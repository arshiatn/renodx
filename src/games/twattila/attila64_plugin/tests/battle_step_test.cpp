/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The battle step row (battle_step.hpp, through its hook in hooks.hpp) against the game's pair resolver: both run on
// the same fake managers, groups, soldiers and pairs in the game's layout, and must make the same calls in the same
// order and leave the same memory, byte for byte.
// - Without the game file: the game's resolver is this file's own transcription of it, its sort and append are fakes
//   at the game's addresses, and the two group kinds' join functions are models of the game's.
// - With the game file: the game's own code runs (mapped at its addresses, its allocator sent to this test's), the
//   group kinds are copies of the game's tables, and the transcription must agree with the game's resolver too. Also
//   there: every code range and table word the row checks, on the file's bytes and in memory, and that nothing jumps
//   into the bytes the hook replaces.
// Cases: seeded random worlds, the hot manager's shape, controls that must differ (an index that misses a holder,
// game code that writes what the row's reasoning says it never writes), each reason for the game's own loop, an entry
// while a call runs, the switch, the status lane and the row's log lines; and the text a batch tool looks for in the
// DLL file.
// The contact split row of the same file (ContactTick, behind hooks.hpp's ContactEntry) has its own part below:
// its tables without the game file, and with it the checked code and table entries byte by byte, the code check's
// lines, and the game's contact pass against the row on fake worlds. The row's helpers go through the engine's task
// queue: the game's own fetch on a fake task manager, the test's lock, unlock and wake at the game's addresses, and
// the test's task threads in the shape of the game's task-thread loop (leftover, skipped, nested and twice-run
// helpers, the lock error, a region stress).
// battle_step_test.exe <renodx_attila64.dll> [<game ELF>]; exit code = failures, or 77 with none when the game-file
// part did not run.

#include <windows.h>
#include <intrin.h>
#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <mutex>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../../prefetch.hpp"

#if !defined(CONTACT_BENCH)
namespace twattila {

// Every address the contact split prefetches while a case arms the recorder, in order. One thread writes it: a case
// arms it for a tick of the step's thread alone and gives it room for that tick; a line past the room fails the case.
static std::vector<uintptr_t> recorded_lines;
static size_t recorded_count = 0;
static bool recorder_armed = false;
// The armed case's own step at every recorded line: it stands in for a second participant, on the recording thread.
static void (*recorder_on_line)() noexcept = nullptr;
static void RecordLine(const void* address) noexcept {
  if (recorder_armed) {
    if (recorded_count < recorded_lines.size()) {
      recorded_lines[recorded_count] = reinterpret_cast<uintptr_t>(address);
    }
    ++recorded_count;
    if (recorder_on_line != nullptr) {
      recorder_on_line();
    }
  }
  PrefetchRead(address);
}

}  // namespace twattila

// The seam, as list_warm_test's: prefetch.hpp is in above, so its own function keeps its name; the row's source below
// is the shipped one, only the name it calls is redirected to the recorder (which calls the real prefetch). Not in the
// bench build: its cells time the shipped twattila::PrefetchRead.
#define PrefetchRead RecordLine
#endif
#include "../hooks.hpp"
#undef PrefetchRead
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::battle_step;
using namespace twattila::attila64_plugin::test;

// The game's fields that only the fakes read, and the fakes' own in bytes the game's code here does not touch.
inline constexpr size_t PAIR_KEY = 0x10;     // a float: the game sorts its pairs by it
inline constexpr size_t PAIR_ANSWER = 0x14;  // the fake pair test's answer
inline constexpr size_t PAIR_BYTES = 0x18;
inline constexpr size_t SOLDIER_VALID = 0x58;  // the fake manager's answer for this soldier
inline constexpr size_t SOLDIER_BYTES = 0x60;
inline constexpr size_t GROUP_MANAGER = 0x10;
inline constexpr size_t GROUP_LIMIT = 0x50;
inline constexpr size_t GROUP_RETIRE_ANSWER = 0x58;
inline constexpr size_t GROUP_BYTES = 0x60;
inline constexpr size_t LIST_CAPACITY = 0x8;
inline constexpr size_t MANAGER_SPARE_GROUPS = 0x100;  // the groups the fake create hands out, in order
inline constexpr size_t MANAGER_SPARE_NEXT = 0x108;
inline constexpr size_t MANAGER_BYTES = 0x110;
// The game's id table is 8196 bytes; the game reads it for any id, so the fake has room for ids up to 131071.
inline constexpr size_t ID_BITS_BYTES = 8196 + 8192 + 12;
inline constexpr uint32_t ID_BITS_LIMIT = 2 * ID_LIMIT;
inline constexpr size_t STORE_BYTES = STORE_USED + 8;
inline constexpr size_t GROUP_JOIN_ONE_SLOT = 0x70 / sizeof(void*);
inline constexpr size_t GROUP_STARTED_SLOT = 0x78 / sizeof(void*);
inline constexpr size_t TABLE_SLOTS = 32;
// A game bool is one byte of a register: the fakes fill the rest.
inline constexpr uintptr_t ANSWER_NOISE = 0x5a5a5a00;
inline constexpr uintptr_t GAME_MALLOC = 0x525f10;
inline constexpr uintptr_t GAME_FREE = 0x525fd0;
// The contact bench's scattered worlds (CONTACT_BENCH): an object and its cell entries each take a slot of their own
// behind the arena's bump part, in the order of `spread_slots`. Empty in every test: all memory is the bump's.
inline constexpr size_t SPREAD_BASE = size_t{16} << 20;
inline constexpr size_t SPREAD_SLOT_BYTES = 0x200;
#if defined(CONTACT_BENCH)
inline constexpr size_t ARENA_BYTES = SPREAD_BASE + (size_t{512} << 20);
#else
inline constexpr size_t ARENA_BYTES = size_t{128} << 20;
#endif

// Every fake object and every allocation of the code under test, front to back: one run's memory is the arena's bytes.
uint8_t* arena = nullptr;
size_t arena_used = 0;
size_t arena_dirty = 0;  // the bytes written since the last clear

void* Take(size_t bytes) {
  void* taken = arena + arena_used;
  arena_used += (bytes + 15) & ~size_t{15};
  if (arena_used > ARENA_BYTES) {
    std::printf("FAIL: the test's arena is full\n");
    ExitProcess(1);
  }
  arena_dirty = std::max(arena_dirty, arena_used);
  return taken;
}

std::vector<uint32_t> spread_slots;
size_t spread_taken = 0;

enum CallKind : uint8_t {
  CALL_SORT,
  CALL_FINISH_SORT,
  CALL_APPEND,
  CALL_PAIR_TEST,
  CALL_VALID,
  CALL_CREATE,
  CALL_RETIRE,
  CALL_RETIRE_TEST,
  CALL_JOIN_TEST,
};
struct Call {
  CallKind kind = CALL_SORT;
  uintptr_t first = 0;
  uintptr_t second = 0;
  uintptr_t third = 0;
  uintptr_t result = 0;
  bool operator==(const Call&) const = default;
};
std::vector<Call> calls;
// The model join test's calls, logged or not: how many the row leaves out.
uint64_t join_tests = 0;

// What a case's fake game code does besides answering.
std::function<void(void* manager, void* pair)> on_pair_test;
std::function<void(void* manager, void* soldier)> on_valid;
std::function<void(void* group)> on_retire_test;

