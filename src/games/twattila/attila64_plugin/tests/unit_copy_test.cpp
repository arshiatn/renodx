/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unit copy row's two hooks as shipped (hooks.hpp ListWarmEntry and RigidWriteEntry with CopyRecords) on fake
// write tasks: the ring bytes against a transcription of the game's own loop (32-bit products, its loads made again on
// every pass), what is written outside a task's records (nothing: the ring lies in a reservation without access, with
// only the pages a case writes committed, once ending at the records' end and once starting at their start), which
// memory is read, the tasks that are passed on to the game's execute, the look-ahead prefetch, and the test key's
// checked tasks. The fakes' layout is the game's numbers written again as literals, so a changed constant of hooks.hpp
// fails here. Built without the optimizer and with it (build.ps1), as list_warm_test is.
// unit_copy_test.exe; exit code = failures (a load or store through a page without access ends the test at once).

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../../prefetch.hpp"

namespace twattila {

// Every address the hooks prefetch, in order (reset before each call of a hook).
static std::array<uintptr_t, 256> recorded_lines = {};
static std::atomic<size_t> recorded_count = 0;
static void RecordLine(const void* address) noexcept {
  const size_t place = recorded_count.fetch_add(1);
  if (place < recorded_lines.size()) {
    recorded_lines[place] = reinterpret_cast<uintptr_t>(address);
  }
  // The top line of the address space is only recorded (the wrap case): no instruction is run on it.
  if (reinterpret_cast<uintptr_t>(address) < UINTPTR_MAX - 63) {
    PrefetchRead(address);
  }
}

}  // namespace twattila

// The test's one seam, as list_warm_test's: the hooks' source below is the shipped one, only the name they call for a
// prefetch is redirected to the recorder.
#define PrefetchRead RecordLine
#include "../hooks.hpp"
#undef PrefetchRead
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

template <typename T>
T Load(const uint8_t* base, size_t offset) {
  T value;
  std::memcpy(&value, base + offset, sizeof(value));
  return value;
}

// The game's two write loops, transcribed from its code (0x354ca10 and 0x354cfe0): every field is loaded again on
// every pass, the product is 32 bits wide and zero-extended, the copy takes the target's size.
void GameLoop(const uint8_t* task, bool soldier) {
  uint32_t index = Load<uint32_t>(task, 0x30);
  if (index == Load<uint32_t>(task, 0x34)) return;
  const auto* body = Load<const uint8_t*>(task, 0x40);
  do {
    const auto* target = Load<const uint8_t*>(body, 0x0);
    const uint8_t* source = nullptr;
    uint32_t ring_index = index;
    if (soldier) {
      const auto* list = Load<const uint8_t*>(body, 0x8);
      source = Load<const uint8_t* const*>(list, 0x8)[index] + 0x88;
      ring_index = index - Load<uint32_t>(body, 0x10);
    } else {
      source = Load<const uint8_t* const*>(target, 0xd0)[index];
    }
    const uint32_t size = Load<uint32_t>(target, 0x74);
    const uint32_t product = ring_index * size;
    std::memcpy(Load<uint8_t*>(target, 0x78) + product, source, size);
    ++index;
  } while (index != Load<uint32_t>(task, 0x34));
}

// The game's two executes: what each got, a result of its own, and (the checked tasks) the game's own write, with one
// byte of it changed on request.
const auto WRITE_RESULT = reinterpret_cast<void*>(uintptr_t{0x5eed1e55});
struct WriteCalls {
  uint32_t calls = 0;
  const void* task = nullptr;
};
std::array<WriteCalls, 2> write_calls;  // rigid, soldier
bool originals_write = false;
uint8_t* changed_byte = nullptr;
void* GameWrite(void* task, bool soldier) noexcept {
  write_calls[soldier ? 1 : 0] = {.calls = write_calls[soldier ? 1 : 0].calls + 1, .task = task};
  if (originals_write) {
    GameLoop(static_cast<const uint8_t*>(task), soldier);
  }
  if (changed_byte != nullptr) {
    *changed_byte ^= 1;
  }
  return WRITE_RESULT;
}
ATTILA64_GAME_CALL void* SoldierWrite(void* task) noexcept { return GameWrite(task, true); }
ATTILA64_GAME_CALL void* RigidWrite(void* task) noexcept { return GameWrite(task, false); }

