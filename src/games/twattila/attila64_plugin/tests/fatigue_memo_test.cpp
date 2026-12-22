/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The fatigue memo (fatigue_memo.hpp) against the game's own lookup. The harness maps the Linux build's load segments
// at their addresses and keeps a copy of the lookup's 60 bytes in code near the game as the reference (the lookup
// holds short jumps only, so the copy runs anywhere).
// Identity, with this file's own copy of the handlers (fatigue_memo.hpp as shipped): the lookup hooked at its entry in
// the mapped image through the tests' loader, so the hook block, the trampoline and the handler all run. Tables in the
// game's layout (none, one, every key, 40 records with one key twice, 200 random ones); for every fatigue -1..9 and
// stat -1..40 the reference, the trampoline, the handler's first call (fill) and second call (hit) give the same
// pointer, the slots hold exactly those answers under the generation's tag, and a hit calls no lookup. Then the free
// handler (its original a recorder): a new table at the same address, a free in the middle of a fill, a free while
// the gate is clear, a generation that wraps, an answer and a table that do not fit in 48 bits, the gate clear, keys
// past the slots. A lost adoption, staged in one thread: a data breakpoint on the owner word traps behind the handler's
// load, and the trap stores a rival adopter's word in front of the handler's compare-exchange (another table: the
// lookup passes through and the rival stays; the same table: the lookup goes on as a fill). Eight threads of 10^6
// random lookups each.
// The install, through copies of the built DLL (dll_cases\memo_*, a ReShade.ini next to this exe for the keys): both
// hooks and the on line, every way out of the step (the key, the row out or refused, the game's code, the loader's
// page, a refused hook, a hook claimed and not written, an original that does not answer as the game's lookup), the
// first lookup's line, the free through its hooked entry, and the game-start check.
// fatigue_memo_test.exe <renodx_attila64.dll> <game ELF> [-bench]; SKIPPED (exit 77) without the ELF or when the
// game's range is taken.
// -bench times instead (no gate; alone on a quiet CPU): the game's lookup in place, the hooked path on a hit, and the
// same handler under a std::shared_mutex shared lock, on tables of 20 / 40 / 80 records with the game's key mix
// (stats 24, 9, 6, 0; fatigue 0..5), nine timings an arm, taken in turn. Written before any timing: the entry-hook
// form stands when the hooked hit costs at most 0.5 times the game's lookup; when the locked arm meets that too, the
// lock is used and the lock-free state goes. Both are read at the 40-record table (the design's estimate of the
// game's table; 20 and 80 are printed beside it). A loop over one key mix trains the branch predictor, so the game's
// lookup is cheaper here than in a battle: the ratio errs against the memo. A run counts (exit 0, the S-FM line) only
// when every arm's nine timings lie within 10 % of their median and the arms' answers are the same; else INVALID
// (exit 1) and it is run again.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <mutex>
#include <random>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../fatigue_memo.hpp"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;
namespace memo = twattila::attila64_plugin::fatigue_memo;

inline constexpr uint32_t LOOKUP = memo::ENTRY_SITES[memo::ENTRY_LOOKUP].address;
inline constexpr uint32_t TABLES_FREE = memo::ENTRY_SITES[memo::ENTRY_TABLES_FREE].address;
inline constexpr uint32_t LOOKUP_END = memo::HELD_CODE[0].hi;
inline constexpr uint32_t GAME_CODE = RowBit(ROW_GAME_CODE);
// The sweep's keys: past both ends of the game's values and of the memo's slots (as unsigned numbers).
inline constexpr int SWEEP_FATIGUE_LAST = 9;
inline constexpr int SWEEP_STAT_LAST = 40;

// The game's fatigue-effect record and table, as the lookup reads them.
struct Record {
  uint32_t stat = 0;
  float value = 0.f;
  uint32_t fatigue = 0;
};
struct Table {
  std::array<uint8_t, memo::TABLE_COUNT> head = {};
  uint32_t count = 0;
  const Record* const* records = nullptr;
};
static_assert(offsetof(Table, count) == memo::TABLE_COUNT && offsetof(Table, records) == memo::TABLE_RECORDS
              && offsetof(Record, stat) == memo::RECORD_STAT && offsetof(Record, fatigue) == memo::RECORD_FATIGUE);

// A table's records and its array of pointers to them; Fill makes `table` this content (the table object stays where
// it is: a new table at the same address).
struct TableContent {
  std::vector<Record> records;
  std::vector<const Record*> pointers;

  void Fill(Table* table) {
    pointers.clear();
    for (const Record& record : records) {
      pointers.push_back(&record);
    }
    table->count = static_cast<uint32_t>(records.size());
    table->records = pointers.data();
  }
};

// The lookup's trampoline in this exe's own hook, for the stand-ins below.
memo::LookupFn game_lookup = nullptr;
int free_calls = 0;
void* free_argument = nullptr;
void ATTILA64_GAME_CALL RecordedFree(void* databases) noexcept {
  ++free_calls;
  free_argument = databases;
}
// A lookup that must not be called on a hit.
inline constexpr uintptr_t POISON = 0x7ffe0000;
std::atomic<int> poison_calls = 0;
const void* ATTILA64_GAME_CALL PoisonLookup(const void* /*table*/, uint32_t /*fatigue*/, uint32_t /*stat*/) noexcept {
  ++poison_calls;
  return reinterpret_cast<const void*>(POISON);
}
// An answer that does not fit in a slot's 48 bits.
inline constexpr uintptr_t WIDE_ANSWER = 0x0001000000000008;
const void* ATTILA64_GAME_CALL WideLookup(const void* /*table*/, uint32_t /*fatigue*/, uint32_t /*stat*/) noexcept {
  return reinterpret_cast<const void*>(WIDE_ANSWER);
}
// The game frees its tables while a lookup's walk is under way and builds a new table at the same address: the walk's
// answer is the old table's.
Table* swapped_table = nullptr;
TableContent* swapped_content = nullptr;
const void* ATTILA64_GAME_CALL FreeDuringLookup(const void* table, uint32_t fatigue, uint32_t stat) noexcept {
  const void* answer = game_lookup(table, fatigue, stat);
  memo::TablesFreeEntry(nullptr);
  swapped_content->Fill(swapped_table);
  return answer;
}