std::vector<std::string> step_lines;
void QuietLog(const char* format, ...) noexcept {
  char line[2048];
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(line, sizeof(line), format, arguments);
  va_end(arguments);
  step_lines.emplace_back(line);
}
size_t LinesWith(std::string_view text) {
  return static_cast<size_t>(
      std::ranges::count_if(step_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

LoaderApi api = {};
PairsFn game_resolver = nullptr;
bool hook_in = false;
uint32_t handled_calls = 0;
// What the plugin's hook holds as the game's function, and the managers it was called for.
std::vector<void*> passed_on;
ATTILA64_GAME_CALL void PassOn(void* manager) noexcept {
  passed_on.push_back(manager);
  game_resolver(manager);
}
// A call of the game's resolver as game code makes it: through the plugin's hook while the hook is in. A call the
// hook did not hand to the game's function was done by the row.
void Resolve(void* manager) {
  if (!hook_in) {
    game_resolver(manager);
    return;
  }
  const size_t passed_before = passed_on.size();
  PairsEntry(manager);
  handled_calls += ((std::find(passed_on.begin() + passed_before, passed_on.end(), manager) == passed_on.end()) ? 1 : 0);
}

ATTILA64_GAME_CALL uintptr_t FakePairTest(void* manager, void* pair) noexcept {
  if (on_pair_test) {
    on_pair_test(manager, pair);
  }
  const uintptr_t result = ANSWER_NOISE | At<uint8_t>(pair, PAIR_ANSWER);
  calls.push_back({CALL_PAIR_TEST, reinterpret_cast<uintptr_t>(manager), reinterpret_cast<uintptr_t>(pair), 0, result});
  return result;
}

ATTILA64_GAME_CALL uintptr_t FakeValid(void* manager, void* soldier) noexcept {
  if (on_valid) {
    on_valid(manager, soldier);
  }
  const uintptr_t result = ANSWER_NOISE | At<uint8_t>(soldier, SOLDIER_VALID);
  calls.push_back({CALL_VALID, reinterpret_cast<uintptr_t>(manager), reinterpret_cast<uintptr_t>(soldier), 0, result});
  return result;
}

// As the game's: the next unused group, empty, then both soldiers through the group's own single join.
ATTILA64_GAME_CALL void* FakeCreate(void* manager, void* first, void* second) noexcept {
  void* group = At<void**>(manager, MANAGER_SPARE_GROUPS)[At<uint32_t>(manager, MANAGER_SPARE_NEXT)];
  ++At<uint32_t>(manager, MANAGER_SPARE_NEXT);
  for (void* soldier : {first, second}) {
    Slot<ManagerTestFn>(group, GROUP_JOIN_ONE_SLOT)(group, soldier);
  }
  calls.push_back({CALL_CREATE, reinterpret_cast<uintptr_t>(manager), reinterpret_cast<uintptr_t>(first),
                   reinterpret_cast<uintptr_t>(second), reinterpret_cast<uintptr_t>(group)});
  return group;
}

ATTILA64_GAME_CALL void FakeRetire(void* manager, void* group) noexcept {
  calls.push_back({CALL_RETIRE, reinterpret_cast<uintptr_t>(manager), reinterpret_cast<uintptr_t>(group)});
}

ATTILA64_GAME_CALL uintptr_t FakeRetireTest(void* group) noexcept {
  if (on_retire_test) {
    on_retire_test(group);
  }
  const uintptr_t result = ANSWER_NOISE | At<uint8_t>(group, GROUP_RETIRE_ANSWER);
  calls.push_back({CALL_RETIRE_TEST, reinterpret_cast<uintptr_t>(group), 0, 0, result});
  return result;
}

// The game's join test of the two indexed kinds: loads only unless the group holds one of the two.
ATTILA64_GAME_CALL uintptr_t ModelJoinTest(void* group, void* first, void* second) noexcept {
  ++join_tests;
  for (uint32_t member = 0; member < At<uint32_t>(group, GROUP_MEMBER_COUNT); ++member) {
    void* held = At<void*>(group, GROUP_MEMBERS + (member * sizeof(void*)));
    if (held == first) return Slot<ManagerTestFn>(group, GROUP_JOIN_ONE_SLOT)(group, second);
    if (held == second) return Slot<ManagerTestFn>(group, GROUP_JOIN_ONE_SLOT)(group, first);
  }
  return ANSWER_NOISE;
}

// Another kind's join test: the same answers, and every call is in the log (the row never leaves one of these out).
ATTILA64_GAME_CALL uintptr_t LoggedJoinTest(void* group, void* first, void* second) noexcept {
  const uintptr_t result = ModelJoinTest(group, first, second);
  calls.push_back({CALL_JOIN_TEST, reinterpret_cast<uintptr_t>(group), reinterpret_cast<uintptr_t>(first),
                   reinterpret_cast<uintptr_t>(second), result});
  return result;
}

// The game's single join: a started group asks its table first (the game's answer is no), a full group says no, then
// the manager's soldier test; a yes appends the soldier and sets its bit. Not in the call log, as the game's own is
// not: what it does shows in the soldier test's call and in the memory.
ATTILA64_GAME_CALL uintptr_t ModelJoinOne(void* group, void* soldier) noexcept {
  uintptr_t result = 0;
  void* manager = At<void*>(group, GROUP_MANAGER);
  const uint32_t count = At<uint32_t>(group, GROUP_MEMBER_COUNT);
  if ((At<uint8_t>(group, GROUP_STARTED) == 0 || (Slot<GroupRetireTestFn>(group, GROUP_STARTED_SLOT)(group) & 0xff) != 0)
      && count < At<uint32_t>(group, GROUP_LIMIT)
      && (Slot<ManagerTestFn>(manager, MANAGER_VALID_SLOT)(manager, soldier) & 0xff) != 0) {
    At<void*>(group, GROUP_MEMBERS + (count * sizeof(void*))) = soldier;
    At<uint32_t>(group, GROUP_MEMBER_COUNT) = count + 1;
    const uint32_t id = At<uint32_t>(soldier, SOLDIER_ID);
    At<uint32_t*>(manager, MANAGER_ID_BITS)[id >> 5] |= 1u << (id & 31);
    result = 1;
  }
  return ANSWER_NOISE | result;
}

ATTILA64_GAME_CALL uintptr_t ModelStarted(void* /*group*/) noexcept { return 0; }

// What the game's code took from the test's allocator while a contact case ran: each block's place in the arena and
// its bytes.
bool note_game_memory = false;
std::vector<std::pair<size_t, size_t>> game_memory;
ATTILA64_GAME_CALL void* TestMalloc(size_t bytes, uint32_t /*heap*/) noexcept {
  void* taken = Take(bytes);
  if (note_game_memory) {
    game_memory.emplace_back(static_cast<size_t>(static_cast<uint8_t*>(taken) - arena), bytes);
  }
  return taken;
}
ATTILA64_GAME_CALL void TestFree(void* /*memory*/) noexcept {}

// The fakes at the game's addresses while the game file is not mapped: any fixed order of the pairs does for a sort.
ATTILA64_GAME_CALL void FakeSortPairs(void*** first, void*** last, uint64_t depth) noexcept {
  calls.push_back({CALL_SORT, reinterpret_cast<uintptr_t>(*first), reinterpret_cast<uintptr_t>(*last), depth});
  std::stable_sort(*first, *last, [](void* left, void* right) { return At<float>(left, PAIR_KEY) < At<float>(right, PAIR_KEY); });
}
ATTILA64_GAME_CALL void FakeFinishSort(void*** first, void*** last) noexcept {
  calls.push_back({CALL_FINISH_SORT, reinterpret_cast<uintptr_t>(*first), reinterpret_cast<uintptr_t>(*last)});
}
// The game's append: one slot at first, then double, the old memory freed.
ATTILA64_GAME_CALL void FakeAppend(void* list, void* group) noexcept {
  const uint32_t count = At<uint32_t>(list, LIST_COUNT);
  if (At<uint32_t>(list, LIST_CAPACITY) == 0) {
    At<uint32_t>(list, LIST_CAPACITY) = 1;
    At<void**>(list, LIST_GROUPS) = static_cast<void**>(TestMalloc(sizeof(void*), 0));
  } else if (count >= At<uint32_t>(list, LIST_CAPACITY)) {
    void** old_groups = At<void**>(list, LIST_GROUPS);
    At<uint32_t>(list, LIST_CAPACITY) *= 2;
    At<void**>(list, LIST_GROUPS) = static_cast<void**>(TestMalloc(At<uint32_t>(list, LIST_CAPACITY) * sizeof(void*), 0));
    std::copy_n(old_groups, count, At<void**>(list, LIST_GROUPS));
    TestFree(old_groups);
  }
  At<void**>(list, LIST_GROUPS)[count] = group;
  At<uint32_t>(list, LIST_COUNT) = count + 1;
  calls.push_back({CALL_APPEND, reinterpret_cast<uintptr_t>(list), reinterpret_cast<uintptr_t>(group)});
}

// The game's resolver, written from its code a second time and on its own: plain numbers, no word of battle_step.hpp
// but the call types and the three addresses. With the game file mapped it must agree with the game's own.
ATTILA64_GAME_CALL void Transcription(void* manager) noexcept {
  const auto yes = [](uintptr_t answer) { return (answer & 0xff) != 0; };
  if (const uint32_t pair_count = At<uint32_t>(manager, 0x1c); pair_count != 0) {
    void** const pairs = At<void**>(manager, 0x20);
    uint64_t depth = 0;
    for (uint32_t rest = pair_count; rest > 1; rest >>= 1) {
      depth += 2;
    }
    void** first_end = pairs;
    void** last_end = pairs + pair_count;
    reinterpret_cast<SortPairsFn>(0x7ea860)(&first_end, &last_end, depth);
    void** first_end_again = pairs;
    void** last_end_again = pairs + pair_count;
    reinterpret_cast<FinishPairSortFn>(0x7ea9c0)(&first_end_again, &last_end_again);
    if (At<uint32_t>(manager, 0x1c) != 0) {
      void** pair_slot = At<void**>(manager, 0x20);
      do {
        void* pair = *pair_slot;
        if (yes(Slot<ManagerTestFn>(manager, 8)(manager, pair))) {
          void* first = At<void*>(pair, 0);
          void* second = At<void*>(pair, 8);
          const uint32_t* bits = At<const uint32_t*>(manager, 0xd8);
          const uint32_t first_id = At<uint32_t>(first, 0x54);
          const uint32_t second_id = At<uint32_t>(second, 0x54);
          const uint32_t first_bit = bits[first_id >> 5] & (1u << (first_id & 31));
          const uint32_t second_bit = bits[second_id >> 5] & (1u << (second_id & 31));
          if (first_bit == 0 && second_bit == 0) {
            if (yes(Slot<ManagerTestFn>(manager, 5)(manager, first)) && yes(Slot<ManagerTestFn>(manager, 5)(manager, second))) {
              void* group = Slot<CreateGroupFn>(manager, 3)(manager, first, second);
              reinterpret_cast<AppendGroupFn>(0x7e0570)(static_cast<uint8_t*>(manager) + 0xc0, group);
            }
          } else if (first_bit == 0 || second_bit == 0) {
            for (const size_t list : {size_t{0xc0}, size_t{0xa8}}) {
              if (At<uint32_t>(manager, list + 0xc) == 0) continue;
              void** group_slot = At<void**>(manager, list + 0x10);
              bool joined = false;
              do {
                joined = yes(Slot<GroupJoinFn>(*group_slot, 6)(*group_slot, first, second));
                ++group_slot;
              } while (!joined && group_slot != At<void**>(manager, list + 0x10) + At<uint32_t>(manager, list + 0xc));
            }
          }
        }
        ++pair_slot;
      } while (pair_slot != At<void**>(manager, 0x20) + At<uint32_t>(manager, 0x1c));
    }
  }
  uint32_t position = At<uint32_t>(manager, 0xb4) - 1;
  if (position != UINT32_MAX) {
    uint32_t count = 0;
    do {
      void* group = At<void**>(manager, 0xb8)[position];
      if (yes(Slot<GroupRetireTestFn>(group, 4)(group))) {
        Slot<RetireGroupFn>(manager, 4)(manager, group);
        count = At<uint32_t>(manager, 0xb4) - 1;
        At<void**>(manager, 0xb8)[position] = At<void**>(manager, 0xb8)[count];
        At<uint32_t>(manager, 0xb4) = count;
      } else {
        count = At<uint32_t>(manager, 0xb4);
      }
      --position;
    } while (position < count);
  }
  if (At<uint32_t>(manager, 0xcc) != 0) {
    void** group_slot = At<void**>(manager, 0xd0);
    do {
      void* group = *group_slot;
      if (yes(Slot<GroupRetireTestFn>(group, 4)(group))) {
        Slot<RetireGroupFn>(manager, 4)(manager, group);
      } else {
        reinterpret_cast<AppendGroupFn>(0x7e0570)(static_cast<uint8_t*>(manager) + 0xa8, group);
      }
      ++group_slot;
    } while (group_slot != At<void**>(manager, 0xd0) + At<uint32_t>(manager, 0xcc));
  }
  At<uint32_t>(manager, 0x1c) = 0;
  void* store = At<void*>(manager, 0x30);
  At<void*>(manager, 0x38) = store;
  if (store != nullptr) {
    At<uint32_t>(store, 0x5dc8) = 0;
  }
  const uint32_t table_count = At<uint32_t>(manager, 0x6c);
  for (uint32_t entry = 0; entry != table_count; ++entry) {
    At<void**>(manager, 0x70)[entry] = nullptr;
  }
  At<uint32_t>(manager, 0xcc) = 0;
}

// The tables of the fake objects: the manager's (and a second one that is not the hot manager's), the two indexed
// group kinds' (models here, copies of the game's with the game file) and another kind's.
std::array<void*, TABLE_SLOTS> manager_table = {};
std::array<void*, TABLE_SLOTS> other_manager_table = {};
std::array<std::array<void*, TABLE_SLOTS>, 2> group_tables = {};
std::array<void*, TABLE_SLOTS> other_group_table = {};

// The fake objects, in the game's layout. Lists and pairs are filled in place: their memory holds `capacity` slots.
void* NewManager(void** table, uint32_t old_capacity, uint32_t new_capacity, uint32_t pair_capacity, uint32_t spare_groups) {
  void* manager = Take(MANAGER_BYTES);
  At<void**>(manager, 0) = table;
  At<void*>(manager, MANAGER_PAIRS) = Take(pair_capacity * sizeof(void*));
  for (const auto [list, capacity] : {std::pair{OLD_LIST, old_capacity}, std::pair{NEW_LIST, new_capacity}}) {
    At<uint32_t>(manager, MANAGER_LISTS[list] + LIST_CAPACITY) = capacity;
    At<void*>(manager, MANAGER_LISTS[list] + LIST_GROUPS) = ((capacity != 0) ? Take(capacity * sizeof(void*)) : nullptr);
  }
  At<void*>(manager, MANAGER_ID_BITS) = Take(ID_BITS_BYTES);
  At<void*>(manager, MANAGER_SPARE_GROUPS) = Take(spare_groups * sizeof(void*));
  // What the resolver resets at its end, set to something else.
  void* store = Take(STORE_BYTES);
  At<uint32_t>(store, STORE_USED) = 77;
  At<void*>(manager, MANAGER_STORE_FIRST) = store;
  At<void*>(manager, MANAGER_STORE_CURRENT) = manager;
  At<uint32_t>(manager, MANAGER_TABLE_COUNT) = 3;
  At<void**>(manager, MANAGER_TABLE) = static_cast<void**>(Take(3 * sizeof(void*)));
  std::fill_n(At<void**>(manager, MANAGER_TABLE), 3, manager);
  return manager;
}
void* NewSoldier(uint32_t id) {
  void* soldier = Take(SOLDIER_BYTES);
  At<uint32_t>(soldier, SOLDIER_ID) = id;
  At<uint8_t>(soldier, SOLDIER_VALID) = 1;
  return soldier;
}
void* NewGroup(void* manager, void** table, uint32_t limit) {
  void* group = Take(GROUP_BYTES);
  At<void**>(group, 0) = table;
  At<void*>(group, GROUP_MANAGER) = manager;
  At<uint32_t>(group, GROUP_LIMIT) = limit;
  return group;
}
void SetBit(void* manager, void* soldier) {
  const uint32_t id = At<uint32_t>(soldier, SOLDIER_ID);
  At<uint32_t*>(manager, MANAGER_ID_BITS)[id >> 5] |= 1u << (id & 31);
}
void AddMember(void* group, void* soldier) {
  At<void*>(group, GROUP_MEMBERS + (At<uint32_t>(group, GROUP_MEMBER_COUNT) * sizeof(void*))) = soldier;
  ++At<uint32_t>(group, GROUP_MEMBER_COUNT);
}
void AddToList(void* manager, uint32_t list, void* group) {
  At<void**>(manager, MANAGER_LISTS[list] + LIST_GROUPS)[At<uint32_t>(manager, MANAGER_LISTS[list] + LIST_COUNT)] = group;
  ++At<uint32_t>(manager, MANAGER_LISTS[list] + LIST_COUNT);
}
void* AddPair(void* manager, void* first, void* second, float key) {
  void* pair = Take(PAIR_BYTES);
  At<void*>(pair, 0) = first;
  At<void*>(pair, PAIR_SECOND) = second;
  At<float>(pair, PAIR_KEY) = key;
  At<uint8_t>(pair, PAIR_ANSWER) = 1;
  At<void**>(manager, MANAGER_PAIRS)[At<uint32_t>(manager, MANAGER_PAIR_COUNT)] = pair;
  ++At<uint32_t>(manager, MANAGER_PAIR_COUNT);
  return pair;
}
// A group of one indexed kind in the older list, its members with their bits set.
void* AddOldGroup(void* manager, std::initializer_list<void*> members, uint32_t limit = MEMBER_LIMIT) {
  void* group = NewGroup(manager, group_tables[0].data(), limit);
  for (void* soldier : members) {
    AddMember(group, soldier);
    SetBit(manager, soldier);
  }
  AddToList(manager, OLD_LIST, group);
  return group;
}

void ClearArena() {
  std::memset(arena, 0, arena_dirty);
  arena_used = 0;
  arena_dirty = 0;
}
// A small manager for a hand-made case: room for 64 groups a list and 64 pairs, 16 groups of limit 2 to hand out.
void* NewScene(void** table = manager_table.data()) {
  void* manager = NewManager(table, 64, 64, 64, 16);
  for (uint32_t spare = 0; spare < 16; ++spare) {
    At<void**>(manager, MANAGER_SPARE_GROUPS)[spare] = NewGroup(manager, group_tables[spare % 2].data(), 2);
  }
  return manager;
}

// One run of the resolver on the world as it was kept: the calls it made and the arena after it.
struct Outcome {
  std::vector<Call> calls;
  std::vector<uint8_t> memory;
  uint32_t reasons = 0;  // battle_step's reasons_logged after it
  uint32_t handled = 0;  // the calls the row did itself
};
std::vector<uint8_t> world;
void KeepWorld() { world.assign(arena, arena + arena_used); }
// `fresh`: the row's own state as at the game's start (its sticky status, its once-only lines, a stale `nested`).
Outcome Run(void* manager, PairsFn game, bool hooked, bool fresh = true) {
  std::memcpy(arena, world.data(), world.size());
  std::memset(arena + world.size(), 0, arena_dirty - world.size());
  arena_used = world.size();
  arena_dirty = world.size();
  calls.clear();
  if (fresh) {
    step_lines.clear();
    state.partly = false;
    state.reasons_logged = 0;
    state.active_logged = false;
    state.nested.store(false);
  }
  game_resolver = game;
  hook_in = hooked;
  handled_calls = 0;
  passed_on.clear();
  Resolve(manager);
  return {.calls = calls,
          .memory = std::vector<uint8_t>(arena, arena + arena_dirty),
          .reasons = state.reasons_logged,
          .handled = handled_calls};
}
bool Same(const Outcome& left, const Outcome& right) { return left.calls == right.calls && left.memory == right.memory; }

// The game's resolver first (with the game file its own code, then the transcription).
std::vector<PairsFn> games;
// The world as built now, through every game resolver without the hook and through the hook: all the same. Returns
// the hooked run.
Outcome ExpectSame(void* manager, const char* what) {
  KeepWorld();
  const Outcome game = Run(manager, games[0], false);
  bool same = true;
  for (size_t other = 1; other < games.size(); ++other) {
    same = same && Same(game, Run(manager, games[other], false));
  }
  Outcome hooked = Run(manager, games[0], true);
  Expect(same && Same(game, hooked), what);
  return hooked;
}
// A control on the world as it was kept: its fake game code breaks what the row stands on, so the hooked run must
// differ.
void ExpectDifferent(void* manager, const char* what) {
  const Outcome game = Run(manager, games[0], false);
  Expect(!Same(game, Run(manager, games[0], true)), what);
}

struct Shape {
  uint32_t soldiers = 0;
  uint32_t old_groups = 0;
  uint32_t new_groups = 0;
  uint32_t pairs = 0;
  uint32_t limit = 0;  // a group's member limit; 0: 1..5 each
  bool high_ids = false;
  bool shared_ids = false;
  bool other_kind_listed = false;
  bool other_kind_created = false;
  bool repeated_groups = false;
  bool over_full = false;
};

// A random world of `shape`: soldiers in and out of groups (in two groups, with and without their bit), groups of
// both indexed kinds (started ones, full ones, empty ones), pairs of every bit state with equal sort keys, and each
// answer byte 0, 1 or another value.
void* BuildWorld(std::mt19937_64* random, const Shape& shape) {
  const auto below = [&](uint32_t limit) { return static_cast<uint32_t>((*random)() % limit); };
  const auto chance = [&](uint32_t percent) { return below(100) < percent; };
  const auto answer = [&](uint32_t yes_percent) {
    return static_cast<uint8_t>(chance(yes_percent) ? 1 : (chance(50) ? 0 : 0xfe));
  };
  ClearArena();
  void* manager = NewManager(manager_table.data(), shape.old_groups + below(3), shape.new_groups + below(3), shape.pairs,
                             shape.pairs);
  if (chance(20)) {
    At<void*>(manager, MANAGER_STORE_FIRST) = nullptr;
  }
  At<uint32_t>(manager, MANAGER_TABLE_COUNT) = below(4);
  if (shape.new_groups == 0 && chance(50)) {
    At<uint32_t>(manager, MANAGER_LISTS[NEW_LIST] + LIST_CAPACITY) = 0;
    At<void*>(manager, MANAGER_LISTS[NEW_LIST] + LIST_GROUPS) = nullptr;
  }

  std::vector<void*> soldiers;
  const uint32_t id_offset = below(ID_LIMIT);
  for (uint32_t soldier = 0; soldier < shape.soldiers; ++soldier) {
    uint32_t id = ((soldier * 40503u) + id_offset) % ID_LIMIT;  // distinct below ID_LIMIT
    if (shape.shared_ids && soldier != 0 && chance(10)) {
      id = At<uint32_t>(soldiers[below(soldier)], SOLDIER_ID);
    }
    if (shape.high_ids && chance(10)) {
      id = std::array<uint32_t, 5>{ID_LIMIT - 1, ID_LIMIT, ID_LIMIT + 1, 100000 + below(1000), ID_BITS_LIMIT - 1}[below(5)];
    }
    soldiers.push_back(NewSoldier(id));
    At<uint8_t>(soldiers.back(), SOLDIER_VALID) = answer(85);
    if (chance(5)) {
      SetBit(manager, soldiers.back());
    }
  }
  const auto any_soldier = [&] { return soldiers[below(shape.soldiers)]; };

  std::vector<void*> groups;
  std::vector<void*> members;
  const auto new_group = [&](bool created) {
    void** table = group_tables[below(2)].data();
    if ((created ? shape.other_kind_created : shape.other_kind_listed) && chance(created ? 10 : 3)) {
      table = other_group_table.data();
    }
    void* group = NewGroup(manager, table, ((shape.limit != 0) ? shape.limit : 1 + below(MEMBER_LIMIT)));
    At<uint8_t>(group, GROUP_STARTED) = (chance(10) ? 1 : 0);
    At<uint8_t>(group, GROUP_RETIRE_ANSWER) = answer(20);
    return group;
  };
  for (const auto [list, count] : {std::pair{OLD_LIST, shape.old_groups}, std::pair{NEW_LIST, shape.new_groups}}) {
    for (uint32_t position = 0; position < count; ++position) {
      if (shape.repeated_groups && !groups.empty() && chance(5)) {
        AddToList(manager, list, groups[below(static_cast<uint32_t>(groups.size()))]);
        continue;
      }
      void* group = new_group(false);
      const uint32_t limit = At<uint32_t>(group, GROUP_LIMIT);
      const uint32_t member_count = (chance(70) ? limit : below(limit + 1));
      for (uint32_t member = 0; member < member_count; ++member) {
        void* soldier = any_soldier();
        AddMember(group, soldier);
        members.push_back(soldier);
        if (chance(95)) {
          SetBit(manager, soldier);
        }
      }
      // More members than the array holds: the count's own bytes are the sixth slot.
      if (shape.over_full && chance(3)) {
        At<uint32_t>(group, GROUP_MEMBER_COUNT) = MEMBER_LIMIT + 1;
      }
      AddToList(manager, list, group);
      groups.push_back(group);
    }
  }
  for (uint32_t spare = 0; spare < shape.pairs; ++spare) {
    At<void**>(manager, MANAGER_SPARE_GROUPS)[spare] = new_group(true);
  }
  for (uint32_t pair = 0; pair < shape.pairs; ++pair) {
    void* first = ((!members.empty() && chance(60)) ? members[below(static_cast<uint32_t>(members.size()))] : any_soldier());
    void* second = (chance(3) ? first : any_soldier());
    if (chance(50)) {
      std::swap(first, second);
    }
    At<uint8_t>(AddPair(manager, first, second, static_cast<float>(below(8))), PAIR_ANSWER) = answer(90);
  }
  return manager;
}

// Every case on the tables and resolvers set up now.
void RunCases(const char* label, uint32_t random_cases, uint32_t hot_cases, uint64_t seed) {
  std::printf("  %s: %u random worlds, %u of the hot manager's shape\n", label, random_cases, hot_cases);
  const int failures_before = failures;
  state.code_read.store(true);
  block.core_wanted.store(CORE_STEP);
  on_pair_test = nullptr;
  on_valid = nullptr;

  // Random worlds: mostly small, some with lists of hundreds, a few of 2000.
  std::mt19937_64 random(seed);
  const auto below = [&](uint32_t limit) { return static_cast<uint32_t>(random() % limit); };
  uint32_t whole = 0;
  std::array<uint32_t, REASON_COUNT> with_reason = {};
  join_tests = 0;
  uint64_t game_join_tests = 0;
  for (uint32_t world_index = 0; world_index < random_cases + hot_cases; ++world_index) {
    Shape shape;
    if (world_index >= random_cases) {
      // Limit 2, thousands of groups, most pairs with one soldier in a group.
      shape = {.soldiers = 12000, .old_groups = 5000, .new_groups = below(20), .pairs = 1000, .limit = 2};
    } else {
      const uint32_t size = below(200);
      const uint32_t most_groups = ((size == 0) ? 2000 : ((size < 10) ? 300 : 12));
      shape = {.soldiers = 2 + below(3 * most_groups),
               .old_groups = below(most_groups + 1),
               .new_groups = below((most_groups / 2) + 1),
               .pairs = below((size < 10) ? 200 : 30),
               .limit = ((below(3) == 0) ? 2u : 0u),
               .high_ids = below(100) < 15,
               .shared_ids = below(100) < 15,
               .other_kind_listed = below(100) < 5,
               .other_kind_created = below(100) < 10,
               .repeated_groups = below(100) < 10,
               .over_full = below(100) < 3};
    }
    void* manager = BuildWorld(&random, shape);
    KeepWorld();
    const uint64_t join_tests_before = join_tests;
    const Outcome game = Run(manager, games[0], false);
    game_join_tests += join_tests - join_tests_before;
    bool same = true;
    for (size_t other = 1; other < games.size(); ++other) {
      same = same && Same(game, Run(manager, games[other], false));
    }
    const uint64_t join_tests_between = join_tests;
    const Outcome hooked = Run(manager, games[0], true);
    join_tests -= join_tests_between - join_tests_before;  // only the hooked runs stay counted
    ++checks;
    if (!same || !Same(game, hooked)) {
      ++failures;
      std::printf("FAIL: %s world %u (seed %llu): %s\n", label, world_index, seed,
                  (same ? "the row differs from the game's resolver" : "the game's resolvers differ"));
    }
    whole += ((hooked.handled != 0 && hooked.reasons == 0) ? 1 : 0);
    for (uint32_t reason = 1; reason < REASON_COUNT; ++reason) {
      with_reason[reason] += (hooked.reasons >> reason) & 1u;
    }
  }
  std::printf("    done by the index alone: %u; with the game's loop for type %u, id %u, pool %u, changed members %u, nested %u\n",
              whole, with_reason[REASON_TYPE], with_reason[REASON_ID], with_reason[REASON_POOL], with_reason[REASON_MEMBERS],
              with_reason[REASON_NESTED]);
  // With the game's own join test in the tables only the other kind's calls are counted.
  if (group_tables[0][GROUP_JOIN_SLOT] == reinterpret_cast<void*>(&ModelJoinTest)) {
    std::printf("    model join tests: the game's resolver %llu, the row %llu\n", game_join_tests, join_tests);
    Expect(join_tests * 4 < game_join_tests, "the row leaves most join tests out");
  }
  Expect(whole * 2 > random_cases && with_reason[REASON_TYPE] != 0 && with_reason[REASON_ID] != 0,
         "the random worlds reach the index and the game's loop");

  // Controls that must differ. An index that misses a holder: X is in a group, the pair (X, E) joins E to it.
  {
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    AddPair(manager, held, NewSoldier(12), 0.f);
    ExpectSame(manager, "control base: the pair's second soldier joins the first one's group");
    on_pair_test = [](void*, void*) { index.entries[10].generation = 0; };
    ExpectDifferent(manager, "control: an index without a holder's entry is found");
    on_pair_test = nullptr;
  }
  // Game code that writes another group's member, and game code that writes a soldier's id: the row's reasoning says
  // neither happens, and the comparison finds both.
  for (const bool writes_id : {false, true}) {
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* other_held = NewSoldier(11);
    void* group = AddOldGroup(manager, {held});
    AddOldGroup(manager, {other_held});
    void* refused = NewSoldier(20);
    At<uint8_t>(refused, SOLDIER_VALID) = 0;
    void* stranger = NewSoldier(30);
    AddPair(manager, refused, NewSoldier(21), 0.f);
    AddPair(manager, (writes_id ? held : stranger), other_held, 1.f);
    on_valid = [=](void*, void* soldier) {
      if (soldier != refused) return;
      if (writes_id) {
        At<uint32_t>(held, SOLDIER_ID) = 22;
      } else {
        AddMember(group, stranger);
      }
    };
    KeepWorld();
    ExpectDifferent(manager, (writes_id ? "control: game code that writes a soldier's id is found"
                                        : "control: game code that writes another group's member is found"));
    on_valid = nullptr;
  }

  // Each reason for the game's own loop, with its line once however often it happens.
  // Also: the row's lane says partly, and the row is free again for the next call.
  const auto expect_reason = [&](void* manager, Reason reason, uint32_t handled, const char* what) {
    block.engine_status.store(uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT);
    const Outcome hooked = ExpectSame(manager, what);
    char line[96];
    std::snprintf(line, sizeof(line), "renodx_attila64: battle step: partly (%s)", REASON_WORDS[reason]);
    const bool partly = block.engine_status.load() == (uint32_t{ENGINE_PARTLY} << ENGINE_STEP_SHIFT);
    const Outcome again = Run(manager, games[0], true, false);
    Expect(hooked.reasons == (1u << reason) && hooked.handled == handled && Same(hooked, again) && LinesWith(line) == 1
               && LinesWith("battle step: ") == 1 && state.partly && partly && !state.busy.load(),
           what);
  };
  {
    // Another kind of group in a list: the game's function.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    AddToList(manager, OLD_LIST, NewGroup(manager, other_group_table.data(), 2));
    AddPair(manager, held, NewSoldier(12), 0.f);
    expect_reason(manager, REASON_TYPE, 0, "type: another kind of group in a list leaves the call to the game");
  }
  {
    // The same group twice in a list, with a member.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddToList(manager, OLD_LIST, AddOldGroup(manager, {held}));
    AddPair(manager, held, NewSoldier(12), 0.f);
    expect_reason(manager, REASON_TYPE, 0, "type: a group with a member listed twice leaves the call to the game");
  }
  {
    // The same empty group twice: nothing to index, the row does the call.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    AddToList(manager, OLD_LIST, AddOldGroup(manager, {}));
    AddPair(manager, held, NewSoldier(12), 0.f);
    const Outcome hooked = ExpectSame(manager, "an empty group listed twice is no reason");
    Expect(hooked.reasons == 0 && hooked.handled == 1, "an empty group listed twice: done by the index");
  }
  {
    // A started group is not indexed and never asked: its join test changes nothing whatever it holds. Its members
    // are not read either: one here has an id past the table, the other is no soldier at all. The pair's soldier it
    // holds joins nothing; the next pair is the index's as ever.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* in_started = NewSoldier(11);
    void* started = AddOldGroup(manager, {NewSoldier(ID_LIMIT + 4464), in_started});
    AddMember(started, reinterpret_cast<void*>(uintptr_t{8}));
    At<uint8_t>(started, GROUP_STARTED) = 1;
    AddOldGroup(manager, {held});
    AddPair(manager, in_started, NewSoldier(12), 0.f);
    AddPair(manager, held, NewSoldier(13), 1.f);
    const Outcome hooked = ExpectSame(manager, "a started group is never asked");
    Expect(hooked.reasons == 0 && hooked.handled == 1, "a started group: not indexed, its members not read");
  }
  {
    // The manager hands out a group of another kind: the game's loop from there on, every call of that kind logged.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    At<void**>(manager, MANAGER_SPARE_GROUPS)[0] = NewGroup(manager, other_group_table.data(), 2);
    void* first_new = NewSoldier(20);
    AddPair(manager, first_new, NewSoldier(21), 0.f);
    AddPair(manager, first_new, NewSoldier(22), 1.f);
    AddPair(manager, held, NewSoldier(23), 2.f);
    expect_reason(manager, REASON_TYPE, 1, "type: a new group of another kind, the game's loop for the rest");
  }
  {
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(ID_LIMIT + 4464);
    AddOldGroup(manager, {held});
    AddPair(manager, held, NewSoldier(12), 0.f);
    expect_reason(manager, REASON_ID, 0, "id: a member's id past the table leaves the call to the game");
  }
  {
    // A soldier with such an id that is in no group: no reason, it has no candidates.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    void* distant = NewSoldier(ID_LIMIT + 4464);
    SetBit(manager, distant);
    AddPair(manager, distant, NewSoldier(12), 0.f);
    AddPair(manager, NewSoldier(13), held, 1.f);
    const Outcome hooked = ExpectSame(manager, "a pair soldier's id past the table is no reason");
    Expect(hooked.reasons == 0 && hooked.handled == 1, "a pair soldier's id past the table: done by the index");
  }
  {
    // After a reason the index takes nothing more in: a new group of another kind then is no second reason.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    At<void**>(manager, MANAGER_SPARE_GROUPS)[0] = NewGroup(manager, other_group_table.data(), 2);
    AddPair(manager, held, NewSoldier(ID_LIMIT + 4464), 0.f);
    AddPair(manager, NewSoldier(20), NewSoldier(21), 1.f);
    expect_reason(manager, REASON_ID, 1, "id: a soldier past the table joins, and a later new group is no second reason");
  }
  {
    // An entry while the manager makes the new group (its second question about the pair's first soldier, from the
    // group's single join): nested is the reason, and the new group, of another kind here, is not looked at.
    ClearArena();
    void* manager = NewScene();
    At<void**>(manager, MANAGER_SPARE_GROUPS)[0] = NewGroup(manager, other_group_table.data(), 2);
    void* first_new = NewSoldier(20);
    AddPair(manager, first_new, NewSoldier(21), 0.f);
    void* inner = NewScene();
    void* inner_held = NewSoldier(10);
    AddOldGroup(inner, {inner_held});
    AddPair(inner, inner_held, NewSoldier(12), 0.f);
    At<uint8_t>(first_new, SOLDIER_VALID) = 1;
    on_valid = [=](void* asked, void* soldier) {
      // The spare byte behind the answer counts the questions about this soldier.
      if (asked == manager && soldier == first_new && ++At<uint8_t>(first_new, SOLDIER_VALID + 1) == 2) {
        Resolve(inner);
      }
    };
    expect_reason(manager, REASON_NESTED, 1, "nested: an entry while the manager makes a new group");
    on_valid = nullptr;
  }
  {
    // An entry after the pairs, from a group's "take me back" answer: the call was the index's, and still says so.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* group = AddOldGroup(manager, {held});
    AddPair(manager, held, NewSoldier(12), 0.f);
    void* inner = NewScene();
    void* inner_held = NewSoldier(10);
    AddOldGroup(inner, {inner_held});
    AddPair(inner, inner_held, NewSoldier(12), 0.f);
    on_retire_test = [=](void* asked) {
      if (asked == group && At<uint32_t>(inner, MANAGER_PAIR_COUNT) != 0) {
        Resolve(inner);
      }
    };
    expect_reason(manager, REASON_NESTED, 1, "nested: an entry after the pairs, in the game's two loops over the lists");
    on_retire_test = nullptr;
  }
  {
    // Fake game code gives the older list other memory (the same groups) under one pair's loop: the second candidate
    // is not taken from it, the game's loop goes on in the memory it read.
    ClearArena();
    void* manager = NewScene();
    void* in_both = NewSoldier(10);
    AddOldGroup(manager, {in_both});
    AddOldGroup(manager, {in_both});
    void* joins = NewSoldier(12);
    At<uint8_t>(joins, SOLDIER_VALID) = 0;
    AddPair(manager, in_both, joins, 0.f);
    void** moved = static_cast<void**>(Take(64 * sizeof(void*)));
    std::copy_n(At<void**>(manager, MANAGER_LISTS[OLD_LIST] + LIST_GROUPS), 2, moved);
    on_valid = [=](void* asked, void* soldier) {
      if (asked != manager || soldier != joins) return;
      // The first group's question gets a no and moves the list; the second group's gets a yes.
      if (At<void**>(manager, MANAGER_LISTS[OLD_LIST] + LIST_GROUPS) == moved) {
        At<uint8_t>(joins, SOLDIER_VALID) = 1;
      } else {
        At<void**>(manager, MANAGER_LISTS[OLD_LIST] + LIST_GROUPS) = moved;
      }
    };
    expect_reason(manager, REASON_MEMBERS, 1, "changed members: the list's memory moved under a pair's loop");
    on_valid = nullptr;
  }
  {
    // An entry during the join test of a candidate at the list's end, which then says no: the game's loop is at its
    // end too. Behind the end, a group of another kind, as above.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    At<void**>(manager, MANAGER_LISTS[OLD_LIST] + LIST_GROUPS)[1] = NewGroup(manager, other_group_table.data(), 2);
    void* refused = NewSoldier(12);
    At<uint8_t>(refused, SOLDIER_VALID) = 0;
    AddPair(manager, held, refused, 0.f);
    void* inner = NewScene();
    void* inner_held = NewSoldier(10);
    AddOldGroup(inner, {inner_held});
    AddPair(inner, inner_held, NewSoldier(13), 0.f);
    on_valid = [=](void* asked, void* soldier) {
      if (asked == manager && soldier == refused && At<uint32_t>(inner, MANAGER_PAIR_COUNT) != 0) {
        Resolve(inner);
      }
    };
    expect_reason(manager, REASON_NESTED, 1, "nested: an entry during the last candidate's join test, which says no");
    on_valid = nullptr;
  }
  {
    // More groups than the pool is sure to hold: one empty group listed 52429 times.
    ClearArena();
    const uint32_t group_count = (NODE_CAPACITY / MEMBER_LIMIT) + 1;
    void* manager = NewManager(manager_table.data(), group_count, 0, 1, 1);
    void* group = NewGroup(manager, group_tables[0].data(), 2);
    for (uint32_t position = 0; position < group_count; ++position) {
      AddToList(manager, OLD_LIST, group);
    }
    At<void**>(manager, MANAGER_SPARE_GROUPS)[0] = NewGroup(manager, group_tables[0].data(), 2);
    AddPair(manager, NewSoldier(10), NewSoldier(12), 0.f);
    expect_reason(manager, REASON_POOL, 0, "pool: more groups than the pool holds leaves the call to the game");
  }
  {
    // The pool runs out during the call: 52428 full groups use all but four nodes, and the third new group does not
    // fit. The last pair then runs the game's loop over every group.
    ClearArena();
    const uint32_t group_count = NODE_CAPACITY / MEMBER_LIMIT;
    void* manager = NewManager(manager_table.data(), group_count, 4, 4, 4);
    std::array<void*, MEMBER_LIMIT - 1> in_every_group = {};
    for (uint32_t soldier = 0; soldier < in_every_group.size(); ++soldier) {
      in_every_group[soldier] = NewSoldier(60001 + soldier);
      SetBit(manager, in_every_group[soldier]);
    }
    for (uint32_t position = 0; position < group_count; ++position) {
      void* group = NewGroup(manager, group_tables[position % 2].data(), MEMBER_LIMIT);
      void* own = NewSoldier(position);
      AddMember(group, own);
      SetBit(manager, own);
      for (void* soldier : in_every_group) {
        AddMember(group, soldier);
      }
      AddToList(manager, OLD_LIST, group);
    }
    void* first_new = NewSoldier(61001);
    AddPair(manager, first_new, NewSoldier(61002), 0.f);
    for (uint32_t pair = 1; pair < 3; ++pair) {
      AddPair(manager, NewSoldier(61001 + (2 * pair)), NewSoldier(61002 + (2 * pair)), static_cast<float>(pair));
    }
    AddPair(manager, first_new, NewSoldier(61009), 3.f);
    for (uint32_t spare = 0; spare < 4; ++spare) {
      At<void**>(manager, MANAGER_SPARE_GROUPS)[spare] = NewGroup(manager, group_tables[0].data(), 2);
    }
    expect_reason(manager, REASON_POOL, 1, "pool: a pool that runs out during the call, the game's loop for the rest");
  }
  {
    // Fake game code shortens the older list under the loop: a candidate's place is past the end.
    ClearArena();
    void* manager = NewScene();
    AddOldGroup(manager, {NewSoldier(10)});
    void* last_held = NewSoldier(11);
    AddOldGroup(manager, {last_held});
    void* refused = NewSoldier(20);
    At<uint8_t>(refused, SOLDIER_VALID) = 0;
    AddPair(manager, refused, NewSoldier(21), 0.f);
    AddPair(manager, last_held, NewSoldier(22), 1.f);
    on_valid = [=](void*, void* soldier) {
      if (soldier == refused) {
        At<uint32_t>(manager, MANAGER_LISTS[OLD_LIST] + LIST_COUNT) = 1;
      }
    };
    expect_reason(manager, REASON_MEMBERS, 1, "changed members: a candidate past the list's end, the game's loop");
    on_valid = nullptr;
  }
  {
    // Fake game code takes a member out of the group whose join test runs (the manager's soldier test, called from
    // the single join).
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* leaves = NewSoldier(11);
    void* group = AddOldGroup(manager, {leaves, held});
    void* joins = NewSoldier(12);
    AddPair(manager, held, joins, 0.f);
    AddPair(manager, held, NewSoldier(13), 1.f);
    on_valid = [=](void*, void* soldier) {
      if (soldier == joins) {
        At<void*>(group, GROUP_MEMBERS) = held;
        At<uint32_t>(group, GROUP_MEMBER_COUNT) = 1;
      }
    };
    expect_reason(manager, REASON_MEMBERS, 1, "changed members: a called group lost a member, the game's loop");
    on_valid = nullptr;
  }
  // Fake game code changes only the member count of the group whose join test runs, and the join is refused: fewer
  // members, then more than the group's array holds.
  for (const uint32_t count_after : {1u, MEMBER_LIMIT + 1}) {
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* group = AddOldGroup(manager, {NewSoldier(11), held});
    void* refused = NewSoldier(12);
    At<uint8_t>(refused, SOLDIER_VALID) = 0;
    AddPair(manager, held, refused, 0.f);
    on_valid = [=](void*, void* soldier) {
      if (soldier == refused) {
        At<uint32_t>(group, GROUP_MEMBER_COUNT) = count_after;
      }
    };
    expect_reason(manager, REASON_MEMBERS, 1, "changed members: a called group's member count changed, the game's loop");
    on_valid = nullptr;
  }
  {
    // An entry during a candidate's join test that the candidate then refuses: the game's loop goes on behind that
    // candidate, where the entry (another manager that lists the next group) put the pair's soldier into that group.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* other_held = NewSoldier(11);
    AddOldGroup(manager, {held});
    void* next_group = AddOldGroup(manager, {other_held});
    void* joins_inside = NewSoldier(12);
    At<uint8_t>(joins_inside, SOLDIER_VALID) = 0;
    AddPair(manager, held, joins_inside, 0.f);
    void* inner = NewScene();
    AddToList(inner, OLD_LIST, next_group);
    SetBit(inner, other_held);
    AddPair(inner, other_held, joins_inside, 0.f);
    on_valid = [=](void* asked, void* soldier) {
      if (asked != manager || soldier != joins_inside || At<uint8_t>(joins_inside, SOLDIER_VALID) != 0
          || At<uint32_t>(inner, MANAGER_PAIR_COUNT) == 0) {
        return;
      }
      // The inner call's own question about the soldier gets a yes, the outer call's a no.
      At<uint8_t>(joins_inside, SOLDIER_VALID) = 1;
      Resolve(inner);
      At<uint8_t>(joins_inside, SOLDIER_VALID) = 0;
    };
    expect_reason(manager, REASON_NESTED, 1, "nested: an entry during a candidate's join test, the game's loop behind it");
    on_valid = nullptr;
  }

  // An entry while a call runs: the inner one runs the game's function, the outer one the game's loop for its rest.
  // The inner entry tells the outer one also when it fails an earlier test: the switch off, or another manager.
  // In the last variant the inner manager lists the outer one's group and joins a soldier to it, which the outer
  // call's index cannot know: its later pair with that soldier is right only through the game's loop. In the one after
  // it, the entry comes in that later pair's own test.
  for (const uint32_t variant : {0u, 1u, 2u, 3u, 4u}) {
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* group = AddOldGroup(manager, {held});
    void* entry_pair = AddPair(manager, held, NewSoldier(12), 0.f);
    AddPair(manager, held, NewSoldier(13), 1.f);
    AddPair(manager, NewSoldier(14), NewSoldier(15), 2.f);
    void* inner = NewScene((variant == 2) ? other_manager_table.data() : manager_table.data());
    if (variant >= 3) {
      void* joins_inside = NewSoldier(16);
      AddToList(inner, OLD_LIST, group);
      SetBit(inner, held);
      AddPair(inner, held, joins_inside, 0.f);
      void* later_pair = AddPair(manager, joins_inside, NewSoldier(17), 3.f);
      if (variant == 4) {
        entry_pair = later_pair;
      }
    } else {
      void* inner_held = NewSoldier(10);
      AddOldGroup(inner, {inner_held});
      AddPair(inner, inner_held, NewSoldier(12), 0.f);
    }
    on_pair_test = [=](void*, void* pair) {
      if (pair != entry_pair) return;
      if (variant == 1) {
        block.core_wanted.store(0);
      }
      Resolve(inner);
      block.core_wanted.store(CORE_STEP);
    };
    const Outcome hooked = ExpectSame(manager, "nested: an entry while a call runs");
    Expect(hooked.reasons == (1u << REASON_NESTED) && hooked.handled == 1 && !state.nested.load() && !state.busy.load()
               && LinesWith("renodx_attila64: battle step: partly (nested)") == 1,
           "nested: the outer call takes the game's loop, whatever test the inner one failed");
    on_pair_test = nullptr;
  }
  {
    // After an entry the index is not read again, also where it still names a group: the pair's soldier is in the
    // second group for the index, and since the entry (another manager that lists the first group) in the first one
    // too, which the game's loop asks first.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    void* in_second = NewSoldier(11);
    void* first_group = AddOldGroup(manager, {held});
    AddOldGroup(manager, {in_second});
    void* entry_pair = AddPair(manager, NewSoldier(14), NewSoldier(15), 0.f);
    AddPair(manager, in_second, NewSoldier(17), 1.f);
    void* inner = NewScene();
    AddToList(inner, OLD_LIST, first_group);
    SetBit(inner, held);
    AddPair(inner, held, in_second, 0.f);
    on_pair_test = [=](void*, void* pair) {
      if (pair == entry_pair) {
        Resolve(inner);
      }
    };
    expect_reason(manager, REASON_NESTED, 1, "nested: the index is not read after an entry, also where it names a group");
    on_pair_test = nullptr;
  }
  {
    // A second thread found the row busy: it runs the game's function and leaves its mark; the next call takes the
    // game's loop once.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    AddPair(manager, held, NewSoldier(12), 0.f);
    KeepWorld();
    const Outcome game = Run(manager, games[0], false);
    std::memcpy(arena, world.data(), world.size());
    calls.clear();
    state.busy.store(true);
    const bool refused = !ResolvePairs(manager, &block, api);
    state.busy.store(false);
    Expect(refused && state.nested.load() && calls.empty() && std::memcmp(arena, world.data(), world.size()) == 0,
           "busy: an entry while the row is busy does nothing but leave its mark");
    const Outcome hooked = Run(manager, games[0], true, false);
    Expect(Same(game, hooked) && hooked.handled == 1 && hooked.reasons == (1u << REASON_NESTED) && !state.nested.load(),
           "busy: a stale mark costs the next call the game's loop, once");
    const Outcome after = Run(manager, games[0], true);
    Expect(Same(game, after) && after.reasons == 0, "busy: the call after that is the index's again");
  }

  {
    // More candidates than the row sorts: that pair asks every group of the list, the index stays in use and takes
    // the join in (the next pair finds the soldier that joined).
    ClearArena();
    void* manager = NewScene();
    void* in_many = NewSoldier(10);
    for (uint32_t group = 0; group < CANDIDATE_LIMIT + 4; ++group) {
      AddOldGroup(manager, {in_many}, ((group < 3) ? 1 : MEMBER_LIMIT));
    }
    void* joins = NewSoldier(12);
    AddPair(manager, in_many, joins, 0.f);
    AddPair(manager, joins, NewSoldier(13), 1.f);
    const Outcome hooked = ExpectSame(manager, "many candidates: every group of the list is asked");
    Expect(hooked.reasons == 0 && hooked.handled == 1 && !state.partly, "many candidates: no reason, the index stays in use");
  }
  {
    // The generation counter wraps: the entries are cleared, so one left from the first generation is not read.
    // The group is full: with the old entry read, the pair would go on to that entry's place.
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held}, 1);
    AddPair(manager, NewSoldier(11), held, 0.f);
    state.generation = UINT32_MAX;
    index.entries[11] = {.generation = 1, .head = NODE_CAPACITY - 1};
    index.nodes[NODE_CAPACITY - 1] = {.next = NO_NODE, .where = (OLD_LIST << WHERE_LIST_SHIFT) | 40};
    const Outcome hooked = ExpectSame(manager, "generation: a wrap clears the entries");
    Expect(state.generation == 1 && hooked.reasons == 0 && hooked.handled == 1, "generation: starts again at 1");
  }

  // The switch, the code check's flag, the manager and the pair count: false, with nothing read for writing.
  {
    ClearArena();
    void* manager = NewScene();
    void* held = NewSoldier(10);
    AddOldGroup(manager, {held});
    AddPair(manager, held, NewSoldier(12), 0.f);
    void* no_pairs = NewScene();
    AddOldGroup(no_pairs, {NewSoldier(10)});
    void* other_manager = NewScene(other_manager_table.data());
    AddPair(other_manager, NewSoldier(10), NewSoldier(12), 0.f);
    KeepWorld();
    calls.clear();
    const uint32_t other_lanes = 0x5a5b0000 | (uint32_t{ENGINE_PARTLY} << ENGINE_SPLIT_SHIFT);
    const auto lane_is = [&](EngineState lane) {
      return block.engine_status.load() == (other_lanes | (uint32_t{lane} << ENGINE_STEP_SHIFT));
    };
    const auto untouched = [&] { return calls.empty() && std::memcmp(arena, world.data(), world.size()) == 0; };
    block.engine_status.store(other_lanes | (uint32_t{ENGINE_NOT_USED_YET} << ENGINE_STEP_SHIFT));
    Expect(!ResolvePairs(no_pairs, &block, api) && !ResolvePairs(other_manager, &block, api) && untouched()
               && lane_is(ENGINE_NOT_USED_YET),
           "no pairs, or another manager: the game's function, the lane as it was");
    state.code_read.store(false);
    Expect(!ResolvePairs(manager, &block, api) && untouched() && lane_is(ENGINE_NOT_USED_YET),
           "the game's code not as read: always the game's function");
    state.code_read.store(true);
    block.core_wanted.store(CORE_BATTLE | CORE_RENDER | CORE_SPLIT);
    Expect(!ResolvePairs(manager, &block, api) && untouched() && lane_is(ENGINE_OFF),
           "the row's bit clear: the game's function, the lane off, the other lanes kept");
    block.core_wanted.store(CORE_STEP);
    Expect(!ResolvePairs(no_pairs, &block, api) && untouched() && lane_is(ENGINE_NOT_USED_YET),
           "the row's bit set again: the lane leaves off at the next call");

    // The lane and its line: active at the first call the index does alone, with that call's sizes, once.
    const Outcome first = Run(manager, games[0], true);
    Expect(first.handled == 1 && lane_is(ENGINE_ACTIVE)
               && LinesWith("renodx_attila64: battle step: active (new 0, active 1, pairs 1)") == 1 && step_lines.size() == 1,
           "lane: active with its line at the first call done by the index");
    const Outcome second = Run(manager, games[0], true, false);
    Expect(second.handled == 1 && lane_is(ENGINE_ACTIVE) && step_lines.size() == 1, "lane: a second such call logs nothing");
    block.core_wanted.store(0);
    Expect(!ResolvePairs(manager, &block, api) && lane_is(ENGINE_OFF), "lane: off again with the bit clear");
    block.core_wanted.store(CORE_STEP);
    Expect(Run(manager, games[0], true, false).handled == 1 && lane_is(ENGINE_ACTIVE) && step_lines.size() == 1,
           "lane: active again without a second line");
    // Partly is sticky: a later call the index does alone does not take it back.
    state.busy.store(true);
    Expect(!ResolvePairs(manager, &block, api), "lane: an entry while busy");
    state.busy.store(false);
    Expect(Run(manager, games[0], true, false).handled == 1 && lane_is(ENGINE_PARTLY), "lane: partly after a reason");
    Expect(Run(manager, games[0], true, false).handled == 1 && lane_is(ENGINE_PARTLY) && step_lines.size() == 2,
           "lane: partly stays, with one line for its reason");
    Expect(std::ranges::all_of(step_lines, [](const std::string& line) { return line.size() < 1024; }),
           "lines: each under 1 KB (the loader's log allocates above that)");
    block.engine_status.store(0);
  }
  std::printf("  %s: %d failure(s)\n", label, failures - failures_before);
}

// The contact split row (ContactTick, CheckContactCode) against the game's contact pass. Both run on the same fake
// world in the game's layout (a manager with its environment, battle model, core, database and table; collision
// objects whose cell entries are their nodes in the grid cells' chains) and must make the same owner calls in the same
// order and leave the same memory. The game's pass is the game's own code, so these cases need the game file.
// - Every fake object's table has the logging fake owner at +0x98, so a walk's one indirect call (0x8045e8) never
//   enters game code: no case reaches 0x7856f0, and with it 0x785905 / 0x785914 / 0x785e60 / 0x272c070. The fake
//   game table is therefore only a non-null word; nothing reads it.
// - Shapes are null: 0x3002e20 returns 0 for two null shapes (0x3002e4b..0x300302e) and changes nothing.
// - The id vector's memory is left out of the comparison: the game pushes every visited id, the row only the kept
//   ones, and the count is 0 again after every object.

// The test's own fields of a fake object, in bytes the game's code here does not touch.
inline constexpr size_t OBJECT_ACTION = 0x120;  // what the fake owner does when this object is the walking one
inline constexpr size_t OBJECT_TARGET = 0x128;
inline constexpr size_t OBJECT_VALUE = 0x130;
inline constexpr size_t OBJECT_BYTES = 0x140;
inline constexpr size_t ID_SET_BYTES = 0x2020;
inline constexpr uintptr_t CONTACT_LOOP = 0x5df300;
inline constexpr uintptr_t TASK_MANAGER_GETTER = 0x3061e60;
enum OwnerAction : uint32_t {
  ACTION_NONE,
  ACTION_FENCE_PUSH,        // class H's path: the fence count goes up and the walking object's flags lose two bits
  ACTION_FENCE_APPEARS,     // the model's fence manager link turns from null to set
  ACTION_DROP_ENVIRONMENT,  // the walking object's environment link turns null
  ACTION_DROP_MODEL,        // the environment's model link turns null
  ACTION_MOVE_OTHER,        // game code that moves another object: the row's reasoning says it never happens
  ACTION_FENCE_PUSH_AND_MOVE,  // class H's path with a write the reasoning does not cover: what the fence is for
  ACTION_SWAP_LISTED,       // once: the object list's entry at OBJECT_VALUE changes places with the next
  ACTION_GROW_LIST,         // once: the object list gets two entries longer (the memory behind it holds objects)
  // Stores the row's reasoning says no walk makes, into what detect's integer tests relied on: the done flag of an
  // object that was walked already is cleared; a later object gets the any-group flag. And the same from class H's
  // path, which the fence covers.
  ACTION_CLEAR_DONE,
  ACTION_SET_FLAG,
  ACTION_FENCE_PUSH_AND_CLEAR_DONE,
  ACTION_FENCE_PUSH_AND_SET_FLAG,
};

struct ContactScene {
  void* manager = nullptr;
  void* environment = nullptr;
  void* model = nullptr;
  void* core = nullptr;
  void* database = nullptr;
  void* fence = nullptr;
  void* task_manager = nullptr;
  size_t id_data = 0;  // the id vector's first memory: its place in the arena and its bytes
  size_t id_data_bytes = 0;
};
ContactScene scene;
uint8_t* const id_set_memory = reinterpret_cast<uint8_t*>(GAME_ID_SET);
std::vector<uint8_t> id_set_world;

struct OwnerCall {
  uintptr_t owner = 0;
  uintptr_t walking = 0;
  bool operator==(const OwnerCall&) const = default;
};
std::vector<OwnerCall> owner_calls;
uint32_t swapped_calls = 0;  // the calls out of a walk over the row's kept nodes
ATTILA64_GAME_CALL void FakeOwner(void* owner, void* walking) noexcept {
  owner_calls.push_back({reinterpret_cast<uintptr_t>(owner), reinterpret_cast<uintptr_t>(walking)});
  swapped_calls += ((At<void*>(walking, OBJECT_CELLS) == contact_cells.entries.data()) ? 1 : 0);
  switch (At<uint32_t>(walking, OBJECT_ACTION)) {
    case ACTION_FENCE_PUSH:
      ++At<uint32_t>(scene.fence, FENCE_COUNT);
      At<uint8_t>(walking, 0x60) &= 0xfc;
      break;
    case ACTION_FENCE_APPEARS:
      At<void*>(scene.model, MODEL_FENCE_MANAGER) = scene.fence;
      break;
    case ACTION_DROP_ENVIRONMENT:
      At<void*>(walking, OBJECT_ENVIRONMENT) = nullptr;
      break;
    case ACTION_DROP_MODEL:
      At<void*>(scene.environment, ENVIRONMENT_MODEL) = nullptr;
      break;
    case ACTION_FENCE_PUSH_AND_MOVE:
      ++At<uint32_t>(scene.fence, FENCE_COUNT);
      [[fallthrough]];
    case ACTION_MOVE_OTHER:
      At<float>(At<void*>(walking, OBJECT_TARGET), OBJECT_X) = At<float>(walking, OBJECT_VALUE);
      break;
    case ACTION_SWAP_LISTED: {
      void** listed = At<void**>(scene.manager, CONTACT_OBJECTS) + static_cast<uint32_t>(At<float>(walking, OBJECT_VALUE));
      std::swap(listed[0], listed[1]);
      At<uint32_t>(walking, OBJECT_ACTION) = ACTION_NONE;
      break;
    }
    case ACTION_GROW_LIST:
      At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT) += 2;
      At<uint32_t>(walking, OBJECT_ACTION) = ACTION_NONE;
      break;
    case ACTION_FENCE_PUSH_AND_CLEAR_DONE:
      ++At<uint32_t>(scene.fence, FENCE_COUNT);
      [[fallthrough]];
    case ACTION_CLEAR_DONE:
      At<uint8_t>(At<void*>(walking, OBJECT_TARGET), 0x59) = 0;
      break;
    case ACTION_FENCE_PUSH_AND_SET_FLAG:
      ++At<uint32_t>(scene.fence, FENCE_COUNT);
      [[fallthrough]];
    case ACTION_SET_FLAG:
      At<uint32_t>(At<void*>(walking, OBJECT_TARGET), 0x60) |= 0x80;
      break;
    default:
      break;
  }
}

// The fake objects' tables, each entered in the row's class table with the mode a case wants (the unknown one is not).
// The two fast ones lie in one pool: the second is picked so that both hash to one slot of the class table.
inline constexpr size_t TABLE_OWNER_CALL = 0x98 / sizeof(void*);
std::array<void*, 4096> fast_table_pool = {};
std::array<void**, 2> fast_tables = {};
std::array<void*, 64> fenced_table = {};
std::array<void*, 64> naval_table = {};
std::array<void*, 64> unknown_table = {};
void EnterClass(void** table, ContactMode mode) {
  table[TABLE_OWNER_CALL] = reinterpret_cast<void*>(&FakeOwner);
  uint8_t slot = ContactClassSlot(reinterpret_cast<uintptr_t>(table));
  while (contact.classes[slot].vptr != 0) {
    ++slot;
  }
  contact.classes[slot] = {.vptr = reinterpret_cast<uintptr_t>(table), .mode = mode};
}

// The engine's task queue under the row (T-B2): the fake task manager's list, written by the row's enqueue and by the
// game's own fetch (0x6e88f0), with the test's lock, unlock and wake at the game's addresses, and the test's task
// threads in the shape of the game's task-thread loop.
inline constexpr uintptr_t FETCH_TASK = 0x6e88f0;
using FetchTaskFn = HelperTask*(ATTILA64_GAME_CALL*)(void* task_manager, uint32_t flag) noexcept;
const std::thread::id step_thread = std::this_thread::get_id();
// The step thread's own: `regions` counts its lock calls inside a tick (one a region, with the region open and no
// helper queued yet), `on_region` runs there, and `queue_lock_result` is what that call returns.
bool in_tick = false;
bool in_region_hook = false;
uint32_t regions = 0;
int queue_lock_result = 0;
std::function<void()> on_region;
bool leave_queued = false;  // a tick's helpers stay in the queue: no task thread answers, nothing drains
uint32_t queue_faults = 0;  // a queue that was not empty and balanced after a drain

std::mutex queue_mutex;
std::atomic<std::thread::id> queue_holder;
std::atomic<uint32_t> queue_locks = 0;
std::atomic<uint32_t> queue_unlocks = 0;
std::atomic<uint32_t> queue_wakes = 0;
std::atomic<uint32_t> helpers_run = 0;
std::atomic<uint32_t> parents_seen = 0;  // tasks with a parent: none of the row's may have one
// The task threads: a wake posts all of them; the first `test_helpers` then fetch until the queue is empty.
std::mutex pool_mutex;
std::condition_variable pool_signal;
uint64_t wake_generation = 0;
std::array<uint64_t, HELPER_COUNT> pool_seen = {};
uint32_t pool_busy = 0;
uint32_t test_helpers = 0;
bool pool_stop = false;
std::atomic<bool> pool_yields = false;
std::vector<std::thread> pool;

ATTILA64_GAME_CALL int FakeQueueLock(void* /*lock*/) noexcept {
  if (std::this_thread::get_id() == step_thread && in_tick && !in_region_hook) {
    ++regions;
    if (on_region) {
      in_region_hook = true;
      on_region();
      in_region_hook = false;
    }
    if (queue_lock_result != 0) return queue_lock_result;
  }
  queue_mutex.lock();
  queue_holder = std::this_thread::get_id();
  ++queue_locks;
  return 0;
}
// An unlock by a thread that does not hold the lock is counted and not done: the counts then differ for good.
ATTILA64_GAME_CALL int FakeQueueUnlock(void* /*lock*/) noexcept {
  ++queue_unlocks;
  if (queue_holder.load() != std::this_thread::get_id()) return 1;
  queue_holder = std::thread::id();
  queue_mutex.unlock();
  return 0;
}
ATTILA64_GAME_CALL void FakeQueueWake(void* /*task_manager*/) noexcept {
  ++queue_wakes;
  {
    const std::lock_guard lock(pool_mutex);
    ++wake_generation;
  }
  pool_signal.notify_all();
}
bool IsHelper(const HelperTask* task) { return task >= contact_helpers.data() && task < contact_helpers.data() + HELPER_COUNT; }
bool Poisoned(const HelperTask& task) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(&task);
  return std::all_of(bytes, bytes + offsetof(HelperTask, state), [](uint8_t byte) { return byte == 0xcc; });
}
// One fetched task as the game's task-thread loop handles it: the parent read first, the table's first entry, the
// table read again, its second entry, and with no parent nothing of the task afterwards. A helper's engine part is
// poisoned before the second call: nothing of the row's reads it from there on, until the next enqueue fills it.
void RunFetchedTask(HelperTask* task) {
  if (task->parent != nullptr) {
    ++parents_seen;
  }
  task->table->run(task);
  const HelperTable* table = task->table;
  if (IsHelper(task)) {
    ++helpers_run;
    std::memset(static_cast<void*>(task), 0xcc, offsetof(HelperTask, state));
  }
  table->done(task, 0);
}
// Fetches until the queue is empty; returns the tasks it ran.
uint32_t RunQueuedTasks(uint32_t flag, std::minstd_rand* random = nullptr) {
  uint32_t count = 0;
  for (;;) {
    if (random != nullptr && (*random)() % 4 == 0) {
      std::this_thread::yield();
    }
    HelperTask* task = reinterpret_cast<FetchTaskFn>(FETCH_TASK)(scene.task_manager, flag);
    if (task == nullptr) return count;
    // A task thread that is slow to start what it took: the helper runs late, in this region or a later one.
    if (random != nullptr && (*random)() % 16 == 0) {
      for (uint32_t wait = (*random)() % 4096; wait != 0; --wait) {
        std::this_thread::yield();
      }
    }
    RunFetchedTask(task);
    ++count;
  }
}
void TaskThread(uint32_t index) {
  std::minstd_rand random(index + 1);
  for (;;) {
    bool active = false;
    {
      std::unique_lock lock(pool_mutex);
      pool_signal.wait(lock, [&] { return pool_stop || pool_seen[index] != wake_generation; });
      if (pool_stop) return;
      pool_seen[index] = wake_generation;
      active = index < test_helpers;
      pool_busy += (active ? 1 : 0);
    }
    if (active) {
      RunQueuedTasks(0, (pool_yields.load() ? &random : nullptr));
      const std::lock_guard lock(pool_mutex);
      --pool_busy;
    }
    pool_signal.notify_all();
  }
}
void SetTaskThreads(uint32_t count) {
  const std::lock_guard lock(pool_mutex);
  test_helpers = count;
}
// Every task thread has answered the last wake and found the queue empty.
void WaitForTaskThreads() {
  std::unique_lock lock(pool_mutex);
  pool_signal.wait(lock, [] {
    return pool_busy == 0 && std::ranges::all_of(pool_seen, [](uint64_t seen) { return seen == wake_generation; });
  });
}
// The queue's own fields of the fake task manager: its list (head, tail, count) and the game's counter.
struct QueueFields {
  std::array<uint8_t, TASK_MANAGER_COUNT + sizeof(uint32_t) - TASK_MANAGER_HEAD> list = {};
  uint32_t inside = 0;
  bool operator==(const QueueFields&) const = default;
};
QueueFields ReadQueue() {
  QueueFields fields = {.inside = At<uint32_t>(scene.task_manager, TASK_MANAGER_INSIDE)};
  std::memcpy(fields.list.data(), static_cast<uint8_t*>(scene.task_manager) + TASK_MANAGER_HEAD, fields.list.size());
  return fields;
}
bool HelpersAre(uint32_t queued_bits) {
  bool right = true;
  for (uint32_t helper = 0; helper < HELPER_COUNT; ++helper) {
    right = right && contact_helpers[helper].state.load() == (((queued_bits >> helper) & 1) != 0 ? HELPER_QUEUED : HELPER_FREE);
  }
  return right;
}