// Every other site's original: no case may reach it.
uint32_t wrong_original_calls = 0;
ATTILA64_GAME_CALL void* WrongOriginal(void*) noexcept {
  ++wrong_original_calls;
  return nullptr;
}

constexpr size_t PAGE_BYTES = 0x1000;
constexpr uint8_t RING_FILL = 0xee;
// The sources: one per slot of the arena, at an odd offset of its own inside the slot; every arena byte differs from
// its neighbours, so a copy from a wrong offset or of a wrong length shows.
constexpr size_t SLOT_BYTES = 0x200;
constexpr size_t SLOTS = 32;
alignas(64) std::array<uint8_t, SLOTS * SLOT_BYTES> arena = {};
// The ring's reservation: 2^31 bytes and a page below the ring, 2^32 and two pages above it. A product taken in 64
// bits, or in 32 bits and sign-extended, lands where nothing is committed.
constexpr size_t RING_BELOW = (size_t{1} << 31) + PAGE_BYTES;
constexpr size_t RING_ABOVE = (size_t{1} << 32) + (2 * PAGE_BYTES);
// The pointer arrays' reservation: an entry for every index up to 2^24 (the rigid task's wrap cases; its first ring
// index is always 0), with only the pages of a case's range committed.
constexpr size_t POINTERS_BYTES = ((size_t{1} << 24) + 1) * sizeof(void*) + (2 * PAGE_BYTES);