// The memo's handler under a shared lock (the bench's third arm).
std::shared_mutex bench_mutex;
const void* ATTILA64_GAME_CALL LockedLookupEntry(const void* table, uint32_t fatigue, uint32_t stat) {
  const std::shared_lock lock(bench_mutex);
  return memo::LookupEntry(table, fatigue, stat);
}

// A rival adopter between the handler's load of the owner word and its compare-exchange, with no second thread and no
// timing: a data breakpoint on the word traps behind the instruction that touched it (Intel SDM Vol. 3B 18.2, debug
// registers), and the trap's handler stores the rival's word. The debug registers are written through an exception's
// context record: ARM_OWNER_TRAP is raised to set the breakpoint, the first trap takes it off again.
inline constexpr DWORD ARM_OWNER_TRAP = 0xe0001550;
uint64_t rival_owner = 0;
int owner_traps = 0;
LONG CALLBACK RivalAdopter(EXCEPTION_POINTERS* info) {
  CONTEXT* context = info->ContextRecord;
  switch (info->ExceptionRecord->ExceptionCode) {
    case ARM_OWNER_TRAP:
      context->Dr0 = reinterpret_cast<uintptr_t>(&memo::state.owner);
      // DR7: breakpoint 0 on for this thread (L0), on a read or a write (R/W0 = 11) of 8 bytes (LEN0 = 10).
      context->Dr7 = 0x000b0001;
      context->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
      return EXCEPTION_CONTINUE_EXECUTION;
    case EXCEPTION_SINGLE_STEP:
      // The first trap is the handler's load. The breakpoint is still set while this runs, so the rival's store traps
      // too, inside this call: that second trap is only counted.
      if (++owner_traps == 1) {
        memo::state.owner.store(rival_owner);
        context->Dr7 = 0;
        context->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
      }
      return EXCEPTION_CONTINUE_EXECUTION;
    default:
      return EXCEPTION_CONTINUE_SEARCH;
  }
}

// A loader whose trampoline comes back through rax (the tests' own FakeHook comes back by a jmp rel32, as loader
// 1.3.56 does): 32 bytes near the game, [0, len) the copied bytes, then mov rax, at + len; jmp rax; the way in behind.
void* RaxHook(uintptr_t at, const uint8_t* expect, int len, void* fn) noexcept {
  auto* site = reinterpret_cast<uint8_t*>(at);
  if (len != 5 || std::memcmp(site, expect, len) != 0) return nullptr;
  auto* code = static_cast<uint8_t*>(FakeCodeNearGame(LOADER_HOOK_BYTES));
  if (code == nullptr) return nullptr;
  std::memcpy(code, site, len);
  WriteJump(reinterpret_cast<uintptr_t>(code) + len, site + len);
  uint8_t* way_in = code + len + 12;
  WriteJump(reinterpret_cast<uintptr_t>(way_in), fn);
  const auto in = static_cast<int32_t>(reinterpret_cast<intptr_t>(way_in) - reinterpret_cast<intptr_t>(site + 5));
  site[0] = 0xe9;
  std::memcpy(site + 1, &in, sizeof(in));
  FlushInstructionCache(GetCurrentProcess(), site, len);
  return code;
}