uintptr_t getter_variable = 0;  // where the game's getter keeps the task manager, from its own code
// A new world without objects: the chain a tick reads (manager -> environment -> model with its tick and fence
// manager; -> core -> database -> table), the task manager behind the game's getter, the game's statics as after the
// pass's first call, and an id vector of `id_capacity`.
void NewContactScene(uint32_t object_capacity, uint32_t id_capacity) {
  ClearArena();
  scene = {.manager = Take(0x408),
           .environment = Take(0x70),
           .model = Take(0x1e0),
           .core = Take(0x28),
           .database = Take(0x21a0),
           .fence = Take(0x50),
           .task_manager = Take(0x50)};
  At<void*>(scene.manager, CONTACT_ENVIRONMENT) = scene.environment;
  At<void*>(scene.manager, CONTACT_OBJECTS) = Take(object_capacity * sizeof(void*));
  At<void*>(scene.environment, ENVIRONMENT_CORE) = scene.core;
  At<void*>(scene.environment, ENVIRONMENT_MODEL) = scene.model;
  At<uint32_t>(scene.model, MODEL_TICK) = 101;
  At<void*>(scene.model, MODEL_FENCE_MANAGER) = scene.fence;
  At<void*>(scene.core, CORE_DATABASE) = scene.database;
  At<void*>(scene.database, DATABASE_TABLE) = Take(16);
  At<uint32_t>(scene.task_manager, TASK_MANAGER_THREADS) = KEPT_OUT_THREADS + 6;
  // The getter's own variable: mov rbx, [rip + rel32] at 0x3061e64.
  int32_t variable_offset = 0;
  std::memcpy(&variable_offset, reinterpret_cast<const void*>(TASK_MANAGER_GETTER + 7), sizeof(variable_offset));
  *reinterpret_cast<void**>(TASK_MANAGER_GETTER + 11 + variable_offset) = scene.task_manager;
  getter_variable = TASK_MANAGER_GETTER + 11 + static_cast<uintptr_t>(variable_offset);
  *reinterpret_cast<uint8_t*>(TASK_FLAG) = 1;
  *reinterpret_cast<float*>(CONTACT_RADIUS_ADDITION) = 0.f;
  std::memset(id_set_memory, 0, ID_SET_BYTES);
  At<uint8_t>(id_set_memory, ID_SET_GUARD) = 1;
  At<uint32_t>(id_set_memory, ID_SET_CAPACITY) = id_capacity;
  scene.id_data_bytes = id_capacity * sizeof(uint16_t);
  if (id_capacity != 0) {
    void* id_data = Take(scene.id_data_bytes);
    At<void*>(id_set_memory, ID_SET_DATA) = id_data;
    scene.id_data = static_cast<size_t>(static_cast<uint8_t*>(id_data) - arena);
  }
}
// An enabled object at the list's end, of a class and with room for `cell_capacity` cell entries: flags, masks,
// heights and the response's factors such that any neighbour of the same make within reach passes every filter.
void* NewObject(void** table, uint32_t id, float x, float z, uint32_t cell_capacity) {
  const auto take = [](size_t bytes) {
    if (spread_slots.empty() || bytes > SPREAD_SLOT_BYTES) return Take(bytes);
    if (spread_taken == spread_slots.size()) {
      std::printf("FAIL: the bench's spread slots are used up\n");
      ExitProcess(1);
    }
    return static_cast<void*>(arena + SPREAD_BASE + (size_t{spread_slots[spread_taken++]} * SPREAD_SLOT_BYTES));
  };
  void* object = take(OBJECT_BYTES);
  At<void**>(object, 0) = table;
  At<void*>(object, OBJECT_ENVIRONMENT) = scene.environment;
  At<uint32_t>(object, 0x54) = UINT32_MAX;
  At<uint8_t>(object, 0x58) = 1;
  At<uint32_t>(object, 0x60) = 0x80;
  At<uint32_t>(object, 0x68) = id;
  At<float>(object, OBJECT_X) = x;
  At<float>(object, OBJECT_Z) = z;
  At<float>(object, OBJECT_HEIGHT) = 2.f;
  At<float>(object, OBJECT_RADIUS) = 0.5f;
  for (const size_t factor : {0x9c, 0xa0, 0xa4, 0xa8}) {
    At<float>(object, factor) = 1.f;
  }
  At<void*>(object, OBJECT_CELLS) = take(cell_capacity * CELL_BYTES);
  At<void**>(scene.manager, CONTACT_OBJECTS)[At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT)] = object;
  ++At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT);
  return object;
}
// The object's next cell entry, at the head of a grid cell's chain: the entry is the object's node there.
void AddToCell(void* object, void** head, uint32_t kind) {
  void* entry = At<uint8_t*>(object, OBJECT_CELLS) + (At<uint32_t>(object, OBJECT_CELL_COUNT) * CELL_BYTES);
  At<uint32_t>(entry, 0) = kind;
  At<uint32_t>(entry, 4) = At<uint32_t>(object, 0x68);
  At<void*>(entry, 8) = static_cast<uint8_t*>(object) + 0x58;
  At<void*>(entry, 0x10) = object;
  At<void*>(entry, 0x20) = *head;
  At<void**>(entry, CELL_HEAD) = head;
  *head = entry;
  ++At<uint32_t>(object, OBJECT_CELL_COUNT);
}
void** NewHead() { return static_cast<void**>(Take(sizeof(void*))); }
// `count` objects of the first fast class, each alone in its own grid cell, far from every other.
std::vector<void*> NewPlainScene(uint32_t count, uint32_t id_capacity = 8192) {
  NewContactScene(count + 8, id_capacity);
  std::vector<void*> objects;
  for (uint32_t object = 0; object < count; ++object) {
    objects.push_back(NewObject(fast_tables[0], object, 10.f * static_cast<float>(object), 0.f, 4));
    AddToCell(objects.back(), NewHead(), 8);
  }
  return objects;
}
// `other` moves next to `object` and into its grid cell: the earlier of the two in the list finds the other, every
// filter passes, the response is written and the other's table is called.
void MakeNeighbours(void* object, void* other) {
  At<float>(other, OBJECT_X) = At<float>(object, OBJECT_X) + 0.25f;
  AddToCell(other, At<void**>(At<void*>(object, OBJECT_CELLS), CELL_HEAD), 8);
}

void KeepContactWorld() {
  KeepWorld();
  id_set_world.assign(id_set_memory, id_set_memory + ID_SET_BYTES);
}
void RestoreContactWorld() {
  std::memcpy(arena, world.data(), world.size());
  std::memset(arena + world.size(), 0, arena_dirty - world.size());
  arena_used = world.size();
  arena_dirty = world.size();
  std::memcpy(id_set_memory, id_set_world.data(), ID_SET_BYTES);
}
// The row's own state as at the game's start, with the row on.
void FreshContact() {
  step_lines.clear();
  contact.reasons_logged.store(0);
  contact.original_ticks.store(0);
  contact.busy.store(false);
  contact.table_off = false;
  contact.foreign_line_logged = false;
  contact.skip_period = NO_PERIOD;
  contact.handled_ticks = 0;
  contact.fence_ticks = 0;
  contact.first_fence_tick = 0;
  contact.first_fence_index = 0;
  contact.region_time = 0;
  contact.longest_region = 0;
  contact.join_wait = 0;
  contact.own_chunks = 0;
  contact.chunks = 0;
  contact.visited = 0;
  contact.listed = 0;
  contact.most_listed = 0;
  contact.plain_objects = 0;
  contact.objects_seen = 0;
  contact.drops = {};
  contact.idle_objects = 0;
  contact_hints.fill(0);
  // No test key, and a core count the helper cap never binds at: a case of the cap stores its own.
  contact.cores_key.store(0);
  battle_core::state.usable_cores.store(HELPER_COUNT + RESERVED_CORES);
  block.core_wanted.store(CORE_SPLIT);
  block.engine_status.store(uint32_t{ENGINE_NOT_USED_YET} << ENGINE_SPLIT_SHIFT);
}
// The lanes but the contact split's reasons (SplitWhy).
bool LaneIs(EngineState lane) {
  const uint32_t lanes = block.engine_status.load() & ~(ENGINE_LANE_MASK << ENGINE_SPLIT_WHY_SHIFT);
  return lanes == (uint32_t{lane} << ENGINE_SPLIT_SHIFT);
}
uint32_t SplitWhy() { return (block.engine_status.load() >> ENGINE_SPLIT_WHY_SHIFT) & ENGINE_LANE_MASK; }
// The floating-point test's two lines, as the DLL holds them.
inline constexpr char FP_STATE_LINE[] = "renodx_attila64: contact split: partly (floating-point state: mxcsr 0x%x, x87 0x%x)";
inline constexpr char FOREIGN_WINDOWS_LINE[] =
    "renodx_attila64: contact split: another mod's checked windows in use (mxcsr 0x%x, x87 0x%x, sw 0x%x)";
// The test thread's MXCSR and x87 control word for a scope; at its end the two it found are back. The x87 status word
// is cleared before each load: a control word that unmasks an exception must find none pending.
struct FpWords {
  FpWords(uint32_t mxcsr, uint16_t x87_control) {
    __asm__ volatile("fnstcw %0" : "=m"(x87_before));
    _mm_setcsr(mxcsr);
    __asm__ volatile("fnclex\n\tfldcw %0" : : "m"(x87_control));
  }
  FpWords(const FpWords&) = delete;
  FpWords& operator=(const FpWords&) = delete;
  ~FpWords() {
    _mm_setcsr(mxcsr_before);
    __asm__ volatile("fnclex\n\tfldcw %0" : : "m"(x87_before));
  }
  uint32_t mxcsr_before = _mm_getcsr();
  uint16_t x87_before = 0;
};
// The nodes detect dropped in the handled ticks since the row's state was fresh, over every test.
uint64_t DropSum() { return std::accumulate(contact.drops.begin(), contact.drops.end(), uint64_t{0}); }

// One tick on the world as it was kept: the owner calls it made and the memory after it.
// The last case that compared the game's pass with the row's, for the line of a run that ends in an access violation
// (a null link read, a write past a list). First in line: the run may have no stack left to unwind.
const char* contact_case = "none";
LONG WINAPI ContactException(EXCEPTION_POINTERS* info) noexcept {
  if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
  // Without the C runtime first: a write past the row's arrays may have gone through the test's own state.
  static constexpr char LINE[] = "FAIL: access violation in the contact part\n";
  DWORD written = 0;
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), LINE, sizeof(LINE) - 1, &written, nullptr);
  std::printf("FAIL: access violation at 0x%llx, in or after the contact case: %s\n",
              static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress)), contact_case);
  TerminateProcess(GetCurrentProcess(), EXCEPTION_ACCESS_VIOLATION);
  return EXCEPTION_CONTINUE_SEARCH;
}
struct ContactOutcome {
  bool handled = false;  // by the row; otherwise the game's function ran
  uint32_t regions = 0;
  std::vector<OwnerCall> calls;
  std::vector<uint8_t> memory;  // the arena, then the game's id set
};
// `with_row`: through the row's hook (the game's function on a false). `fresh`: the row's state as at the game's
// start. `threads`: the helpers a region gets.
// What the plugin's contact hook holds as the game's function: it only counts (Tick's caller runs the game's pass).
uint32_t contact_passed_on = 0;
ATTILA64_GAME_CALL void ContactPassOn(void* /*manager*/) noexcept { ++contact_passed_on; }
// A tick through the row's hook, then the task threads' answer and what they left in the queue (taken as a task thread
// takes a helper late, or the step thread in its own join). A tick the hook did not hand to the game's function was
// done by the row; one it handed on is the caller's to run.
bool Tick() {
  in_tick = true;
  const uint32_t passed_on_before = contact_passed_on;
  twattila::attila64_plugin::ContactEntry(scene.manager);
  const bool handled = contact_passed_on == passed_on_before;
  in_tick = false;
  if (!leave_queued) {
    WaitForTaskThreads();
    RunQueuedTasks(0);
    queue_faults += ((ReadQueue() == QueueFields{} && HelpersAre(0) && queue_locks.load() == queue_unlocks.load()) ? 0 : 1);
  }
  return handled;
}
ContactOutcome RunContact(bool with_row, uint32_t threads = 0, bool fresh = true) {
  // The queue is the engine's, not the world's: it stays as it is over the restore.
  const QueueFields queue = ReadQueue();
  RestoreContactWorld();
  std::memcpy(static_cast<uint8_t*>(scene.task_manager) + TASK_MANAGER_HEAD, queue.list.data(), queue.list.size());
  At<uint32_t>(scene.task_manager, TASK_MANAGER_INSIDE) = queue.inside;
  owner_calls.clear();
  swapped_calls = 0;
  game_memory.clear();
  note_game_memory = true;
  regions = 0;
  SetTaskThreads(leave_queued ? 0 : threads);
  if (fresh) {
    FreshContact();
  }
  const bool handled = with_row && Tick();
  if (!handled) {
    reinterpret_cast<PairsFn>(CONTACT_LOOP)(scene.manager);
  }
  note_game_memory = false;
  ContactOutcome outcome = {.handled = handled,
                            .regions = regions,
                            .calls = owner_calls,
                            .memory = std::vector<uint8_t>(arena, arena + arena_dirty)};
  std::fill_n(outcome.memory.begin() + scene.id_data, scene.id_data_bytes, uint8_t{0});
  // The queue's fields are compared by the cases that leave tasks in it.
  const size_t queue_place = static_cast<size_t>(static_cast<uint8_t*>(scene.task_manager) - arena);
  std::fill_n(outcome.memory.begin() + queue_place + TASK_MANAGER_HEAD, sizeof(QueueFields::list), uint8_t{0});
  std::fill_n(outcome.memory.begin() + queue_place + TASK_MANAGER_INSIDE, sizeof(uint32_t), uint8_t{0});
  for (const auto& [offset, bytes] : game_memory) {
    std::fill_n(outcome.memory.begin() + offset, bytes, uint8_t{0});
  }
  outcome.memory.insert(outcome.memory.end(), id_set_memory, id_set_memory + ID_SET_BYTES);
  return outcome;
}
bool Same(const ContactOutcome& left, const ContactOutcome& right) {
  return left.calls == right.calls && left.memory == right.memory;
}
// The world as built now through the game's pass, then through the row with the step's thread alone and with three
// helpers: all the same. Returns the run with the step's thread alone.
ContactOutcome ExpectContactSame(const char* what) {
  contact_case = what;
  KeepContactWorld();
  const ContactOutcome game = RunContact(false);
  const ContactOutcome threaded = RunContact(true, 3);
  ContactOutcome alone = RunContact(true);
  Expect(Same(game, alone) && Same(game, threaded) && alone.handled == threaded.handled, what);
  // T-F9: a visited node is kept or has exactly one drop counter.
  Expect(!alone.handled || contact.visited == contact.listed + DropSum(), "counts: visited is listed plus the ten drop counts");
  return alone;
}
// A tick the row must refuse before it touches anything: false, no region, the arena and the id set as they were.
bool Refused() {
  RestoreContactWorld();
  regions = 0;
  const bool handled = Tick();
  return !handled && regions == 0 && std::memcmp(arena, world.data(), world.size()) == 0
         && std::memcmp(id_set_memory, id_set_world.data(), ID_SET_BYTES) == 0;
}
// The kept world's tick: the next runs are that tick of the same battle.
void KeepTick(uint32_t tick) {
  RestoreContactWorld();
  At<uint32_t>(scene.model, MODEL_TICK) = tick;
  KeepContactWorld();
}

struct ContactShape {
  uint32_t objects = 0;
  uint32_t special_percent = 0;  // values 0, negative, NaN, infinite and huge in the geometry
  uint32_t boundary_percent = 0;  // objects placed at reach +- 1 ulp of the one before
  uint32_t fenced_per_mille = 0;
  uint32_t big_objects = 0;  // with more cells than the row swaps
  uint32_t id_capacity = 8192;
  float radius_addition = 0.f;
  float per_cell = 2.f;      // objects a grid cell
  float radius_scale = 1.f;  // on every object's radius
};
// A random world: objects on a grid of unit cells, about two a cell, each in up to six cells around its own; every
// byte the game's filters read takes each of its values somewhere.
void BuildContactWorld(std::mt19937_64* random, const ContactShape& shape) {
  const auto below = [&](uint32_t limit) { return static_cast<uint32_t>((*random)() % limit); };
  const auto chance = [&](uint32_t percent) { return below(100) < percent; };
  const auto unit = [&] { return static_cast<float>((*random)() >> 40) * 0x1p-24f; };
  const auto special = [&](float normal) {
    if (!chance(shape.special_percent)) return normal;
    return std::array<float, 8>{0.f,   -normal, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                -0.f, 1e30f,   -std::numeric_limits<float>::infinity(), 1e-30f}[below(8)];
  };
  NewContactScene(shape.objects + 8, shape.id_capacity);
  *reinterpret_cast<float*>(CONTACT_RADIUS_ADDITION) = shape.radius_addition;
  const uint32_t side = std::max<uint32_t>(1, static_cast<uint32_t>(std::sqrt(static_cast<float>(shape.objects) / shape.per_cell)));
  std::vector<void**> heads(size_t{side} * side);
  for (void**& head : heads) {
    head = NewHead();
  }
  const std::array<void*, 3> groups = {nullptr, reinterpret_cast<void*>(uintptr_t{0x10}), reinterpret_cast<void*>(uintptr_t{0x20})};
  void* previous = nullptr;
  for (uint32_t index = 0; index < shape.objects; ++index) {
    const bool big = index < shape.big_objects;
    void** table = fast_tables[below(2)];
    const bool fenced = below(1000) < shape.fenced_per_mille;
    if (fenced) {
      table = fenced_table.data();
    }
    float x = unit() * static_cast<float>(side);
    float z = unit() * static_cast<float>(side);
    const float radius = (0.15f + (unit() * 0.45f)) * shape.radius_scale;
    const bool at_boundary = previous != nullptr && chance(shape.boundary_percent);
    if (at_boundary) {
      // Reach as the game adds it (with the addition on neither, one or both), then one float up or down.
      const float reach = radius + At<float>(previous, OBJECT_RADIUS) + (static_cast<float>(below(3)) * shape.radius_addition);
      x = At<float>(previous, OBJECT_X) + reach;
      z = At<float>(previous, OBJECT_Z);
      x = std::array<float, 3>{x, std::nextafter(x, 0.f), std::nextafter(x, 1e30f)}[below(3)];
    }
    // Ids are 16 bits in the id vector; a few alias another id's bit.
    void* object = NewObject(table, index + (chance(2) ? 0x10000 : 0), special(x), special(z), (big ? 70 : 6));
    At<uint32_t>(object, 0x54) = (chance(10) ? below(shape.objects) : UINT32_MAX);
    At<uint8_t>(object, 0x58) = (chance(95) ? 1 : 0);
    At<uint8_t>(object, 0x59) = (chance(5) ? 1 : 0);
    At<uint8_t>(object, 0x5a) = (chance(10) ? 1 : 0);
    At<uint8_t>(object, 0x5b) = (chance(20) ? std::array<uint8_t, 3>{1, 2, 0xff}[below(3)] : 0);
    uint32_t flags = (chance(60) ? 0x80 : 0);
    for (const uint32_t flag : {0x1u, 0x2u, 0x4u, 0x20u, 0x200u, 0x8000u, 0x10000u}) {
      flags |= (chance(30) ? flag : 0);
    }
    At<uint32_t>(object, 0x60) = (chance(4) ? 0 : flags);
    At<uint32_t>(object, 0x64) = (chance(80) ? 0 : std::array<uint32_t, 6>{0x1, 0x80, 0x800, 0x2000, 0x4000, 0x801}[below(6)]);
    At<void*>(object, 0x70) = groups[below(3)];
    At<float>(object, OBJECT_Y) = special(unit());
    At<float>(object, OBJECT_HEIGHT) = special(0.5f + (unit() * 2.5f));
    At<float>(object, OBJECT_RADIUS) = special(radius);
    At<uint16_t>(object, 0x98) = static_cast<uint16_t>(below(16));
    for (const size_t factor : {0x9c, 0xa0, 0xa4, 0xa8}) {
      At<float>(object, factor) = 0.5f + (unit() * 1.5f);
    }
    At<uint32_t>(object, 0xc4) = below(4);
    At<float>(object, 0xc8) = unit();
    At<float>(object, 0xd0) = unit();
    At<uint32_t>(object, 0xe4) = below(3);
    if (fenced && chance(50)) {
      At<uint32_t>(object, OBJECT_ACTION) = ACTION_FENCE_PUSH;
    }
    const auto cell_of = [&](float place) {
      return std::min(side - 1, static_cast<uint32_t>(std::max(0.f, std::isfinite(place) ? place : 0.f)));
    };
    const uint32_t cell_count = (big ? 70 : below(7));
    for (uint32_t cell = 0; cell < cell_count; ++cell) {
      const uint32_t column = std::min(side - 1, cell_of(x) + ((cell == 0) ? 0 : below(2)));
      const uint32_t row = std::min(side - 1, cell_of(z) + ((cell == 0) ? 0 : below(2)));
      AddToCell(object, heads[(size_t{row} * side) + column], (chance(50) ? 8 : below(10)));
    }
    if (at_boundary && At<uint32_t>(object, OBJECT_CELL_COUNT) < 6 && At<uint32_t>(previous, OBJECT_CELL_COUNT) != 0) {
      AddToCell(object, At<void**>(At<void*>(previous, OBJECT_CELLS), CELL_HEAD), 8);
    }
    // After the object's nodes took its id: the id its walk passes by is, for some, another object's (the other's
    // +0x68 against this one's +0x54 is varied above).
    if (chance(10)) {
      At<uint32_t>(object, 0x68) = below(shape.objects);
    }
    previous = object;
  }
}

// The row's items of the last region as one value: each place's object, mode, counts and kept chain.
uint64_t ItemsValue(uint32_t object_count) {
  uint64_t value = FNV_OFFSET_BASIS<uint64_t>;
  const auto add = [&](const auto& field) { value = Fnv1a(reinterpret_cast<const uint8_t*>(&field), sizeof(field), value); };
  for (uint32_t place = 0; place < object_count; ++place) {
    const ContactItem& item = contact_items[place];
    add(item.object);
    add(item.mode);
    add(item.node_count);
    add(item.mark_count);
    add(item.has_hint);
    add(item.hint_key);
    const ContactNode* node = ((item.node_count != 0) ? &contact_nodes[item.first_node] : nullptr);
    for (uint32_t kept = 0; kept < item.node_count; ++kept) {
      add(node->kind);
      add(node->id);
      add(node->record);
      add(node->owner);
      node = node->next;
    }
  }
  return value;
}

// The world as built now through the game's pass, then for three helpers and for the step's thread alone: a fresh tick
// (no order hints) and the same tick again with the first one's hints, as the next tick of the same list order. All
// four the same as the game's, and the items the same for both thread counts on the first tick and on the second.
// Returns the second run alone; the row's sums are then the two ticks' alone.
ContactOutcome ExpectContactSameTwice(const char* what) {
  contact_case = what;
  KeepContactWorld();
  const uint32_t object_count = At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT);
  const ContactOutcome game = RunContact(false);
  std::array<ContactOutcome, 4> runs;
  std::array<uint64_t, 4> items = {};
  for (size_t run = 0; run < runs.size(); ++run) {
    runs[run] = RunContact(true, ((run < 2) ? 3 : 0), run % 2 == 0);
    items[run] = ItemsValue(object_count);
  }
  Expect(std::ranges::all_of(runs, [&](const ContactOutcome& run) { return Same(game, run); })
             && runs[0].handled == runs[2].handled && runs[1].handled == runs[3].handled
             && (!runs[2].handled || items[0] == items[2]) && (!runs[3].handled || items[1] == items[3]),
         what);
  Expect(contact.visited == contact.listed + DropSum(), "counts: visited is listed plus the ten drop counts, over two ticks");
  return runs[3];
}

// A fake task of the engine's (no parent, not a child task), and one whose run is a join: it fetches as a task thread
// does inside a join and runs what it gets.
std::atomic<uint32_t> engine_tasks_done = 0;
HelperTask* joined_task = nullptr;
ATTILA64_GAME_CALL void FakeTaskRun(HelperTask* /*task*/) noexcept {}
ATTILA64_GAME_CALL void FakeTaskDone(HelperTask* /*task*/, uint32_t /*flag*/) noexcept { ++engine_tasks_done; }
ATTILA64_GAME_CALL void FakeJoinRun(HelperTask* /*task*/) noexcept {
  joined_task = reinterpret_cast<FetchTaskFn>(FETCH_TASK)(scene.task_manager, 0);
  if (joined_task != nullptr) {
    RunFetchedTask(joined_task);
  }
}
const HelperTable fake_task_table = {.run = &FakeTaskRun, .done = &FakeTaskDone};
const HelperTable fake_join_table = {.run = &FakeJoinRun, .done = &FakeTaskDone};
// The game's enqueue for one task, as the test's own copy.
void LinkAtTail(HelperTask* task) {
  void* const manager = scene.task_manager;
  FakeQueueLock(nullptr);
  if (At<void*>(manager, TASK_MANAGER_HEAD) == nullptr) {
    At<void*>(manager, TASK_MANAGER_HEAD) = task;
  } else {
    At<HelperTask*>(manager, TASK_MANAGER_TAIL)->next = task;
  }
  task->previous = At<void*>(manager, TASK_MANAGER_TAIL);
  task->next = nullptr;
  At<void*>(manager, TASK_MANAGER_TAIL) = task;
  task->in_queue = 1;
  ++At<uint32_t>(manager, TASK_MANAGER_COUNT);
  FakeQueueUnlock(nullptr);
}
// The queue holds exactly these tasks in this order, each linked both ways and marked as queued.
bool QueueIs(const std::vector<HelperTask*>& tasks) {
  void* const manager = scene.task_manager;
  bool right = At<uint32_t>(manager, TASK_MANAGER_COUNT) == tasks.size() && At<uint32_t>(manager, TASK_MANAGER_INSIDE) == 0
               && At<void*>(manager, TASK_MANAGER_HEAD) == (tasks.empty() ? nullptr : tasks.front())
               && At<void*>(manager, TASK_MANAGER_TAIL) == (tasks.empty() ? nullptr : tasks.back());
  for (size_t place = 0; place < tasks.size(); ++place) {
    right = right && tasks[place]->in_queue == 1 && tasks[place]->previous == ((place != 0) ? tasks[place - 1] : nullptr)
            && tasks[place]->next == ((place + 1 < tasks.size()) ? tasks[place + 1] : nullptr);
  }
  return right;
}

// T-B2, before any tick: the row's enqueue and its helpers against the game's own fetch, on the fake task manager.
void RunQueueCases() {
  const auto fetch = reinterpret_cast<FetchTaskFn>(FETCH_TASK);
  HelperTask* const helpers = contact_helpers.data();
  {
    // The apply's four stores, in the source: the count before the pointer on the way in, the pointer before the
    // count on the way out (one thread cannot see the order; another thread's read of the two fields can).
    std::string path = __FILE__;
    path.resize(path.find_last_of("\\/"));
    path.resize(path.find_last_of("\\/") + 1);
    std::ifstream file(path + "battle_step.hpp", std::ios::binary);
    const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    size_t place = 0;
    bool in_order = !source.empty();
    for (const char* store : {".store(((item.node_count != 0) ? 1 : 0), std::memory_order_release);",
                              ".store(contact_cells.entries.data(), std::memory_order_release);",
                              "std::atomic_ref<void*>(At<void*>(object, OBJECT_CELLS)).store(cells, std::memory_order_release);",
                              "std::atomic_ref<uint32_t>(At<uint32_t>(object, OBJECT_CELL_COUNT)).store(cell_count, std::memory_order_release);"}) {
      const size_t found = source.find(store);
      in_order = in_order && found != std::string::npos && found >= place && source.find(store, found + 1) == std::string::npos;
      place = found;
    }
    Expect(in_order, "apply: the swap's four stores in the source, each once: count, pointer, call, pointer, count");
  }
  {
    // The enqueue and the fetch, by hand, with no region open.
    NewPlainScene(16);
    KeepContactWorld();
    FreshContact();
    void* const manager = scene.task_manager;
    Expect(HelpersAre(0) && QueueIs({}) && !contact.open, "tasks: nothing queued before the first case");
    Expect(StartHelpers(manager, 3) && QueueIs({helpers, helpers + 1, helpers + 2}) && HelpersAre(0b111) && queue_wakes.load() == 1,
           "tasks: three helpers at the tail in index order, one wake from the empty queue");
    Expect(std::ranges::all_of(contact_helpers.begin(), contact_helpers.begin() + 3,
                               [](const HelperTask& helper) {
                                 return helper.table == &HELPER_TABLE && helper.parent == nullptr && helper.child == 1;
                               }),
           "tasks: a queued helper has the row's table, no parent and the child byte");
    HelperTask engine_task = {.table = &fake_task_table};
    LinkAtTail(&engine_task);
    Expect(StartHelpers(manager, 5)
               && QueueIs({helpers, helpers + 1, helpers + 2, &engine_task, helpers + 3, helpers + 4}) && HelpersAre(0b11111)
               && queue_wakes.load() == 1,
           "tasks: queued helpers are skipped, the free ones follow at the tail, no wake from a filled queue");
    Expect(fetch(manager, 1) == &engine_task && fetch(manager, 1) == nullptr
               && QueueIs({helpers, helpers + 1, helpers + 2, helpers + 3, helpers + 4}),
           "tasks: a fetch for a thread that is no task thread takes the engine's task between the helpers, and no helper");
    // A helper taken with no region open (late, or by the step thread's own join): it returns at once, also with a
    // chunk of an earlier region's left (here one without objects).
    contact.object_count = 0;
    contact.chunk_count = 1;
    contact.next_chunk.store(0);
    contact.stop_bits.store(0);
    HelperTask* const first = fetch(manager, 0);
    if (first != nullptr) {
      RunFetchedTask(first);
    }
    Expect(first == helpers && HelpersAre(0b11110) && Poisoned(helpers[0]) && contact.next_chunk.load() == 0
               && QueueIs({helpers + 1, helpers + 2, helpers + 3, helpers + 4}) && helpers_run.load() == 1,
           "tasks: a helper taken outside a region claims nothing, is free, and its task is not touched after its run");
    // With helpers still queued, only the free ones below the count are linked, and none above it.
    Expect(StartHelpers(manager, 1) && StartHelpers(manager, 2)
               && QueueIs({helpers + 1, helpers + 2, helpers + 3, helpers + 4, helpers}) && HelpersAre(0b11111),
           "tasks: a still-queued helper is skipped and no higher index takes its place");
    Expect(StartHelpers(manager, 4) && QueueIs({helpers + 1, helpers + 2, helpers + 3, helpers + 4, helpers}),
           "tasks: stale and new helpers together stay within the count");
    Expect(RunQueuedTasks(0) == 5 && QueueIs({}) && HelpersAre(0) && helpers_run.load() == 6
               && std::ranges::all_of(contact_helpers.begin(), contact_helpers.begin() + 5, Poisoned),
           "tasks: the loop's shape empties the queue, every helper free");
    // A helper taken nested inside another task's join.
    HelperTask join_task = {.table = &fake_join_table};
    LinkAtTail(&join_task);
    Expect(StartHelpers(manager, 2) && QueueIs({&join_task, helpers, helpers + 1}) && queue_wakes.load() == 1,
           "tasks: helpers behind a task of the engine's");
    Expect(RunQueuedTasks(0) == 2 && joined_task == helpers && QueueIs({}) && HelpersAre(0) && helpers_run.load() == 8
               && engine_tasks_done.load() == 1 && Poisoned(helpers[0]) && Poisoned(helpers[1]),
           "tasks: a helper taken inside another task's join is run as in the loop");
    // All fifteen, the first two after a run (their engine part poisoned): every link is written anew.
    std::vector<HelperTask*> all;
    for (HelperTask& helper : contact_helpers) {
      all.push_back(&helper);
    }
    Expect(StartHelpers(manager, HELPER_COUNT) && QueueIs(all) && HelpersAre((1u << HELPER_COUNT) - 1) && queue_wakes.load() == 2,
           "tasks: all fifteen helpers, linked anew, a second wake from the queue empty again");
    Expect(RunQueuedTasks(0) == HELPER_COUNT && QueueIs({}) && HelpersAre(0), "tasks: fifteen runs, the queue empty");
  }
}
// T-B2 with ticks: helpers left over from an earlier region, the lock error, the region under load.
inline constexpr uint32_t STRESS_REGIONS = 100000;
void RunRegionCases(const std::function<std::vector<void*>(uint32_t)>& base_scene) {
  {
    // Helpers left over from an earlier region. A tick whose helpers nobody takes leaves six queued; the next ticks
    // start from that world and that queue.
    base_scene(2100);
    KeepContactWorld();
    leave_queued = true;
    const ContactOutcome before = RunContact(true);
    Expect(before.handled && HelpersAre(0b111111) && At<uint32_t>(scene.task_manager, TASK_MANAGER_COUNT) == 6,
           "leftover helpers: six stay queued after a tick nobody helped");
    KeepContactWorld();
    const ContactOutcome game = RunContact(false);
    // The lock error with a leftover helper inside: it is taken with the region open, does its share and leaves; the
    // lock call then fails. No helper's state and nothing of the queue is changed by the enqueue, the region is
    // closed with no chunk left, and the tick is the game's.
    QueueFields queue_at_lock = {};
    on_region = [&] {
      if (HelperTask* leftover = reinterpret_cast<FetchTaskFn>(FETCH_TASK)(scene.task_manager, 0); leftover != nullptr) {
        RunFetchedTask(leftover);
      }
      queue_at_lock = ReadQueue();
    };
    queue_lock_result = 22;
    const ContactOutcome refused = RunContact(true, 0, false);
    Expect(!refused.handled && refused.regions == 1 && Same(game, refused) && ReadQueue() == queue_at_lock && HelpersAre(0b111110)
               && At<uint32_t>(scene.task_manager, TASK_MANAGER_COUNT) == 5 && !contact.open && !contact.busy.load()
               && contact.next_chunk.load() >= contact.chunk_count && LinesWith("renodx_attila64: contact split: partly (queue lock)") == 1,
           "lock error: no helper and nothing of the queue changed, the region closed, a leftover helper gone, the game's tick");
    Expect(!RunContact(true, 0, false).handled && HelpersAre(0b111100)
               && LinesWith("renodx_attila64: contact split: partly (queue lock)") == 1,
           "lock error: a second one takes the next leftover helper and logs nothing");
    queue_lock_result = 0;
    // The same helper twice in one region: the third leftover helper is taken with the region open (the step
    // thread's enqueue is held back that long), does every chunk and turns free; the enqueue then queues it again
    // with the first two, and skips those of the other three that are still queued or running. Task threads are
    // fetching, as they do while the queue holds tasks: each of the three runs once or twice.
    leave_queued = false;
    const uint32_t runs_before = helpers_run.load();
    const uint64_t own_chunks_before = contact.own_chunks;
    HelperTask* taken = nullptr;
    on_region = [&] {
      taken = reinterpret_cast<FetchTaskFn>(FETCH_TASK)(scene.task_manager, 0);
      if (taken != nullptr) {
        RunFetchedTask(taken);
      }
      FakeQueueWake(nullptr);
    };
    const ContactOutcome twice = RunContact(true, 3, false);
    on_region = nullptr;
    Expect(twice.handled && Same(game, twice) && taken == &contact_helpers[2] && contact.own_chunks == own_chunks_before
               && helpers_run.load() - runs_before >= 7 && helpers_run.load() - runs_before <= 10 && QueueIs({}) && HelpersAre(0),
           "the same helper twice in one region: its first run does every chunk, the second finds none, the tick is the game's");
  }
  {
    // The region under load: fifteen task threads that yield at random, no wait between regions (so helpers are taken
    // late, left over, skipped and queued again), a world the game's pass answers nothing in (every pair is rejected
    // by its done flag, which detect never reads and the pass only ever sets), so every tick starts from the same one.
    // Every region's items equal the one-thread detect's, with the order hints of the tick before.
    std::vector<void*> objects = NewPlainScene(MIN_OBJECTS + 1);
    for (uint32_t object = 0; object + 1 < objects.size(); object += 2) {
      MakeNeighbours(objects[object], objects[object + 1]);
    }
    for (void* object : objects) {
      At<uint8_t>(object, 0x59) = 1;
    }
    At<uint32_t>(scene.task_manager, TASK_MANAGER_THREADS) = HELPER_COUNT + KEPT_OUT_THREADS;
    KeepContactWorld();
    const ContactOutcome first = RunContact(true);
    const bool first_right = first.handled && first.calls.empty() && contact.listed == MIN_OBJECTS;
    // The tick after it, with the first one's hints: the later object of each pair drops the earlier one's node.
    const ContactOutcome alone = RunContact(true, 0, false);
    const uint64_t items_alone = ItemsValue(MIN_OBJECTS + 1);
    // The id set must be empty after a tick: its count would grow with every region otherwise.
    const bool repeatable = first_right && alone.handled && alone.calls.empty() && At<uint32_t>(id_set_memory, ID_SET_COUNT) == 0;
    Expect(repeatable && contact.listed == MIN_OBJECTS + (MIN_OBJECTS / 2) && contact.drops[DROP_ORDER] == MIN_OBJECTS / 2
               && LinesWith("helpers 15, cores 20, radius addition 0)") == 1,
           "region stress: a world without a response, every object but the last with one kept node on a fresh tick, every "
           "second one on the tick after it, fifteen helpers a region");
    const uint32_t runs_before = helpers_run.load();
    const uint64_t own_chunks_before = contact.own_chunks;
    uint32_t wrong_regions = 0;
    pool_yields = true;
    SetTaskThreads(HELPER_COUNT);
    in_tick = true;
    const auto start = std::chrono::steady_clock::now();
    for (uint32_t region = 0; region < (repeatable ? STRESS_REGIONS : 0); ++region) {
      const bool handled = ContactTick(scene.manager, &block, api, HELPER_COUNT + RESERVED_CORES);
      // The close let everyone out: nothing writes the items from here on.
      wrong_regions += ((handled && !contact.open && contact.next_chunk.load() >= contact.chunk_count
                         && ItemsValue(MIN_OBJECTS + 1) == items_alone)
                            ? 0
                            : 1);
      if (region % 64 == 0) {
        std::this_thread::yield();
      }
    }
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    in_tick = false;
    WaitForTaskThreads();
    RunQueuedTasks(0);
    pool_yields = false;
    const uint64_t chunks = uint64_t{STRESS_REGIONS} * contact.chunk_count;
    std::printf("    region stress: %u regions in %.1f s, %u helper runs, the step's thread did %llu of %llu chunks\n", STRESS_REGIONS,
                seconds, helpers_run.load() - runs_before, static_cast<unsigned long long>(contact.own_chunks - own_chunks_before),
                static_cast<unsigned long long>(chunks));
    Expect(wrong_regions == 0 && QueueIs({}) && HelpersAre(0) && helpers_run.load() - runs_before > STRESS_REGIONS
               && helpers_run.load() - runs_before < STRESS_REGIONS * HELPER_COUNT && contact.own_chunks - own_chunks_before < chunks,
           "region stress: every region's items equal the one-thread detect, the queue empty and every helper free at the end");
  }
}