// One task of a case: which hook, its range, the soldier task's first ring index and the target's record size.
struct CopyTask {
  bool soldier = false;
  uint32_t first = 0;
  uint32_t end = 0;
  uint32_t first_ring_index = 0;
  uint32_t record_bytes = 0;
};
// What a hook's call left behind.
struct Outcome {
  const void* result = nullptr;
  uint32_t own_calls = 0;        // of the hook's own original, with the task
  uint32_t other_calls = 0;      // of any other original
  bool ring_as_game = false;     // the committed ring pages equal the game's loop's
  bool ring_untouched = false;   // they still hold the fill
  bool sources_unchanged = false;
};

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using twattila::recorded_count;
  using twattila::recorded_lines;
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  // Unbuffered: a fault ends the test at once, and the lines of the cases before it must be out by then.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals.fill(reinterpret_cast<void*>(&WrongOriginal));
  originals[LABEL_LIST_WARM_ENTRY] = reinterpret_cast<void*>(&SoldierWrite);
  originals[LABEL_RIGID_WRITE_ENTRY] = reinterpret_cast<void*>(&RigidWrite);

  Expect(ROW_UNIT_COPY == 22 && ROW_COUNT == 23 && std::wstring_view(ROW_INI_KEYS[ROW_UNIT_COPY]) == L"UnitCopy"
             && SITES[LABEL_RIGID_WRITE_ENTRY].row == ROW_UNIT_COPY && SITES[LABEL_RIGID_WRITE_ENTRY].address == 0x354cfe0
             && SITES[LABEL_RIGID_WRITE_ENTRY].length == 5 && SITES[LABEL_RIGID_WRITE_ENTRY].kind == SITE_HOOK
             && std::wstring_view(INI_UNIT_COPY) == L"UnitCopy" && UNIT_COPY_DEFAULT == 0
             && std::wstring_view(INI_UNIT_COPY_CHECK) == L"UnitCopyCheck" && UNIT_COPY_CHECK_MAX == 65536,
         "the unit copy row's number, keys, default and site");
  Expect(!unit_copy.live.load() && !unit_copy.start_pending.load() && unit_copy.checks_left.load() == 0,
         "the unit copy is not live, not pending and checks nothing before an init says so");

  auto* const no_access = static_cast<uint8_t*>(VirtualAlloc(nullptr, PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  auto* const ring_reservation =
      static_cast<uint8_t*>(VirtualAlloc(nullptr, RING_BELOW + RING_ABOVE, MEM_RESERVE, PAGE_NOACCESS));
  auto* const pointers = static_cast<uint8_t*>(VirtualAlloc(nullptr, POINTERS_BYTES, MEM_RESERVE, PAGE_NOACCESS));
  if (no_access == nullptr || ring_reservation == nullptr || pointers == nullptr) {
    std::printf("FAIL: no address space for the ring's and the pointer arrays' reservations\n");
    return 1;
  }
  for (size_t place = 0; place < arena.size(); ++place) {
    arena[place] = static_cast<uint8_t>((place * 2654435761u) >> 11);
  }
  const std::array<uint8_t, SLOTS * SLOT_BYTES> arena_before = arena;

  // The fake task, body, list and target at the game's offsets: the range at task +0x30 / +0x34, the body at task
  // +0x40; the target at body +0x0, the soldier task's list at body +0x8 (its items at list +0x8) and first ring index
  // at body +0x10; the record size at target +0x74, the ring at target +0x78, the rigid task's records at target
  // +0xd0. Every pointer the task at hand does not follow (task +0x38, list +0x0; the rigid task's body +0x8; the
  // soldier task's target +0xd0) is a decoy without access, and the rigid task's body +0x10 holds a number that is not
  // its first ring index.
  alignas(8) std::array<uint8_t, 0x48> task = {};
  alignas(8) std::array<uint8_t, 0x18> body = {};
  alignas(8) std::array<uint8_t, 0x10> list = {};
  alignas(8) std::array<uint8_t, 0xd8> target = {};
  const auto store = [](uint8_t* base, size_t offset, auto value) { std::memcpy(base + offset, &value, sizeof(value)); };
  // Where the sources of the last task lie, by index - first.
  std::vector<uintptr_t> sources;
  struct Pages {
    uint8_t* start = nullptr;
    size_t bytes = 0;
  };
  // The pages that hold [from, from + bytes), committed (one page for no bytes).
  const auto commit = [](uint8_t* from, size_t bytes) {
    const auto first_page = reinterpret_cast<uintptr_t>(from) & ~uintptr_t{PAGE_BYTES - 1};
    const uintptr_t end_page =
        (reinterpret_cast<uintptr_t>(from) + std::max<size_t>(bytes, 1) + PAGE_BYTES - 1) & ~uintptr_t{PAGE_BYTES - 1};
    const Pages pages = {.start = reinterpret_cast<uint8_t*>(first_page), .bytes = end_page - first_page};
    if (VirtualAlloc(pages.start, pages.bytes, MEM_COMMIT, PAGE_READWRITE) == nullptr) {
      std::printf("FAIL: no memory for a case's pages\n");
      std::exit(1);
    }
    return pages;
  };
  // The fakes of `copy`: its sources in the arena (all in slot 0 with `one_source`), their pointer array ending right
  // before a page without access (entry `end` is the first that cannot be read), and the ring placed so that the
  // records' bytes end at a page's end (`end_aligned`) or start at a page's start, with no other page of the ring's
  // reservation committed. Returns the ring's committed pages and its first written byte.
  struct Placed {
    Pages ring;
    Pages pointer_pages;
    uint8_t* first_record = nullptr;
    size_t record_span = 0;
  };
  const auto place = [&](const CopyTask& copy, bool end_aligned, bool one_source) {
    const uint32_t count = copy.end - copy.first;
    const size_t array_shift = (PAGE_BYTES - ((size_t{copy.end} * sizeof(void*)) % PAGE_BYTES)) % PAGE_BYTES;
    auto* const array = reinterpret_cast<uintptr_t*>(pointers + array_shift);
    Placed placed;
    placed.pointer_pages = commit(reinterpret_cast<uint8_t*>(array + copy.first), size_t{count} * sizeof(void*));
    sources.assign(count, 0);
    for (uint32_t index = 0; index < count; ++index) {
      const size_t slot = (one_source ? 0 : index);
      const uintptr_t source = reinterpret_cast<uintptr_t>(arena.data()) + (slot * SLOT_BYTES) + 1 + (2 * (slot % 7));
      sources[index] = source + (copy.soldier ? 0x88 : 0);
      array[copy.first + index] = source;
    }
    const uint32_t first_offset = (copy.first - copy.first_ring_index) * copy.record_bytes;
    placed.record_span = size_t{count} * copy.record_bytes;
    const size_t aligned_offset = size_t{first_offset} + (end_aligned ? placed.record_span : 0);
    uint8_t* const ring =
        ring_reservation + RING_BELOW + ((PAGE_BYTES - (aligned_offset % PAGE_BYTES)) % PAGE_BYTES);
    placed.first_record = ring + first_offset;
    placed.ring = commit(placed.first_record, placed.record_span);
    const void* const decoy = no_access;
    store(task.data(), 0x30, copy.first);
    store(task.data(), 0x34, copy.end);
    store(task.data(), 0x38, decoy);
    store(task.data(), 0x40, static_cast<const void*>(body.data()));
    store(body.data(), 0x0, static_cast<const void*>(target.data()));
    store(body.data(), 0x8, (copy.soldier ? static_cast<const void*>(list.data()) : decoy));
    store(body.data(), 0x10, uint64_t{copy.soldier ? copy.first_ring_index : 7});
    store(list.data(), 0x0, decoy);
    store(list.data(), 0x8, static_cast<const void*>(array));
    store(target.data(), 0x74, copy.record_bytes);
    store(target.data(), 0x78, ring);
    store(target.data(), 0xd0, (copy.soldier ? decoy : static_cast<const void*>(array)));
    return placed;
  };
  const auto release = [](const Placed& placed) {
    VirtualFree(placed.ring.start, placed.ring.bytes, MEM_DECOMMIT);
    VirtualFree(placed.pointer_pages.start, placed.pointer_pages.bytes, MEM_DECOMMIT);
  };
  const auto call_hook = [&](bool soldier) {
    return (soldier ? ListWarmEntry(task.data()) : RigidWriteEntry(task.data()));
  };
  // One task through its hook: the game's loop first, for the bytes the ring must hold; then the ring filled again,
  // the hook, and what it left. `change` flips one bit of the last record's last byte behind the game's execute.
  const auto run = [&](const CopyTask& copy, bool end_aligned, bool one_source = false, bool change = false) {
    const Placed placed = place(copy, end_aligned, one_source);
    std::memset(placed.ring.start, RING_FILL, placed.ring.bytes);
    GameLoop(task.data(), copy.soldier);
    const std::vector<uint8_t> as_game(placed.ring.start, placed.ring.start + placed.ring.bytes);
    std::memset(placed.ring.start, RING_FILL, placed.ring.bytes);
    recorded_count = 0;
    write_calls = {};
    wrong_original_calls = 0;
    changed_byte = (change ? placed.first_record + placed.record_span - 1 : nullptr);
    Outcome outcome;
    outcome.result = call_hook(copy.soldier);
    changed_byte = nullptr;
    outcome.own_calls = (write_calls[copy.soldier ? 1 : 0].task == task.data()) ? write_calls[copy.soldier ? 1 : 0].calls : 0;
    outcome.other_calls = write_calls[copy.soldier ? 0 : 1].calls + wrong_original_calls;
    outcome.ring_as_game = std::memcmp(placed.ring.start, as_game.data(), as_game.size()) == 0;
    outcome.ring_untouched = std::ranges::all_of(std::span(placed.ring.start, placed.ring.bytes),
                                                 [](uint8_t byte) { return byte == RING_FILL; });
    outcome.sources_unchanged = (arena == arena_before);
    release(placed);
    return outcome;
  };
  // A live, unchecked task: the ring as the game's loop leaves it, null back, no original called.
  const auto copied = [](const Outcome& outcome) {
    return outcome.result == nullptr && outcome.own_calls == 0 && outcome.other_calls == 0 && outcome.ring_as_game
           && outcome.sources_unchanged;
  };
  // A task passed on: the hook's own original once with the task, its result back, the ring not written by us.
  const auto passed_on = [](const Outcome& outcome) {
    return outcome.result == WRITE_RESULT && outcome.own_calls == 1 && outcome.other_calls == 0
           && outcome.ring_untouched && outcome.sources_unchanged;
  };
  // A checked task: the game's execute once (it wrote the ring), its result back.
  const auto checked = [](const Outcome& outcome) {
    return outcome.result == WRITE_RESULT && outcome.own_calls == 1 && outcome.other_calls == 0 && outcome.ring_as_game
           && outcome.sources_unchanged;
  };
  const auto set_unit_copy = [](bool live, int32_t checks) {
    unit_copy.live.store(live);
    unit_copy.checks_left.store(checks);
    const std::unique_lock lock(unit_copy_check.mutex);
    unit_copy_check.tally = {};
    unit_copy_check.wanted = static_cast<uint32_t>(checks);
  };
  const auto lines_with = [](const char* text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines,
                                 [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  // Each case's name before it runs: a case that faults is named by the last line.
  const auto begin_case = [](const char* name) {
    std::printf("  case %s\n", name);
    std::fflush(stdout);
  };
  constexpr std::array<bool, 2> LAYOUTS = {true, false};  // the records end at a page's end; start at a page's start

  begin_case("C6");
  // C6 not live (first, so that the ring line cannot have come yet): both tasks are passed on, the ring is not written.
  for (const bool end_aligned : LAYOUTS) {
    set_unit_copy(false, 0);
    Expect(passed_on(run({.soldier = true, .first = 3, .end = 11, .first_ring_index = 2, .record_bytes = 120}, end_aligned))
               && passed_on(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 112}, end_aligned)),
           "C6: while the unit copy is not live both tasks are passed on to the game's execute, nothing written");
  }
  Expect(lines_with("unit copy: ") == 0, "C6: no unit copy line while it is not live");

  begin_case("C1");
  // C1 soldier range [3, 11) with the first ring index 2 (not 0 and not the range's first).
  for (const bool end_aligned : LAYOUTS) {
    set_unit_copy(true, 0);
    list_warm_prefetches = true;
    Expect(copied(run({.soldier = true, .first = 3, .end = 11, .first_ring_index = 2, .record_bytes = 120}, end_aligned)),
           "C1: the soldier task's ring bytes are the game's loop's, nothing else written or read, null back, the game's "
           "execute not called");
  }
  begin_case("C1b");
  // C1b the same with the list warm's value key 0: the copy does not depend on the warm.
  for (const bool end_aligned : LAYOUTS) {
    list_warm_prefetches = false;
    Expect(copied(run({.soldier = true, .first = 3, .end = 11, .first_ring_index = 2, .record_bytes = 120}, end_aligned)),
           "C1b: with ListWarm 0 the soldier task is copied the same");
  }
  begin_case("C2");
  // C2 rigid range [0, 9); the body's +0x8 is a decoy and its +0x10 a number that is not the first ring index (0).
  for (const bool end_aligned : LAYOUTS) {
    Expect(copied(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 112}, end_aligned))
               && copied(run({.soldier = false, .first = 5, .end = 14, .record_bytes = 112}, end_aligned)),
           "C2: the rigid task's ring bytes are the game's loop's, from the target's records, the first ring index 0");
  }
  begin_case("C3");
  // C3 every record size of the game's types, one that is none of them (the default path) and 0, in both tasks.
  for (const uint32_t record_bytes : {120u, 112u, 108u, 64u, 56u, 28u, 16u, 40u, 0u}) {
    bool as_game = true;
    for (const bool end_aligned : LAYOUTS) {
      as_game = as_game
                && copied(run({.soldier = false, .first = 0, .end = 9, .record_bytes = record_bytes}, end_aligned))
                && copied(run({.soldier = true, .first = 4, .end = 13, .first_ring_index = 1, .record_bytes = record_bytes},
                              end_aligned));
    }
    if (!as_game) {
      std::printf("  C3: size %u differs\n", record_bytes);
    }
    Expect(as_game, "C3: a record size's bytes are the game's loop's in both tasks, nothing written outside them");
  }
  begin_case("C4");
  // C4 empty range, C5 reversed range: the body pointer has no access (nothing of it is read), the task is passed on.
  {
    const auto bodiless = [&](bool soldier, uint32_t first, uint32_t end) {
      store(task.data(), 0x30, first);
      store(task.data(), 0x34, end);
      store(task.data(), 0x40, static_cast<const void*>(no_access));
      write_calls = {};
      wrong_original_calls = 0;
      const void* const result = call_hook(soldier);
      return result == WRITE_RESULT && write_calls[soldier ? 1 : 0].calls == 1
             && write_calls[soldier ? 1 : 0].task == task.data() && write_calls[soldier ? 0 : 1].calls == 0
             && wrong_original_calls == 0;
    };
    list_warm_prefetches = true;
    Expect(bodiless(true, 5, 5) && bodiless(false, 5, 5), "C4: an empty range reads no body and is passed on");
    begin_case("C5");
    Expect(bodiless(true, 6, 2) && bodiless(false, 6, 2), "C5: a reversed range reads no body and is passed on");
  }
  begin_case("C7");
  // C7 the product wraps at 32 bits: (index - first ring index) x size = 2^32 exactly lands on the ring's first byte.
  // The soldier task's first ring index is above its index (the difference wraps too); the rigid task's index is 2^24.
  for (const bool end_aligned : LAYOUTS) {
    Expect(copied(run({.soldier = true, .first = 5, .end = 6, .first_ring_index = 5 - 0x01000000u, .record_bytes = 0x100},
                      end_aligned))
               && copied(run({.soldier = false, .first = 0x01000000, .end = 0x01000001, .record_bytes = 0x100}, end_aligned)),
           "C7: a product of 2^32 is written at the ring's start, as the game's 32-bit multiply");
  }
  begin_case("C7b");
  // C7b the product's top bit: 0x80000100 is added zero-extended.
  for (const bool end_aligned : LAYOUTS) {
    Expect(copied(run({.soldier = true, .first = 5, .end = 6, .first_ring_index = 5 - 0x00800001u, .record_bytes = 0x100},
                      end_aligned))
               && copied(run({.soldier = false, .first = 0x00800001, .end = 0x00800002, .record_bytes = 0x100}, end_aligned)),
           "C7b: a product of 0x80000100 is written that far above the ring's start, zero-extended");
  }
  begin_case("C8");
  // C8 the look-ahead: for each index with more than PREFETCH_RECORDS_AHEAD records left, the lines of the record that
  // far ahead, each once, rising, in index order; no line of a record at or past the range's end. (ListWarm 0, so the
  // soldier task's instance walk records nothing.)
  for (const CopyTask& copy : {CopyTask{.soldier = false, .first = 0, .end = 20, .record_bytes = 112},
                               CopyTask{.soldier = true, .first = 3, .end = 23, .first_ring_index = 2, .record_bytes = 120}}) {
    list_warm_prefetches = false;
    const bool as_game = copied(run(copy, true));
    size_t count = 0;
    bool as_expected = PREFETCH_RECORDS_AHEAD == 8;
    for (uint32_t index = 0; index + 8 < copy.end - copy.first; ++index) {
      const uintptr_t record = sources[index + 8];
      for (uintptr_t line = record - (record % 64); line <= record + copy.record_bytes - 1; line += 64) {
        as_expected = as_expected && count < recorded_count && count < recorded_lines.size() && recorded_lines[count] == line;
        ++count;
      }
    }
    Expect(as_game && as_expected && count == recorded_count && count >= 12 * 2,
           "C8: the record 8 ahead is prefetched line by line, and none at or past the range's end");
  }
  list_warm_prefetches = true;
  begin_case("C12");
  // C12 the line walk itself: 2 lines for 2 bytes across a line's end, none for a range of no bytes at a line's start,
  // and one line for a range in the last line of the address space (a walk by address would wrap and never end; run
  // on a thread of its own and waited for).
  {
    const auto walk = reinterpret_cast<uintptr_t>(arena.data()) + 128;
    recorded_count = 0;
    battle_step::PrefetchLines(walk - 1, 2);
    battle_step::PrefetchLines(walk, 0);
    const bool two_lines = recorded_count == 2 && recorded_lines[0] == walk - 64 && recorded_lines[1] == walk;
    recorded_count = 0;
    std::thread top_walk([] { battle_step::PrefetchLines(UINTPTR_MAX - 31, 16); });
    if (WaitForSingleObject(top_walk.native_handle(), 5000) != WAIT_OBJECT_0) {
      std::printf("FAIL: C12: the walk over the address space's last line does not end\n");
      std::printf("FAIL: %d checks, %d failure(s)\n", checks + 1, failures + 1);
      std::fflush(stdout);
      std::_Exit(failures + 1);  // the thread cannot be joined
    }
    top_walk.join();
    Expect(two_lines && recorded_count == 1 && recorded_lines[0] == UINTPTR_MAX - 63,
           "C12: the line walk counts its lines: 2, 0 and, at the top of the address space, 1");
  }
  begin_case("C10");
  // C10 the test key, count 3: two soldier tasks and a rigid one are checked (the game's execute runs once for each
  // and writes the ring), the fourth is copied without it; one line, after the third.
  {
    set_unit_copy(true, 3);
    originals_write = true;
    const bool first_two =
        checked(run({.soldier = true, .first = 3, .end = 11, .first_ring_index = 2, .record_bytes = 120}, true))
        && checked(run({.soldier = true, .first = 0, .end = 6, .first_ring_index = 0, .record_bytes = 120}, false));
    const bool no_line_yet = lines_with("unit copy: check: ") == 0;
    const bool third = checked(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 112}, true));
    const bool line = lines_with("unit copy: check: ") == 1
                      && Logged("renodx_attila64: unit copy: check: 3 tasks (soldier 2, objects 1), record sizes 120 112, "
                                "0 differ, 2 KB read back in ")
                      && Logged(" ms, 0 unchecked");
    const bool fourth = copied(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 112}, true));
    Expect(first_two && no_line_yet && third && line && fourth && lines_with("unit copy: check: ") == 1
               && unit_copy.live.load(),
           "C10: UnitCopyCheck 3 runs the game's execute under the first three tasks, logs one line with the tasks, "
           "sizes and bytes after the third, and copies the fourth alone");
  }
  begin_case("C10b");
  // C10b a task above the check's byte bound (9000 records of 120 bytes) and a task of no bytes run the game's
  // execute unchecked, and the line says so.
  {
    set_unit_copy(true, 2);
    const bool big = checked(run({.soldier = false, .first = 0, .end = 9000, .record_bytes = 120}, true, true));
    const bool empty_records = checked(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 0}, true));
    Expect(big && empty_records && size_t{9000} * 120 > UNIT_COPY_CHECK_TASK_BYTES
               && Logged("renodx_attila64: unit copy: check: 2 tasks (soldier 0, objects 2), record sizes, 0 differ, "
                         "0 KB read back in ")
               && Logged(" ms, 2 unchecked"),
           "C10b: a task past the byte bound, or of no bytes, counts as unchecked");
  }
  begin_case("C10c");
  // C10c a record size that is none of the game's types' is named "other".
  {
    set_unit_copy(true, 1);
    Expect(checked(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 40}, true))
               && Logged("check: 1 tasks (soldier 0, objects 1), record sizes other, 0 differ, "),
           "C10c: the check line names a size outside the game's types as other");
  }
  begin_case("C11");
  // C11 a difference: the second task's game execute leaves one byte of its last record different. Its line names the
  // size and the record, the unit copy is off from then on (the third and fourth tasks are passed on, nothing written
  // by us), and no check line follows.
  {
    set_unit_copy(true, 3);
    const auto check_lines_before = lines_with("unit copy: check: ");
    const bool first = checked(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 112}, true));
    const Outcome second = run({.soldier = true, .first = 3, .end = 11, .first_ring_index = 2, .record_bytes = 120}, true,
                               false, true);
    const bool off = !unit_copy.live.load();
    originals_write = false;
    const bool rest = passed_on(run({.soldier = false, .first = 0, .end = 9, .record_bytes = 112}, true))
                      && passed_on(run({.soldier = true, .first = 3, .end = 11, .first_ring_index = 2, .record_bytes = 120}, true));
    Expect(first && second.result == WRITE_RESULT && second.own_calls == 1 && !second.ring_as_game && off && rest
               && lines_with("unit copy: check: ") == check_lines_before + 1
               && Logged("renodx_attila64: unit copy: check: differs (size 120, record 10 of a soldier task), the game's "
                         "copies run"),
           "C11: a byte of the last record that differs is found, named in its line, and ends the unit copy");
  }
  begin_case("C9");
  // C9 the ring's line and the first-call lines: once each over the whole run.
  Expect(lines_with("renodx_attila64: unit copy: ring memory protect 0x4, type 0x20000 (its pages, not its cache type)") == 1
             && lines_with("unit copy: ring memory") == 1
             && lines_with("renodx_attila64: LIST_WARM_ENTRY: first call (thread ") == 1
             && lines_with("renodx_attila64: RIGID_WRITE_ENTRY: first call (thread ") == 1
             && lines_with(": first call (thread ") == 2,
         "C9: the ring's pages are logged once (read-write, private), and each write hook's first call once");

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