// A table with one record for each of `keys` (fatigue, stat), in a seeded random order, each with its own value.
TableContent ContentOf(std::vector<std::pair<uint32_t, uint32_t>> keys, uint32_t seed) {
  std::mt19937 random(seed);
  std::ranges::shuffle(keys, random);
  TableContent content;
  for (const auto& [fatigue, stat] : keys) {
    content.records.push_back(
        {.stat = stat, .value = static_cast<float>(content.records.size()) + 0.5f, .fatigue = fatigue});
  }
  return content;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  // Unbuffered: a crash further down keeps every line printed before it.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there. Executable: the reference is the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game range 0x400000..0x527d000 is taken\n");
    return EXIT_SKIPPED;
  }
  if (argc < 3) {
    std::printf("SKIPPED: fatigue_memo_test.exe <renodx_attila64.dll> <game ELF> [-bench]\n");
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[2], &image); mapped != 0) return mapped;
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  LoaderApi api = MakeApi(exe_dir, image.end);
  loader = &api;
  memo::state.originals[memo::ENTRY_TABLES_FREE] = reinterpret_cast<void*>(&RecordedFree);
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  const std::array<const uint8_t*, memo::ENTRY_COUNT> game_site_bytes = {
      memo::ENTRY_SITES[memo::ENTRY_TABLES_FREE].bytes.data(), memo::ENTRY_SITES[memo::ENTRY_LOOKUP].bytes.data()};

  // Another image's bytes are never run: the test fails here instead of crashing in them.
  const bool image_read = memo::ChangedCode(game_site_bytes) == 0;
  Expect(image_read,
         "the mapped image holds the lookup, the publish stores and the free block as the design read them");
  if (!image_read) {
    std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
    return 1;
  }
  // The image as mapped, put back before each part that hooks it.
  const std::vector<uint8_t> mapped_image(at(GAME_LO), at(image.end));
  const auto restore_image = [&] { std::memcpy(at(GAME_LO), mapped_image.data(), mapped_image.size()); };
  // The reference: the game's lookup, copied before anything hooks it.
  auto* reference_code = static_cast<uint8_t*>(api.code_near_game(64));
  std::memcpy(reference_code, at(LOOKUP), LOOKUP_END - LOOKUP);
  FlushInstructionCache(GetCurrentProcess(), reference_code, LOOKUP_END - LOOKUP);
  const auto reference = reinterpret_cast<memo::LookupFn>(reference_code);
  const auto hooked = reinterpret_cast<memo::LookupFn>(uintptr_t{LOOKUP});
  // This exe's own hook of the lookup with `handler`, the free handler's original the recorder, the gate set.
  const auto hook_lookup = [&](void* handler) {
    restore_image();
    memo::state.originals[memo::ENTRY_TABLES_FREE] = reinterpret_cast<void*>(&RecordedFree);
    game_lookup = reinterpret_cast<memo::LookupFn>(
        FakeHook(LOOKUP, memo::ENTRY_SITES[memo::ENTRY_LOOKUP].bytes.data(), memo::ENTRY_BYTES, handler));
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(game_lookup);
    memo::state.on.store(true);
    return game_lookup != nullptr;
  };

  // The tables. Every key the game can ask for and the memo can hold, each with its own record; the game's mix with
  // one key twice (different values), rows of fatigue 6 (a level name the game does not know), 7 and 8, stats 31
  // and 32.
  std::vector<std::pair<uint32_t, uint32_t>> every_key;
  for (uint32_t fatigue = 0; fatigue < memo::FATIGUE_COUNT; ++fatigue) {
    for (uint32_t stat = 0; stat < memo::STAT_COUNT; ++stat) {
      every_key.emplace_back(fatigue, stat);
    }
  }
  std::vector<std::pair<uint32_t, uint32_t>> forty_keys;
  for (uint32_t fatigue = 0; fatigue < 6; ++fatigue) {
    for (const uint32_t stat : {0u, 6u, 9u, 24u, 31u, 32u}) {
      forty_keys.emplace_back(fatigue, stat);
    }
  }
  for (const auto& key : std::initializer_list<std::pair<uint32_t, uint32_t>>{{3, 24}, {6, 24}, {7, 9}, {8, 6}}) {
    forty_keys.push_back(key);
  }
  Expect(forty_keys.size() == 40, "the game's mix is a table of 40 records");
  std::vector<TableContent> contents;
  contents.push_back({});
  contents.push_back(ContentOf({{2, 9}}, 1));
  contents.push_back(ContentOf(every_key, 2));
  contents.push_back(ContentOf(forty_keys, 3));
  std::mt19937 random(1550);
  for (int table = 0; table < 200; ++table) {
    std::vector<std::pair<uint32_t, uint32_t>> keys(random() % 81);
    for (auto& [fatigue, stat] : keys) {
      fatigue = random() % 10;
      stat = random() % 36;
    }
    contents.push_back(ContentOf(keys, 4 + table));
  }
  Table table;
  const auto in_slots = [](uint32_t fatigue, uint32_t stat) {
    return fatigue < memo::FATIGUE_COUNT && stat < memo::STAT_COUNT;
  };

  if (argc > 3 && std::wcscmp(argv[3], L"-bench") == 0) {
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << (GetCurrentProcessorNumber() % 64));
    bool valid = true;
    std::array<double, 2> ratios = {};
    for (const size_t record_count : {size_t{20}, size_t{40}, size_t{80}}) {
      // The game's stats first, then others, each at the fatigue levels 0..5 while records are left; the rest as rows
      // of fatigue 6.
      std::vector<std::pair<uint32_t, uint32_t>> keys;
      for (const uint32_t stat : {24u, 9u, 6u, 0u, 1u, 2u, 3u, 4u, 5u, 7u, 8u, 10u, 11u, 12u}) {
        for (uint32_t fatigue = 0; fatigue < 6 && keys.size() < record_count; ++fatigue) {
          keys.emplace_back(fatigue, stat);
        }
      }
      TableContent content = ContentOf(keys, 7);
      content.Fill(&table);
      constexpr int PASSES = 200000;
      constexpr std::array<uint32_t, 4> STATS = {24, 9, 6, 0};
      const auto time_lookups = [&] {
        uintptr_t sum = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int pass = 0; pass < PASSES; ++pass) {
          for (const uint32_t stat : STATS) {
            for (uint32_t fatigue = 0; fatigue < 6; ++fatigue) {
              sum += reinterpret_cast<uintptr_t>(hooked(&table, fatigue, stat));
            }
          }
        }
        const std::chrono::duration<double, std::nano> took = std::chrono::steady_clock::now() - start;
        // The sum keeps the calls; its value is the same for every arm.
        return std::pair{took.count() / (double{PASSES} * STATS.size() * 6), sum};
      };
      constexpr size_t TIMINGS = 9;
      constexpr size_t ARMS = 3;
      const std::array<void*, ARMS> handlers = {nullptr, memo::HOOKS[memo::ENTRY_LOOKUP],
                                                reinterpret_cast<void*>(&LockedLookupEntry)};
      std::array<std::array<double, TIMINGS>, ARMS> times = {};
      std::array<uintptr_t, ARMS> sums = {};
      for (size_t timing = 0; timing < TIMINGS; ++timing) {
        for (size_t arm = 0; arm < ARMS; ++arm) {
          restore_image();
          memo::TablesFreeEntry(nullptr);
          if (handlers[arm] != nullptr && !hook_lookup(handlers[arm])) {
            std::printf("FAIL: bench: the lookup's hook\n");
            return 1;
          }
          // One pass first: the memo's fills, the caches.
          time_lookups();
          std::tie(times[arm][timing], sums[arm]) = time_lookups();
        }
      }
      for (auto& arm_times : times) {
        std::ranges::sort(arm_times);
      }
      const char* same = ((sums[0] == sums[1] && sums[0] == sums[2]) ? "the same answers" : "ANSWERS DIFFER");
      std::printf(
          "  bench %zu records (%s): ns a call, lowest / median / highest of %zu: the game's %.2f / %.2f / "
          "%.2f, hooked hit %.2f / %.2f / %.2f, locked hit %.2f / %.2f / %.2f; hooked / game %.3f, locked / "
          "game %.3f (medians)\n",
          record_count, same, TIMINGS, times[0].front(), times[0][TIMINGS / 2], times[0].back(),
          times[1].front(), times[1][TIMINGS / 2], times[1].back(), times[2].front(), times[2][TIMINGS / 2],
          times[2].back(), times[1][TIMINGS / 2] / times[0][TIMINGS / 2],
          times[2][TIMINGS / 2] / times[0][TIMINGS / 2]);
      valid = valid && sums[0] == sums[1] && sums[0] == sums[2]
              && std::ranges::all_of(times, [](const auto& arm_times) {
                   return arm_times.back() - arm_times.front() <= 0.1 * arm_times[TIMINGS / 2];
                 });
      if (record_count == 40) {
        ratios = {times[1][TIMINGS / 2] / times[0][TIMINGS / 2], times[2][TIMINGS / 2] / times[0][TIMINGS / 2]};
      }
    }
    if (!valid) {
      std::printf("S-FM: INVALID (an arm's timings spread more than 10 %% of their median, or answers differ)\n");
      return 1;
    }
    std::printf("S-FM: %s (40 records: hooked / game %.3f, bar 0.5); locked arm %s (locked / game %.3f)\n",
                ratios[0] <= 0.5 ? "PASS" : "FAIL", ratios[0],
                ratios[1] <= 0.5 ? "meets the bar: use the lock" : "misses the bar: the lock-free state stands",
                ratios[1]);
    return 0;
  }

  std::printf("  identity: the hooked entry against the game's lookup\n");
  Expect(hook_lookup(memo::HOOKS[memo::ENTRY_LOOKUP]) && *at(LOOKUP) == 0xe9, "the lookup is hooked at its entry");
  // Every key of the sweep on `table`: the reference, the trampoline, and the hooked entry twice.
  const auto sweep_equal = [&] {
    bool equal = true;
    for (int fatigue = -1; fatigue <= SWEEP_FATIGUE_LAST; ++fatigue) {
      for (int stat = -1; stat <= SWEEP_STAT_LAST; ++stat) {
        const void* answer = reference(&table, fatigue, stat);
        equal = equal && game_lookup(&table, fatigue, stat) == answer && hooked(&table, fatigue, stat) == answer
                && hooked(&table, fatigue, stat) == answer;
      }
    }
    return equal;
  };
  // After a sweep of the adopted `table`: each key's slot holds the reference's answer under the owner's generation,
  // and the hooked entry answers those keys without a lookup (the others pass through).
  const auto hits_without_lookup = [&] {
    const uint64_t owner = memo::state.owner.load();
    bool held = (owner & memo::POINTER_MASK) == reinterpret_cast<uintptr_t>(&table);
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(&PoisonLookup);
    for (int fatigue = -1; fatigue <= SWEEP_FATIGUE_LAST; ++fatigue) {
      for (int stat = -1; stat <= SWEEP_STAT_LAST; ++stat) {
        poison_calls = 0;
        const void* answer = hooked(&table, fatigue, stat);
        if (in_slots(fatigue, stat)) {
          const auto wanted = reinterpret_cast<uintptr_t>(reference(&table, fatigue, stat));
          held = held && poison_calls == 0 && reinterpret_cast<uintptr_t>(answer) == wanted
                 && memo::state.slots[(size_t{static_cast<uint32_t>(stat)} * memo::FATIGUE_COUNT) + fatigue].load()
                        == ((owner & ~memo::POINTER_MASK) | wanted);
        } else {
          held = held && poison_calls == 1 && reinterpret_cast<uintptr_t>(answer) == POISON;
        }
      }
    }
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(game_lookup);
    return held;
  };
  // What lies behind the slot array (the owner, the originals, the gate), for the bounds checks: the owner word is
  // the first thing behind the last slot.
  static_assert(offsetof(memo::State, owner) == sizeof(memo::State::slots));
  const auto state_tail = [] {
    std::array<uint8_t, sizeof(memo::State) - offsetof(memo::State, owner)> tail = {};
    std::memcpy(tail.data(), reinterpret_cast<const uint8_t*>(&memo::state) + offsetof(memo::State, owner),
                tail.size());
    return tail;
  };
  {
    // First, since the sweeps below go past the slots: the first keys past them on each axis read and store nothing
    // behind the slot array. Their slots would be the owner word (a hit: the table's own address comes back) and the
    // free's original (a fill over it), so the run ends here when it fails.
    memo::TablesFreeEntry(nullptr);
    contents.front().Fill(&table);
    hooked(&table, 0, 0);
    const auto tail_before = state_tail();
    constexpr uint32_t LAST_STAT = memo::STAT_COUNT - 1;
    bool past_kept = true;
    for (const auto& [fatigue, stat] : std::initializer_list<std::pair<uint32_t, uint32_t>>{
             {memo::FATIGUE_COUNT, LAST_STAT}, {memo::FATIGUE_COUNT + 1, LAST_STAT}, {0, memo::STAT_COUNT}}) {
      past_kept = past_kept && hooked(&table, fatigue, stat) == reference(&table, fatigue, stat);
    }
    past_kept = past_kept && state_tail() == tail_before;
    Expect(past_kept,
           "bounds: the first keys past the slots (fatigue 8 and 9, stat 32) are the game's answers, nothing behind "
           "the slot array read or written");
    if (!past_kept) {
      std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
      return 1;
    }
  }
  bool tables_equal = true;
  bool tables_held = true;
  bool frees_passed_on = true;
  for (TableContent& content : contents) {
    // A table of its own generation each: the memo adopts one table a generation.
    const int calls_before = free_calls;
    memo::TablesFreeEntry(&content);
    frees_passed_on = frees_passed_on && free_calls == calls_before + 1 && free_argument == &content;
    content.Fill(&table);
    tables_equal = tables_equal && sweep_equal();
    tables_held = tables_held && hits_without_lookup();
  }
  Expect(tables_equal,
         "identity: reference, trampoline, fill and hit give the same pointer for every key of every table");
  Expect(tables_held,
         "identity: every key in the slots is held under the generation's tag and answered without a "
         "lookup, every other key passes through");
  Expect(frees_passed_on, "free: the handler calls the game's free once, with its argument");

  std::printf("  the free handler\n");
  TableContent& first = contents[2];
  TableContent& second = contents[3];
  const auto adopt_and_fill = [&](TableContent* content) {
    memo::TablesFreeEntry(nullptr);
    content->Fill(&table);
    return sweep_equal();
  };
  // The second table of the next two blocks: one object, so both orders run on the same pair of addresses.
  Table other;
  {
    // Another table while one is adopted: the game's answers, nothing stored, the owner kept.
    Expect(adopt_and_fill(&first), "free: a table adopted and filled");
    const uint64_t owner = memo::state.owner.load();
    second.Fill(&other);
    bool other_equal = true;
    for (int fatigue = -1; fatigue <= SWEEP_FATIGUE_LAST; ++fatigue) {
      for (int stat = -1; stat <= SWEEP_STAT_LAST; ++stat) {
        other_equal = other_equal && hooked(&other, fatigue, stat) == reference(&other, fatigue, stat);
      }
    }
    Expect(other_equal && memo::state.owner.load() == owner && hits_without_lookup(),
           "another table than the adopted one: the game's answers, the adopted table's slots and the owner kept");
    // The free, then a new table at the same address.
    memo::TablesFreeEntry(nullptr);
    Expect(memo::state.owner.load() == (owner & ~memo::POINTER_MASK) + (uint64_t{1} << memo::POINTER_BITS)
               && std::ranges::all_of(memo::state.slots, [](const auto& slot) { return slot.load() == 0; }),
           "free: the next generation without a table, every slot empty");
    second.Fill(&table);
    Expect(sweep_equal() && hits_without_lookup(), "free: a new table at the same address gets its own answers");
  }
  {
    // The other way round, `other` adopted and `table` asked: of two addresses at least one has a bit the other
    // lacks, so an adoption on top of the adopted table changes the owner word in one of the two orders.
    memo::TablesFreeEntry(nullptr);
    second.Fill(&other);
    first.Fill(&table);
    hooked(&other, 0, 0);
    const uint64_t owner = memo::state.owner.load();
    bool table_equal = true;
    for (int fatigue = -1; fatigue <= SWEEP_FATIGUE_LAST; ++fatigue) {
      for (int stat = -1; stat <= SWEEP_STAT_LAST; ++stat) {
        table_equal = table_equal && hooked(&table, fatigue, stat) == reference(&table, fatigue, stat);
      }
    }
    Expect((owner & memo::POINTER_MASK) == reinterpret_cast<uintptr_t>(&other) && table_equal
               && memo::state.owner.load() == owner,
           "another table than the adopted one, the other way round: the game's answers, the owner kept");
  }
  {
    // A free in the middle of a fill, and a new table at the same address: the fill's answer is the old table's and
    // must never be handed out for the new one.
    Expect(adopt_and_fill(&first), "free during a fill: a table adopted and filled");
    memo::TablesFreeEntry(nullptr);
    first.Fill(&table);
    swapped_table = &table;
    swapped_content = &second;
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(&FreeDuringLookup);
    const void* old_answer = reference(&table, 3, 24);
    const bool answered_old = hooked(&table, 3, 24) == old_answer;
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(game_lookup);
    Expect(answered_old && reference(&table, 3, 24) != old_answer && sweep_equal() && hits_without_lookup(),
           "free during a fill: the walk's own answer comes back, and the new table at the same address gets its own "
           "answers (the late fill's tag is the ended generation's)");
  }
  {
    // The generation wraps after 0xffff frees: the slots must be empty all the same.
    Expect(adopt_and_fill(&first), "wrap: a table adopted and filled");
    const uint64_t owner = memo::state.owner.load();
    for (uint64_t frees = 0; frees < memo::LAST_GENERATION; ++frees) {
      memo::TablesFreeEntry(nullptr);
    }
    Expect(memo::state.owner.load() == (owner & ~memo::POINTER_MASK), "wrap: 0xffff frees later the same generation");
    second.Fill(&table);
    Expect(sweep_equal() && hits_without_lookup(), "wrap: a new table at the same address gets its own answers");
  }
  {
    // A free while the gate is clear still ends the generation.
    Expect(adopt_and_fill(&first), "gate: a table adopted and filled");
    memo::state.on.store(false);
    memo::TablesFreeEntry(nullptr);
    second.Fill(&table);
    memo::state.on.store(true);
    Expect(sweep_equal() && hits_without_lookup(),
           "gate: after a free with the gate clear, a new table at the same address gets its own answers");
    // With the gate clear: the game's answers, nothing adopted, nothing stored.
    memo::TablesFreeEntry(nullptr);
    memo::state.on.store(false);
    const uint64_t owner = memo::state.owner.load();
    Expect(sweep_equal() && memo::state.owner.load() == owner && (owner & memo::POINTER_MASK) == 0
               && std::ranges::all_of(memo::state.slots, [](const auto& slot) { return slot.load() == 0; }),
           "gate: clear, every lookup is the game's, no table adopted, the slots stay empty");
    memo::state.on.store(true);
  }
  {
    // Words that do not fit beside a generation.
    memo::TablesFreeEntry(nullptr);
    first.Fill(&table);
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(&WideLookup);
    const bool wide_returned = reinterpret_cast<uintptr_t>(hooked(&table, 1, 9)) == WIDE_ANSWER
                               && reinterpret_cast<uintptr_t>(hooked(&table, 1, 9)) == WIDE_ANSWER;
    Expect(wide_returned && memo::state.slots[(9 * memo::FATIGUE_COUNT) + 1].load() == 0,
           "48 bits: an answer above them comes back and is not stored");
    memo::TablesFreeEntry(nullptr);
    const uint64_t owner = memo::state.owner.load();
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(&PoisonLookup);
    // Bits on both sides of bit 48: adopted, it would change the owner word whatever the generation is.
    const void* high_table = reinterpret_cast<const void*>((uintptr_t{1} << memo::POINTER_BITS) | 0x1000);
    Expect(reinterpret_cast<uintptr_t>(hooked(high_table, 1, 9)) == POISON && memo::state.owner.load() == owner,
           "48 bits: a table above them is never adopted, its lookups pass through");
    memo::state.originals[memo::ENTRY_LOOKUP] = reinterpret_cast<void*>(game_lookup);
  }
  {
    // Keys past the slots write nothing: what lies behind the slot array (the owner, the originals, the gate) stays.
    Expect(adopt_and_fill(&first), "bounds: a table adopted and filled");
    const auto tail_before = state_tail();
    bool passed_through = true;
    for (uint32_t stat = memo::STAT_COUNT; stat < 2 * memo::STAT_COUNT; ++stat) {
      for (uint32_t fatigue = 0; fatigue < 2 * memo::FATIGUE_COUNT; ++fatigue) {
        passed_through = passed_through && hooked(&table, fatigue, stat) == reference(&table, fatigue, stat);
      }
    }
    Expect(passed_through && state_tail() == tail_before,
           "bounds: stats 32..63 at fatigue 0..15 pass through and change nothing behind the slot array");
  }

  std::printf("  a lost adoption\n");
  {
    void* const rival_adopter = AddVectoredExceptionHandler(1, &RivalAdopter);
    first.Fill(&table);
    second.Fill(&other);
    const std::atomic<uint64_t>& slot = memo::state.slots[(24 * memo::FATIGUE_COUNT) + 3];
    // A new generation without a table, then one lookup of `table` whose load of the owner word is followed by the
    // rival's adoption of `rival`.
    const auto lookup_behind_rival = [&](const Table* rival) {
      memo::TablesFreeEntry(nullptr);
      owner_traps = 0;
      rival_owner = memo::state.owner.load() | reinterpret_cast<uintptr_t>(rival);
      RaiseException(ARM_OWNER_TRAP, 0, 0, nullptr);
      return hooked(&table, 3, 24);
    };
    const void* passed_answer = lookup_behind_rival(&other);
    Expect(owner_traps == 2,
           "a lost adoption: the breakpoint on the owner word trapped behind the handler's load, and once more on the "
           "rival's store");
    Expect(passed_answer == reference(&table, 3, 24) && memo::state.owner.load() == rival_owner && slot.load() == 0,
           "a lost adoption, the rival another table: the game's answer, the rival's table stays the owner, nothing "
           "stored");
    const void* filled_answer = lookup_behind_rival(&table);
    Expect(owner_traps == 2 && filled_answer == reference(&table, 3, 24) && memo::state.owner.load() == rival_owner
               && slot.load() == ((rival_owner & ~memo::POINTER_MASK) | reinterpret_cast<uintptr_t>(filled_answer)),
           "a lost adoption, the rival the same table: the lookup goes on as a fill under the rival's word");
    RemoveVectoredExceptionHandler(rival_adopter);
  }

  std::printf("  threads\n");
  {
    memo::TablesFreeEntry(nullptr);
    first.Fill(&table);
    std::atomic<uint64_t> differences = 0;
    std::vector<std::thread> threads;
    for (uint32_t thread = 0; thread < 8; ++thread) {
      threads.emplace_back([&, thread] {
        std::mt19937 keys(thread);
        uint64_t differing = 0;
        for (int lookup = 0; lookup < 1000000; ++lookup) {
          const uint32_t key = keys();
          const uint32_t fatigue = key % 10;
          const uint32_t stat = (key >> 8) % 36;
          differing += hooked(&table, fatigue, stat) != reference(&table, fatigue, stat);
        }
        differences += differing;
      });
    }
    for (std::thread& thread : threads) {
      thread.join();
    }
    Expect(differences.load() == 0 && hits_without_lookup(),
           "threads: 8 x 10^6 random lookups on one table, no difference from the game's lookup");
  }

  // The install through the built DLL: copies under dll_cases\<case>\ (each its own module and globals), on the image
  // as mapped. Only the game code row is installed; FatigueMemo is 1 unless a case says otherwise.
  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\dll_cases";
  const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
  CreateDirectoryW(cases_dir.c_str(), nullptr);
  const auto write_ini = [&](const wchar_t* memo_key, bool stubs_wanted) {
    DeleteFileW(ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
    for (uint32_t row = 0; row < ROW_COUNT; ++row) {
      if (row == ROW_GAME_CODE) continue;
      WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
    }
    if (memo_key != nullptr) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, memo_key, ini_path.c_str());
    }
    if (!stubs_wanted) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, L"0", ini_path.c_str());
    }
  };
  // The game's free behind its first three pushes, for the cases that call it: count the call, take the pushes off,
  // return. mov rax, &free_calls; inc dword ptr [rax]; pop r14; pop r15; pop rbp; ret
  const auto write_free_tail = [&] {
    uint8_t* tail = at(TABLES_FREE + memo::ENTRY_BYTES);
    const int* counter = &free_calls;
    tail[0] = 0x48;
    tail[1] = 0xb8;
    std::memcpy(tail + 2, &counter, sizeof(counter));
    constexpr std::array<uint8_t, 8> REST = {0xff, 0x00, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3};
    std::memcpy(tail + 10, REST.data(), REST.size());
  };
  const auto game_free = reinterpret_cast<memo::TablesFreeFn>(uintptr_t{TABLES_FREE});
  // The image as mapped but for one bit of the byte at `changed` (0: none) and at each of `also_changed`, one DLL copy
  // loaded, the log emptied; the copy and its init's result (-1: not loaded).
  std::vector<uintptr_t> also_changed;
  const auto init_case = [&](const wchar_t* folder, uintptr_t changed) {
    restore_image();
    write_free_tail();
    if (changed != 0) {
      *at(changed) ^= 1;
    }
    for (const uintptr_t address : also_changed) {
      *at(address) ^= 1;
    }
    const std::wstring directory = cases_dir + L"\\" + folder;
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::wstring target = directory + L"\\" + MODULE_NAME;
    Expect(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
    const Plugin plugin = LoadPlugin(target.c_str());
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    return std::pair{plugin, ((plugin.init != nullptr) ? plugin.init(&api) : -1)};
  };
  const auto lines_with = [](std::string_view text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines,
                                 [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  // The log's site lines and rows line: what the rest of the init did.
  const auto row_lines = [] {
    const std::shared_lock lock(log_mutex);
    std::vector<std::string> lines;
    for (const std::string& line : log_lines) {
      if (line.starts_with("renodx_attila64: site ") || line.starts_with("renodx_attila64: rows: ")) {
        lines.push_back(line);
      }
    }
    return lines;
  };
  const auto holds_game_bytes = [&](memo::EntryLabel entry) {
    return std::memcmp(at(memo::ENTRY_SITES[entry].address), memo::ENTRY_SITES[entry].bytes.data(), memo::ENTRY_BYTES)
           == 0;
  };
  const auto rows_are = [](const Plugin& plugin, uint32_t applied, uint32_t refused) {
    return plugin.block != nullptr && plugin.block->rows_applied == applied
           && (plugin.block->rows_refused & GAME_CODE) == refused && plugin.block->rows_changed.load() == 0;
  };
  // Lookups through the lookup's entry as the case left it, on `content`: the game's answers.
  const auto entry_equal = [&](TableContent* content) {
    content->Fill(&table);
    bool equal = true;
    for (int pass = 0; pass < 2; ++pass) {
      for (int fatigue = -1; fatigue <= SWEEP_FATIGUE_LAST; ++fatigue) {
        for (int stat = -1; stat <= SWEEP_STAT_LAST; ++stat) {
          equal = equal && hooked(&table, fatigue, stat) == reference(&table, fatigue, stat);
        }
      }
    }
    return equal;
  };
  // The game's start, twice (false: the DLL has no such export).
  const auto start_game = [&](const Plugin& plugin) {
    if (plugin.game_started == nullptr) return false;
    plugin.game_started(&api);
    plugin.game_started(&api);
    return true;
  };
  constexpr std::string_view ON_LINE = "renodx_attila64: fatigue memo: on (0x1e79490, 0x265bad0; block ";
  constexpr std::string_view TABLE_LINE = "renodx_attila64: fatigue memo: table set (";
  const auto off_line = [&](const char* why) {
    return lines_with(std::string("renodx_attila64: fatigue memo: off (") + why + ")") == 1
           && lines_with("fatigue memo: ") == 1;
  };

  std::printf("  install: off by its key 0, on with any other number and without the key\n");
  std::vector<std::string> lines_without;
  int requests_ahead = 0;
  int hooks_ahead = 0;
  {
    write_ini(L"0", true);
    // How many requests for the loader's page, and how many hook calls, this whole init makes without the memo: the
    // fake shifts each mask once a call, and a bit this high refuses none of them. The memo's own come right behind
    // them only while its step is the init's last taker, so the cases below that refuse "the next request" also
    // hold that order (the second guard beside build.ps1's memo-last-taker).
    failing_code_calls = uint64_t{1} << 63;
    failing_hook_calls = uint64_t{1} << 63;
    const auto [plugin, result] = init_case(L"memo_key_0", 0);
    requests_ahead = std::countl_zero(failing_code_calls);
    hooks_ahead = std::countl_zero(failing_hook_calls);
    failing_code_calls = 0;
    failing_hook_calls = 0;
    lines_without = row_lines();
    Expect(requests_ahead > 0 && requests_ahead < 30 && hooks_ahead < 30,
           "the requests for the loader's page and the hook calls ahead of the memo's are counted");
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && start_game(plugin) && off_line("FatigueMemo 0")
               && holds_game_bytes(memo::ENTRY_TABLES_FREE) && holds_game_bytes(memo::ENTRY_LOOKUP),
           "install: FatigueMemo 0: the memo is off, both sites the game's, nothing at the game's start");
  }
  {
    write_ini(L"1", true);
    const auto [plugin, result] = init_case(L"memo_on", 0);
    char thread_words[48];
    std::snprintf(thread_words, sizeof(thread_words), " records; thread %lu)", GetCurrentThreadId());
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && lines_with(ON_LINE) == 1
               && lines_with("fatigue memo: ") == 1
               && lines_with("; handler ") == 1 && lines_with(" B left)") == 1 && *at(TABLES_FREE) == 0xe9
               && *at(LOOKUP) == 0xe9 && row_lines() == lines_without,
           "install: both hooks in, the on line, the rows and every site's line as without the memo");
    Expect(lines_with(TABLE_LINE) == 0 && entry_equal(&first) && lines_with(TABLE_LINE) == 1
               && lines_with(std::string(TABLE_LINE) + std::to_string(first.records.size()) + thread_words) == 1,
           "install: lookups through the hooked entry are the game's, the first one's line names the table's records");
    const int calls_before = free_calls;
    game_free(nullptr);
    Expect(free_calls == calls_before + 1 && entry_equal(&second) && lines_with(TABLE_LINE) == 1,
           "install: the free through its hooked entry reaches the game's free once; a new table at the same address "
           "gets its own answers and no second line");
    Expect(start_game(plugin) && rows_are(plugin, GAME_CODE, 0) && lines_with("fatigue memo: ") == 2
               && entry_equal(&second),
           "game start: both sites and the held code unchanged, no line");
  }
  {
    // No key: FATIGUE_MEMO_DEFAULT, the memo on.
    write_ini(nullptr, true);
    const auto [plugin, result] = init_case(L"memo_no_key", 0);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && lines_with(ON_LINE) == 1
               && lines_with("fatigue memo: ") == 1 && *at(TABLES_FREE) == 0xe9 && *at(LOOKUP) == 0xe9
               && row_lines() == lines_without,
           "install: without its key the memo is on, both hooks in, the rows and every site's line as without the "
           "memo");
  }
  std::printf("  install: the ways out\n");
  {
    write_ini(L"1", false);
    const auto [plugin, result] = init_case(L"memo_stubs_off", 0);
    Expect(result == 0 && off_line("FasterGameCpuCode 0") && holds_game_bytes(memo::ENTRY_TABLES_FREE)
               && holds_game_bytes(memo::ENTRY_LOOKUP),
           "install: with the game code row's value key 0 the memo is off");
  }
  {
    // The row out by its own switch (a changed byte of one of its sites may take out only that site's group).
    write_ini(L"1", true);
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_GAME_CODE], L"0", ini_path.c_str());
    const auto [plugin, result] = init_case(L"memo_row_out", 0);
    Expect(result == 0 && rows_are(plugin, 0, GAME_CODE) && start_game(plugin) && off_line("game code row not applied")
               && holds_game_bytes(memo::ENTRY_TABLES_FREE) && holds_game_bytes(memo::ENTRY_LOOKUP),
           "install: the game code row out: one off line, no hook, nothing at the game's start");
  }
  write_ini(L"1", true);
  {
    // The row tried and refused whole: one bit of every one of its sites changed, so each of its sites is refused
    // (one site's change alone may take out only that site's group). The memo reads the applied rows after the
    // init's refusals are taken off them.
    for (const Site& site : SITES) {
      if (site.row == ROW_GAME_CODE) {
        also_changed.push_back(site.address);
      }
    }
    const auto [plugin, result] = init_case(L"memo_row_refused", 0);
    also_changed.clear();
    Expect(result == 0 && plugin.block != nullptr && (plugin.block->rows_tried & GAME_CODE) != 0
               && rows_are(plugin, 0, GAME_CODE) && start_game(plugin) && off_line("game code row not applied")
               && holds_game_bytes(memo::ENTRY_TABLES_FREE) && holds_game_bytes(memo::ENTRY_LOOKUP),
           "install: the game code row refused whole: one off line, no hook, nothing at the game's start");
  }
  // One changed byte of the memo's code before the init: off with the first address that differs, no hook, the row in.
  const auto differs_case = [&](const wchar_t* folder, uintptr_t changed, const char* why) {
    const auto [plugin, result] = init_case(folder, changed);
    *at(changed) ^= 1;
    return result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line(why) && holds_game_bytes(memo::ENTRY_TABLES_FREE)
           && holds_game_bytes(memo::ENTRY_LOOKUP) && row_lines() == lines_without;
  };
  Expect(differs_case(L"memo_lookup_site", LOOKUP + 1, "game code differs at 0x1e79490"),
         "install: a changed byte of the lookup's site: off, no hook on either site");
  Expect(differs_case(L"memo_free_site", TABLES_FREE + 2, "game code differs at 0x265bad0"),
         "install: a changed byte of the free's site: off, no hook on either site");
  Expect(differs_case(L"memo_lookup_loop", 0x1e794b3, "game code differs at 0x1e79495"),
         "install: a changed byte of the lookup's loop: off, no hook on either site");
  Expect(differs_case(L"memo_publish_const", memo::HELD_CODE[1].lo + 5, "game code differs at 0x26f93b0"),
         "install: a changed byte of the first publish store: off, no hook on either site");
  Expect(differs_case(L"memo_publish", memo::HELD_CODE[2].lo + 5, "game code differs at 0x26f94d0"),
         "install: a changed byte of a publish store: off, no hook on either site");
  Expect(differs_case(L"memo_free_block", memo::HELD_CODE[3].hi - 1, "game code differs at 0x265ec23"),
         "install: a changed byte of the free block: off, no hook on either site");
  {
    // The loader's page: the free's hook is the first request behind the ones counted above.
    failing_code_calls = uint64_t{1} << requests_ahead;
    const auto [plugin, result] = init_case(L"memo_no_page", 0);
    failing_code_calls = 0;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line("no hook memory at 0x265bad0")
               && holds_game_bytes(memo::ENTRY_TABLES_FREE) && holds_game_bytes(memo::ENTRY_LOOKUP)
               && row_lines() == lines_without,
           "install: no room left in the loader's page: off, both sites the game's, the row and its sites as without "
           "the memo");
  }
  {
    failing_code_calls = uint64_t{2} << requests_ahead;
    const auto [plugin, result] = init_case(L"memo_one_block", 0);
    failing_code_calls = 0;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line("no hook memory at 0x1e79490")
               && *at(TABLES_FREE) == 0xe9 && holds_game_bytes(memo::ENTRY_LOOKUP) && row_lines() == lines_without,
           "install: room for one hook: the free's is in, the lookup the game's bytes, off");
  }
  {
    failing_hook_calls = uint64_t{1} << hooks_ahead;
    const auto [plugin, result] = init_case(L"memo_free_refused", 0);
    failing_hook_calls = 0;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line("no hook memory at 0x265bad0")
               && holds_game_bytes(memo::ENTRY_TABLES_FREE) && holds_game_bytes(memo::ENTRY_LOOKUP)
               && entry_equal(&first) && lines_with(TABLE_LINE) == 0,
           "install: the loader refuses the free's hook: off, the lookup is never hooked without it");
  }
  {
    failing_hook_calls = uint64_t{2} << hooks_ahead;
    const auto [plugin, result] = init_case(L"memo_lookup_refused", 0);
    failing_hook_calls = 0;
    const int calls_before = free_calls;
    game_free(nullptr);
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line("no hook memory at 0x1e79490")
               && *at(TABLES_FREE) == 0xe9 && holds_game_bytes(memo::ENTRY_LOOKUP) && entry_equal(&first)
               && lines_with(TABLE_LINE) == 0 && free_calls == calls_before + 1,
           "install: the lookup's hook refused after the free's: lookups are the game's, the free's handler still "
           "calls the game's free once");
  }
  {
    // A loader that returns an original and writes nothing.
    lying_hook_calls = uint64_t{1} << hooks_ahead;
    const auto [plugin, result] = init_case(L"memo_free_unwritten", 0);
    lying_hook_calls = 0;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line("bytes differ at 0x265bad0")
               && holds_game_bytes(memo::ENTRY_TABLES_FREE) && holds_game_bytes(memo::ENTRY_LOOKUP),
           "install: the free's hook claimed and not written: off, both sites the game's");
    lying_hook_calls = uint64_t{2} << hooks_ahead;
    const auto [plugin_2, result_2] = init_case(L"memo_lookup_unwritten", 0);
    lying_hook_calls = 0;
    Expect(result_2 == 0 && rows_are(plugin_2, GAME_CODE, 0) && off_line("bytes differ at 0x1e79490")
               && *at(TABLES_FREE) == 0xe9 && holds_game_bytes(memo::ENTRY_LOOKUP) && entry_equal(&first)
               && lines_with(TABLE_LINE) == 0,
           "install: the lookup's hook claimed and not written: off, lookups the game's");
  }
  {
    hook_mode = HOOK_WRITE_FAILS;
    const auto [plugin, result] = init_case(L"memo_write_fails", 0);
    hook_mode = HOOK_NORMAL;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0) && off_line("bytes differ at 0x265bad0")
               && holds_game_bytes(memo::ENTRY_LOOKUP),
           "install: a site changed under the hook: off, the lookup not hooked");
  }
  {
    // A loader whose trampoline comes back through rax: the empty table's answer is then the jump's target.
    api.hook = &RaxHook;
    const auto [plugin, result] = init_case(L"memo_rax_loader", 0);
    api.hook = &FakeHook;
    Expect(result == 0 && rows_are(plugin, GAME_CODE, 0)
               && off_line("the loader's original differs (0000000001E79495 for case 0)")
               && *at(TABLES_FREE) == 0xe9 && holds_game_bytes(memo::ENTRY_LOOKUP) && entry_equal(&first)
               && lines_with(TABLE_LINE) == 0,
           "install: an original that does not answer as the game's lookup: off, the lookup's bytes the game's again, "
           "lookups the game's");
  }
  std::printf("  game start\n");
  // One changed byte after the init: the gate clears at the game's start with one line, no row changes, and the hook
  // passes every call on (no table is adopted: no line).
  const auto start_case = [&](const wchar_t* folder, uintptr_t changed, const char* why) {
    const auto [plugin, result] = init_case(folder, 0);
    if (result != 0 || lines_with(ON_LINE) != 1) return false;
    *at(changed) ^= 1;
    const bool started = start_game(plugin);
    *at(changed) ^= 1;
    return started && rows_are(plugin, GAME_CODE, 0)
           && lines_with(std::string("renodx_attila64: fatigue memo: off at game start (") + why + ")") == 1
           && lines_with("fatigue memo: ") == 2 && entry_equal(&first) && lines_with(TABLE_LINE) == 0;
  };
  Expect(start_case(L"memo_start_free_block", memo::HELD_CODE[3].lo + 2, "game code differs at 0x265ec23"),
         "game start: a changed byte of the free block clears the gate, one line, no row changed");
  Expect(start_case(L"memo_start_lookup_site", LOOKUP + 4, "game code differs at 0x1e79490"),
         "game start: the lookup's site changed clears the gate, one line, no row changed");
  Expect(start_case(L"memo_start_free_site", TABLES_FREE + 4, "game code differs at 0x265bad0"),
         "game start: the free's site changed clears the gate, one line, no row changed");
  DeleteFileW(ini_path.c_str());

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