// T-B1 and T-B4's ticks: the game file is mapped, its allocator sent to the test's.
void RunContactCases() {
  std::printf("  contact split: the game's pass against the row\n");
  const int failures_before = failures;
  contact.code_read.store(true);
  for (uint32_t index = 0; index < HELPER_COUNT; ++index) {
    pool.emplace_back(&TaskThread, index);
  }
  RunQueueCases();
  const auto active_line = [](uint32_t objects, uint32_t plain) {
    char line[96];
    std::snprintf(line, sizeof(line), "renodx_attila64: contact split: active (objects %u, plain %u, listed ", objects, plain);
    return LinesWith(line);
  };
  const auto cells_untouched = [] {
    bool untouched = contact_cells.none == nullptr && contact_cells.entries[0].head == &contact_cells.head;
    for (size_t entry = 0; entry < contact_cells.entries.size(); ++entry) {
      untouched = untouched && contact_cells.entries[entry].zero == decltype(ContactCell::zero){}
                  && (entry == 0 || contact_cells.entries[entry].head == &contact_cells.none);
    }
    return untouched;
  };

  // Random worlds: under the row's object minimum (the game's function), then big enough for a region; plain
  // geometry, special values, the reach boundary with and without the radius addition, class H objects, objects
  // with more cells than the row swaps, an id vector the walks outgrow.
  const auto world_shape = [](std::mt19937_64* random, uint32_t world_index, uint32_t small_worlds) {
    const auto below = [&](uint32_t limit) { return static_cast<uint32_t>((*random)() % limit); };
    ContactShape shape = {.objects = ((world_index < small_worlds) ? below(MIN_OBJECTS) : MIN_OBJECTS + below(1000))};
    switch (world_index % 5) {
      case 1:
        shape.special_percent = 3;
        break;
      case 2:
        shape.boundary_percent = 30;
        shape.radius_addition = ((below(2) == 0) ? 0.f : 0.1f);
        break;
      case 3:
        shape.fenced_per_mille = 10;
        shape.big_objects = below(3);
        break;
      case 4:
        shape.id_capacity = std::array<uint32_t, 4>{0, 1, 8, 64}[below(4)];
        shape.special_percent = 1;
        shape.boundary_percent = 5;
        shape.radius_addition = 0.05f;
        break;
      default:
        break;
    }
    return shape;
  };
  {
    std::mt19937_64 random(0x636f6e74);
    uint32_t handled = 0;
    uint32_t with_calls = 0;
    uint32_t fence_worlds = 0;
    uint64_t listed = 0;
    uint64_t visited = 0;
    constexpr uint32_t WORLDS = 150;
    for (uint32_t world_index = 0; world_index < WORLDS; ++world_index) {
      BuildContactWorld(&random, world_shape(&random, world_index, 20));
      KeepContactWorld();
      const ContactOutcome game = RunContact(false);
      const ContactOutcome threaded = RunContact(true, 3);
      const ContactOutcome alone = RunContact(true);
      ++checks;
      if (!Same(game, alone) || !Same(game, threaded)) {
        ++failures;
        std::printf("FAIL: contact world %u: the row differs from the game's pass (%s)\n", world_index,
                    (Same(game, alone) ? "with helpers" : "alone"));
      }
      if (alone.handled && contact.visited != contact.listed + DropSum()) {
        ++failures;
        std::printf("FAIL: contact world %u: visited is not listed plus the drop counts\n", world_index);
      }
      handled += (alone.handled ? 1 : 0);
      with_calls += (game.calls.empty() ? 0 : 1);
      fence_worlds += contact.fence_ticks;
      listed += contact.listed;
      visited += contact.visited;
    }
    std::printf("    %u worlds: %u done by the row, %u with owner calls, %u with a fence fire; visited %llu, kept %llu\n", WORLDS,
                handled, with_calls, fence_worlds, visited, listed);
    Expect(handled * 2 > WORLDS && with_calls * 2 > WORLDS && fence_worlds != 0 && listed != 0 && listed < visited,
           "contact: the random worlds reach the row, the owner calls, the fence and a shorter list");
  }

  // The base case: neighbours every 40 objects. Done by the row, with its lane and its line once.
  const auto base_scene = [](uint32_t count = 2100) {
    std::vector<void*> objects = NewPlainScene(count);
    for (uint32_t object = 0; object + 1 < count; object += 40) {
      MakeNeighbours(objects[object], objects[object + 1]);
    }
    return objects;
  };
  {
    base_scene();
    const ContactOutcome alone = ExpectContactSame("contact base: neighbours pass the game's filters, the row does the tick");
    Expect(alone.handled && alone.regions == 1 && alone.calls.size() == 53 && LaneIs(ENGINE_ACTIVE) && active_line(2100, 0) == 1
               && step_lines.size() == 1 && LinesWith("listed 106, helpers 6, cores 20, radius addition 0)") == 1
               && !contact.busy.load() && !contact.open,
           "contact base: active, one line with the tick's sizes, the row free again");
    Expect(cells_untouched(), "contact base: the swap's cell entries are zero but each head pointer, after a tick too");
    const ContactOutcome again = RunContact(true, 0, false);
    Expect(again.handled && step_lines.size() == 1, "contact base: a second tick logs nothing");
    // An id's first node only, as the game's id set does it: a neighbour twice in one cell is visited and kept once.
    // Its own walk meets its second node there, once: 107 visits for the 106 of the base. That node carries the id
    // its walk passes by, so detect drops it as the game's walk does: 106 kept.
    RestoreContactWorld();
    std::vector<void*> objects = base_scene();
    AddToCell(objects[1], At<void**>(At<void*>(objects[0], OBJECT_CELLS), CELL_HEAD), 8);
    Expect(ExpectContactSame("an object twice in one cell").handled && contact.visited == 107 && contact.listed == 106
               && contact.most_listed == 106 && contact.drops[DROP_SKIPPED_ID] == 1 && DropSum() == 1,
           "an object twice in one cell: visited once, kept once, its own second node dropped by its id");
    // A smaller tick after it, without the reset: the largest shortlist stays. It runs with the hints of the tick
    // before, so the later object of each of the 53 pairs drops the earlier one's node: 53 kept, not 106.
    base_scene();
    KeepContactWorld();
    Expect(RunContact(true, 0, false).handled && contact.listed == 106 + 53 && contact.most_listed == 106
               && contact.drops[DROP_ORDER] == 53,
           "listed max: a smaller tick after a larger one keeps the larger (the second tick drops by order: 53 kept)");
    // The active line's radius addition.
    base_scene();
    *reinterpret_cast<float*>(CONTACT_RADIUS_ADDITION) = 0.1f;
    Expect(ExpectContactSame("contact base with a radius addition").handled
               && LinesWith(", radius addition 0.1)") == 1,
           "contact base: the active line with the radius addition");
    base_scene();
    KeepContactWorld();
    // Control: detect drops one passing node (here in the seam, with the region open: the first helper's slot does
    // every chunk, then the first kept list is emptied).
    on_region = [] {
      RunRegionShare(0);
      for (ContactItem& item : contact_items) {
        if (item.node_count != 0) {
          item.node_count = 0;
          break;
        }
      }
    };
    const ContactOutcome game = RunContact(false);
    Expect(!Same(game, RunContact(true)), "control: a kept list without a passing node is found");
    on_region = nullptr;
  }
  {
    // Control: game code that moves another object. The first object's owner call moves a far object next to its
    // cell neighbour, which the neighbour's kept list (made before) does not hold.
    std::vector<void*> objects = base_scene();
    AddToCell(objects[900], At<void**>(At<void*>(objects[800], OBJECT_CELLS), CELL_HEAD), 8);
    KeepContactWorld();
    Expect(Same(RunContact(false), RunContact(true)), "control base: two far objects in one cell");
    RestoreContactWorld();
    At<uint32_t>(objects[0], OBJECT_ACTION) = ACTION_MOVE_OTHER;
    At<void*>(objects[0], OBJECT_TARGET) = objects[900];
    At<float>(objects[0], OBJECT_VALUE) = At<float>(objects[800], OBJECT_X) + 0.25f;
    KeepContactWorld();
    const ContactOutcome game = RunContact(false);
    Expect(!Same(game, RunContact(true)), "control: game code that moves another object is found");
  }
  {
    // Control: a detect margin that is too small. Two objects in one cell, 0.998 of their radii's sum apart: the
    // game's circle filter passes them, a margin of 0.99 on the squared reach does not.
    std::vector<void*> objects = base_scene();
    At<float>(objects[1], OBJECT_X) =
        At<float>(objects[0], OBJECT_X) + (0.998f * (At<float>(objects[0], OBJECT_RADIUS) + At<float>(objects[1], OBJECT_RADIUS)));
    const ContactOutcome alone = ExpectContactSame("control base: a pair just inside the game's circle");
    Expect(alone.handled && alone.calls.size() == 53, "control base: the pair just inside the game's circle answers");
    const ContactOutcome game = RunContact(false);
    contact.reach_margin = 0.99;
    const ContactOutcome tight = RunContact(true);
    contact.reach_margin = REACH_MARGIN;
    Expect(tight.handled && !Same(game, tight) && tight.calls.size() == 52, "control: a detect margin of 0.99 is found");
  }
  {
    // Control: an apply without the restore. What it would leave in an object with two cells and a kept node (the swap's
    // cell list and its count of one) is not the game's memory: the compare covers both fields.
    std::vector<void*> objects = base_scene();
    KeepContactWorld();
    const ContactOutcome game = RunContact(false);
    ContactOutcome row = RunContact(true);
    Expect(row.handled && Same(game, row), "control base: the restored cell lists are the game's");
    const size_t object_place = static_cast<size_t>(static_cast<uint8_t*>(objects[1]) - arena);
    ContactOutcome no_pointer = row;
    void* const swapped_cells = contact_cells.entries.data();
    std::memcpy(no_pointer.memory.data() + object_place + OBJECT_CELLS, &swapped_cells, sizeof(swapped_cells));
    ContactOutcome no_count = row;
    const uint32_t swapped_count = 1;
    std::memcpy(no_count.memory.data() + object_place + OBJECT_CELL_COUNT, &swapped_count, sizeof(swapped_count));
    Expect(!Same(game, no_pointer) && !Same(game, no_count) && At<uint32_t>(objects[1], OBJECT_CELL_COUNT) == 2,
           "control: an apply without the restore of the cell list or of its count is found");
  }

  // A stopped region: the tick is the game's, with the reason's line once, the row's lane partly, the row free, and
  // no further region in the same 100 ticks. `stopped_at`: the chunk the stop is in, with the step's thread alone.
  const auto expect_stop = [&](const char* line, uint32_t stopped_chunks, const char* what) {
    KeepContactWorld();
    for (uint32_t place = CHUNK_OBJECTS * stopped_chunks; place < 2100; ++place) {
      contact_items[place].object = &scene;
    }
    const ContactOutcome game = RunContact(false);
    const ContactOutcome alone = RunContact(true);
    bool later_items_unwritten = contact.next_chunk.load() == stopped_chunks;
    for (uint32_t place = CHUNK_OBJECTS * stopped_chunks; place < 2100; ++place) {
      later_items_unwritten = later_items_unwritten && contact_items[place].object == &scene;
    }
    Expect(Same(game, alone) && !alone.handled && alone.regions == 1 && LinesWith(line) == 1 && step_lines.size() == 1
               && LaneIs(ENGINE_PARTLY) && !contact.busy.load() && !contact.table_off && contact.skip_period == 1,
           what);
    Expect(later_items_unwritten, "stop: the claiming ends with the chunk that found it, later items stay unwritten");
    // The pool line's chunk count is the helpers' claims: with them, the text before it.
    const std::string_view threaded_line = std::string_view(line).substr(0, std::string_view(line).find(", chunks "));
    const ContactOutcome threaded = RunContact(true, 3);
    // Its claims lie between the step thread's alone and all.
    bool chunks_in_range = true;
    if (threaded_line.size() != std::strlen(line)) {
      const std::string_view logged = ((step_lines.size() == 1) ? std::string_view(step_lines[0]) : std::string_view());
      const size_t chunks_at = logged.find(", chunks ");
      uint32_t claimed = 0;
      chunks_in_range = false;
      if (chunks_at != std::string_view::npos) {
        const char* const number = logged.data() + chunks_at + std::strlen(", chunks ");
        const auto [rest, error] = std::from_chars(number, logged.data() + logged.size(), claimed);
        chunks_in_range = error == std::errc{}
                          && std::string_view(rest, logged.data() + logged.size()).starts_with(" of 17)")
                          && claimed >= stopped_chunks && claimed <= 17;
      }
    }
    Expect(Same(game, threaded) && !threaded.handled && LinesWith(threaded_line) == 1 && step_lines.size() == 1
               && chunks_in_range,
           "stop: the same with helpers");
    // The skip latch: the period's other ticks run no region; the re-sort tick is the game's as ever; the tick
    // after it tries again.
    KeepTick(150);
    const ContactOutcome skipped = RunContact(true, 0, false);
    Expect(Same(RunContact(false, 0, false), skipped) && !skipped.handled && skipped.regions == 0 && step_lines.size() == 1,
           "skip latch: no region in the rest of the period");
    KeepTick(200);
    Expect(Refused(), "skip latch: the re-sort tick is the game's");
    KeepTick(201);
    Expect(RunContact(true, 0, false).regions == 1 && step_lines.size() == 1, "skip latch: the tick after the re-sort tick tries again");
  };
  {
    std::vector<void*> objects = base_scene();
    At<void**>(objects[5], 0) = unknown_table.data();
    char line[96];
    std::snprintf(line, sizeof(line), "renodx_attila64: contact split: partly (unknown class: vtable 0x%llx)",
                  reinterpret_cast<uint64_t>(unknown_table.data()));
    expect_stop(line, 1, "unknown class: the game's tick, the line with the table's pointer");
  }
  {
    // The NAVAL class without a tail entry.
    std::vector<void*> objects = base_scene();
    At<void**>(objects[300], 0) = naval_table.data();
    expect_stop("renodx_attila64: contact split: partly (ships)", 3, "naval class: the game's tick");
    Expect(SplitWhy() == ENGINE_WHY_SHIPS, "naval class: the lane's reasons name ships alone");
    // The word as the add-on's build reads it: the lane in bits 8-15, the reasons from bit 24.
    Expect(block.engine_status.load() == (0x01000000u | (uint32_t{ENGINE_PARTLY} << 8)),
           "naval class: the status word holds partly in the split's lane and the ships bit at bit 24");
  }
  {
    // An object of another environment, in the first chunk.
    std::vector<void*> objects = base_scene();
    At<void*>(objects[3], OBJECT_ENVIRONMENT) = Take(0x70);
    expect_stop("renodx_attila64: contact split: partly (environment differs)", 1, "another environment: the game's tick");
  }
  // The node pool: the first `crowded` objects in one cell, at one place, with the done flag set, which the game's
  // walk rejects at once and detect never reads, so each of their walks keeps crowded - 1 nodes on a fresh tick; the
  // rest of the 2100 alone in their own cells.
  const auto crowded_scene = [](uint32_t crowded) {
    NewContactScene(2108, 8192);
    void** head = NewHead();
    for (uint32_t object = 0; object < 2100; ++object) {
      if (object < crowded) {
        void* made = NewObject(fast_tables[0], object, 0.f, 0.f, 1);
        At<uint8_t>(made, 0x59) = 1;
        AddToCell(made, head, 8);
      } else {
        AddToCell(NewObject(fast_tables[0], object, 10.f * static_cast<float>(object), 0.f, 1), NewHead(), 8);
      }
    }
  };
  {
    // 2099 nodes a walk: the 1000th object's (in chunk 7) does not fit.
    crowded_scene(2100);
    expect_stop("renodx_attila64: contact split: partly (list pool: objects 2100, chunks 8 of 17)", 8,
                "list pool: the game's tick, the line with how far the pool reached");
    Expect(step_lines.size() == 1 && step_lines[0].size() < 1024, "list pool: the line once, under 1 KB");
    Expect(SplitWhy() == ENGINE_WHY_LARGE_BATTLE, "list pool: the lane's reasons name a very large battle alone");
  }
  {
    // The pool's edge with the step's thread alone: 1448 x 1447 kept nodes fit, 1449 x 1448 do not.
    crowded_scene(1448);
    KeepContactWorld();
    contact_case = "the pool's edge: 1448 objects in one cell";
    const ContactOutcome game = RunContact(false);
    const ContactOutcome alone = RunContact(true);
    Expect(alone.handled && Same(game, alone) && contact.listed == uint64_t{1448} * 1447
               && contact.most_listed == uint64_t{1448} * 1447,
           "the pool's edge: 1448 objects in one cell fit");
    crowded_scene(1449);
    expect_stop("renodx_attila64: contact split: partly (list pool: objects 2100, chunks 12 of 17)", 12,
                "the pool's edge: 1449 objects in one cell stop");
  }
  {
    // With helpers (the scene's 9 task threads queue 6 helper tasks: 7 participants with the step thread) each may
    // leave up to 1023 nodes of its last block unused: 1446 x 1445 + 7 x 1023 = 2,096,631 <= 2,097,152 fit.
    crowded_scene(1446);
    const ContactOutcome alone = ExpectContactSame("the pool's edge with helpers: 1446 objects in one cell");
    Expect(alone.handled && contact.listed == uint64_t{1446} * 1445, "the pool's edge with helpers: 1446 objects fit");
  }

  // The table test: a null table or link. The game's own walk would build the table (a file read), so the game's
  // function is not run here: the tick is refused untouched, the row is off until the game ends.
  for (const uint32_t null_link : {0u, 1u, 2u}) {
    base_scene();
    void** const links[] = {&At<void*>(scene.database, DATABASE_TABLE), &At<void*>(scene.core, CORE_DATABASE),
                            &At<void*>(scene.environment, ENVIRONMENT_CORE)};
    void* const link_value = *links[null_link];
    *links[null_link] = nullptr;
    KeepContactWorld();
    FreshContact();
    Expect(Refused() && contact.table_off && LaneIs(ENGINE_PARTLY) && !contact.busy.load() && contact.skip_period == NO_PERIOD
               && LinesWith("renodx_attila64: contact split: partly (game table not loaded)") == 1 && step_lines.size() == 1,
           "table test: a null table or link refuses the tick and switches the row off");
    // Sticky: with the table back, also after a re-sort tick; no exchange of `busy` (a set one stays, without the
    // nested line); the lane comes back to partly after the player's off and on.
    RestoreContactWorld();
    *links[null_link] = link_value;
    KeepContactWorld();
    const ContactOutcome game = RunContact(false, 0, false);
    const ContactOutcome later = RunContact(true, 0, false);
    Expect(Same(game, later) && !later.handled && later.regions == 0, "table test: sticky with the table back");
    KeepTick(201);
    const ContactOutcome next_period = RunContact(true, 0, false);
    Expect(!next_period.handled && next_period.regions == 0, "table test: sticky after a re-sort tick");
    contact.busy.store(true);
    Expect(Refused() && contact.busy.load(), "table test: an off row does not touch `busy`");
    contact.busy.store(false);
    block.core_wanted.store(0);
    Expect(Refused() && LaneIs(ENGINE_OFF), "table test: the switch off shows off");
    block.core_wanted.store(CORE_SPLIT);
    Expect(Refused() && LaneIs(ENGINE_PARTLY) && contact.table_off && step_lines.size() == 1,
           "table test: the switch on again shows partly, without a second line");
  }

  // The fence around a class H object (the 11th here, with a neighbour so that its owner call comes).
  for (const OwnerAction action :
       {ACTION_FENCE_PUSH, ACTION_NONE, ACTION_FENCE_APPEARS, ACTION_DROP_ENVIRONMENT, ACTION_DROP_MODEL}) {
    std::vector<void*> objects = base_scene();
    At<void**>(objects[10], 0) = fenced_table.data();
    MakeNeighbours(objects[10], objects[11]);
    At<uint32_t>(objects[10], OBJECT_ACTION) = action;
    if (action == ACTION_NONE || action == ACTION_FENCE_APPEARS) {
      At<void*>(scene.model, MODEL_FENCE_MANAGER) = nullptr;
    }
    const ContactOutcome alone = ExpectContactSame("fence: a class H object, the tick as the game's");
    const bool fires = action != ACTION_NONE;
    Expect(alone.handled && contact.fence_ticks == (fires ? 1u : 0u) && contact.first_fence_tick == (fires ? 101u : 0u)
               && contact.first_fence_index == (fires ? 10u : 0u) && active_line(2100, 1) == 1 && LaneIs(ENGINE_ACTIVE),
           "fence: fires on a count or a link that changed, not on a link that stays null");
  }
  {
    // Class H's path with a write the reasoning does not cover (it moves a far object next to its cell neighbour):
    // the fence fires, and every later object takes the game's walk, so the tick is still the game's.
    std::vector<void*> objects = base_scene();
    At<void**>(objects[10], 0) = fenced_table.data();
    MakeNeighbours(objects[10], objects[11]);
    AddToCell(objects[900], At<void**>(At<void*>(objects[800], OBJECT_CELLS), CELL_HEAD), 8);
    At<uint32_t>(objects[10], OBJECT_ACTION) = ACTION_FENCE_PUSH_AND_MOVE;
    At<void*>(objects[10], OBJECT_TARGET) = objects[900];
    At<float>(objects[10], OBJECT_VALUE) = At<float>(objects[800], OBJECT_X) + 0.25f;
    const ContactOutcome alone = ExpectContactSame("fence: what class H's path wrote is seen by the later walks");
    Expect(alone.handled && contact.fence_ticks == 1 && alone.calls.size() == 56, "fence: the moved object's new neighbour answers");
  }
  {
    // Game code that changes the object list under the pass (the reasoning says none does): from the first place
    // that holds another object than detect saw, the game's walk.
    std::vector<void*> objects = base_scene();
    MakeNeighbours(objects[1500], objects[1700]);
    At<uint32_t>(objects[0], OBJECT_ACTION) = ACTION_SWAP_LISTED;
    At<float>(objects[0], OBJECT_VALUE) = 1500.f;
    const ContactOutcome alone = ExpectContactSame("a changed object list: the game's walk from there on");
    Expect(alone.handled && alone.calls.size() == 54, "a changed object list: the row's tick, the moved object's neighbour found");
    // The 38 pairs before place 1500 call out of a swapped walk; none after it does.
    Expect(swapped_calls == 38, "a changed object list: no kept nodes from the changed place on");
  }
  {
    // Game code that makes the object list longer under the pass: a place past the list detect saw is the game's
    // walk, whatever an earlier tick left in the row's items there. The first tick leaves the last two places'
    // objects with empty kept lists; the second starts two objects shorter, and the first owner call brings them
    // back, now neighbours.
    base_scene(2101);
    Expect(ExpectContactSame("a longer object list: the tick before").handled, "a longer object list: the tick before");
    std::vector<void*> objects = base_scene(2101);
    MakeNeighbours(objects[2099], objects[2100]);
    At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT) -= 2;
    contact_case = "a longer object list";
    At<uint32_t>(objects[0], OBJECT_ACTION) = ACTION_GROW_LIST;
    KeepContactWorld();
    const ContactOutcome game = RunContact(false);
    const ContactOutcome row = RunContact(true, 0, false);
    Expect(row.handled && Same(game, row) && row.calls.size() == 54 && contact_items[2100].object == objects[2100]
               && contact_items[2100].mode == CONTACT_FAST && contact_items[2100].node_count == 0,
           "a longer object list: a place past the list detect saw takes the game's walk");
  }
  {
    // Walks that visit more ids than the visited list holds: 2100 objects in one cell, in pairs far from each other
    // (the first with the last, and so on inwards). The first object is each chain walk's last node, past the
    // visited list, and its id's word is no other's: a mark left there would hide it from its neighbour, the last.
    NewContactScene(2108, 8192);
    void** head = NewHead();
    for (uint32_t object = 0; object < 2100; ++object) {
      const float x = (10.f * static_cast<float>(std::min(object, 2099 - object))) + ((object < 1050) ? 0.f : 0.25f);
      AddToCell(NewObject(fast_tables[object % 2], ((object == 0) ? 30000 : object), x, 0.f, 1), head, 8);
    }
    const ContactOutcome alone = ExpectContactSame("one cell: every walk visits every other object");
    Expect(alone.handled && alone.calls.size() == 1050 && contact.visited == uint64_t{2100} * 2099 && contact.listed == 2100,
           "one cell: 2099 ids a walk, one kept");
  }
  {
    // An object with more cells than the row swaps takes the game's walk.
    std::vector<void*> objects = base_scene();
    void* big = NewObject(fast_tables[1], 3000, -50.f, 0.f, FAKE_ENTRY_COUNT + 1);
    for (uint32_t cell = 0; cell < FAKE_ENTRY_COUNT + 1; ++cell) {
      AddToCell(big, At<void**>(At<void*>(objects[cell], OBJECT_CELLS), CELL_HEAD), 8);
    }
    At<float>(big, OBJECT_X) = At<float>(objects[64], OBJECT_X) + 0.25f;
    const ContactOutcome alone = ExpectContactSame("many cells: the game's walk for that object");
    Expect(alone.handled && active_line(2101, 1) == 1, "many cells: one plain object in the row's tick");
    RestoreContactWorld();
    At<uint32_t>(big, OBJECT_CELL_COUNT) = FAKE_ENTRY_COUNT;
    Expect(ExpectContactSame("64 cells: swapped").handled && active_line(2101, 0) == 1, "64 cells: the row's own");
  }
  {
    // The capacity rule: an id vector of four, and one walk that visits six ids. That tick is the game's (its own
    // pushes grow the vector), with no latch and no change of the lane; the next one is the row's.
    std::vector<void*> objects = NewPlainScene(2100, 4);
    for (uint32_t other = 1; other < 7; ++other) {
      AddToCell(objects[other], At<void**>(At<void*>(objects[0], OBJECT_CELLS), CELL_HEAD), 8);
    }
    const ContactOutcome alone = ExpectContactSame("id set: a walk past the id vector's capacity, the game's tick");
    Expect(!alone.handled && alone.regions == 1 && contact.skip_period == NO_PERIOD && LaneIs(ENGINE_NOT_USED_YET)
               && !contact.busy.load() && LinesWith("renodx_attila64: contact split: partly (id set)") == 1 && step_lines.size() == 1
               && At<uint32_t>(id_set_memory, ID_SET_CAPACITY) == 8,
           "id set: one line, no latch, the lane as it was, the game grew the vector");
    Expect(Tick() && LaneIs(ENGINE_ACTIVE) && step_lines.size() == 2,
           "id set: the next tick is the row's, and active");
    // Exactly the capacity is no reason: five objects in one cell, each walk visits the four others.
    objects = NewPlainScene(2100, 4);
    for (uint32_t other = 1; other < 5; ++other) {
      AddToCell(objects[other], At<void**>(At<void*>(objects[0], OBJECT_CELLS), CELL_HEAD), 8);
    }
    Expect(ExpectContactSame("id set: walks of exactly the capacity").handled && step_lines.size() == 1,
           "id set: exactly the capacity is the row's");
  }
  {
    // The queue lock error: no helper, no share, the region closed, the tick the game's; no latch.
    base_scene();
    queue_lock_result = 22;
    const ContactOutcome alone = ExpectContactSame("queue lock: the game's tick");
    Expect(!alone.handled && alone.regions == 1 && contact.skip_period == NO_PERIOD && LaneIs(ENGINE_PARTLY) && !contact.busy.load()
               && !contact.open && contact.next_chunk.load() == 17 && step_lines.size() == 1
               && LinesWith("renodx_attila64: contact split: partly (queue lock)") == 1,
           "queue lock: one line, partly, no latch, the row free and the region closed with no chunk left");
    queue_lock_result = 0;
    const ContactOutcome next = RunContact(true, 0, false);
    Expect(next.handled && LaneIs(ENGINE_PARTLY) && step_lines.size() == 2 && LinesWith("(nested)") == 0,
           "queue lock: the next tick is the row's; partly stays");
  }

  // The gate's rows: each refuses the tick untouched.
  {
    base_scene();
    KeepContactWorld();
    FreshContact();
    const auto row = [&](const std::function<void()>& set, EngineState lane, const char* line, const char* what) {
      FreshContact();
      RestoreContactWorld();
      set();
      const std::vector<uint8_t> kept_world = world;
      const std::vector<uint8_t> kept_id_set = id_set_world;
      KeepContactWorld();
      const bool refused = Refused();
      Expect(refused && LaneIs(lane) && step_lines.size() == ((line == nullptr) ? 0u : 1u) && (line == nullptr || LinesWith(line) == 1),
             what);
      Expect(Refused() && step_lines.size() == ((line == nullptr) ? 0u : 1u), "gate: the same row again logs nothing more");
      world = kept_world;
      id_set_world = kept_id_set;
    };
    row([] { block.core_wanted.store(CORE_BATTLE | CORE_STEP); }, ENGINE_OFF, nullptr, "gate: the row's bit clear, the lane off");
    row([] { contact.code_read.store(false); }, ENGINE_NOT_USED_YET, nullptr, "gate: the game's code not as read");
    contact.code_read.store(true);
    row([] { At<uint8_t>(id_set_memory, ID_SET_GUARD) = 0; }, ENGINE_NOT_USED_YET, nullptr, "gate: the pass's first call");
    row([] { At<uint8_t>(scene.manager, CONTACT_RESORT) = 1; }, ENGINE_NOT_USED_YET, nullptr, "gate: a re-sort asked for");
    row([] { At<uint32_t>(scene.model, MODEL_TICK) = 300; }, ENGINE_NOT_USED_YET, nullptr, "gate: a re-sort tick");
    row([] { At<uint32_t>(scene.manager, CONTACT_TAIL_COUNT) = 1; }, ENGINE_PARTLY, "renodx_attila64: contact split: partly (ships)",
        "gate: a tail entry");
    row([] { *reinterpret_cast<uint8_t*>(TASK_FLAG) = 0; }, ENGINE_PARTLY, "renodx_attila64: contact split: partly (too few task threads)",
        "gate: a step without tasks");
    *reinterpret_cast<uint8_t*>(TASK_FLAG) = 1;
    // No task manager yet: the game's getter would build one (a block from the game's heap, thread starts). The row
    // reads the getter's variable and calls nothing: no block is taken, nothing is written.
    Expect(getter_variable == TASK_MANAGER_POINTER, "gate: the task manager's pointer is the variable of the game's getter");
    game_memory.clear();
    note_game_memory = true;
    row([] { *reinterpret_cast<void**>(TASK_MANAGER_POINTER) = nullptr; }, ENGINE_PARTLY,
        "renodx_attila64: contact split: partly (too few task threads)", "gate: no task manager yet");
    note_game_memory = false;
    Expect(game_memory.empty() && *reinterpret_cast<void**>(TASK_MANAGER_POINTER) == nullptr,
           "gate: with no task manager the getter is not called (none is built)");
    *reinterpret_cast<void**>(TASK_MANAGER_POINTER) = scene.task_manager;
    row([] { At<uint32_t>(scene.task_manager, TASK_MANAGER_THREADS) = MIN_TASK_THREADS - 1; }, ENGINE_PARTLY,
        "renodx_attila64: contact split: partly (too few task threads)", "gate: four task threads");
    Expect(SplitWhy() == ENGINE_WHY_THREADS, "gate: four task threads: the lane's reasons name too few CPU threads");
    row([] { At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT) = MIN_OBJECTS - 1; }, ENGINE_NOT_USED_YET, nullptr, "gate: a short list");
    row([] { At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT) = OBJECT_LIMIT + 1; }, ENGINE_NOT_USED_YET, nullptr,
        "gate: more objects than ids");
    row([] { contact.skip_period = 1; }, ENGINE_NOT_USED_YET, nullptr, "gate: the skip latch's period");
    row([] { contact.busy.store(true); }, ENGINE_PARTLY, "renodx_attila64: contact split: partly (nested)", "gate: an entry while a tick runs");
    Expect(SplitWhy() == 0, "gate: nested: no reason word (the plain partly text)");
    Expect(contact.busy.load(), "gate: the entry that found the row busy leaves `busy` set");
    contact.busy.store(false);

    // The boundaries are the row's: five task threads, the shortest list, and a stale period of another battle.
    FreshContact();
    RestoreContactWorld();
    At<uint32_t>(scene.task_manager, TASK_MANAGER_THREADS) = MIN_TASK_THREADS;
    KeepContactWorld();
    Expect(RunContact(true).handled && LinesWith("helpers 2, cores 20, radius addition 0)") == 1,
           "gate: five task threads are enough, two helpers");
    KeepTick(250);
    contact.skip_period = 1;
    Expect(RunContact(true, 0, false).handled, "skip latch: a stale period skips only its own number");
    // The lane: off with the bit clear, back with it set, active again without a second line.
    block.core_wanted.store(0);
    Expect(Refused() && LaneIs(ENGINE_OFF), "lane: off with the bit clear");
    block.core_wanted.store(CORE_SPLIT);
    KeepTick(300);
    Expect(Refused() && LaneIs(ENGINE_NOT_USED_YET), "lane: the bit set again leaves off at the next tick, whatever the tick");
    KeepTick(301);
    const size_t lines_before = step_lines.size();
    Expect(RunContact(true, 0, false).handled && LaneIs(ENGINE_ACTIVE) && step_lines.size() == lines_before,
           "lane: active again without a second line");
    // The two summary lines, at the 1000th and the 3000th tick the row did.
    // Between the two, a tick with a tail entry is the game's and counts as one.
    for (const uint32_t ticks : {1000u, 2000u, 3000u}) {
      contact.handled_ticks = ticks - 1;
      const size_t lines_before_tick = step_lines.size();
      char line[96];
      std::snprintf(line, sizeof(line), "renodx_attila64: contact split: %u ticks (region mean ", ticks);
      char tail[96];
      std::snprintf(tail, sizeof(tail), ", plain 0 %%, fence ticks 0 (first at tick 0, index 0), original ticks %u)", ticks / 3000);
      const bool handled = RunContact(true, 0, false).handled;
      if (ticks == 2000) {
        Expect(handled && step_lines.size() == lines_before_tick, "summary: no line at the 2000th tick");
        RestoreContactWorld();
        At<uint32_t>(scene.manager, CONTACT_TAIL_COUNT) = 1;
        Expect(!Tick() && LinesWith("contact split: partly (ships)") == 1,
               "summary: a tick with a tail entry between the lines");
        continue;
      }
      Expect(handled && LinesWith(line) == 1 && LinesWith("own chunks 100 %, visited ") != 0 && LinesWith(tail) == 1
                 && LinesWith(", listed max 106, plain ") == ((ticks == 1000) ? 1u : 2u),
             "summary: one line at the 1000th and at the 3000th tick");
      // The second line. Every tick here but the first ran with hints (53 of the 106 dropped by order): the ticks at
      // 250 and 301 and this loop's, so three of them before the first line and five before the second.
      char drops_line[256];
      std::snprintf(drops_line, sizeof(drops_line),
                    "renodx_attila64: contact split: %u ticks, dropped: off 0, skipped id 0, skips us 0, no group 0, other "
                    "group 0, same group 0, tie 0, mask 0, reach 0, order %u; idle 0 %%",
                    ticks, ((ticks == 1000) ? 3u : 5u) * 53);
      Expect(step_lines.size() == lines_before_tick + 2 && step_lines.back() == drops_line,
             "summary: the drop counts' line behind it, the listed max of 106 from the first tick, 53 a tick by order after it");
    }
    Expect(std::ranges::all_of(step_lines, [](const std::string& line) { return line.size() < 1024; }),
           "contact lines: each under 1 KB");
  }

  // The floating-point test (d10 3.4 item 4): with another mod's checked windows in use, a tick whose MXCSR or x87
  // control word is outside the checked states is the game's, with one line; a tick inside them is the row's, the
  // first with the windows' line. Without such windows no tick is tested.
  {
    base_scene();
    KeepContactWorld();
    // A member of the checked states: every sticky MXCSR flag set, so the value the row reads is the one set here;
    // the x87 control word with its reserved bit 6 as the CPU keeps it. Outside them: denormals-are-zero, and the x87
    // rounding up.
    constexpr uint32_t MXCSR_INSIDE = FP_MXCSR_WANTED | 0x3f;
    constexpr uint16_t X87_INSIDE = FP_X87_WANTED | 0x40;
    constexpr uint32_t MXCSR_DAZ = MXCSR_INSIDE | 0x40;
    constexpr uint16_t X87_UP = X87_INSIDE | 0x0800;
    constexpr std::string_view FP_WORDS = "floating-point state";
    constexpr std::string_view IN_USE_WORDS = "checked windows in use";
    // The windows' line up to its status word's digits (status word 0: the text ends "0x0)").
    char in_use[128];
    const int in_use_length = std::snprintf(in_use, sizeof(in_use), FOREIGN_WINDOWS_LINE, MXCSR_INSIDE, uint32_t{X87_INSIDE}, 0u);
    in_use[in_use_length - 2] = 0;
    Expect((MXCSR_INSIDE & FP_MXCSR_MASK) == FP_MXCSR_WANTED && (X87_INSIDE & FP_X87_MASK) == FP_X87_WANTED
               && (MXCSR_DAZ & FP_MXCSR_MASK) != FP_MXCSR_WANTED && (X87_UP & FP_X87_MASK) != FP_X87_WANTED
               && CONTACT_REASON_FP_STATE + 1 == CONTACT_REASON_COUNT && CONTACT_REASON_WORDS[CONTACT_REASON_FP_STATE] == FP_WORDS,
           "fp state: the test's two states are inside and outside the checked ones; the reason is the list's last");
    // One tick of the kept world with the thread's two words set, the row's state fresh or as the tick before left it.
    const auto tick_in = [](uint32_t mxcsr, uint16_t x87_control, bool fresh) {
      const FpWords words(mxcsr, x87_control);
      return RunContact(true, 0, fresh).handled;
    };
    // The same tick refused before the row touched anything: the game's, with the reason's one line for these words.
    const auto refused_in = [&](uint32_t mxcsr, uint16_t x87_control) {
      char line[128];
      std::snprintf(line, sizeof(line), FP_STATE_LINE, mxcsr, uint32_t{x87_control});
      FreshContact();
      const FpWords words(mxcsr, x87_control);
      return Refused() && LaneIs(ENGINE_PARTLY) && step_lines.size() == 1 && step_lines[0] == line && !contact.busy.load()
             && contact.original_ticks.load() == 1 && contact.reasons_logged.load() == 1u << CONTACT_REASON_FP_STATE
             && contact.refused_mxcsr == mxcsr && contact.refused_x87 == x87_control;
    };

    contact.foreign_windows = false;
    Expect(tick_in(MXCSR_DAZ, X87_UP, true) && LaneIs(ENGINE_ACTIVE) && step_lines.size() == 1 && LinesWith(FP_WORDS) == 0
               && LinesWith(IN_USE_WORDS) == 0 && contact.original_ticks.load() == 0,
           "fp state: with the game's own windows a tick outside the checked states is the row's, without a line");

    contact.foreign_windows = true;
    Expect(tick_in(MXCSR_INSIDE, X87_INSIDE, true) && LaneIs(ENGINE_ACTIVE) && step_lines.size() == 2 && LinesWith(in_use) == 1
               && step_lines[0].starts_with(in_use) && LinesWith(FP_WORDS) == 0 && contact.original_ticks.load() == 0
               && contact.reasons_logged.load() == 0,
           "fp state: another mod's windows, a checked state: the row's tick, the windows' line with the two words and the status word, the lane active");
    Expect(tick_in(MXCSR_INSIDE, X87_INSIDE, false) && step_lines.size() == 2 && LaneIs(ENGINE_ACTIVE),
           "fp state: the windows' line once, the next tick logs nothing");

    Expect(refused_in(MXCSR_DAZ, X87_INSIDE), "fp state: denormals-are-zero set: the game's tick, the line with both words, partly");
    Expect(refused_in(MXCSR_INSIDE, X87_UP), "fp state: the x87 rounding up: the game's tick, the line with both words, partly");
    Expect(refused_in(MXCSR_DAZ, X87_UP), "fp state: both words outside: the game's tick, one line");
    // From that tick on: a checked state again is the row's tick and writes the windows' line, its first passing
    // tick; the lane stays partly; a second tick outside counts and logs nothing more.
    Expect(tick_in(MXCSR_INSIDE, X87_INSIDE, false) && LaneIs(ENGINE_PARTLY) && LinesWith(in_use) == 1 && LinesWith(FP_WORDS) == 1
               && step_lines.size() == 3,
           "fp state: the next tick in a checked state is the row's, with the windows' line; partly stays");
    {
      const FpWords words(MXCSR_INSIDE, X87_UP);
      Expect(Refused() && contact.original_ticks.load() == 2 && step_lines.size() == 3 && !contact.busy.load(),
             "fp state: a second tick outside the checked states is the game's and logs nothing more");
    }
    Expect(tick_in(MXCSR_INSIDE, X87_INSIDE, false) && step_lines.size() == 3, "fp state: the windows' line once a run");

    // Every bit of the two words, one at a time, from the member above: the tick is the row's exactly when the word
    // under its mask is still the wanted value. The x87 word's reserved bits and its infinity bit are left out.
    bool bits_hold = true;
    for (uint32_t bit = 0; bit < 16; ++bit) {
      const uint32_t mxcsr = MXCSR_INSIDE ^ (1u << bit);
      const bool row_tick = (mxcsr & FP_MXCSR_MASK) == FP_MXCSR_WANTED;
      if (row_tick ? !(tick_in(mxcsr, X87_INSIDE, true) && LinesWith(FP_WORDS) == 0 && LinesWith(IN_USE_WORDS) == 1)
                   : !refused_in(mxcsr, X87_INSIDE)) {
        std::printf("  fp state: mxcsr %#x is not %s\n", mxcsr, (row_tick ? "the row's tick" : "refused with its line"));
        bits_hold = false;
      }
    }
    for (const uint32_t bit : {0u, 1u, 2u, 3u, 4u, 5u, 8u, 9u, 10u, 11u}) {
      const uint16_t x87_control = static_cast<uint16_t>(X87_INSIDE ^ (1u << bit));
      const bool row_tick = (x87_control & FP_X87_MASK) == FP_X87_WANTED;
      if (row_tick ? !(tick_in(MXCSR_INSIDE, x87_control, true) && LinesWith(FP_WORDS) == 0 && LinesWith(IN_USE_WORDS) == 1)
                   : !refused_in(MXCSR_INSIDE, x87_control)) {
        std::printf("  fp state: x87 control word %#x is not %s\n", x87_control, (row_tick ? "the row's tick" : "refused with its line"));
        bits_hold = false;
      }
    }
    Expect(bits_hold, "fp state: each bit of MXCSR and of the x87 control word changed alone: the row's tick or the game's, by the two masks");
    // Fixed values, whatever the four constants say (d10 3.2; src: kp7eq final key S1): the measured baseline is the
    // row's tick; 64-bit and 24-bit precision, denormals-are-zero, rounding up and one unmasked exception each are
    // the game's.
    Expect(tick_in(0x1fa0, 0x027f, true) && LinesWith(FP_WORDS) == 0 && LinesWith(IN_USE_WORDS) == 1,
           "fp state: the measured baseline (mxcsr 0x1fa0, x87 0x27f) is the row's tick");
    Expect(refused_in(0x1fa0, 0x037f) && refused_in(0x1fa0, 0x007f), "fp state: x87 precision 64-bit and 24-bit: the game's tick");
    Expect(refused_in(0x1fe0, 0x027f) && refused_in(0x1fa0, 0x0a7f), "fp state: denormals-are-zero, x87 rounding up: the game's tick");
    Expect(refused_in(0x1f20, 0x027f) && refused_in(0x1fa0, 0x027e), "fp state: one exception unmasked in either word: the game's tick");

    // The ticks that are the game's by their own state stay so outside the checked states: no line, and none of them
    // counted for this reason (the skip latch's tick counts as before).
    const auto game_tick = [&](const std::function<void()>& set, uint32_t original_ticks, const char* what) {
      FreshContact();
      RestoreContactWorld();
      set();
      const std::vector<uint8_t> kept_world = world;
      const std::vector<uint8_t> kept_id_set = id_set_world;
      KeepContactWorld();
      {
        const FpWords words(MXCSR_DAZ, X87_UP);
        Expect(Refused() && LaneIs(ENGINE_NOT_USED_YET) && step_lines.empty() && contact.reasons_logged.load() == 0
                   && contact.original_ticks.load() == original_ticks,
               what);
      }
      world = kept_world;
      id_set_world = kept_id_set;
    };
    game_tick([] { At<uint8_t>(id_set_memory, ID_SET_GUARD) = 0; }, 0, "fp state: the pass's first call outside the checked states: no line, not counted");
    game_tick([] { At<uint8_t>(scene.manager, CONTACT_RESORT) = 1; }, 0, "fp state: a re-sort asked for outside the checked states: no line, not counted");
    game_tick([] { At<uint32_t>(scene.model, MODEL_TICK) = 300; }, 0, "fp state: a re-sort tick outside the checked states: no line, not counted");
    game_tick([] { At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT) = MIN_OBJECTS - 1; }, 0,
              "fp state: a short list outside the checked states: no line, not counted");
    game_tick([] { contact.skip_period = 1; }, 1, "fp state: the skip latch's period outside the checked states: its own count, no line");
    contact.foreign_windows = false;
    FreshContact();
  }
  {
    // The helper cap: the game's task threads, the battle core's count of usable cores (0: not read) and the
    // ContactCores test key (0: none) give the helpers a region queues (the tick's helpers are left in the queue and
    // counted), or the reason the tick is the game's.
    struct CapRow {
      uint32_t task_threads = 0;
      uint32_t usable_cores = 0;
      uint32_t cores_key = 0;
      uint32_t helpers = 0;         // 0: the game's loop, with `words`
      const char* words = nullptr;  // the active line's part behind the helpers, or the reason
    };
    for (const CapRow& row : std::initializer_list<CapRow>{
             {15, 8, 0, 3, "cores 8,"},
             {15, 16, 0, 11, "cores 16,"},
             {15, 0, 0, 3, "cores 8 (default),"},
             {11, 0, 0, 0, "too few cores"},
             {15, 6, 0, 0, "too few cores"},
             {15, 7, 0, 2, "cores 7,"},
             {5, 16, 0, 2, "cores 16,"},
             {6, 16, 0, 3, "cores 16,"},
             {8, 16, 0, 5, "cores 16,"},
             {HELPER_COUNT + KEPT_OUT_THREADS, 20, 0, 15, "cores 20,"},
             {15, 8, 16, 11, "cores 16 (test key),"},
             {15, 8, 10, 5, "cores 10 (test key),"},
             {15, 16, 6, 0, "too few cores"},
             {4, 16, 0, 0, "too few task threads"},
             // The thread term binds from 18 usable cores on.
             {15, 20, 0, 12, "cores 20,"},
             {15, 18, 0, 12, "cores 18,"},
             {15, 17, 0, 12, "cores 17,"},
             // 6 cores with one logical CPU each: the threads pass, the cores do not. Then 8 such cores.
             {5, 6, 0, 0, "too few cores"},
             {7, 8, 0, 3, "cores 8,"},
         }) {
      base_scene();
      At<uint32_t>(scene.task_manager, TASK_MANAGER_THREADS) = row.task_threads;
      KeepContactWorld();
      FreshContact();
      battle_core::state.usable_cores.store(row.usable_cores);
      contact.cores_key.store(row.cores_key);
      const ContactOutcome game = RunContact(false, 0, false);
      leave_queued = true;
      const ContactOutcome tick = RunContact(true, 0, false);
      leave_queued = false;
      const uint32_t queued = At<uint32_t>(scene.task_manager, TASK_MANAGER_COUNT);
      RunQueuedTasks(0);
      char line[96];
      if (row.helpers != 0) {
        std::snprintf(line, sizeof(line), "helpers %u, %s radius addition 0)", row.helpers, row.words);
      } else {
        std::snprintf(line, sizeof(line), "renodx_attila64: contact split: partly (%s)", row.words);
      }
      char what[160];
      std::snprintf(what, sizeof(what), "helper cap: %u task threads, %u usable cores, key %u: %u helpers, %s", row.task_threads,
                    row.usable_cores, row.cores_key, row.helpers, row.words);
      Expect(Same(game, tick) && tick.handled == (row.helpers != 0) && queued == row.helpers && tick.regions == ((row.helpers != 0) ? 1u : 0u)
                 && step_lines.size() == 1 && LinesWith(line) == 1 && LaneIs((row.helpers != 0) ? ENGINE_ACTIVE : ENGINE_PARTLY)
                 && SplitWhy() == ((row.helpers != 0) ? 0u : uint32_t{ENGINE_WHY_THREADS}) && QueueIs({}) && HelpersAre(0),
             what);
    }
    contact.cores_key.store(0);
  }
  {
    // The smallest list the row takes, and a short last chunk.
    base_scene(MIN_OBJECTS);
    Expect(ExpectContactSame("the shortest list").handled, "gate: 2048 objects are enough");
    base_scene(MIN_OBJECTS + 1);
    Expect(ExpectContactSame("a last chunk of one object").handled && contact.chunks == 17, "a last chunk of one object");
  }
  // T-F1..T-F6 and T-F8: the game's integer tests in detect, each on the base world's pair at places 80 and 81 in a
  // fresh tick (no order hints). The comparison with the game's pass says a drop is right; the pair's kept counts and
  // the one counter that moved say the test is used. A pair the game lets through answers once: 53 owner calls with
  // the other 52 pairs', else 52.
  static char family_case[200];
  {
    std::vector<void*> objects;
    const auto expect_pair = [&](const char* what, uint32_t first_kept, uint32_t second_kept, ContactDrop counter,
                                 uint64_t dropped, size_t calls) {
      const ContactOutcome alone = ExpectContactSame(what);
      Expect(alone.handled && alone.calls.size() == calls && contact_items[80].node_count == first_kept
                 && contact_items[81].node_count == second_kept && DropSum() == dropped
                 && (counter == DROP_COUNT || contact.drops[counter] == dropped) && contact.listed == 104 + first_kept + second_kept,
             what);
    };

    // T-F1: the other's active byte. An object that is not active is idle itself.
    objects = base_scene();
    At<uint8_t>(objects[81], 0x58) = 0;
    expect_pair("T-F1: the other is not active: dropped", 0, 0, DROP_OFF, 1, 52);
    Expect(contact_items[81].mode == CONTACT_IDLE && contact.idle_objects == 1, "T-F1: the object that is not active is idle");
    for (const uint8_t active : {uint8_t{2}, uint8_t{0xff}}) {
      objects = base_scene();
      At<uint8_t>(objects[81], 0x58) = active;
      expect_pair("T-F1: an active byte of 2 or 0xff is active: kept", 1, 1, DROP_COUNT, 0, 53);
    }

    // T-F2: the id this object's walk passes by (+0x68, written after the nodes took their ids).
    objects = base_scene();
    At<uint32_t>(objects[80], 0x68) = 81;
    expect_pair("T-F2: the first skips the second's node id: dropped (the second's walk finds the first done)", 0, 1,
                DROP_SKIPPED_ID, 1, 52);
    objects = base_scene();
    At<uint32_t>(objects[81], 0x68) = 80;
    expect_pair("T-F2: the second skips the first's node id: dropped, after the first's walk answered", 1, 0,
                DROP_SKIPPED_ID, 1, 53);
    objects = base_scene();
    At<uint32_t>(objects[80], 0x68) = 500;
    expect_pair("T-F2: the first skips a third object's id: kept", 1, 1, DROP_COUNT, 0, 53);

    // T-F3: the other's skipped id against this object's own id (+0x54).
    objects = base_scene();
    At<uint32_t>(objects[80], 0x54) = 7777;
    At<uint32_t>(objects[81], 0x68) = 7777;
    expect_pair("T-F3: the second skips the first's id: dropped in the first's walk", 0, 1, DROP_SKIPS_US, 1, 52);
    objects = base_scene();
    At<uint32_t>(objects[81], 0x54) = 7777;
    At<uint32_t>(objects[80], 0x68) = 7777;
    expect_pair("T-F3: the first skips the second's id: dropped in the second's walk", 1, 0, DROP_SKIPS_US, 1, 53);
    objects = base_scene();
    At<uint32_t>(objects[80], 0x54) = 7777;
    At<uint32_t>(objects[81], 0x68) = 7778;
    expect_pair("T-F3: the second skips another id than the first's: kept", 1, 1, DROP_COUNT, 0, 53);

    // T-F4: flags and groups, every branch. A row: the two objects' flags, groups (pointers that are only compared)
    // and ties, and the counter both walks drop the other's node by (DROP_COUNT: the pair passes). Every flag an
    // object has here is a walk flag, so none is idle.
    struct FlagRow {
      uint32_t first_flags = 0;
      uint32_t second_flags = 0;
      uintptr_t first_group = 0;
      uintptr_t second_group = 0;
      uint32_t first_tie = 0;
      uint32_t second_tie = 0;
      ContactDrop drop = DROP_COUNT;
    };
    constexpr uintptr_t G = 0x10;
    constexpr uintptr_t H = 0x20;
    for (const FlagRow& row : std::initializer_list<FlagRow>{
             // The any-group flag in common: passes whatever the groups.
             {0x80, 0x80, 0, 0, 0, 0, DROP_COUNT},
             {0x80, 0x80, G, G, 0, 0, DROP_COUNT},
             {0x80, 0x80, G, H, 0, 0, DROP_COUNT},
             {0x280, 0x280, G, G, 3, 3, DROP_COUNT},
             // On one side only it is not in common: the groups decide.
             {0x80, 0x4, 0, 0, 0, 0, DROP_NO_GROUP},
             {0x84, 0x4, 0, 0, 0, 0, DROP_COUNT},
             {0x80, 0x2, G, H, 0, 0, DROP_OTHER_GROUP},
             {0x82, 0x2, G, H, 0, 0, DROP_COUNT},
             {0x80, 0x1, G, G, 0, 0, DROP_SAME_GROUP},
             {0x81, 0x1, G, G, 0, 0, DROP_COUNT},
             // A null group on this side, on the other, on both: the no-group flag in common, on one side, on none.
             {0x4, 0x4, 0, G, 0, 0, DROP_COUNT},
             {0x4, 0x4, G, 0, 0, 0, DROP_COUNT},
             {0x4, 0x4, 0, 0, 0, 0, DROP_COUNT},
             {0x4, 0x3, 0, G, 0, 0, DROP_NO_GROUP},
             {0x3, 0x4, 0, G, 0, 0, DROP_NO_GROUP},
             {0x4, 0x3, G, 0, 0, 0, DROP_NO_GROUP},
             {0x3, 0x4, 0, 0, 0, 0, DROP_NO_GROUP},
             {0x3, 0x3, 0, G, 0, 0, DROP_NO_GROUP},
             {0x3, 0x3, G, 0, 0, 0, DROP_NO_GROUP},
             {0x203, 0x203, 0, 0, 3, 3, DROP_NO_GROUP},
             {0x204, 0x204, 0, 0, 3, 3, DROP_COUNT},
             // Different groups: the other-group flag.
             {0x2, 0x2, G, H, 0, 0, DROP_COUNT},
             {0x2, 0x5, G, H, 0, 0, DROP_OTHER_GROUP},
             {0x5, 0x2, G, H, 0, 0, DROP_OTHER_GROUP},
             {0x5, 0x5, G, H, 0, 0, DROP_OTHER_GROUP},
             {0x201, 0x201, G, H, 3, 3, DROP_OTHER_GROUP},
             {0x203, 0x203, G, H, 3, 3, DROP_COUNT},
             // The same group: the same-group flag, then the tie.
             {0x1, 0x1, G, G, 0, 0, DROP_COUNT},
             {0x1, 0x6, G, G, 0, 0, DROP_SAME_GROUP},
             {0x6, 0x1, G, G, 0, 0, DROP_SAME_GROUP},
             {0x6, 0x6, G, G, 0, 0, DROP_SAME_GROUP},
             {0x206, 0x206, G, G, 3, 3, DROP_SAME_GROUP},
             {0x201, 0x201, G, G, 3, 3, DROP_TIE},
             {0x201, 0x201, G, G, 0, 0, DROP_TIE},
             {0x201, 0x201, G, G, 3, 4, DROP_COUNT},
             {0x201, 0x1, G, G, 3, 3, DROP_COUNT},
             {0x1, 0x201, G, G, 3, 3, DROP_COUNT},
         }) {
      objects = base_scene();
      At<uint32_t>(objects[80], 0x60) = row.first_flags;
      At<uint32_t>(objects[81], 0x60) = row.second_flags;
      At<uintptr_t>(objects[80], 0x70) = row.first_group;
      At<uintptr_t>(objects[81], 0x70) = row.second_group;
      At<uint32_t>(objects[80], 0xe4) = row.first_tie;
      At<uint32_t>(objects[81], 0xe4) = row.second_tie;
      std::snprintf(family_case, sizeof(family_case), "T-F4: flags %#x / %#x, groups %#llx / %#llx, ties %u / %u: %s",
                    row.first_flags, row.second_flags, uint64_t{row.first_group}, uint64_t{row.second_group}, row.first_tie,
                    row.second_tie, ((row.drop == DROP_COUNT) ? "kept" : "dropped by both walks"));
      if (row.drop == DROP_COUNT) {
        expect_pair(family_case, 1, 1, DROP_COUNT, 0, 53);
      } else {
        expect_pair(family_case, 0, 0, row.drop, 2, 52);
      }
    }

    // T-F5: the masks (+0x64) against the other's flags, each way. A mask that hits only its own object's flags, or
    // only the other's mask, hits nothing.
    struct MaskRow {
      uint32_t first_flags = 0;
      uint32_t first_mask = 0;
      uint32_t second_mask = 0;
      bool hits = false;
    };
    for (const MaskRow& row : std::initializer_list<MaskRow>{{0x80, 0x80, 0, true},
                                                             {0x80, 0, 0x80, true},
                                                             {0xa0, 0, 0x20, true},
                                                             {0x80, 0x800, 0, false},
                                                             {0x80, 0x100, 0x100, false},
                                                             {0xa0, 0x20, 0, false}}) {
      objects = base_scene();
      At<uint32_t>(objects[80], 0x60) = row.first_flags;
      At<uint32_t>(objects[80], 0x64) = row.first_mask;
      At<uint32_t>(objects[81], 0x64) = row.second_mask;
      std::snprintf(family_case, sizeof(family_case), "T-F5: flags %#x / 0x80, masks %#x / %#x: %s", row.first_flags,
                    row.first_mask, row.second_mask, (row.hits ? "dropped by both walks" : "kept"));
      if (row.hits) {
        expect_pair(family_case, 0, 0, DROP_MASK, 2, 52);
      } else {
        expect_pair(family_case, 1, 1, DROP_COUNT, 0, 53);
      }
    }

    // T-F6: the radius addition, C = 0.5 in the game's constant, radii 0.5 + 0.5. The pair just inside and just
    // outside (beyond detect's margin) of r0 + r1, + C and + 2C; the adds byte of each side 0, 1, 2 and 0xff. The
    // addition counts once per side that adds and only in a wide pair: different groups under the other-group flag,
    // not under the any-group flag, not without groups.
    uint32_t addition_cases = 0;
    for (const uint32_t make : {0u, 1u, 2u}) {
      for (const uint8_t first_adds : {uint8_t{0}, uint8_t{1}, uint8_t{2}, uint8_t{0xff}}) {
        for (const uint8_t second_adds : {uint8_t{0}, uint8_t{1}, uint8_t{2}, uint8_t{0xff}}) {
          for (const float target : {1.f, 1.5f, 2.f}) {
            for (const float factor : {0.999f, 1.002f}) {
              objects = base_scene();
              *reinterpret_cast<float*>(CONTACT_RADIUS_ADDITION) = 0.5f;
              for (const uint32_t place : {80u, 81u}) {
                At<uint32_t>(objects[place], 0x60) = std::array<uint32_t, 3>{0x80, 0x2, 0x82}[make];
                At<uintptr_t>(objects[place], 0x70) = ((make == 0) ? 0 : ((place == 80) ? G : H));
              }
              At<uint8_t>(objects[80], 0x5b) = first_adds;
              At<uint8_t>(objects[81], 0x5b) = second_adds;
              At<float>(objects[81], OBJECT_X) = At<float>(objects[80], OBJECT_X) + (target * factor);
              const float sides = static_cast<float>(((first_adds != 0) ? 1 : 0) + ((second_adds != 0) ? 1 : 0));
              const float reach = 1.f + ((make == 1) ? (0.5f * sides) : 0.f);
              std::snprintf(family_case, sizeof(family_case),
                            "T-F6: make %u (0 no groups, 1 wide, 2 any-group flag), adds %u / %u, apart %g x %g, reach %g", make,
                            first_adds, second_adds, double{target}, double{factor}, double{reach});
              if (target * factor < reach) {
                expect_pair(family_case, 1, 1, DROP_COUNT, 0, 53);
              } else {
                expect_pair(family_case, 0, 0, DROP_REACH, 2, 52);
              }
              ++addition_cases;
            }
          }
        }
      }
    }
    Expect(addition_cases == 288, "T-F6: 288 cases of the radius addition");

    // T-F8: idle objects. Not active, or without a walk flag: the game's function on the object's own list (it
    // returns at once), no marks, not a plain object.
    for (const bool inactive : {true, false}) {
      objects = base_scene();
      if (inactive) {
        At<uint8_t>(objects[80], 0x58) = 0;
      } else {
        At<uint32_t>(objects[80], 0x60) = 0x8020;
      }
      expect_pair((inactive ? "T-F8: the first is not active: idle" : "T-F8: the first has no walk flag: idle"), 0, 0,
                  (inactive ? DROP_OFF : DROP_NO_GROUP), 1, 52);
      Expect(contact_items[80].mode == CONTACT_IDLE && contact_items[80].mark_count == 0 && contact_items[80].has_hint
                 && contact.idle_objects == 1 && contact.visited == 105 && active_line(2100, 0) == 1,
             "T-F8: an idle object has no marks and no kept list, keeps its hint and is not a plain one");
    }
    // An object in four cells whose walk would visit three ids, with an id vector of two: the game's tick while it
    // is active, the row's once it is idle (its marks are no longer counted).
    objects = NewPlainScene(2100, 2);
    for (uint32_t other = 1; other < 4; ++other) {
      AddToCell(objects[0], At<void**>(At<void*>(objects[other], OBJECT_CELLS), CELL_HEAD), 8);
    }
    Expect(!ExpectContactSame("T-F8 control: an active object's walk past the id vector's capacity").handled
               && LinesWith("renodx_attila64: contact split: partly (id set)") == 1,
           "T-F8 control: an active object's walk past the id vector's capacity is the game's tick");
    RestoreContactWorld();
    At<uint8_t>(objects[0], 0x58) = 0;
    Expect(ExpectContactSame("T-F8: an idle object with more neighbours than the id vector holds").handled
               && LinesWith("(id set)") == 0 && contact.idle_objects == 1 && contact.drops[DROP_OFF] == 3 && DropSum() == 3,
           "T-F8: an idle object with more neighbours than the id vector holds gives no id-set tick");
  }

  // T-F7: the order test, on two ticks of one world (the second with the first one's hints). The numbers are the
  // two ticks' sums: the first tick drops nothing by order (a hint of 0 is none).
  {
    std::vector<void*> objects = base_scene();
    Expect(ExpectContactSameTwice("T-F7: the earlier of a pair is dropped from the later one's list").handled
               && contact_items[80].node_count == 1 && contact_items[81].node_count == 0 && contact.drops[DROP_ORDER] == 53
               && DropSum() == 53 && contact.listed == 106 + 53 && contact.most_listed == 106,
           "T-F7: on the second tick the later object of each pair drops the earlier one's node, and nothing else is dropped");
    objects = base_scene();
    std::swap(At<void**>(scene.manager, CONTACT_OBJECTS)[80], At<void**>(scene.manager, CONTACT_OBJECTS)[81]);
    Expect(ExpectContactSameTwice("T-F7: the pair in the other order").handled && contact_items[80].object == objects[81]
               && contact_items[80].node_count == 1 && contact_items[81].object == objects[80]
               && contact_items[81].node_count == 0 && contact.drops[DROP_ORDER] == 53,
           "T-F7: the other way round in the list, the other one's node is dropped");
    // The earlier one without a walk flag, and not active: its function returned early and set no done flag. The
    // game's own tests take those nodes, before the order test.
    objects = base_scene();
    At<uint32_t>(objects[80], 0x60) = 0x20;
    Expect(ExpectContactSameTwice("T-F7: the earlier one without a walk flag").handled && contact_items[80].mode == CONTACT_IDLE
               && contact_items[81].node_count == 0 && contact.drops[DROP_NO_GROUP] == 2 && contact.drops[DROP_ORDER] == 52
               && DropSum() == 54,
           "T-F7: an earlier object without a walk flag is dropped by the flags, not by order");
    objects = base_scene();
    At<uint8_t>(objects[80], 0x58) = 0;
    Expect(ExpectContactSameTwice("T-F7: the earlier one not active").handled && contact_items[80].mode == CONTACT_IDLE
               && contact_items[81].node_count == 0 && contact.drops[DROP_OFF] == 2 && contact.drops[DROP_ORDER] == 52
               && DropSum() == 54,
           "T-F7: an earlier object that is not active is dropped by its active byte, not by order");
    // The earlier one of class H: its walk is the game's and sets the done flag too. With a fence fire every later
    // object takes the game's walk.
    for (const OwnerAction action : {ACTION_NONE, ACTION_FENCE_PUSH}) {
      objects = base_scene();
      At<void**>(objects[80], 0) = fenced_table.data();
      At<uint32_t>(objects[80], OBJECT_ACTION) = action;
      Expect(ExpectContactSameTwice("T-F7: the earlier one of class H").handled && contact_items[80].mode == CONTACT_FENCED
                 && contact_items[80].has_hint && contact_items[81].node_count == 0 && contact.drops[DROP_ORDER] == 53
                 && contact.fence_ticks == ((action == ACTION_NONE) ? 0u : 2u),
             "T-F7: an earlier object of class H is dropped by order; with a fence fire the tick is the game's from there on");
    }
    // The earlier one with more cells than the row swaps (the game's walk): a later object beside it drops its node,
    // and the node of the object whose cell it is in.
    {
      objects = base_scene();
      void* big = NewObject(fast_tables[1], 3000, At<float>(objects[64], OBJECT_X) + 0.25f, 0.f, FAKE_ENTRY_COUNT + 1);
      for (uint32_t cell = 0; cell < FAKE_ENTRY_COUNT + 1; ++cell) {
        AddToCell(big, At<void**>(At<void*>(objects[cell], OBJECT_CELLS), CELL_HEAD), 8);
      }
      void* late = NewObject(fast_tables[0], 3001, At<float>(objects[64], OBJECT_X) + 0.5f, 0.f, 4);
      AddToCell(late, At<void**>(At<void*>(objects[64], OBJECT_CELLS), CELL_HEAD), 8);
      const ContactOutcome first = ExpectContactSame("T-F7: an object with 65 cells and a later one beside it, a fresh tick");
      Expect(first.handled && contact_items[2100].mode == CONTACT_PLAIN && contact_items[2100].has_hint
                 && contact_items[2101].node_count == 2 && contact.drops[DROP_ORDER] == 0,
             "T-F7: the later object keeps both neighbours on a fresh tick");
      RestoreContactWorld();
      Expect(ExpectContactSameTwice("T-F7: an object with 65 cells and a later one beside it").handled
                 && contact_items[2100].mode == CONTACT_PLAIN && contact_items[2101].node_count == 0
                 && contact.drops[DROP_ORDER] == 55,
             "T-F7: an earlier object with more than 64 cells is dropped by order");
    }
    // A stale hint: the list reordered between two ticks. The hint proposes a place, detect's own compare of the
    // object at that place decides.
    {
      // The object of place 80 moves to place 1000: its hint still says 81, where another object sits now. Its
      // neighbour at place 81 keeps its node (it is walked later now), and it drops the neighbour's.
      objects = base_scene();
      KeepContactWorld();
      contact_case = "T-F7: a stale hint";
      const bool first_handled = RunContact(true).handled;
      RestoreContactWorld();
      std::swap(At<void**>(scene.manager, CONTACT_OBJECTS)[80], At<void**>(scene.manager, CONTACT_OBJECTS)[1000]);
      KeepContactWorld();
      const ContactOutcome game = RunContact(false, 0, false);
      const ContactOutcome second = RunContact(true, 3, false);
      const bool second_right = second.handled && Same(game, second) && contact_items[81].node_count == 1
                                && contact_items[1000].object == objects[80] && contact_items[1000].node_count == 0;
      const ContactOutcome third = RunContact(true, 0, false);
      Expect(first_handled && second_right && third.handled && Same(game, third) && contact_items[81].node_count == 1
                 && contact_items[1000].node_count == 0,
             "T-F7: a hint whose place holds another object keeps the node");
      // Two neighbours change places: on the tick after it both hints point past their walker (both nodes kept), a
      // tick later the hints are the new places.
      objects = base_scene();
      KeepContactWorld();
      const bool swap_first_handled = RunContact(true).handled;
      RestoreContactWorld();
      std::swap(At<void**>(scene.manager, CONTACT_OBJECTS)[80], At<void**>(scene.manager, CONTACT_OBJECTS)[81]);
      KeepContactWorld();
      const ContactOutcome swapped_game = RunContact(false, 0, false);
      const ContactOutcome swapped_second = RunContact(true, 3, false);
      const bool swapped_second_right = swapped_second.handled && Same(swapped_game, swapped_second)
                                        && contact_items[80].node_count == 1 && contact_items[81].node_count == 1;
      const ContactOutcome swapped_third = RunContact(true, 0, false);
      Expect(swap_first_handled && swapped_second_right && swapped_third.handled && Same(swapped_game, swapped_third)
                 && contact_items[80].node_count == 1 && contact_items[81].object == objects[80]
                 && contact_items[81].node_count == 0,
             "T-F7: after a reorder a stale hint keeps the node for one tick; the tick after it drops it");
    }
    // Two objects whose ids share the low 16 bits (the first of the pairs at 80 and at 1000) share a hint: the later
    // place's stays, so the earlier one's node is kept where it could have been dropped, and the later one's is
    // dropped as in the other 51 pairs.
    objects = base_scene();
    At<uint32_t>(objects[1000], 0x68) = 0x10000 + 80;
    At<uint32_t>(At<void*>(objects[1000], OBJECT_CELLS), offsetof(ContactNode, id)) = 0x10000 + 80;
    Expect(ExpectContactSameTwice("T-F7: two ids that share their low 16 bits").handled && contact_items[80].hint_key == 80
               && contact_items[1000].hint_key == 80 && contact_hints[80] == 1001 && contact_items[81].node_count == 1
               && contact_items[1001].node_count == 0 && contact.drops[DROP_ORDER] == 52,
           "T-F7: a shared hint keeps the one object's node and drops the other's");
  }

  // T-F10: random worlds on two ticks, with every field the integer tests read varied.
  {
    std::mt19937_64 random(0x6f726472);
    std::array<uint64_t, DROP_COUNT> drops = {};
    uint64_t idle_objects = 0;
    uint64_t listed = 0;
    uint32_t handled = 0;
    constexpr uint32_t WORLDS = 60;
    for (uint32_t world_index = 0; world_index < WORLDS; ++world_index) {
      BuildContactWorld(&random, world_shape(&random, world_index, 0));
      std::snprintf(family_case, sizeof(family_case), "T-F10: random world %u on two ticks", world_index);
      handled += (ExpectContactSameTwice(family_case).handled ? 1 : 0);
      for (size_t drop = 0; drop < DROP_COUNT; ++drop) {
        drops[drop] += contact.drops[drop];
      }
      idle_objects += contact.idle_objects;
      listed += contact.listed;
    }
    std::printf("    %u worlds on two ticks: %u done by the row; kept %llu; dropped: off %llu, skipped id %llu, skips us %llu, "
                "no group %llu, other group %llu, same group %llu, tie %llu, mask %llu, reach %llu, order %llu; idle %llu\n",
                WORLDS, handled, listed, drops[DROP_OFF], drops[DROP_SKIPPED_ID], drops[DROP_SKIPS_US], drops[DROP_NO_GROUP],
                drops[DROP_OTHER_GROUP], drops[DROP_SAME_GROUP], drops[DROP_TIE], drops[DROP_MASK], drops[DROP_REACH],
                drops[DROP_ORDER], idle_objects);
    Expect(handled * 2 > WORLDS && idle_objects != 0 && std::ranges::all_of(drops, [](uint64_t count) { return count != 0; }),
           "T-F10: the random worlds reach the row, idle objects and every drop counter");
  }

  // Negative controls: the comparison must be able to fail. Only a store that lets a dropped node pass can differ.
  {
    // N1a / N2a: the done flag of an object that was walked already is cleared by a later walk's owner call. The
    // first object has a second neighbour at place 100, which drops its node by order on the second tick; the game's
    // walk finds the flag clear and answers. From class H's path with the fence push the tick is the game's.
    for (const OwnerAction action : {ACTION_NONE, ACTION_CLEAR_DONE, ACTION_FENCE_PUSH_AND_CLEAR_DONE}) {
      std::vector<void*> objects = base_scene();
      MakeNeighbours(objects[0], objects[100]);
      At<float>(objects[100], OBJECT_X) = At<float>(objects[0], OBJECT_X) - 0.25f;
      At<uint32_t>(objects[40], OBJECT_ACTION) = action;
      At<void*>(objects[40], OBJECT_TARGET) = objects[0];
      if (action == ACTION_CLEAR_DONE) {
        KeepContactWorld();
        contact_case = "N1a";
        const ContactOutcome game = RunContact(false);
        const ContactOutcome first = RunContact(true);
        const ContactOutcome second = RunContact(true, 0, false);
        Expect(first.handled && Same(game, first) && second.handled && !Same(game, second)
                   && second.calls.size() + 1 == game.calls.size() && contact_items[100].node_count == 0,
               "N1a: a cleared done flag of a walked object is found (the order drop misses one answer)");
        continue;
      }
      if (action == ACTION_FENCE_PUSH_AND_CLEAR_DONE) {
        At<void**>(objects[40], 0) = fenced_table.data();
      }
      Expect(ExpectContactSameTwice("N1 base / N2a").handled && contact_items[100].node_count == 0
                 && contact.fence_ticks == ((action == ACTION_NONE) ? 0u : 2u),
             "N1 base / N2a: without the store, or with it from class H's path and the fence push, the tick is the game's");
    }
    // N1b / N2b: a later object gets the any-group flag after detect dropped its pair by the flags.
    for (const OwnerAction action : {ACTION_NONE, ACTION_SET_FLAG, ACTION_FENCE_PUSH_AND_SET_FLAG}) {
      std::vector<void*> objects = base_scene();
      MakeNeighbours(objects[100], objects[101]);
      At<uint32_t>(objects[100], 0x60) = 0x1;
      At<uint32_t>(objects[40], OBJECT_ACTION) = action;
      At<void*>(objects[40], OBJECT_TARGET) = objects[100];
      if (action == ACTION_SET_FLAG) {
        KeepContactWorld();
        contact_case = "N1b";
        const ContactOutcome game = RunContact(false);
        const ContactOutcome row = RunContact(true);
        Expect(row.handled && !Same(game, row) && row.calls.size() + 1 == game.calls.size()
                   && contact_items[100].node_count == 0 && contact.drops[DROP_NO_GROUP] == 2,
               "N1b: a flag set on a later object whose pair the flags dropped is found");
        continue;
      }
      if (action == ACTION_FENCE_PUSH_AND_SET_FLAG) {
        At<void**>(objects[40], 0) = fenced_table.data();
      }
      Expect(ExpectContactSame("N1 base / N2b").handled && contact_items[100].node_count == 0
                 && contact.drops[DROP_NO_GROUP] == 2 && contact.fence_ticks == ((action == ACTION_NONE) ? 0u : 1u),
             "N1 base / N2b: without the store, or with it from class H's path and the fence push, the tick is the game's");
    }
  }
  // I-1 (b) (d_c1548_1208 6.1): every line the tick prefetches, in order, against this case's own list. The step's
  // thread alone, so one thread records. The list is written from the design's byte ranges: in detect the object
  // DETECT_AHEAD places on in the chunk (+0x00..+0x113), the cell entries of the one half as far on, and at every node
  // of a walked chain the next node's record (+0x00..+0x33 and +0x8c) and the node behind it; in the apply the object
  // APPLY_AHEAD places on (+0x54..+0x113) and the records of its first two kept nodes (+0x00..+0x8f), by the kept
  // chain. The world: 511 pairs, then a middle object between two that are out of each other's reach, so its first
  // kept node is the last of the thread's first node block; a second participant takes the block behind it (the
  // recorder's step), so its second kept node is not the next node of the pool. Behind them objects that keep nothing,
  // and one that does not walk. One recorded tick per part mask: every part (with the layout's checks), none, then
  // each part alone, so a part whose test reads another bit, or not ContactState::prefetch_parts, records other lines;
  // last the two detect parts (the bench pair's ContactPrefetchPartsArm=6): detect's lines alone, none in the apply.
  // Not in the bench build: it has no recorder.
#if !defined(CONTACT_BENCH)
  {
    constexpr uint32_t OBJECTS = 2304;
    constexpr uint32_t MIDDLE = NODE_BLOCK_NODES - 1;
    std::vector<void*> objects = NewPlainScene(OBJECTS);
    for (uint32_t pair = 0; pair < (MIDDLE - 1) / 2; ++pair) {
      MakeNeighbours(objects[2 * pair], objects[(2 * pair) + 1]);
    }
    for (const int side : {-1, 1}) {
      void* const beside = objects[MIDDLE + side];
      At<float>(beside, OBJECT_X) = At<float>(objects[MIDDLE], OBJECT_X) + (0.9f * static_cast<float>(side));
      AddToCell(beside, At<void**>(At<void*>(objects[MIDDLE], OBJECT_CELLS), CELL_HEAD), 8);
    }
    constexpr uint32_t IDLE = 1500;
    At<uint8_t>(objects[IDLE], 0x58) = 0;
    KeepContactWorld();
    contact_case = "prefetch lines";
    const ContactOutcome game = RunContact(false);

    const auto address = [](const void* object, size_t offset) { return reinterpret_cast<uintptr_t>(object) + offset; };
    for (const uint32_t parts :
         {PREFETCH_PARTS, 0u, PART_APPLY, PART_DETECT_OBJECTS, PART_DETECT_CHAIN, PART_DETECT_OBJECTS | PART_DETECT_CHAIN}) {
      std::vector<uintptr_t> expected;
      const auto lines = [&](uintptr_t first_byte, size_t bytes) {
        for (uintptr_t line = (first_byte / 64) * 64; line < first_byte + bytes; line += 64) {
          expected.push_back(line);
        }
      };
      RestoreContactWorld();
      for (uint32_t place = 0; place < OBJECTS; ++place) {
        const uint32_t chunk_end = std::min(((place / CHUNK_OBJECTS) + 1) * CHUNK_OBJECTS, OBJECTS);
        if ((parts & PART_DETECT_OBJECTS) != 0) {
          if (place + DETECT_AHEAD < chunk_end) {
            lines(address(objects[place + DETECT_AHEAD], 0), 0x114);
          }
          if (place + (DETECT_AHEAD / 2) < chunk_end) {
            void* const near_object = objects[place + (DETECT_AHEAD / 2)];
            expected.push_back(address(At<void*>(near_object, 0x108), 0x28));
            if (At<uint32_t>(near_object, 0x110) > 1) {
              expected.push_back(address(At<void*>(near_object, 0x108), 0x30 + 0x28));
            }
          }
        }
        if (place == IDLE || (parts & PART_DETECT_CHAIN) == 0) continue;
        for (uint32_t cell = 0; cell < At<uint32_t>(objects[place], 0x110); ++cell) {
          void* const entry = At<uint8_t*>(objects[place], 0x108) + (cell * 0x30);
          for (const ContactNode* node = *At<ContactNode**>(entry, 0x28); node != nullptr; node = node->next) {
            if (node->next == nullptr) continue;
            lines(address(node->next->record, 0), 0x34);
            expected.push_back(address(node->next->record, 0x8c));
            expected.push_back(address(node->next->next, 0));
          }
        }
      }
      const size_t detect_lines = expected.size();

      // The pool's node behind the first block's last: the middle object's second record if the apply took it by index.
      contact_nodes[NODE_BLOCK_NODES] = {.record = scene.database};
      twattila::recorded_lines.assign(size_t{OBJECTS} * 64, 0);
      twattila::recorded_count = 0;
      twattila::recorder_on_line = []() noexcept {
        uint32_t first_block_taken = 1;
        contact.next_block.compare_exchange_strong(first_block_taken, 2);
      };
      contact.prefetch_parts = parts;
      twattila::recorder_armed = true;
      const ContactOutcome row = RunContact(true);
      twattila::recorder_armed = false;
      twattila::recorder_on_line = nullptr;

      for (uint32_t place = 0; (parts & PART_APPLY) != 0 && place + APPLY_AHEAD < OBJECTS; ++place) {
        const ContactItem& ahead = contact_items[place + APPLY_AHEAD];
        lines(address(objects[place + APPLY_AHEAD], 0x54), 0x114 - 0x54);
        if (ahead.mode != CONTACT_FAST || ahead.node_count == 0) continue;
        const ContactNode* kept = &contact_nodes[ahead.first_node];
        for (uint32_t listed_record = 0; listed_record < 2 && kept != nullptr; ++listed_record) {
          lines(address(kept->record, 0), 0x90);
          kept = kept->next;
        }
      }
      Expect(row.handled && Same(game, row), "prefetch lines: every recorded tick is the game's");
      if (parts == PREFETCH_PARTS) {
        const ContactItem& middle = contact_items[MIDDLE];
        const ContactNode& first_kept = contact_nodes[MIDDLE];
        Expect(contact.listed == (2 * ((MIDDLE - 1) / 2)) + 4 && middle.node_count == 2 && middle.first_node == MIDDLE
                   && first_kept.next == &contact_nodes[2 * NODE_BLOCK_NODES]
                   && first_kept.record == static_cast<uint8_t*>(objects[MIDDLE + 1]) + OBJECT_RECORD
                   && first_kept.next->record == static_cast<uint8_t*>(objects[MIDDLE - 1]) + OBJECT_RECORD
                   && contact_items[MIDDLE + APPLY_AHEAD].mode == CONTACT_FAST
                   && contact_items[MIDDLE + APPLY_AHEAD].node_count == 0 && contact_items[IDLE].mode == CONTACT_IDLE,
               "prefetch lines: the middle object's first kept node is its block's last and leads into another block; "
               "an object that keeps nothing and one that does not walk are in the list");
      }
      const size_t recorded_kept = std::min(twattila::recorded_count, twattila::recorded_lines.size());
      size_t first_other = 0;
      while (first_other < expected.size() && first_other < recorded_kept
             && twattila::recorded_lines[first_other] == expected[first_other]) {
        ++first_other;
      }
      const bool lines_same = twattila::recorded_count == expected.size() && first_other == expected.size();
      if (!lines_same) {
        std::printf(
            "  prefetch lines, parts %u: %zu recorded (room %zu), %zu expected (%zu in detect); at %zu "
            "recorded %#zx, expected %#zx\n",
            parts, twattila::recorded_count, twattila::recorded_lines.size(), expected.size(), detect_lines,
            first_other, ((first_other < recorded_kept) ? twattila::recorded_lines[first_other] : 0),
            ((first_other < expected.size()) ? expected[first_other] : 0));
      }
      Expect(lines_same,
             "prefetch lines: each part mask's tick prefetches the case's own list of lines, in order, and no other");
      Expect(parts != (PART_DETECT_OBJECTS | PART_DETECT_CHAIN)
                 || (twattila::recorded_count == detect_lines && detect_lines != 0),
             "prefetch lines: parts 6 (ContactPrefetchPartsArm=6) prefetch in detect and nothing in the apply");
    }
    contact.prefetch_parts = PREFETCH_PARTS;
  }
#endif
  RunRegionCases(base_scene);
  {
    const std::lock_guard lock(pool_mutex);
    pool_stop = true;
  }
  pool_signal.notify_all();
  for (std::thread& task_thread : pool) {
    task_thread.join();
  }
  pool.clear();
  Expect(queue_faults == 0 && parents_seen.load() == 0 && queue_locks.load() == queue_unlocks.load(),
         "tasks: after every tick's drain the queue is empty, every helper free, every lock call paired; no task had a parent");
  block.engine_status.store(0);
  block.core_wanted.store(CORE_STEP);
  std::printf("  contact split: %d failure(s)\n", failures - failures_before);
}

inline constexpr char CODE_DIFFERS_LINE[] = "renodx_attila64: contact split: off (game code differs at 0x%llx+0x%x)";
inline constexpr char OTHER_MOD_LINE[] =
    "renodx_attila64: contact split: off (another mod changed the game code at 0x%llx: hash 0x%016llx is not one this plugin checked (the game's, PerfFix 7.5's or 7.7.1's))";
// The pinned masks, each kind found by its key and never by its place in the list: the list is in address order, and
// a mask of ours stands wherever its site's address puts it (the two list append entries in front of every window).
// A case that took the first 18 masks for the windows would check other masks and pass.
// The other mod's windows: the masks with more than one allowed value, PIN_VALUES each (the game's, PerfFix 7.5's,
// PerfFix 7.7.1's) and, where PerfFix 7.7.1 changes the block, a fourth: our own rewrite of that mod's block.
// LEFT_WINDOW is the one window that mod leaves the game's.
inline constexpr size_t WINDOW_COUNT = 18;
inline constexpr size_t PIN_VALUES = 3;
inline constexpr uint32_t LEFT_WINDOW = 0x796d4b;
constexpr bool IsWindow(const ContactMask& mask) { return mask.value_count > 1; }
// Our own sites inside a contact range: the masks with one allowed value whose start is a call site's (sites.h
// CALL_SITES, kind SITE_CALL; the row gives the form, the length and the written shape): three x87 maths sites and
// the two list append entries.
inline constexpr size_t OWN_MASK_COUNT = 5;
constexpr bool IsOurs(const ContactMask& mask) {
  return mask.value_count == 1 && std::ranges::any_of(CALL_SITES, [&mask](const CallSite& call) {
    return SITES[call.label].address == mask.start && SITES[call.label].kind == SITE_CALL;
  });
}
// The masks of one kind in the list's order, and each one's first place in the allowed values: the sum of
// value_count of the masks before it, as main.cpp's store counts it.
template <size_t COUNT>
struct KeyedMasks {
  std::array<ContactMask, COUNT> masks = {};
  std::array<size_t, COUNT> first_values = {};
};
template <size_t COUNT>
constexpr KeyedMasks<COUNT> MasksWhere(bool (*wanted)(const ContactMask&)) {
  KeyedMasks<COUNT> found;
  size_t next = 0;
  size_t first_value = 0;
  for (const ContactMask& mask : CONTACT_MASKS) {
    if (wanted(mask) && next < COUNT) {
      found.masks[next] = mask;
      found.first_values[next] = first_value;
      ++next;
    }
    first_value += mask.value_count;
  }
  return found;
}
// The counts by rule: 18 windows, 5 of ours, and the task-thread loop's one mask without a value.
static_assert(std::ranges::count_if(CONTACT_MASKS, IsWindow) == WINDOW_COUNT
              && std::ranges::count_if(CONTACT_MASKS, IsOurs) == OWN_MASK_COUNT
              && std::ranges::count(CONTACT_MASKS, 0, &ContactMask::value_count) == 1
              && CONTACT_MASKS.size() == WINDOW_COUNT + OWN_MASK_COUNT + 1);
inline constexpr KeyedMasks<WINDOW_COUNT> WINDOWS = MasksWhere<WINDOW_COUNT>(IsWindow);
inline constexpr KeyedMasks<OWN_MASK_COUNT> OWN_MASKS = MasksWhere<OWN_MASK_COUNT>(IsOurs);
inline constexpr ContactMask LOOP_MASK = *std::ranges::find(CONTACT_MASKS, 0, &ContactMask::value_count);
// One call of the row's code check as init makes its first: whether it held, and its line.
struct CodeCheck {
  bool held = false;
  std::vector<std::string> lines;
};
CodeCheck CheckCode() {
  contact.code_line_logged = false;
  step_lines.clear();
  const bool held = CheckContactCode(api);
  return {.held = held && contact.code_read.load(), .lines = step_lines};
}
bool Names(const CodeCheck& check, uint64_t address, uint32_t offset) {
  char line[96];
  std::snprintf(line, sizeof(line), CODE_DIFFERS_LINE, address, offset);
  return !check.held && !contact.code_read.load() && check.lines.size() == 1 && check.lines[0] == line;
}

// The contact split's tables, without the game file: the class table and its lookup, the ranges' order, the swap's
// cell entries, the row's default, and the code check on memory that is not the game's.
void RunContactTableChecks() {
  uint64_t class_value = FNV_OFFSET_BASIS<uint64_t>;
  std::array<uint32_t, 4> with_mode = {};
  bool ascending = true;
  bool found = true;
  for (size_t index = 0; index < CONTACT_CLASSES.size(); ++index) {
    const ContactClass& known = CONTACT_CLASSES[index];
    std::array<uint8_t, sizeof(uint64_t) + 1> bytes = {};
    const uint64_t vptr = known.vptr;
    std::memcpy(bytes.data(), &vptr, sizeof(vptr));
    bytes.back() = known.mode;
    class_value = Fnv1a(bytes.data(), bytes.size(), class_value);
    ++with_mode[known.mode];
    ascending = ascending && (index == 0 || CONTACT_CLASSES[index - 1].vptr < known.vptr);
    uint8_t slot = ContactClassSlot(known.vptr);
    while (contact.classes[slot].vptr != 0 && contact.classes[slot].vptr != known.vptr) {
      ++slot;
    }
    found = found && contact.classes[slot].vptr == known.vptr && contact.classes[slot].mode == known.mode;
  }
  Expect(CONTACT_CLASSES.size() == 55 && with_mode[CONTACT_FAST] == 53 && with_mode[CONTACT_FENCED] == 1
             && with_mode[CONTACT_NAVAL] == 1 && ascending && class_value == 0x3565fe60c67e4d69,
         "class table: 55 classes in pointer order, 53 fast, one fenced, one naval, the census's check value");
  Expect(found && std::ranges::count_if(contact.classes, [](const ContactClass& slot) { return slot.vptr != 0; }) == 55,
         "class table: the lookup finds each class with its mode and holds nothing else");

  bool ranges_in_order = true;
  size_t mask_index = 0;
  for (size_t index = 0; index < CONTACT_RANGES.size(); ++index) {
    const ContactRange& range = CONTACT_RANGES[index];
    ranges_in_order = ranges_in_order && range.size != 0
                      && (index == 0 || CONTACT_RANGES[index - 1].start + CONTACT_RANGES[index - 1].size <= range.start);
    // The range's masks are the next ones of the list: each whole inside the range, behind the one before it.
    uint32_t unmasked_from = range.start;
    for (const size_t end = mask_index + range.mask_count; mask_index < end && ranges_in_order; ++mask_index) {
      ranges_in_order = mask_index < CONTACT_MASKS.size() && CONTACT_MASKS[mask_index].size != 0
                        && CONTACT_MASKS[mask_index].start >= unmasked_from
                        && CONTACT_MASKS[mask_index].start + CONTACT_MASKS[mask_index].size <= range.start + range.size;
      if (ranges_in_order) {
        unmasked_from = CONTACT_MASKS[mask_index].start + CONTACT_MASKS[mask_index].size;
      }
    }
  }
  ranges_in_order = ranges_in_order && mask_index == CONTACT_MASKS.size();
  // The pin's shape, by key: the 18 windows hold three allowed values each and all but the left one a fourth, our
  // five sites one, the task-thread loop's mask none; the check's copy is the table.
  Expect(std::ranges::all_of(WINDOWS.masks, [](const ContactMask& mask) { return mask.value_count == PIN_VALUES + ((mask.start == LEFT_WINDOW) ? 0u : 1u); })
             && std::ranges::all_of(OWN_MASKS.masks, [](const ContactMask& mask) { return mask.value_count == 1; })
             && CONTACT_MASK_VALUES.size() == (PIN_VALUES * WINDOW_COUNT) + (WINDOW_COUNT - 1) + OWN_MASK_COUNT
             && contact.mask_values == CONTACT_MASK_VALUES
             && ENGINE_OTHER_MOD == ENGINE_CODE_DIFFERS + 1 && ENGINE_OTHER_MOD <= ENGINE_LANE_MASK,
         "pin: 18 windows with three allowed values each and a fourth in all but the left one, our five sites "
         "with one, the task-thread loop's mask without, each found by its key; the new lane state is appended");
  // The control, every run: the lookup by place (the list's first 18 masks as the windows, the masks behind them as
  // ours, the last as the loop's) must fail its shape on this table, since the two list append entries' masks stand
  // in front. Where it passes, those masks are not in the table or not in front, and the cases below prove nothing.
  constexpr size_t BEHIND_WINDOWS = CONTACT_MASKS.size() - WINDOW_COUNT - 1;
  Expect(!(std::ranges::all_of(std::span(CONTACT_MASKS).first(WINDOW_COUNT), [](const ContactMask& mask) { return mask.value_count == PIN_VALUES + ((mask.start == LEFT_WINDOW) ? 0u : 1u); })
           && std::ranges::all_of(std::span(CONTACT_MASKS).subspan(WINDOW_COUNT, BEHIND_WINDOWS),
                                  [](const ContactMask& mask) { return mask.value_count == 1; })
           && CONTACT_MASKS.back().value_count == 0)
             && OWN_MASKS.masks[0].start == 0x6877b0 && OWN_MASKS.first_values[0] == 0
             && OWN_MASKS.masks[1].start == 0x6b7f50 && OWN_MASKS.first_values[1] == 1
             && WINDOWS.first_values[0] == 2,
         "pin control: the lookup by place fails its shape on this table (the list append entries' two masks stand in "
         "front of the windows), the lookup by key finds them there");
  bool entries_in_order = true;
  for (size_t index = 1; index < CONTACT_ENTRIES.size(); ++index) {
    const battle_step::ContactEntry& before = CONTACT_ENTRIES[index - 1];
    const battle_step::ContactEntry& entry = CONTACT_ENTRIES[index];
    entries_in_order = entries_in_order && (before.vtable < entry.vtable || (before.vtable == entry.vtable && before.slot < entry.slot));
  }
  Expect(ranges_in_order && CONTACT_RANGES.size() == 184 && CONTACT_RANGE_CHECKS.size() == 2441 && entries_in_order
             && CONTACT_ENTRIES.size() == 1415 && CONTACT_ENTRY_CHAIN == 0x43d70ccc80a103b8,
         "code tables: 184 ranges in address order without overlap, each range's masks inside it, in list order, none left over; 1415 entries in order");
  Expect((CORE_WANTED_DEFAULT & CORE_SPLIT) != 0, "the contact split's bit is in the build's default (ATN 12-06)");
  // The row's place in the block and in the site table: appended after the battle step's, its key as the batch tool
  // writes it, its one site the contact pass's first bytes, which the code check's range of the pass leaves out.
  Expect(ROW_BATTLE_STEP == 12 && ROW_CONTACT_SPLIT == 13 && ROW_COUNT == 22
             && std::wstring_view(ROW_INI_KEYS[ROW_CONTACT_SPLIT]) == L"ContactSplit" && CORE_SPLIT == 1u << 3
             && ENGINE_SPLIT_SHIFT == 8,
         "the contact split's row, key, bit and lane");
  const Site& contact_site = SITES[LABEL_CONTACT_ENTRY];
  Expect(contact_site.address == CONTACT_LOOP && contact_site.length == HOOK_BYTES && contact_site.row == ROW_CONTACT_SPLIT
             && contact_site.kind == SITE_HOOK
             && std::ranges::count_if(SITES, [](const Site& site) { return site.row == ROW_CONTACT_SPLIT; }) == 1
             && std::ranges::any_of(CONTACT_RANGES, [&](const ContactRange& range) {
                  return range.start == contact_site.address + contact_site.length && range.size == 0x358 - HOOK_BYTES;
                }),
         "the contact split's site: the pass's first five bytes, outside the code check");

  bool cells_zero = contact_cells.head == nullptr && contact_cells.none == nullptr
                    && contact_cells.entries[0].head == &contact_cells.head;
  for (size_t entry = 0; entry < contact_cells.entries.size(); ++entry) {
    cells_zero = cells_zero && contact_cells.entries[entry].zero == decltype(ContactCell::zero){}
                 && (entry == 0 || contact_cells.entries[entry].head == &contact_cells.none);
  }
  Expect(cells_zero && contact_cells.entries.size() == FAKE_ENTRY_COUNT,
         "swap cells: 64 entries, zero but each head pointer, the first to the head slot and the others to the null one");

  // Memory that is not the game's: the first range is named, once however often the check runs. No window is named
  // (their ranges are not the game's either), and the row is off for the game's code, not for another mod.
  Expect(Names(CheckCode(), CONTACT_RANGES[0].start, 0) && !contact.other_mod,
         "code check: memory that is not the game's is refused, the first range named and no window");
  step_lines.clear();
  Expect(!CheckContactCode(api) && step_lines.empty(), "code check: a second miss logs nothing");
}

// T-B3 and the code check's lines, on the game file as the plugin's init finds it (mapped, the stack-check rewrite
// done, the game's allocator still its own).
void RunContactByteChecks() {
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  // Ours: by address over the whole mask list, not by the ranges' counts, so a wrong count or running index in the
  // check shows as a value that differs.
  const auto masked = [](const ContactRange& range, uint32_t offset) {
    return std::ranges::any_of(CONTACT_MASKS, [&](const ContactMask& mask) { return range.start + offset - mask.start < mask.size; });
  };
  // Each range's value and check words again, byte by byte: a word after every 16th byte and after the last.
  // The census's own value is the 176 whole functions' bytes, unmasked, as one chain: every range but the eight
  // that are a function's part or outside the light closure.
  constexpr std::array<uint32_t, 8> NOT_CENSUS_FUNCTIONS = {0x5df305, 0x6e88f5, 0x803e70, 0xba51a0, 0xc501c0, 0x3061e60, 0x3062aa0, 0x3062d00};
  size_t check_index = 0;
  bool ranges_hold = true;
  uint64_t census_value = FNV_OFFSET_BASIS<uint64_t>;
  uint32_t census_functions = 0;
  for (const ContactRange& range : CONTACT_RANGES) {
    uint64_t hash = FNV_OFFSET_BASIS<uint64_t>;
    for (uint32_t offset = 0; offset < range.size; ++offset) {
      const uint8_t byte = (masked(range, offset) ? uint8_t{0} : *at(range.start + offset));
      hash = Fnv1a(&byte, 1, hash);
      if (offset % 16 == 15 || offset + 1 == range.size) {
        ranges_hold = ranges_hold && check_index < CONTACT_RANGE_CHECKS.size() && static_cast<uint16_t>(hash) == CONTACT_RANGE_CHECKS[check_index];
        ++check_index;
      }
    }
    if (hash != range.value) {
      std::printf("  contact range %#x+%#x: not the table's value\n", range.start, range.size);
      ranges_hold = false;
    }
    if (std::ranges::find(NOT_CENSUS_FUNCTIONS, range.start) == NOT_CENSUS_FUNCTIONS.end()) {
      census_value = Fnv1a<uint64_t>(at(range.start), range.size, census_value);
      ++census_functions;
    }
  }
  Expect(ranges_hold && check_index == CONTACT_RANGE_CHECKS.size(),
         "contact code: every range's value (masked where the table masks) and every check word are the game's, in memory");
  Expect(census_functions == 176 && census_value == 0x9fb6fdf272eda086, "contact code: the census's value over its 176 functions, unmasked");
  // The design's named ranges with their values; the task-thread loop's is the masked one.
  constexpr std::array<CodeRange, 16> NAMED_RANGES = {{
      {.address = 0x5df305, .length = 0x353, .hash = 0xf1c67b3ac5c52819}, {.address = 0x803e70, .length = 0x7f7, .hash = 0xb4eeb581f66bba51},
      {.address = 0x6b7f50, .length = 0x122, .hash = 0xb4f21536c842e716}, {.address = 0xc501c0, .length = 0xf, .hash = 0x6228baa51b3be82c},
      {.address = 0x7856d0, .length = 0x15, .hash = 0x4dc09ac03f94d7aa},  {.address = 0x807630, .length = 0x2c, .hash = 0xac0085666de6660d},
      {.address = 0x7856f0, .length = 0x499, .hash = 0xdb37f23b20d93d1b}, {.address = 0x807660, .length = 0x223, .hash = 0x991769e1cc561873},
      {.address = 0xb29860, .length = 5, .hash = 0x5355f252f285f1e8},     {.address = 0x95c090, .length = 0xe6, .hash = 0x14aa7c24caa5e9e6},
      {.address = 0xb409e0, .length = 0xb7, .hash = 0x5dc12e54833395cd},  {.address = 0xba51a0, .length = 0xb1, .hash = 0x19afaa62477ed725},
      {.address = 0x6e88f5, .length = 0x108, .hash = 0x4042fdbb65bfeef4}, {.address = 0x3062d00, .length = 0xb8, .hash = 0xe829e488b475825f},
      {.address = 0x3062aa0, .length = 0x67, .hash = 0xdb25a6d158992c20}, {.address = 0x3061e60, .length = 0x5d, .hash = 0xa74e22f15a95c1c6},
  }};
  const auto range_at = [](uint32_t start) {
    const auto range = std::ranges::find(CONTACT_RANGES, start, &ContactRange::start);
    return ((range != CONTACT_RANGES.end()) ? &*range : nullptr);
  };
  bool named_hold = true;
  for (const CodeRange& named : NAMED_RANGES) {
    const ContactRange* range = range_at(named.address);
    named_hold = named_hold && range != nullptr && range->size == named.length && range->value == named.hash;
  }
  Expect(named_hold && Fnv1a<uint64_t>(at(0x3062d00), 0xb8) == 0x5ca2674289a8b5b7 && Fnv1a<uint64_t>(at(CONTACT_LOOP), 0x358) == 0x875d9d8f5e3c3893
             && range_at(0x3062d00)->mask_count == 1 && LOOP_MASK.start == 0x3062d92 && LOOP_MASK.size == 4
             // The 16-bit list append's function holds our entry's mask: unmasked it is the census's value.
             && Fnv1a<uint64_t>(at(0x6b7f50), 0x122) == 0x90b774c9bf1883e0 && range_at(0x6b7f50)->mask_count == 1,
         "contact code: the named ranges with the design's values; the task-thread loop's one mask, the one without a value, on its four bytes");

  // ours: the other mod's windows (PerfFix 7.5, x87fix), 18 masks in six functions of the census. In the game file each window
  // is, whole and nothing else, the compiler's block for one float -> int store under a changed x87 control word:
  // nine instructions, every operand a stack slot (rsp with an 8- or 32-bit offset).
  const auto is_control_word_block = [&](uint32_t start, uint32_t size) {
    struct Step {
      uint8_t prefix = 0;
      uint8_t opcode = 0;
      uint8_t reg_field = 0;
    };
    constexpr uint8_t NO_OPERAND = 0xff;
    constexpr std::array<Step, 9> STEPS = {{
        {.opcode = 0xd9, .reg_field = 0},                  // float load
        {.opcode = 0x9b, .reg_field = NO_OPERAND},         // wait
        {.opcode = 0xd9, .reg_field = 7},                  // control word store
        {.prefix = 0x66, .opcode = 0x8b, .reg_field = 0},  // the stored word to ax
        {.prefix = 0x66, .opcode = 0x0b, .reg_field = 0},  // or the rounding mode into ax
        {.prefix = 0x66, .opcode = 0x89, .reg_field = 0},  // ax to a slot
        {.opcode = 0xd9, .reg_field = 5},                  // control word load
        {.opcode = 0xdb, .reg_field = 3},                  // int store
        {.opcode = 0xd9, .reg_field = 5},                  // control word load, the stored one
    }};
    const uint8_t* code = at(start);
    uint32_t offset = 0;
    for (const Step& step : STEPS) {
      if (step.prefix != 0) {
        if (code[offset] != step.prefix) return false;
        ++offset;
      }
      if (code[offset] != step.opcode) return false;
      ++offset;
      if (step.reg_field == NO_OPERAND) continue;
      const uint8_t modrm = code[offset];
      const uint8_t offset_kind = modrm >> 6;
      if ((offset_kind != 1 && offset_kind != 2) || ((modrm >> 3) & 7) != step.reg_field || (modrm & 7) != 4 || code[offset + 1] != 0x24) return false;
      offset += 2 + ((offset_kind == 1) ? 1 : 4);
    }
    return offset == size;
  };
  struct MaskedFunction {
    uint32_t start = 0;
    uint16_t mask_count = 0;
    uint64_t unmasked = 0;  // the census's value of the whole function
  };
  constexpr std::array<MaskedFunction, 6> MASKED_FUNCTIONS = {{
      {.start = 0x773b90, .mask_count = 2, .unmasked = 0x687356a9d31ed992}, {.start = 0x7769c0, .mask_count = 2, .unmasked = 0x53d1ab1e90a178dd},
      {.start = 0x78c7c0, .mask_count = 4, .unmasked = 0x5920c6a869342780}, {.start = 0x7969f0, .mask_count = 4, .unmasked = 0xe0360af71e5f8e55},
      {.start = 0x7dfe30, .mask_count = 4, .unmasked = 0x6022169d1659fe6a}, {.start = 0x7e0650, .mask_count = 2, .unmasked = 0x34825c85f26ca00c},
  }};
  bool functions_hold = true;
  bool windows_decode = true;
  bool shifted_decode = false;
  size_t window = 0;
  uint32_t window_bytes = 0;
  for (const MaskedFunction& function : MASKED_FUNCTIONS) {
    const ContactRange* range = range_at(function.start);
    functions_hold = functions_hold && range != nullptr && range->mask_count == function.mask_count && range->value != function.unmasked
                     && Fnv1a<uint64_t>(at(function.start), range->size) == function.unmasked
                     && std::ranges::find(NOT_CENSUS_FUNCTIONS, function.start) == NOT_CENSUS_FUNCTIONS.end();
    for (const size_t end = window + function.mask_count; functions_hold && window < end; ++window) {
      const ContactMask& mask = WINDOWS.masks[window];
      if (mask.start < range->start || mask.start + mask.size > range->start + range->size || !is_control_word_block(mask.start, mask.size)) {
        std::printf("  contact mask %#x+%u: not the control-word block, or outside %#x+%#x\n", mask.start, mask.size, range->start, range->size);
        windows_decode = false;
      }
      // A wrong address or length is no such block.
      shifted_decode = shifted_decode || is_control_word_block(mask.start - 1, mask.size) || is_control_word_block(mask.start + 1, mask.size)
                       || is_control_word_block(mask.start, mask.size - 1) || is_control_word_block(mask.start, mask.size + 1);
      window_bytes += mask.size;
    }
  }
  Expect(functions_hold && window == WINDOW_COUNT,
         "contact code: the six functions with the other mod's windows hold 2, 2, 4, 4, 4, 2 masks; unmasked each is the census's value, the table's is the masked one");
  Expect(windows_decode && window == 18 && window_bytes == 744,
         "contact code: each of the 18 windows (744 bytes) is the game's nine-instruction control-word block, inside its function");
  // The pin: a window's first allowed value is the game's, FNV-1a 64 over the window's own bytes in the game file.
  // Its second is PerfFix 7.5's, as the plugin's own lines of a start with that mod gave it (the windows of one
  // function hold the same bytes, before and after: one value per function).
  {
    constexpr std::array<uint64_t, WINDOW_COUNT> OTHER_MOD_VALUES = {
        0x70e83e6d1e406f93, 0x70e83e6d1e406f93, 0x54b5736cf1a6f163, 0x54b5736cf1a6f163, 0x4cf40bd417e02f03, 0x4cf40bd417e02f03,
        0x4cf40bd417e02f03, 0x4cf40bd417e02f03, 0xfde0bad51b629e90, 0xfde0bad51b629e90, 0xfde0bad51b629e90, 0xfde0bad51b629e90,
        0xfaa4fd17198eaa23, 0xfaa4fd17198eaa23, 0xfaa4fd17198eaa23, 0xfaa4fd17198eaa23, 0x5ed4575eb83eea53, 0x5ed4575eb83eea53,
    };
    // Its third is PerfFix 7.7.1's, the same way (the lines of four starts with that mod agree): one value per
    // function for 17 windows. The window at LEFT_WINDOW had no line in any of them (that mod leaves the game's block
    // there): its third slot repeats the game's value.
    constexpr std::array<uint64_t, WINDOW_COUNT> NEWER_MOD_VALUES = {
        0x55dff2e69dd956f2, 0x55dff2e69dd956f2, 0x1ea276eb07d8500a, 0x1ea276eb07d8500a, 0x58a39bf65ddc5932, 0x58a39bf65ddc5932,
        0x58a39bf65ddc5932, 0x58a39bf65ddc5932, 0x7628203e49485f06, 0x6b0d2025cb862f06, 0x7628203e49485f06, 0x7628203e49485f06,
        0x699d3e4d5d5c6ef2, 0x699d3e4d5d5c6ef2, 0x699d3e4d5d5c6ef2, 0x699d3e4d5d5c6ef2, 0x7fa9f42079bc39b2, 0x7fa9f42079bc39b2,
    };
    // Its fourth, in the 17 windows PerfFix 7.7.1 changes, is our own rewrite of that mod's block there: the hash of
    // the bytes the generator's encoder gives for the window (one value per function: its windows hold the same
    // slots and pad).
    constexpr std::array<uint64_t, WINDOW_COUNT> OUR_REWRITE_VALUES = {
        0x6179ee969174e5b4, 0x6179ee969174e5b4, 0x51c4b7df7457a2bd, 0x51c4b7df7457a2bd, 0xdfdfd7a839fedb76, 0xdfdfd7a839fedb76,
        0xdfdfd7a839fedb76, 0xdfdfd7a839fedb76, 0x3ba77177245e33d5, 0x0000000000000000, 0x3ba77177245e33d5, 0x3ba77177245e33d5,
        0xf79d128b9e0288f2, 0xf79d128b9e0288f2, 0xf79d128b9e0288f2, 0xf79d128b9e0288f2, 0x76030efed00e8768, 0x76030efed00e8768,
    };
    bool game_values = true;
    bool other_mod_values = true;
    bool newer_mod_values = true;
    bool our_rewrite_values = true;
    // The windows whose allowed value at `slot` is `value`.
    const auto windows_with = [](size_t slot, uint64_t value) {
      size_t count = 0;
      for (size_t index = 0; index < WINDOW_COUNT; ++index) {
        count += ((CONTACT_MASK_VALUES[WINDOWS.first_values[index] + slot] == value) ? 1 : 0);
      }
      return count;
    };
    size_t function_window = 0;
    for (const MaskedFunction& function : MASKED_FUNCTIONS) {
      // Within a function every window has the function's first window's first two values, and no other function has
      // them.
      for (size_t index = function_window; index < function_window + function.mask_count; ++index) {
        other_mod_values = other_mod_values && CONTACT_MASK_VALUES[WINDOWS.first_values[index]] == CONTACT_MASK_VALUES[WINDOWS.first_values[function_window]]
                           && CONTACT_MASK_VALUES[WINDOWS.first_values[index] + 1] == CONTACT_MASK_VALUES[WINDOWS.first_values[function_window] + 1];
      }
      other_mod_values = other_mod_values && windows_with(0, CONTACT_MASK_VALUES[WINDOWS.first_values[function_window]]) == function.mask_count
                         && windows_with(1, CONTACT_MASK_VALUES[WINDOWS.first_values[function_window] + 1]) == function.mask_count
                         && windows_with(1, CONTACT_MASK_VALUES[WINDOWS.first_values[function_window]]) == 0
                         && windows_with(0, CONTACT_MASK_VALUES[WINDOWS.first_values[function_window] + 1]) == 0;
      function_window += function.mask_count;
    }
    for (size_t index = 0; index < WINDOW_COUNT; ++index) {
      const ContactMask& mask = WINDOWS.masks[index];
      uint64_t hash = FNV_OFFSET_BASIS<uint64_t>;
      for (uint32_t byte = 0; byte < mask.size; ++byte) {
        hash = (hash ^ *at(mask.start + byte)) * 0x100000001b3;
      }
      if (hash != CONTACT_MASK_VALUES[WINDOWS.first_values[index]]) {
        std::printf("  contact mask %#x+%u: its first allowed value is not the game file's\n", mask.start, mask.size);
        game_values = false;
      }
      if (CONTACT_MASK_VALUES[WINDOWS.first_values[index] + 1] != OTHER_MOD_VALUES[index] || CONTACT_MASK_VALUES[WINDOWS.first_values[index] + 1] == hash) {
        std::printf("  contact mask %#x+%u: its second allowed value is not the other mod's\n", mask.start, mask.size);
        other_mod_values = false;
      }
      const uint64_t third = CONTACT_MASK_VALUES[WINDOWS.first_values[index] + 2];
      if (third != NEWER_MOD_VALUES[index] || (third == hash) != (mask.start == LEFT_WINDOW) || third == OTHER_MOD_VALUES[index]
          || windows_with(0, third) != ((mask.start == LEFT_WINDOW) ? 4u : 0u) || windows_with(1, third) != 0) {
        std::printf("  contact mask %#x+%u: its third allowed value is not the newer mod's\n", mask.start, mask.size);
        newer_mod_values = false;
      }
      if (mask.start == LEFT_WINDOW) continue;
      const uint64_t fourth = CONTACT_MASK_VALUES[WINDOWS.first_values[index] + PIN_VALUES];
      if (fourth != OUR_REWRITE_VALUES[index] || fourth == hash || fourth == OTHER_MOD_VALUES[index] || fourth == third) {
        std::printf("  contact mask %#x+%u: its fourth allowed value is not our rewrite's\n", mask.start, mask.size);
        our_rewrite_values = false;
      }
    }
    Expect(game_values, "pin: each window's first allowed value is the game file's, re-computed from its bytes");
    Expect(other_mod_values && function_window == WINDOW_COUNT,
           "pin: each window's second allowed value is PerfFix 7.5's from the run, not the game's; one pair of values per function");
    Expect(newer_mod_values && std::ranges::count(WINDOWS.masks, LEFT_WINDOW, &ContactMask::start) == 1,
           "pin: each window's third allowed value is PerfFix 7.7.1's from the runs, in 17 windows neither the game's nor 7.5's; the window that mod leaves holds the game's");
    Expect(our_rewrite_values,
           "pin: the fourth allowed value of each window PerfFix 7.7.1 changes is our rewrite of that mod's block, none of the window's other three");
  }
  Expect(!shifted_decode && !is_control_word_block(LOOP_MASK.start, LOOP_MASK.size),
         "contact code: a window one byte off, one byte shorter or longer, or the task-thread loop's mask is no such block");

  // The entries: the chain and each check word again; every word is the start of a function of the census's list
  // (a range, or one of the 15 math leaves that are not in the value).
  constexpr std::array<uint32_t, 15> MATH_LEAVES = {0x3002e20, 0x3003660, 0x30040f0, 0x3004a70, 0x3004c60, 0x3005d80, 0x3007cf0, 0x301d610,
                                                    0x301ff20, 0x30200f0, 0x3020980, 0x3025cf0, 0x3026090, 0x3027ec0, 0x30678e0};
  const auto entry_word = [&](const battle_step::ContactEntry& entry) { return reinterpret_cast<uint64_t*>(at(uintptr_t{entry.vtable} + entry.slot)); };
  // The entries' chain on the memory as it is: its end value, and the first entry whose check word differs (the
  // last entry if none does).
  struct Chain {
    uint64_t value = 0;
    size_t named = 0;
  };
  const auto chain_now = [&] {
    Chain chain = {.value = FNV_OFFSET_BASIS<uint64_t>, .named = CONTACT_ENTRIES.size()};
    for (size_t index = 0; index < CONTACT_ENTRIES.size(); ++index) {
      chain.value = Fnv1a(reinterpret_cast<const uint8_t*>(entry_word(CONTACT_ENTRIES[index])), sizeof(uint64_t), chain.value);
      if (chain.named == CONTACT_ENTRIES.size() && static_cast<uint16_t>(chain.value) != CONTACT_ENTRIES[index].check) {
        chain.named = index;
      }
    }
    chain.named = std::min(chain.named, CONTACT_ENTRIES.size() - 1);
    return chain;
  };
  {
    bool words_are_functions = true;
    std::vector<uint32_t> vtables;
    std::vector<uint16_t> slots;
    for (const battle_step::ContactEntry& entry : CONTACT_ENTRIES) {
      const uint64_t word = *entry_word(entry);
      words_are_functions = words_are_functions && word <= UINT32_MAX
                            && ((range_at(static_cast<uint32_t>(word)) != nullptr
                                 && std::ranges::find(NOT_CENSUS_FUNCTIONS, word) == NOT_CENSUS_FUNCTIONS.end())
                                || std::ranges::find(MATH_LEAVES, word) != MATH_LEAVES.end());
      vtables.push_back(entry.vtable);
      slots.push_back(entry.slot);
    }
    std::ranges::sort(vtables);
    std::ranges::sort(slots);
    const Chain chain = chain_now();
    Expect(chain.value == CONTACT_ENTRY_CHAIN && chain.named == CONTACT_ENTRIES.size() - 1
               && static_cast<uint16_t>(chain.value) == CONTACT_ENTRIES.back().check,
           "contact entries: the chain's end value and every check word are the game's");
    Expect(words_are_functions && std::ranges::unique(vtables).begin() - vtables.begin() == 235
               && std::ranges::unique(slots).begin() - slots.begin() == 37,
           "contact entries: every word is a function start of the census's list; 235 tables, 37 slots");
  }
  // The class table against the game: each class's mode from the two words of its table, by the census's rule.
  {
    bool modes_hold = true;
    for (const ContactClass& known : CONTACT_CLASSES) {
      const uint64_t first = *reinterpret_cast<const uint64_t*>(at(known.vptr + 0x98));
      const uint64_t second = *reinterpret_cast<const uint64_t*>(at(known.vptr + 0xa0));
      const bool first_fast = first == 0x7856d0 || first == 0x807630;
      ContactMode mode = CONTACT_PLAIN;
      if (first_fast && (second == 0x7856f0 || second == 0x807660 || second == 0xb29860)) {
        mode = CONTACT_FAST;
      } else if (first == 0x7856d0 && second == 0x95c090) {
        mode = CONTACT_FENCED;
      } else if (second == 0xc516d0) {
        mode = CONTACT_NAVAL;
      }
      modes_hold = modes_hold && mode == known.mode;
    }
    bool targets_hold = true;
    for (const uint32_t target : {0x7856d0u, 0x807630u, 0x7856f0u, 0x807660u, 0xb29860u, 0x95c090u, 0xc516d0u}) {
      targets_hold = targets_hold && range_at(target) != nullptr;
    }
    Expect(modes_hold && targets_hold, "class table: each mode follows from the game's two table words; the seven targets are function starts");
  }
  {
    // The engine's enqueue as read (the region's will be its transcription), and the table chain's source where the
    // row's table test says: the walk's loads at 0x785e74 and the accessor's at 0x272c07f, both inside checked ranges.
    constexpr std::array<uint8_t, 13> WALK_LOADS = {0x49, 0x8b, 0x45, 0x18, 0x48, 0x8b, 0x40, 0x58, 0x48, 0x8b, 0x78, 0x20, 0xe8};
    constexpr std::array<uint8_t, 7> ACCESSOR_LOAD = {0x48, 0x8b, 0x83, 0x98, 0x21, 0x00, 0x00};
    int32_t accessor_offset = 0;
    std::memcpy(&accessor_offset, at(0x785e81), sizeof(accessor_offset));
    Expect(Fnv1a<uint64_t>(at(0x5df9a5), 0x5dfb9c - 0x5df9a5) == 0x3af36b1c2f92753b, "contact code: the engine's enqueue is the one read");
    Expect(std::memcmp(at(0x785e74), WALK_LOADS.data(), WALK_LOADS.size()) == 0 && 0x785e85 + accessor_offset == 0x272c070
               && std::memcmp(at(0x272c07f), ACCESSOR_LOAD.data(), ACCESSOR_LOAD.size()) == 0 && range_at(0x785e60) != nullptr
               && range_at(0x785e60)->size == 0x50f && range_at(0x272c070) != nullptr && range_at(0x272c070)->size == 0x123
               && OBJECT_ENVIRONMENT == 0x18 && ENVIRONMENT_CORE == 0x58 && CORE_DATABASE == 0x20 && DATABASE_TABLE == 0x2198,
           "table test: the chain is the game's (object +0x18, +0x58, +0x20, the accessor's +0x2198), in checked code");
  }

  // A refused check's lines are the other mod's line for each of `windows`, in order, each with its window's start
  // and the value of the bytes that stand there now.
  const auto names_windows = [&](const CodeCheck& check, std::span<const ContactMask> windows) {
    if (check.held || contact.code_read.load() || check.lines.size() != windows.size()) return false;
    for (size_t index = 0; index < windows.size(); ++index) {
      char line[256];
      std::snprintf(line, sizeof(line), OTHER_MOD_LINE, uint64_t{windows[index].start},
                    Fnv1a<uint64_t>(at(windows[index].start), windows[index].size));
      if (check.lines[index] != line) return false;
    }
    return true;
  };
  // The check itself: it holds without a line, also with a hook's jump in the pass's first five bytes.
  {
    const CodeCheck game = CheckCode();
    Expect(game.held && game.lines.empty() && !contact.other_mod && !contact.foreign_windows,
           "code check: the game file passes, without a line and without another mod's windows");
    std::array<uint8_t, HOOK_BYTES> game_bytes = {};
    std::memcpy(game_bytes.data(), at(CONTACT_LOOP), HOOK_BYTES);
    const std::array<uint8_t, HOOK_BYTES> jump = {0xe9, 0x12, 0x34, 0x56, 0x00};
    std::memcpy(at(CONTACT_LOOP), jump.data(), HOOK_BYTES);
    Expect(CheckCode().held, "code check: it passes with the hook's jump in the pass's five bytes");
    std::memcpy(at(CONTACT_LOOP), game_bytes.data(), HOOK_BYTES);
  }
  // A changed byte: the line names the range's start and the byte's 16-byte block. Under a mask: no miss.
  {
    bool named = true;
    for (const ContactRange& range : CONTACT_RANGES) {
      for (const uint32_t offset : {0u, range.size / 2u, range.size - 1u}) {
        if (masked(range, offset)) continue;
        *at(range.start + offset) ^= 0x40;
        named = named && Names(CheckCode(), range.start, offset & ~15u);
        *at(range.start + offset) ^= 0x40;
      }
    }
    Expect(named, "code check: a changed byte is found, the line names its range and block");
    // Every mask: each byte of an unpinned one changed is no miss; each byte of a window changed is the other
    // mod's line with the window's start and its bytes' value, and nothing else. The byte before a mask and the
    // byte behind it are checked as the game's code, and the line names that byte's block of the mask's range.
    bool masked_pass = true;
    bool windows_named = true;
    bool beside_named = true;
    for (const ContactMask& mask : CONTACT_MASKS) {
      for (uint32_t byte = 0; byte < mask.size; ++byte) {
        *at(mask.start + byte) ^= 0xff;
        const CodeCheck check = CheckCode();
        if (mask.value_count == 0 && !check.held) {
          std::printf("  contact mask %#x+%u: the byte at +%u is checked\n", mask.start, mask.size, byte);
          masked_pass = false;
        }
        if (mask.value_count != 0 && !(names_windows(check, std::span(&mask, 1)) && contact.other_mod)) {
          std::printf("  contact mask %#x+%u: the byte at +%u is not pinned, or the window not named\n", mask.start, mask.size, byte);
          windows_named = false;
        }
        *at(mask.start + byte) ^= 0xff;
      }
      const auto range = std::ranges::find_if(CONTACT_RANGES, [&](const ContactRange& candidate) { return mask.start - candidate.start < candidate.size; });
      for (const uint32_t beside : {mask.start - 1, mask.start + mask.size}) {
        // A list append entry's mask starts its range: the byte before it is not that range's.
        if (range != CONTACT_RANGES.end() && beside < range->start) continue;
        *at(beside) ^= 1;
        if (range == CONTACT_RANGES.end() || !Names(CheckCode(), range->start, (beside - range->start) & ~15u) || contact.other_mod) {
          std::printf("  contact mask %#x+%u: the byte at %#x beside it is not checked, or not named\n", mask.start, mask.size, beside);
          beside_named = false;
        }
        *at(beside) ^= 1;
      }
    }
    Expect(masked_pass, "code check: a changed byte under the unpinned mask is no miss, for each of its bytes");
    Expect(windows_named,
           "pin: a changed byte inside a window is refused with the other mod's line naming the window, for every byte "
           "of the 18 and of our five sites");
    Expect(beside_named, "code check: the byte before and the byte behind each mask are checked, the line names their block");
  }
  // The pin's later values: bytes that are not the game's pass in a window once their value stands in one of that
  // window's later slots, as another mod's checked bytes (or, the control of the list's first place, in its first,
  // as the game's), and in no other window's.
  {
    bool later_pass = true;
    bool first_passes = true;
    bool other_slots_refuse = true;
    for (size_t window = 0; window < WINDOW_COUNT; ++window) {
      const ContactMask& mask = WINDOWS.masks[window];
      *at(mask.start + 4 + window) ^= 0x5a;
      const uint64_t value = Fnv1a<uint64_t>(at(mask.start), mask.size);
      for (size_t slot = 1; slot < mask.value_count; ++slot) {
        for (size_t other = 0; other < WINDOW_COUNT; ++other) {
          if (other != window && slot < WINDOWS.masks[other].value_count) {
            contact.mask_values[WINDOWS.first_values[other] + slot] = value;
          }
        }
        other_slots_refuse = other_slots_refuse && names_windows(CheckCode(), std::span(&mask, 1)) && !contact.foreign_windows;
        contact.mask_values = CONTACT_MASK_VALUES;
        contact.mask_values[WINDOWS.first_values[window] + slot] = value;
        const CodeCheck check = CheckCode();
        if (!(check.held && check.lines.empty() && !contact.other_mod && contact.foreign_windows)) {
          std::printf("  contact mask %#x+%u: its allowed value %zu does not pass as another mod's\n", mask.start, mask.size, slot + 1);
          later_pass = false;
        }
        contact.mask_values = CONTACT_MASK_VALUES;
      }
      contact.mask_values[WINDOWS.first_values[window]] = value;
      first_passes = first_passes && CheckCode().held && !contact.foreign_windows;
      contact.mask_values = CONTACT_MASK_VALUES;
      // Another mod's checked bytes here, and a window with bytes nobody checked: refused for that one, and the row
      // has no checked windows of another mod to run with.
      const ContactMask& unchecked = WINDOWS.masks[(window + 1) % WINDOW_COUNT];
      contact.mask_values[WINDOWS.first_values[window] + PIN_VALUES - 1] = value;
      *at(unchecked.start + 2) ^= 0x11;
      other_slots_refuse = other_slots_refuse && names_windows(CheckCode(), std::span(&unchecked, 1)) && contact.other_mod
                           && !contact.foreign_windows;
      *at(unchecked.start + 2) ^= 0x11;
      contact.mask_values = CONTACT_MASK_VALUES;
      *at(mask.start + 4 + window) ^= 0x5a;
    }
    Expect(later_pass, "pin: a window's second and each later allowed value pass, without a line, as another mod's checked windows");
    Expect(first_passes, "pin: the same value in the window's first place passes, as the game's");
    Expect(other_slots_refuse,
           "pin: a value that is allowed in every other window's same slot is refused in this one; a refused check has no other mod's checked windows");
    Expect(CheckCode().held && !contact.foreign_windows, "pin: the game's bytes back, no other mod's windows");
  }
  // Our own sites inside a contact range (three x87 maths sites, the two list append entries): each a pinned mask
  // over the bytes its site writes, with one allowed value, the game's. The bytes written there hold where the
  // loader's code page lies, so the plugin's init stores their value in that mask's place of the check's copy
  // (main.cpp): then they pass as ours, not as another mod's checked windows. Without the store, with one byte of
  // them changed, with the value in another site's place, or with the game's bytes under a stored value, the other
  // mod's line names the site.
  {
    constexpr uintptr_t MADE_UP_SLOTS = 0x5301f80;
    // The longest written site among them: a maths call with its jmp short and two words.
    constexpr size_t WRITTEN_MOST = 12;
    bool table_holds = true;
    bool written_pass = true;
    bool others_refused = true;
    size_t entry_masks = 0;
    for (size_t index = 0; index < OWN_MASK_COUNT && table_holds; ++index) {
      const ContactMask& mask = OWN_MASKS.masks[index];
      const size_t value_index = OWN_MASKS.first_values[index];
      const auto call =
          std::ranges::find_if(CALL_SITES, [&](const CallSite& site) { return SITES[site.label].address == mask.start; });
      table_holds = call != CALL_SITES.end() && SITES[call->label].kind == SITE_CALL && SITES[call->label].length == mask.size
                    && mask.size <= WRITTEN_MOST
                    && (FORM_JUMP_ENTRY[call->form] ? (mask.size == 6 && call->word_count == 0)
                                                    : (call->form == FORM_ATAN2_LRINT && call->word_count == 2 && mask.size == 12))
                    && CONTACT_MASK_VALUES[value_index] == Fnv1a<uint64_t>(at(mask.start), mask.size)
                    && std::memcmp(at(mask.start), SITES[call->label].window.data() + SITE_MARGIN, mask.size) == 0;
      if (!table_holds) break;
      entry_masks += (FORM_JUMP_ENTRY[call->form] ? 1 : 0);
      // The site as the plugin writes it. A list append entry: jmp qword [rip + disp32] to a slot, six bytes. A maths
      // site: call qword [rip + disp32] to a slot, jmp short, the two slot words, both ways of an atan2_lrint site:
      // through its form's slot over the game's int tail, and as a plain atan2 site (no slot for the form, or
      // MathsLrintArm=0) to its atan2 window's end.
      const auto displacement = static_cast<uint32_t>(MADE_UP_SLOTS - (mask.start + 6));
      std::vector<std::array<uint8_t, WRITTEN_MOST>> shapes;
      if (FORM_JUMP_ENTRY[call->form]) {
        shapes.push_back({0xff, 0x25});
      } else {
        for (const uint32_t jump_end : {call->window_end, call->plain_end}) {
          shapes.push_back({0xff, 0x15, 0, 0, 0, 0, 0xeb, static_cast<uint8_t>(jump_end - (mask.start + 8))});
          std::memcpy(shapes.back().data() + 8, call->words.data(), 2 * sizeof(int16_t));
        }
      }
      for (std::array<uint8_t, WRITTEN_MOST>& written : shapes) {
        std::memcpy(written.data() + 2, &displacement, sizeof(displacement));
        std::array<uint8_t, WRITTEN_MOST> game_bytes = {};
        std::memcpy(game_bytes.data(), at(mask.start), mask.size);
        std::memcpy(at(mask.start), written.data(), mask.size);
        const uint64_t value = Fnv1a<uint64_t>(written.data(), mask.size);
        others_refused = others_refused && names_windows(CheckCode(), std::span(&mask, 1)) && contact.other_mod
                         && !contact.foreign_windows;
        // The value in the next site's place: this site's bytes and the next site's game bytes both miss.
        const size_t next = (index + 1) % OWN_MASK_COUNT;
        contact.mask_values[OWN_MASKS.first_values[next]] = value;
        const std::array both = {OWN_MASKS.masks[std::min(index, next)], OWN_MASKS.masks[std::max(index, next)]};
        others_refused = others_refused && names_windows(CheckCode(), both) && contact.other_mod;
        contact.mask_values = CONTACT_MASK_VALUES;
        contact.mask_values[value_index] = value;
        const CodeCheck check = CheckCode();
        if (!(check.held && check.lines.empty() && !contact.other_mod && !contact.foreign_windows)) {
          std::printf("  contact mask %#x+%u: our written bytes do not pass as ours\n", mask.start, mask.size);
          written_pass = false;
        }
        // Another slot's address in the call or the jmp.
        *at(mask.start + 2) ^= 0x08;
        others_refused = others_refused && names_windows(CheckCode(), std::span(&mask, 1)) && contact.other_mod;
        *at(mask.start + 2) ^= 0x08;
        // The site withdrawn: the game's bytes are back before the game's value is.
        std::memcpy(at(mask.start), game_bytes.data(), mask.size);
        others_refused = others_refused && names_windows(CheckCode(), std::span(&mask, 1)) && contact.other_mod;
        contact.mask_values = CONTACT_MASK_VALUES;
      }
    }
    Expect(table_holds && entry_masks == 2,
           "our sites: each of the five masks is a call site's written bytes (three atan2_lrint sites, the two list "
           "append entries), its one allowed value the game file's");
    Expect(written_pass,
           "our sites: the written call or jmp passes once its value stands in the site's place, without a line and "
           "not as another mod's checked windows");
    Expect(others_refused,
           "our sites: the written bytes without their value, with a byte changed, with the value in another site's "
           "place, and the game's bytes under a written value are refused with the other mod's line naming the site");
    // The two entries' values in each other's place, by address: both written, both stored, one swap; the check names
    // both entries.
    {
      const std::array entries = {OWN_MASKS.masks[0], OWN_MASKS.masks[1]};
      std::array<std::array<uint8_t, 6>, 2> game_bytes = {};
      for (size_t entry = 0; entry < entries.size(); ++entry) {
        std::array<uint8_t, 6> written = {0xff, 0x25};
        const auto displacement = static_cast<uint32_t>(MADE_UP_SLOTS + (8 * entry) - (entries[entry].start + 6));
        std::memcpy(written.data() + 2, &displacement, sizeof(displacement));
        std::memcpy(game_bytes[entry].data(), at(entries[entry].start), written.size());
        std::memcpy(at(entries[entry].start), written.data(), written.size());
        contact.mask_values[OWN_MASKS.first_values[entry]] = Fnv1a<uint64_t>(written.data(), written.size());
      }
      const CodeCheck stored = CheckCode();
      std::swap(contact.mask_values[OWN_MASKS.first_values[0]], contact.mask_values[OWN_MASKS.first_values[1]]);
      Expect(entries[0].start == 0x6877b0 && entries[1].start == 0x6b7f50 && stored.held && stored.lines.empty()
                 && names_windows(CheckCode(), entries) && contact.other_mod,
             "our sites: both list append entries written pass with each value in its place; with the two values "
             "swapped the check names both entries");
      for (size_t entry = 0; entry < entries.size(); ++entry) {
        std::memcpy(at(entries[entry].start), game_bytes[entry].data(), game_bytes[entry].size());
      }
      contact.mask_values = CONTACT_MASK_VALUES;
    }
    Expect(CheckCode().held && !contact.foreign_windows, "our sites: the game's bytes and values back, it holds");
  }
  // Every refused window gets its line, in address order, in one check; a second check logs nothing. With a byte of
  // the game's code changed as well, that range's line comes too and the row is off for the game's code.
  {
    const std::span<const ContactMask> windows = WINDOWS.masks;
    for (const ContactMask& mask : windows) {
      *at(mask.start + mask.size - 1) ^= 0x21;
    }
    const CodeCheck all = CheckCode();
    step_lines.clear();
    Expect(names_windows(all, windows) && contact.other_mod && !CheckContactCode(api) && step_lines.empty() && contact.other_mod,
           "pin: all 18 windows changed give 18 lines, one per window; a second check logs nothing");
    // The changed byte of the game's code lies behind every window: its line is the last.
    *at(CONTACT_RANGES.back().start) ^= 1;
    // Whether the check's first or last line is the game-code line for that place; the line is taken out, so that
    // names_windows can go over the rest.
    const auto takes_game_code_line = [](CodeCheck* check, bool last, uint64_t address, uint32_t offset) {
      char line[96];
      std::snprintf(line, sizeof(line), CODE_DIFFERS_LINE, address, offset);
      if (check->lines.empty() || (last ? check->lines.back() : check->lines.front()) != line) return false;
      check->lines.erase(last ? check->lines.end() - 1 : check->lines.begin());
      return true;
    };
    CodeCheck both = CheckCode();
    Expect(takes_game_code_line(&both, true, CONTACT_RANGES.back().start, 0) && names_windows(both, windows) && !contact.other_mod,
           "pin: with a byte outside the windows changed too, the 18 lines and the game-code line; the row is off for the game's code");
    *at(CONTACT_RANGES.back().start) ^= 1;
    // A changed table word instead (the ranges hold): the 18 lines, then that entry's game-code line, and the row is
    // off for the game's code.
    {
      const battle_step::ContactEntry& entry = CONTACT_ENTRIES[CONTACT_ENTRIES.size() / 2];
      *entry_word(entry) ^= 0x10;
      CodeCheck with_entry = CheckCode();
      Expect(takes_game_code_line(&with_entry, true, entry.vtable, entry.slot) && names_windows(with_entry, windows) && !contact.other_mod,
             "pin: with a table word changed too, the 18 lines and that entry's game-code line; the row is off for the game's code");
      *entry_word(entry) ^= 0x10;
    }
    for (const ContactMask& mask : windows) {
      *at(mask.start + mask.size - 1) ^= 0x21;
    }
    // A byte of the first range and the last window: the range's line, then the window's, whose own range holds.
    {
      *at(CONTACT_RANGES[0].start) ^= 1;
      *at(windows.back().start + 6) ^= 4;
      CodeCheck early = CheckCode();
      Expect(takes_game_code_line(&early, false, CONTACT_RANGES[0].start, 0) && names_windows(early, windows.last(1)) && !contact.other_mod,
             "pin: a window in a range that holds gets its line also behind an earlier range that differs");
      *at(windows.back().start + 6) ^= 4;
      *at(CONTACT_RANGES[0].start) ^= 1;
    }
    // A window changed in a function whose other code is changed too: the game-code line alone, for that function.
    bool function_named = true;
    for (const ContactMask& mask : windows) {
      const auto range = std::ranges::find_if(CONTACT_RANGES, [&](const ContactRange& candidate) { return mask.start - candidate.start < candidate.size; });
      *at(mask.start + 6) ^= 4;
      *at(range->start) ^= 1;
      function_named = function_named && Names(CheckCode(), range->start, 0) && !contact.other_mod;
      *at(range->start) ^= 1;
      *at(mask.start + 6) ^= 4;
    }
    Expect(function_named, "pin: a changed window in a function that differs elsewhere gets no line of its own, the function's game-code line stands");
    const CodeCheck again = CheckCode();
    Expect(again.held && again.lines.empty() && !contact.other_mod, "pin: the game's bytes back, it holds again");
  }
  // A changed table word: the line names its table and slot.
  {
    bool named = true;
    for (size_t index = 0; index < CONTACT_ENTRIES.size(); index += 7) {
      const battle_step::ContactEntry& entry = CONTACT_ENTRIES[(index == 0) ? CONTACT_ENTRIES.size() - 1 : index - 1];
      *entry_word(entry) ^= 0x10;
      named = named && Names(CheckCode(), entry.vtable, entry.slot);
      *entry_word(entry) ^= 0x10;
    }
    Expect(named, "code check: a changed table word is found, the line names its table and slot");
    // A changed word whose own check word still matches (found by search): the 64-bit end value still refuses it,
    // and the line names a later entry.
    constexpr size_t CHANGED = 100;
    const uint64_t game_word = *entry_word(CONTACT_ENTRIES[CHANGED]);
    uint64_t before_changed = FNV_OFFSET_BASIS<uint64_t>;
    for (size_t index = 0; index < CHANGED; ++index) {
      before_changed = Fnv1a(reinterpret_cast<const uint8_t*>(entry_word(CONTACT_ENTRIES[index])), sizeof(uint64_t), before_changed);
    }
    uint64_t other_word = game_word;
    do {
      other_word += uint64_t{1} << 32;
    } while (static_cast<uint16_t>(Fnv1a(reinterpret_cast<const uint8_t*>(&other_word), sizeof(other_word), before_changed))
             != CONTACT_ENTRIES[CHANGED].check);
    *entry_word(CONTACT_ENTRIES[CHANGED]) = other_word;
    const Chain chain = chain_now();
    Expect(chain.value != CONTACT_ENTRY_CHAIN && chain.named > CHANGED
               && Names(CheckCode(), CONTACT_ENTRIES[chain.named].vtable, CONTACT_ENTRIES[chain.named].slot),
           "code check: a changed word whose check word matches is still refused, by the chain's 64-bit end value");
    *entry_word(CONTACT_ENTRIES[CHANGED]) = game_word;
  }
  // One line however many misses: at init and again at the game's start.
  {
    *at(CONTACT_RANGES[3].start) ^= 1;
    const CodeCheck first = CheckCode();
    step_lines.clear();
    Expect(!first.held && first.lines.size() == 1 && !CheckContactCode(api) && step_lines.empty(), "code check: a second miss logs no second line");
    *at(CONTACT_RANGES[3].start) ^= 1;
    const CodeCheck again = CheckCode();
    Expect(again.held && again.lines.empty() && contact.code_read.load(), "code check: the game's bytes back, it holds again");
  }
}

#if defined(CONTACT_BENCH)
// The contact tick's micro-bench (R-1548; d_c1548_1208 6.2): the row's tick on a fake world of the replay's size, with
// the shipped twattila::PrefetchRead. x87bench's rules [OURS: testbin\x87bench\x87bench.cpp Time]: the step's thread
// pinned to one logical CPU at high priority, rdtsc and the performance counter around one tick, `repeats` x 2 samples
// a cell in a new random order each repeat (forward, then backward), an A/A copy of the base cell, floor =
// max(|median #1 - median #2|, IQR / 2 of either), a clock drift of at most 3 %.
//   battle_step_bench.exe time [--cpu 14] [--repeats 16] [--out <dir>] [--elf <game ELF>]
//   battle_step_bench.exe tune [--megabytes 0] [--per-cell <float>] [--radius-scale <float>] [--elf <game ELF>]
// The tune command times nothing: the world's two counts, and the row against the game's pass on that world.
// A replay tick of stress_test_log2 (the 12-06 batch's 1000-tick lines): what the bench world's tick must be near.
inline constexpr uint32_t BENCH_OBJECTS = 47355;
inline constexpr double BENCH_VISITED = 701725.0;
inline constexpr double BENCH_LISTED = 38475.0;
inline constexpr double BENCH_COUNT_BAND = 0.20;
// The bench world's own shape values (d_c1548_1208_recheck4 S5): tuned on the two counts alone in `tune` runs, which
// time nothing, and frozen here before the first timed run.
inline constexpr float BENCH_PER_CELL = 5.2f;
inline constexpr float BENCH_RADIUS_SCALE = 1.f;
inline constexpr uint64_t BENCH_SEED = 0x1548;
// The detect helpers' logical CPUs (three other cores of the step CPU's cache; none its SMT sibling), the CPU that
// restores and reads the world before a tick, and where the task threads that take no task wait.
inline constexpr std::array<uint32_t, 3> BENCH_HELPER_CPUS = {8, 10, 12};
inline constexpr uint32_t BENCH_STAGE_CPU = 6;
inline constexpr DWORD_PTR BENCH_IDLE_CPUS = 0xffff0000;
inline constexpr uint32_t BENCH_GAME_CORES = 8;  // the replay's line: helpers 3, cores 8
inline constexpr std::array<uint32_t, 6> BENCH_DISTANCES = {1, 2, 3, 4, 6, 8};
inline constexpr uint32_t BENCH_JUDGED_MEGABYTES = 64;
inline constexpr std::array<uint32_t, 3> BENCH_ARENAS = {0, BENCH_JUDGED_MEGABYTES, 512};  // 0: compact, in build order

const wchar_t* ArgumentValue(int argc, wchar_t** argv, std::wstring_view name, const wchar_t* fallback) {
  for (int index = 2; index + 1 < argc; ++index) {
    if (name == argv[index]) return argv[index + 1];
  }
  return fallback;
}

struct BenchCell {
  std::string name;
  uint32_t megabytes = 0;
  uint32_t helpers = 3;
  uint32_t parts = 0;
  uint32_t apply_ahead = 0;
  uint32_t detect_ahead = 0;
  std::vector<double> tick_ns;
  std::vector<double> region_ns;
  std::vector<double> tick_tsc;
  uint64_t own_chunks = 0;
  uint64_t chunks = 0;
  uint32_t off_cpu = 0;
  uint32_t not_handled = 0;
  uint32_t other_work = 0;  // samples whose visited, listed or kept lists are not the arena's first tick's
};
// A tick's work without an address: the counts and every item's mode, counts and kept chain, records as arena offsets.
struct BenchWork {
  uint64_t visited = 0;
  uint64_t listed = 0;
  uint64_t kept_lists = 0;
  bool operator==(const BenchWork&) const = default;
};

// The bench world in the arena: `megabytes` 0 in build order, else every object and its cell entries in a slot of
// their own, in a fixed random order over that many megabytes behind the bump part.
void BuildBenchWorld(uint32_t megabytes, float per_cell, float radius_scale) {
  spread_slots.clear();
  spread_taken = 0;
  if (megabytes != 0) {
    spread_slots.resize((size_t{megabytes} << 20) / SPREAD_SLOT_BYTES);
    std::iota(spread_slots.begin(), spread_slots.end(), 0u);
    std::mt19937_64 order(BENCH_SEED + megabytes);
    std::shuffle(spread_slots.begin(), spread_slots.end(), order);
  }
  std::mt19937_64 random(BENCH_SEED);
  BuildContactWorld(&random, {.objects = BENCH_OBJECTS, .per_cell = per_cell, .radius_scale = radius_scale});
  spread_slots.clear();
  if (megabytes != 0) {
    if (arena_used > SPREAD_BASE) {
      std::printf("FAIL: the bench world's bump part (%zu bytes) reaches the spread part\n", arena_used);
      ExitProcess(1);
    }
    arena_used = SPREAD_BASE + (size_t{megabytes} << 20);
    arena_dirty = arena_used;
  }
  KeepContactWorld();
}

int RunContactBench(int argc, wchar_t** argv) {
  const bool tune = std::wstring_view(argv[1]) == L"tune";
  const uint32_t cpu_index = static_cast<uint32_t>(std::wcstoul(ArgumentValue(argc, argv, L"--cpu", L"14"), nullptr, 10));
  const uint32_t repeats = static_cast<uint32_t>(std::wcstoul(ArgumentValue(argc, argv, L"--repeats", L"16"), nullptr, 10));
  const std::wstring out_dir = ArgumentValue(argc, argv, L"--out", L".");
  const float per_cell = (tune ? std::wcstof(ArgumentValue(argc, argv, L"--per-cell", L"0"), nullptr) : 0.f);
  const float radius_scale = (tune ? std::wcstof(ArgumentValue(argc, argv, L"--radius-scale", L"0"), nullptr) : 0.f);
  const float used_per_cell = ((per_cell > 0.f) ? per_cell : BENCH_PER_CELL);
  const float used_radius_scale = ((radius_scale > 0.f) ? radius_scale : BENCH_RADIUS_SCALE);

  contact.code_read.store(true);
  for (uint32_t index = 0; index < HELPER_COUNT; ++index) {
    pool.emplace_back(&TaskThread, index);
    SetThreadAffinityMask(pool.back().native_handle(),
                          ((index < BENCH_HELPER_CPUS.size()) ? DWORD_PTR{1} << BENCH_HELPER_CPUS[index] : BENCH_IDLE_CPUS));
  }
  const HANDLE thread = GetCurrentThread();
  SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  SetThreadPriority(thread, THREAD_PRIORITY_HIGHEST);
  const DWORD_PTR pinned = SetThreadAffinityMask(thread, DWORD_PTR{1} << cpu_index);
  Sleep(1);
  LARGE_INTEGER frequency{};
  QueryPerformanceFrequency(&frequency);
  const auto nanoseconds = [&](const LARGE_INTEGER& from, const LARGE_INTEGER& to) {
    return static_cast<double>(to.QuadPart - from.QuadPart) * 1e9 / static_cast<double>(frequency.QuadPart);
  };

  // One tick of the kept world. The stage thread puts the world back and reads all of it once, on a core that takes
  // no part: the tick then finds the world's lines in the shared cache and in no participant's own.
  BenchWork last_work;
  const auto run_sample = [&](BenchCell* cell, bool keep) {
    contact.prefetch_parts = cell->parts;
#if defined(CONTACT_BENCH_KNOBS)
    APPLY_AHEAD = cell->apply_ahead;
    DETECT_AHEAD = cell->detect_ahead;
#endif
    const QueueFields queue = ReadQueue();
    std::thread stage([&] {
      SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << BENCH_STAGE_CPU);
      RestoreContactWorld();
      std::memcpy(static_cast<uint8_t*>(scene.task_manager) + TASK_MANAGER_HEAD, queue.list.data(), queue.list.size());
      At<uint32_t>(scene.task_manager, TASK_MANAGER_INSIDE) = queue.inside;
      volatile uint8_t read = 0;
      for (size_t offset = 0; offset < arena_dirty; offset += CACHE_LINE_BYTES) {
        read = arena[offset];
      }
    });
    stage.join();
    owner_calls.clear();
    swapped_calls = 0;
    game_memory.clear();
    regions = 0;
    step_lines.clear();
    SetTaskThreads(cell->helpers);
    const uint64_t visited_before = contact.visited;
    const uint64_t listed_before = contact.listed;
    const uint64_t region_before = contact.region_time;
    const uint64_t own_chunks_before = contact.own_chunks;
    const uint64_t chunks_before = contact.chunks;
    const uint32_t passed_on_before = contact_passed_on;
    const DWORD cpu_before = GetCurrentProcessorNumber();
    in_tick = true;
    LARGE_INTEGER counter_before{};
    LARGE_INTEGER counter_after{};
    QueryPerformanceCounter(&counter_before);
    const uint64_t tsc_before = __rdtsc();
    twattila::attila64_plugin::ContactEntry(scene.manager);
    const uint64_t tsc_after = __rdtsc();
    QueryPerformanceCounter(&counter_after);
    const DWORD cpu_after = GetCurrentProcessorNumber();
    in_tick = false;
    WaitForTaskThreads();
    RunQueuedTasks(0);
    last_work = {.visited = contact.visited - visited_before, .listed = contact.listed - listed_before,
                 .kept_lists = FNV_OFFSET_BASIS<uint64_t>};
    const auto add = [&](const auto& field) {
      last_work.kept_lists = Fnv1a(reinterpret_cast<const uint8_t*>(&field), sizeof(field), last_work.kept_lists);
    };
    for (uint32_t place = 0; place < At<uint32_t>(scene.manager, CONTACT_OBJECT_COUNT); ++place) {
      const ContactItem& item = contact_items[place];
      add(item.mode);
      add(item.node_count);
      add(item.mark_count);
      add(item.hint_key);
      const ContactNode* node = ((item.node_count != 0) ? &contact_nodes[item.first_node] : nullptr);
      for (uint32_t kept = 0; kept < item.node_count; ++kept) {
        add(node->kind);
        add(node->id);
        const ptrdiff_t record_place = static_cast<uint8_t*>(node->record) - arena;
        add(record_place);
        node = node->next;
      }
    }
    if (!keep) return;
    cell->tick_ns.push_back(nanoseconds(counter_before, counter_after));
    cell->tick_tsc.push_back(static_cast<double>(tsc_after - tsc_before));
    cell->region_ns.push_back(static_cast<double>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::duration(static_cast<std::chrono::steady_clock::rep>(contact.region_time - region_before)))
            .count()));
    cell->own_chunks += contact.own_chunks - own_chunks_before;
    cell->chunks += contact.chunks - chunks_before;
    cell->off_cpu += ((cpu_before != cpu_index || cpu_after != cpu_index) ? 1 : 0);
    cell->not_handled += ((contact_passed_on != passed_on_before) ? 1 : 0);
  };
  // The core's speed, from a multiply chain of a fixed length [OURS: in place of x87bench's assembly loop].
  const auto core_speed = [&] {
    std::array<double, 5> speeds = {};
    for (double& speed : speeds) {
      LARGE_INTEGER counter_before{};
      LARGE_INTEGER counter_after{};
      QueryPerformanceCounter(&counter_before);
      volatile uint64_t chain = 1;
      uint64_t value = chain;
      for (uint32_t turn = 0; turn < (1u << 22); ++turn) {
        value = (value * 6364136223846793005ull) + 1442695040888963407ull;
      }
      chain = value;
      QueryPerformanceCounter(&counter_after);
      speed = 1e9 / nanoseconds(counter_before, counter_after);
    }
    std::ranges::sort(speeds);
    return speeds[2];
  };
  const auto quantile = [](std::vector<double> values, double place) {
    std::ranges::sort(values);
    return values[static_cast<size_t>((place * static_cast<double>(values.size() - 1)) + 0.5)];
  };
  // The world's own start for a cell set: the row's state as at the game's start with the replay's core count, the
  // game's pass against the row once (the cells' results are the game's), then two ticks so the order hints are the
  // steady ones. Returns the steady tick's work.
  bool worlds_same_as_game = true;
  std::string active_line;
  const auto start_world = [&](uint32_t megabytes, bool against_game) {
    BuildBenchWorld(megabytes, used_per_cell, used_radius_scale);
    if (against_game) {
      contact_case = "bench world";
      const ContactOutcome game = RunContact(false);
      const ContactOutcome row = RunContact(true, 3);
      worlds_same_as_game = worlds_same_as_game && row.handled && Same(game, row);
    }
    FreshContact();
    contact.cores_key.store(BENCH_GAME_CORES);
    BenchCell warm = {.megabytes = megabytes, .parts = 0, .apply_ahead = 1, .detect_ahead = 1};
    run_sample(&warm, false);
    for (const std::string& line : step_lines) {
      if (line.find("contact split: active") != std::string::npos) {
        active_line = line;
      }
    }
    run_sample(&warm, false);
    run_sample(&warm, false);
    return last_work;
  };
  const auto counts_in_band = [](const BenchWork& work) {
    return std::fabs((static_cast<double>(work.visited) / BENCH_VISITED) - 1.0) <= BENCH_COUNT_BAND
           && std::fabs((static_cast<double>(work.listed) / BENCH_LISTED) - 1.0) <= BENCH_COUNT_BAND;
  };

  if (tune) {
    const uint32_t megabytes = static_cast<uint32_t>(std::wcstoul(ArgumentValue(argc, argv, L"--megabytes", L"0"), nullptr, 10));
    const BenchWork work = start_world(megabytes, megabytes <= BENCH_JUDGED_MEGABYTES);
    std::printf("tune: arena %u MB, per cell %g, radius scale %g: visited %llu (replay %.0f, %+.1f %%), listed %llu (replay %.0f, %+.1f %%), "
                "kept lists %#llx; %s; the row against the game's pass: %s\n",
                megabytes, double{used_per_cell}, double{used_radius_scale}, work.visited, BENCH_VISITED,
                ((static_cast<double>(work.visited) / BENCH_VISITED) - 1.0) * 100.0, work.listed, BENCH_LISTED,
                ((static_cast<double>(work.listed) / BENCH_LISTED) - 1.0) * 100.0, work.kept_lists,
                (counts_in_band(work) ? "both counts in the band" : "OUT of the +-20 % band"),
                ((megabytes > BENCH_JUDGED_MEGABYTES) ? "not run" : (worlds_same_as_game ? "same" : "DIFFERS")));
    std::printf("tune: %s\n", active_line.c_str());
    ExitProcess((counts_in_band(work) && worlds_same_as_game) ? 0 : 1);
  }

  // The cells. Screen pass (CONTACT_BENCH_KNOBS): distances and parts from here. Confirm pass (CONTACT_BENCH_PARTS):
  // the build's own constants, this exe's one cell and its A/A copy.
  std::vector<BenchCell> cells;
  for (const uint32_t megabytes : BENCH_ARENAS) {
    const std::string arena_name = ((megabytes == 0) ? "compact" : std::to_string(megabytes) + " MB");
    const auto add_cell = [&](const std::string& name, uint32_t helpers, uint32_t parts, uint32_t apply_ahead,
                              uint32_t detect_ahead) {
      cells.push_back({.name = name + " | " + arena_name, .megabytes = megabytes, .helpers = helpers, .parts = parts,
                       .apply_ahead = apply_ahead, .detect_ahead = detect_ahead});
    };
#if defined(CONTACT_BENCH_KNOBS)
    add_cell("C0 #1", 3, 0, 1, 1);
    add_cell("C0 #2", 3, 0, 1, 1);
    if (megabytes == 0) continue;
    if (megabytes == BENCH_JUDGED_MEGABYTES) {
      add_cell("C0-1t", 0, 0, 1, 1);
    }
    for (const uint32_t distance : BENCH_DISTANCES) {
      add_cell("C1(" + std::to_string(distance) + ")", 3, PART_APPLY, distance, 1);
    }
    for (const uint32_t distance : BENCH_DISTANCES) {
      add_cell("C2a(" + std::to_string(distance) + ")", 3, PART_DETECT_OBJECTS, 1, distance);
    }
    add_cell("C2b", 3, PART_DETECT_CHAIN, 1, 1);
#else
    char cell_name[64];
    std::snprintf(cell_name, sizeof(cell_name), "parts %u (apply %u, detect %u)", PREFETCH_PARTS, APPLY_AHEAD, DETECT_AHEAD);
    add_cell(std::string(cell_name) + " #1", 3, PREFETCH_PARTS, APPLY_AHEAD, DETECT_AHEAD);
    add_cell(std::string(cell_name) + " #2", 3, PREFETCH_PARTS, APPLY_AHEAD, DETECT_AHEAD);
#endif
  }

  std::mt19937 order_random(1548);
  std::vector<double> clock = {core_speed()};
  std::vector<std::pair<uint32_t, BenchWork>> arena_work;
  bool counts_right = true;
  for (const uint32_t megabytes : BENCH_ARENAS) {
    // The game's pass against the row on the two smaller worlds (the 512 MB one would hold three copies of itself).
    const BenchWork steady = start_world(megabytes, megabytes <= BENCH_JUDGED_MEGABYTES);
    arena_work.emplace_back(megabytes, steady);
    counts_right = counts_right && counts_in_band(steady);
    std::vector<BenchCell*> own;
    for (BenchCell& cell : cells) {
      if (cell.megabytes == megabytes) {
        own.push_back(&cell);
      }
    }
    for (BenchCell* cell : own) {
      run_sample(cell, false);
      cell->other_work += ((last_work == steady) ? 0 : 1);
    }
    for (uint32_t repeat = 0; repeat < repeats; ++repeat) {
      std::ranges::shuffle(own, order_random);
      for (uint32_t pass = 0; pass < 2; ++pass) {
        for (BenchCell* cell : own) {
          run_sample(cell, true);
          cell->other_work += ((last_work == steady) ? 0 : 1);
        }
        std::ranges::reverse(own);
      }
    }
    clock.push_back(core_speed());
  }

  CreateDirectoryW(out_dir.c_str(), nullptr);
  std::FILE* samples = nullptr;
  _wfopen_s(&samples, (out_dir + L"\\samples.tsv").c_str(), L"w");
  std::FILE* summary = nullptr;
  _wfopen_s(&summary, (out_dir + L"\\summary.txt").c_str(), L"w");
  if (samples == nullptr || summary == nullptr) {
    std::printf("FAIL: cannot write samples.tsv / summary.txt into --out\n");
    ExitProcess(1);
  }
  std::fprintf(samples, "cell\tsample\ttick_ns\tregion_ns\ttick_tsc\n");
  for (const BenchCell& cell : cells) {
    for (size_t sample = 0; sample < cell.tick_ns.size(); ++sample) {
      std::fprintf(samples, "%s\t%zu\t%.0f\t%.0f\t%.0f\n", cell.name.c_str(), sample, cell.tick_ns[sample],
                   cell.region_ns[sample], cell.tick_tsc[sample]);
    }
  }
  std::fclose(samples);
  const auto say = [&](const char* format, auto... arguments) {
    std::printf(format, arguments...);
    std::fprintf(summary, format, arguments...);
  };
  const auto [clock_low, clock_high] = std::ranges::minmax(clock);
  const bool clock_right = (clock_high / clock_low) <= 1.03;
  uint32_t off_cpu = 0;
  uint32_t not_handled = 0;
  uint32_t other_work = 0;
  for (const BenchCell& cell : cells) {
    off_cpu += cell.off_cpu;
    not_handled += cell.not_handled;
    other_work += cell.other_work;
  }
  say("battle_step_bench time: prefetch: shipped twattila::PrefetchRead; build %s; logical CPU %u (pin %s, %u samples off "
      "it), helpers on CPUs 8 / 10 / 12, stage CPU %u; clock drift %.2f %% (%s); %u repeats x 2 samples\n",
#if defined(CONTACT_BENCH_KNOBS)
      "knobs (screen pass)",
#else
      "constants (confirm pass)",
#endif
      cpu_index, ((pinned != 0) ? "ok" : "FAILED"), off_cpu, BENCH_STAGE_CPU, ((clock_high / clock_low) - 1.0) * 100.0,
      (clock_right ? "ok" : "OVER 3 %"), repeats);
  say("world: %u objects, seed %#llx, per cell %g, radius scale %g; %s\n", BENCH_OBJECTS, BENCH_SEED,
      double{BENCH_PER_CELL}, double{BENCH_RADIUS_SCALE}, active_line.c_str());
  for (const auto& [megabytes, work] : arena_work) {
    say("work | %s: visited %llu, listed %llu, kept lists %#llx (replay tick: %.0f / %.0f; band +-20 %%: %s)\n",
        ((megabytes == 0) ? "compact" : (std::to_string(megabytes) + " MB").c_str()), work.visited, work.listed,
        work.kept_lists, BENCH_VISITED, BENCH_LISTED, (counts_in_band(work) ? "in" : "OUT"));
  }
  // The kept lists hold arena offsets, which differ between a compact and a scattered world: the counts are compared.
  const bool work_same_in_every_arena =
      std::ranges::all_of(arena_work, [&](const auto& entry) {
        return entry.second.visited == arena_work.front().second.visited
               && entry.second.listed == arena_work.front().second.listed;
      });
  // Per arena: the base cell's two copies give the floor; every cell against the first copy.
  std::array<double, BENCH_ARENAS.size()> base_median = {};
  std::array<double, BENCH_ARENAS.size()> floors = {};
  for (size_t arena_index = 0; arena_index < BENCH_ARENAS.size(); ++arena_index) {
    std::vector<const BenchCell*> own;
    for (const BenchCell& cell : cells) {
      if (cell.megabytes == BENCH_ARENAS[arena_index]) {
        own.push_back(&cell);
      }
    }
    const double first = quantile(own[0]->tick_ns, 0.5);
    double floor = std::fabs(first - quantile(own[1]->tick_ns, 0.5));
    for (const BenchCell* copy : {own[0], own[1]}) {
      floor = std::max(floor, 0.5 * (quantile(copy->tick_ns, 0.75) - quantile(copy->tick_ns, 0.25)));
    }
    base_median[arena_index] = first;
    floors[arena_index] = floor;
    say("\n[%s] base %.1f us a tick; A/A floor %.1f us (a difference counts only above it)\n",
        own[0]->name.substr(own[0]->name.find(" | ") + 3).c_str(), first / 1e3, floor / 1e3);
    say("  %-34s %10s %10s %8s %10s %10s %8s %6s %6s\n", "cell", "tick us", "- base us", "%", "region us", "rest us",
        "IQR us", "own %", "work");
    for (const BenchCell* cell : own) {
      std::vector<double> rest;
      for (size_t sample = 0; sample < cell->tick_ns.size(); ++sample) {
        rest.push_back(cell->tick_ns[sample] - cell->region_ns[sample]);
      }
      const double median = quantile(cell->tick_ns, 0.5);
      say("  %-34s %10.1f %+10.1f %+8.2f %10.1f %10.1f %8.1f %6llu %6s\n", cell->name.substr(0, cell->name.find(" | ")).c_str(),
          median / 1e3, (median - first) / 1e3, ((median / first) - 1.0) * 100.0, quantile(cell->region_ns, 0.5) / 1e3,
          quantile(rest, 0.5) / 1e3, (quantile(cell->tick_ns, 0.75) - quantile(cell->tick_ns, 0.25)) / 1e3,
          ((cell->chunks != 0) ? (cell->own_chunks * 100) / cell->chunks : 0),
          ((cell->other_work == 0 && cell->not_handled == 0) ? "same" : "OTHER"));
    }
  }
  // The arena's own validity (d_c1548_1208_recheck4 S4, design 6.2): C0, the same world scattered over the judged arena,
  // is slower than in build order by more than the floor, else the arena does not miss. Judged only by an exe whose
  // base cell is C0 (the screen pass's, the C0 confirm cell's): a prefetching cell may close the gap, so the other
  // confirm cells record it.
  const double arena_floor = std::max(floors[0], floors[1]);
  const bool arena_judged = cells.front().parts == 0;
  const bool arena_misses = base_median[1] - base_median[0] > arena_floor;
  say("\narena: %s at %u MB %.1f us against compact %.1f us, floor %.1f us: %s\n",
      cells.front().name.substr(0, cells.front().name.find(" | ")).c_str(), BENCH_JUDGED_MEGABYTES, base_median[1] / 1e3,
      base_median[0] / 1e3, arena_floor / 1e3,
      (arena_judged ? (arena_misses ? "the judged arena misses (valid)" : "NO difference beyond the floor (INVALID)")
                    : "recorded, not judged (C0's run judges the arena)"));
#if defined(CONTACT_BENCH_KNOBS)
  // The distance rule, fixed before data (d_c1548_1208 4): the smallest distance whose median is within the floor of
  // the best median in the judged arena.
  for (const char* part : {"C1(", "C2a("}) {
    double best = 0.0;
    for (const BenchCell& cell : cells) {
      if (cell.megabytes == BENCH_JUDGED_MEGABYTES && cell.name.starts_with(part)) {
        const double median = quantile(cell.tick_ns, 0.5);
        best = ((best == 0.0) ? median : std::min(best, median));
      }
    }
    for (const BenchCell& cell : cells) {
      if (cell.megabytes == BENCH_JUDGED_MEGABYTES && cell.name.starts_with(part)
          && quantile(cell.tick_ns, 0.5) <= best + floors[1]) {
        const double median = quantile(cell.tick_ns, 0.5);
        say("screen %s: distance of %s, %.1f us (best %.1f us), base %.1f us, floor %.1f us: %s\n", part,
            cell.name.substr(0, cell.name.find(" | ")).c_str(), median / 1e3, best / 1e3, base_median[1] / 1e3, floors[1] / 1e3,
            ((median < base_median[1] - floors[1]) ? "below the base beyond the floor"
             : ((median > base_median[1] + floors[1]) ? "SLOWER beyond the floor" : "within the floor")));
        break;
      }
    }
  }
#endif
  const bool valid = pinned != 0 && off_cpu == 0 && clock_right && not_handled == 0 && other_work == 0 && counts_right
                     && work_same_in_every_arena && worlds_same_as_game && (arena_misses || !arena_judged);
  say("\nchecks: pin %s, clock %s, every tick the row's %s, every cell's work the arena's first tick's %s, counts in the "
      "band %s, the same work in every arena %s, the row against the game's pass %s, arena %s\n",
      ((pinned != 0 && off_cpu == 0) ? "ok" : "FAILED"), (clock_right ? "ok" : "FAILED"), ((not_handled == 0) ? "ok" : "FAILED"),
      ((other_work == 0) ? "ok" : "FAILED"), (counts_right ? "ok" : "FAILED"), (work_same_in_every_arena ? "ok" : "FAILED"),
      (worlds_same_as_game ? "same" : "DIFFERS"), (arena_judged ? (arena_misses ? "ok" : "FAILED") : "not judged here"));
  say("time: %s\n", (valid ? "VALID" : "INVALID (re-run in a quiet window, or see the failed check)"));
  std::fclose(summary);
  // The task threads wait on the pool's signal: the process ends here.
  ExitProcess(valid ? 0 : 2);
}
#endif

}  // namespace

int wmain(int argc, wchar_t** argv) {
  // Unbuffered: a run that ends in the game's code (an access violation) still shows the lines before it.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there. Execute: the fakes at the game's addresses, then the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
#if defined(CONTACT_BENCH)
  // The bench build runs its two commands only; the game file is its own argument, with the depot's as the default.
  if (argc < 2 || (std::wstring_view(argv[1]) != L"time" && std::wstring_view(argv[1]) != L"tune")) {
    std::printf("FAIL: battle_step_bench.exe time [--cpu 14] [--repeats 16] [--out <dir>] [--elf <game ELF>] | tune\n");
    return 1;
  }
  std::printf("prefetch: shipped twattila::PrefetchRead\n");
  const wchar_t* const game_file = ArgumentValue(
      argc, argv, L"--elf", L"C:\\Program Files (x86)\\Steam\\steamapps\\content\\app_325610\\depot_325624\\Attila");
#else
  if (argc < 2) {
    std::printf("FAIL: battle_step_test.exe <renodx_attila64.dll> [<game ELF>]\n");
    return 1;
  }
  if (std::wstring_view(argv[1]) == L"time" || std::wstring_view(argv[1]) == L"tune") {
    std::printf("FAIL: battle_step_test times nothing (the contact bench is the CONTACT_BENCH build)\n");
    return 1;
  }
  const wchar_t* const game_file = ((argc < 3) ? nullptr : argv[2]);
#endif
  arena = static_cast<uint8_t*>(VirtualAlloc(nullptr, ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  if (arena == nullptr) {
    std::printf("FAIL: no memory for the test's arena (error %lu)\n", GetLastError());
    return 1;
  }
  api = MakeApi(".", GAME_HI_MIN);
  api.log = &QuietLog;
  // The plugin's hook as its init leaves it: the loader, and the game's function it passes on to.
  loader = &api;
  originals[LABEL_PAIRS_ENTRY] = reinterpret_cast<void*>(&PassOn);
  originals[LABEL_CONTACT_ENTRY] = reinterpret_cast<void*>(&ContactPassOn);
  // The hook's first-call line is patcher_test's: here it would be one more line in the first tick's case.
  first_call_logged[LABEL_CONTACT_ENTRY].store(true);

  // The DLL file holds the row's word as one whole string of its own (a zero byte before and after): the batch tool
  // looks for exactly that. The bare bytes would not do, they are in every "battle step: ..." line too. The row's
  // three lines are whole strings as well, and the row's bit is in the build's default.
#if !defined(CONTACT_BENCH)
  {
    using std::string_view_literals::operator""sv;
    std::ifstream dll_file(argv[1], std::ios::binary);
    const std::string dll_bytes{std::istreambuf_iterator<char>(dll_file), std::istreambuf_iterator<char>()};
    Expect(dll_bytes.find("\0battle step\0"sv) != std::string::npos, "dll: the file holds the row's word as a whole string");
    Expect(dll_bytes.find("\0renodx_attila64: battle step: active (new %u, active %u, pairs %u)\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: battle step: partly (%s)\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: battle step: game code differs (%#x+%#x)\0"sv) != std::string::npos,
           "dll: the file holds the row's three lines as whole strings");
    Expect((CORE_WANTED_DEFAULT & CORE_STEP) != 0, "the row's bit is in the build's default");
    // The contact split row's word the same, and its code check's line in the format the batch reads.
    Expect(dll_bytes.find("\0contact split\0"sv) != std::string::npos,
           "dll: the file holds the contact split row's word as a whole string");
    Expect(dll_bytes.find(std::string(1, '\0') + CODE_DIFFERS_LINE + std::string(1, '\0')) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: contact split: partly (%s)\0"sv) != std::string::npos,
           "dll: the file holds the contact split row's lines as whole strings");
    Expect(dll_bytes.find(std::string(1, '\0') + OTHER_MOD_LINE + std::string(1, '\0')) != std::string::npos
               && dll_bytes.find(std::string(1, '\0') + FP_STATE_LINE + std::string(1, '\0')) != std::string::npos
               && dll_bytes.find(std::string(1, '\0') + FOREIGN_WINDOWS_LINE + std::string(1, '\0'))
                      != std::string::npos,
           "dll: the file holds the other mod's line and the two floating-point lines as whole strings");
  }
#endif

  manager_table[MANAGER_CREATE_SLOT] = reinterpret_cast<void*>(&FakeCreate);
  manager_table[MANAGER_RETIRE_SLOT] = reinterpret_cast<void*>(&FakeRetire);
  manager_table[MANAGER_VALID_SLOT] = reinterpret_cast<void*>(&FakeValid);
  manager_table[MANAGER_PAIR_TEST_SLOT] = reinterpret_cast<void*>(&FakePairTest);
  other_manager_table = manager_table;
  other_group_table[GROUP_RETIRE_TEST_SLOT] = reinterpret_cast<void*>(&FakeRetireTest);
  other_group_table[GROUP_JOIN_SLOT] = reinterpret_cast<void*>(&LoggedJoinTest);
  other_group_table[GROUP_JOIN_ONE_SLOT] = reinterpret_cast<void*>(&ModelJoinOne);
  other_group_table[GROUP_STARTED_SLOT] = reinterpret_cast<void*>(&ModelStarted);
  for (auto& table : group_tables) {
    table = other_group_table;
    table[GROUP_JOIN_SLOT] = reinterpret_cast<void*>(&ModelJoinTest);
  }
  state.manager_vptr = reinterpret_cast<uintptr_t>(manager_table.data());
  state.group_vptrs = {reinterpret_cast<uintptr_t>(group_tables[0].data()), reinterpret_cast<uintptr_t>(group_tables[1].data())};

  // Without the game file: the transcription is the game's resolver, on fakes at the game's three addresses.
  WriteJump(SORT_PAIRS, reinterpret_cast<void*>(&FakeSortPairs));
  WriteJump(FINISH_PAIR_SORT, reinterpret_cast<void*>(&FakeFinishSort));
  WriteJump(APPEND_GROUP, reinterpret_cast<void*>(&FakeAppend));
  FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  games = {&Transcription};
#if !defined(CONTACT_BENCH)
  RunCases("model", 10000, 1, 0x70616972);
#endif
  RunContactTableChecks();

  GameImage image;
  if (game_file == nullptr || MapGameElf(game_file, &image) != 0) {
#if defined(CONTACT_BENCH)
    std::printf("FAIL: the bench needs the game file (--elf <game ELF>)\n");
    return 1;
#endif
    std::printf("SKIPPED: the game-file part (battle_step_test.exe <renodx_attila64.dll> <game ELF>)\n");
    std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
    return ((failures == 0) ? EXIT_SKIPPED : failures);
  }
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  // Each code range in memory as the plugin's init finds it (MapGameElf applies the loader's stack-check rewrite):
  // the row's hashes are the memory's.
  for (const CodeRange& range : CODE_RANGES) {
    Expect(Fnv1a<uint64_t>(at(range.address), range.length) == range.hash, "code: each range's hash is the game's, in memory");
  }
  for (const TableWord& word : TABLE_WORDS) {
    Expect(*reinterpret_cast<const uint64_t*>(uintptr_t{word.address}) == word.value, "code: each table word is the game's");
  }
  step_lines.clear();
  Expect(CheckGameCode(api) && step_lines.empty(), "code: the game file passes the row's check, without a line");
  {
    // The hook's own five bytes are not in the check: a jump there (ours, once the site is in) passes.
    const Site& site = SITES[LABEL_PAIRS_ENTRY];
    std::array<uint8_t, HOOK_BYTES> game_bytes = {};
    std::memcpy(game_bytes.data(), at(RESOLVER), HOOK_BYTES);
    const std::array<uint8_t, HOOK_BYTES> jump = {0xe9, 0x12, 0x34, 0x56, 0x00};
    std::memcpy(at(RESOLVER), jump.data(), HOOK_BYTES);
    Expect(site.address == RESOLVER && site.length == HOOK_BYTES && site.row == ROW_BATTLE_STEP && CheckGameCode(api),
           "code: the check passes with the hook's jump in the site's five bytes");
    std::memcpy(at(RESOLVER), game_bytes.data(), HOOK_BYTES);
  }
  // One byte of each range, and each table word, changed: refused with the row's line naming it.
  for (const CodeRange& range : CODE_RANGES) {
    for (const uint32_t offset : {0u, range.length - 1}) {
      *at(range.address + offset) ^= 1;
      step_lines.clear();
      char line[96];
      std::snprintf(line, sizeof(line), "renodx_attila64: battle step: game code differs (%#x+%#x)", range.address, range.length);
      Expect(!CheckGameCode(api) && step_lines.size() == 1 && LinesWith(line) == 1, "code: a changed byte in a range is found");
      *at(range.address + offset) ^= 1;
    }
  }
  for (const TableWord& word : TABLE_WORDS) {
    *at(word.address) ^= 1;
    step_lines.clear();
    char line[96];
    std::snprintf(line, sizeof(line), "renodx_attila64: battle step: game code differs (%#x+0x8)", word.address);
    Expect(!CheckGameCode(api) && step_lines.size() == 1 && LinesWith(line) == 1, "code: a changed table word is found");
    *at(word.address) ^= 1;
  }
  {
    // Nothing enters the resolver or the contact pass past its first byte: no rel32 call or jump (e8, e9, 0f 8x) and no rel8 jump (eb, 7x,
    // e0..e3) in the code segment ends in the hook's other four bytes, and no pointer in the data does. A raw scan:
    // a hit would be read by hand.
    uint32_t into_the_site = 0;
    const auto inside = [](uint64_t target) {
      return (target > RESOLVER && target < RESOLVER + HOOK_BYTES) || (target > CONTACT_LOOP && target < CONTACT_LOOP + HOOK_BYTES);
    };
    for (uintptr_t address = GAME_LO; address + 8 <= image.writable_lo; ++address) {
      const uint8_t* code = at(address);
      int32_t rel32 = 0;
      std::memcpy(&rel32, code + 1 + ((code[0] == 0x0f) ? 1 : 0), sizeof(rel32));
      const bool near_jump = code[0] == 0xe8 || code[0] == 0xe9;
      const bool near_branch = code[0] == 0x0f && (code[1] & 0xf0) == 0x80;
      const bool short_jump = code[0] == 0xeb || (code[0] & 0xf0) == 0x70 || (code[0] & 0xfc) == 0xe0;
      if ((near_jump && inside(address + 5 + rel32)) || (near_branch && inside(address + 6 + rel32))
          || (short_jump && inside(address + 2 + static_cast<int8_t>(code[1])))) {
        std::printf("  a jump into the site at %#llx\n", uint64_t{address});
        ++into_the_site;
      }
    }
    for (uintptr_t address = GAME_LO; address + 8 <= image.end; address += 8) {
      uint64_t word = 0;
      std::memcpy(&word, at(address), sizeof(word));
      if (inside(word)) {
        std::printf("  a pointer into the site at %#llx\n", uint64_t{address});
        ++into_the_site;
      }
    }
    Expect(into_the_site == 0, "code: nothing jumps or points into either hook's bytes past the first");
  }
  RunContactByteChecks();

  // The game's own code: its allocator's two entries go to the test's (the only functions outside the game file the
  // resolver's closure calls), the group kinds are copies of the game's tables with the fake "take me back" answer.
  WriteJump(GAME_MALLOC, reinterpret_cast<void*>(&TestMalloc));
  WriteJump(GAME_FREE, reinterpret_cast<void*>(&TestFree));
  // The task queue's lock, unlock and wake (the first two are import stubs, the third posts the engine's threads).
  WriteJump(QUEUE_LOCK, reinterpret_cast<void*>(&FakeQueueLock));
  WriteJump(QUEUE_UNLOCK, reinterpret_cast<void*>(&FakeQueueUnlock));
  WriteJump(QUEUE_WAKE, reinterpret_cast<void*>(&FakeQueueWake));
  FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  for (size_t kind = 0; kind < group_tables.size(); ++kind) {
    std::memcpy(group_tables[kind].data(), at(GROUP_VPTRS[kind]), sizeof(group_tables[kind]));
    Expect(group_tables[kind][GROUP_JOIN_SLOT] == reinterpret_cast<void*>(uintptr_t{0x79f090})
               && group_tables[kind][GROUP_JOIN_ONE_SLOT] == reinterpret_cast<void*>(uintptr_t{0x79f210})
               && group_tables[kind][GROUP_STARTED_SLOT] == reinterpret_cast<void*>(uintptr_t{0x7a84a0}),
           "game file: a group kind's copy holds the game's join test, single join and answer");
    group_tables[kind][GROUP_RETIRE_TEST_SLOT] = reinterpret_cast<void*>(&FakeRetireTest);
  }
  games = {reinterpret_cast<PairsFn>(uintptr_t{RESOLVER}), &Transcription};
#if !defined(CONTACT_BENCH)
  RunCases("game file", 4000, 3, 0x67616d65);
#endif
  fast_tables[0] = fast_table_pool.data();
  for (size_t place = 64; place + 64 < fast_table_pool.size() && fast_tables[1] == nullptr; ++place) {
    if (ContactClassSlot(reinterpret_cast<uintptr_t>(&fast_table_pool[place])) == ContactClassSlot(reinterpret_cast<uintptr_t>(fast_tables[0]))) {
      fast_tables[1] = &fast_table_pool[place];
    }
  }
  Expect(fast_tables[1] != nullptr, "contact: two fake tables that share a slot of the class table");
  for (void** table : fast_tables) {
    EnterClass(table, CONTACT_FAST);
  }
  EnterClass(fenced_table.data(), CONTACT_FENCED);
  EnterClass(naval_table.data(), CONTACT_NAVAL);
  unknown_table[TABLE_OWNER_CALL] = reinterpret_cast<void*>(&FakeOwner);
  AddVectoredExceptionHandler(1, &ContactException);
#if defined(CONTACT_BENCH)
  return RunContactBench(argc, argv);
#else
  RunContactCases();
#endif

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
