/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The list warm row's hook as shipped (hooks.hpp ListWarmEntry) on a fake write task: which memory it reads (pages
// without access stand wherever it may not load), which cache lines it prefetches and in which order, and that it
// passes the task on to the game's execute once, through its own original, and the result back. The fake's layout is
// the game's numbers written again as literals, so a changed constant of hooks.hpp fails here.
// Built without the optimizer (build.ps1): with it, a load whose value is not used is no load, and the cases L2 and
// L2b would pass a hook that reads the body of an empty or reversed range.
// list_warm_test.exe; exit code = failures (a load through a page without access ends the test at once).

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>

#include "../../prefetch.hpp"

namespace twattila {

// Every address the hook prefetches, in order (reset before each call of the hook).
static std::array<uintptr_t, 256> recorded_lines = {};
static size_t recorded_count = 0;
static void RecordLine(const void* address) noexcept {
  if (recorded_count < recorded_lines.size()) {
    recorded_lines[recorded_count] = reinterpret_cast<uintptr_t>(address);
  }
  ++recorded_count;
  PrefetchRead(address);
}

}  // namespace twattila

// The test's one seam: prefetch.hpp is in above, so its own function keeps its name; the hook's source below is the
// shipped one, only the name it calls is redirected to the recorder (which calls the real prefetch).
#define PrefetchRead RecordLine
#include "../hooks.hpp"
#undef PrefetchRead
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

// The game's write task execute: what it got, and a result of its own.
const auto WRITE_RESULT = reinterpret_cast<void*>(uintptr_t{0x5eed1e55});
struct WriteCalls {
  uint32_t calls = 0;
  const void* task = nullptr;
};
WriteCalls write_calls;
ATTILA64_GAME_CALL void* GameWrite(void* task) noexcept {
  write_calls = {.calls = write_calls.calls + 1, .task = task};
  return WRITE_RESULT;
}

// Every other site's original: no case may reach it.
uint32_t wrong_original_calls = 0;
ATTILA64_GAME_CALL void* WrongOriginal(void*) noexcept {
  ++wrong_original_calls;
  return nullptr;
}

constexpr size_t INSTANCE_BYTES = 0x108;
// One instance per slot of the arena, at an offset of its own inside the slot.
constexpr size_t SLOT_BYTES = 0x200;
constexpr size_t SLOTS = 9;
alignas(64) std::array<uint8_t, SLOTS * SLOT_BYTES> arena = {};

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using twattila::recorded_count;
  using twattila::recorded_lines;
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  // Unbuffered: a load through a page without access ends the test at once, and the lines of the cases before it must
  // be out by then.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals.fill(reinterpret_cast<void*>(&WrongOriginal));
  originals[LABEL_LIST_WARM_ENTRY] = reinterpret_cast<void*>(&GameWrite);

  Expect(ROW_LIST_WARM == 19 && std::wstring_view(ROW_INI_KEYS[ROW_LIST_WARM]) == L"ListWarm"
             && SITES[LABEL_LIST_WARM_ENTRY].row == ROW_LIST_WARM && SITES[LABEL_LIST_WARM_ENTRY].address == 0x354ca10,
         "the list warm row's number, key and site");

  // Three pages: the middle one holds the item array, the ones around it have no access. The first also stands for
  // every pointer nothing may load through.
  auto* const no_access =
      static_cast<uint8_t*>(VirtualAlloc(nullptr, 3 * PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  uint8_t* const item_page = no_access + PAGE_BYTES;
  DWORD protection_before = 0;
  if (no_access == nullptr || VirtualProtect(item_page, PAGE_BYTES, PAGE_READWRITE, &protection_before) == 0) {
    std::printf("FAIL: no memory for the item array's pages\n");
    return 1;
  }

  // The fake task, its body and the body's instance list, at the game's offsets: the range at task +0x30 / +0x34, the
  // body at task +0x40, the list at body +0x8, the item array at list +0x8. Every pointer beside them (task +0x38,
  // body +0x0 and +0x10, list +0x0) is a decoy without access.
  std::array<uint8_t, 0x48> task = {};
  std::array<uint8_t, 0x18> body = {};
  std::array<uint8_t, 0x10> list = {};
  const auto set_task = [&](uint32_t first, uint32_t end, const void* body_pointer, const void* items) {
    const void* const decoy = no_access;
    std::memcpy(task.data() + 0x30, &first, sizeof(first));
    std::memcpy(task.data() + 0x34, &end, sizeof(end));
    std::memcpy(task.data() + 0x38, &decoy, sizeof(decoy));
    std::memcpy(task.data() + 0x40, &body_pointer, sizeof(body_pointer));
    std::memcpy(body.data() + 0x0, &decoy, sizeof(decoy));
    const void* const list_pointer = list.data();
    std::memcpy(body.data() + 0x8, &list_pointer, sizeof(list_pointer));
    std::memcpy(body.data() + 0x10, &decoy, sizeof(decoy));
    std::memcpy(list.data() + 0x0, &decoy, sizeof(decoy));
    std::memcpy(list.data() + 0x8, &items, sizeof(items));
  };
  // The instances of a case: slot `index`'s instance lies `offsets[index]` bytes into its slot, every byte set; the
  // item array's entries [first_item, first_item + offsets.size()) at `items` point at them. Returns their addresses.
  std::array<uintptr_t, SLOTS> instances = {};
  std::array<uint8_t, SLOTS * SLOT_BYTES> arena_before = {};
  const auto set_instances = [&](uintptr_t* items, size_t first_item, std::span<const size_t> offsets) {
    std::memset(item_page, 0, PAGE_BYTES);
    for (size_t index = 0; index < offsets.size(); ++index) {
      instances[index] = reinterpret_cast<uintptr_t>(arena.data()) + (index * SLOT_BYTES) + offsets[index];
      std::memset(reinterpret_cast<void*>(instances[index]), static_cast<int>(0xa0 + index), INSTANCE_BYTES);
      items[first_item + index] = instances[index];
    }
    arena_before = arena;
  };
  // The hook once: the game's execute called once with the task, its result passed back, no other original called.
  const auto run = [&] {
    recorded_count = 0;
    write_calls = {};
    const void* const result = ListWarmEntry(task.data());
    return result == WRITE_RESULT && write_calls.calls == 1 && write_calls.task == task.data()
           && wrong_original_calls == 0 && arena == arena_before;
  };
  // The prefetched addresses are exactly, per instance in the given order, each cache line from the one that holds the
  // instance's first byte to the one that holds its last (byte 0x107), rising.
  const auto lines_are = [&](std::span<const uintptr_t> warmed) {
    size_t count = 0;
    bool as_expected = true;
    for (const uintptr_t instance : warmed) {
      for (uintptr_t line = instance - (instance % 64); line <= instance + 0x107; line += 64) {
        as_expected = as_expected && count < recorded_count && count < recorded_lines.size()
                      && recorded_lines[count] == line;
        ++count;
      }
    }
    return as_expected && count == recorded_count;
  };
  const std::array<size_t, SLOTS> ODD_OFFSETS = {1, 9, 23, 39, 61, 77, 91, 105, 119};
  // Each case's name before it runs: a case that faults (its no-access page) is named by the last line.
  const auto begin_case = [](const char* name) {
    std::printf("  case %s\n", name);
    std::fflush(stdout);
  };

  begin_case("L1");
  // L1 range: 9 instances at odd offsets, the range [3, 9); the item array ends right before the page without access.
  {
    auto* const items = reinterpret_cast<uintptr_t*>(item_page + PAGE_BYTES) - SLOTS;
    set_instances(items, 0, ODD_OFFSETS);
    set_task(3, 9, body.data(), items);
    Expect(run(), "L1: the task passed on once, its result back, no instance byte changed, nothing read past the end");
    Expect(lines_are(std::span(instances).subspan(3, 6)) && recorded_count >= 6 * 5 && recorded_count <= 6 * 6,
           "L1: each line of the range's 6 instances once, in order, and no other address");
  }
  begin_case("L2");
  // L2 empty: the range [5, 5), the body pointer without access: the body is not read.
  {
    set_task(5, 5, no_access, nullptr);
    Expect(run() && recorded_count == 0, "L2: an empty range reads no body and prefetches nothing");
  }
  begin_case("L2b");
  // L2b reversed: the range [6, 2): bounded where the game's own loop would wrap.
  {
    set_task(6, 2, no_access, nullptr);
    Expect(run() && recorded_count == 0, "L2b: a reversed range reads no body and prefetches nothing");
  }
  begin_case("L3");
  // L3 first 0: the range [0, 4), the item array starts right after the page without access.
  {
    auto* const items = reinterpret_cast<uintptr_t*>(item_page);
    set_instances(items, 0, std::span(ODD_OFFSETS).first(4));
    set_task(0, 4, body.data(), items);
    Expect(run() && lines_are(std::span(instances).first(4)), "L3: nothing before item 0 is read");
  }
  begin_case("L3b");
  // L3b items below first: the range [3, 7); item 3 is the first of the readable page, so items 0..2 have no access.
  {
    auto* const items = reinterpret_cast<uintptr_t*>(item_page) - 3;
    set_instances(items, 3, std::span(ODD_OFFSETS).first(4));
    set_task(3, 7, body.data(), items);
    Expect(run() && lines_are(std::span(instances).first(4)), "L3b: no item below the range's first is read");
  }
  begin_case("L4");
  // L4 decoys: only task +0x40, body +0x8 and list +0x8 are followed (every case's fake holds the decoys; this one is
  // theirs alone, with the items in the middle of the page).
  {
    auto* const items = reinterpret_cast<uintptr_t*>(item_page + (PAGE_BYTES / 2));
    set_instances(items, 0, std::span(ODD_OFFSETS).first(3));
    set_task(1, 3, body.data(), items);
    Expect(run() && lines_are(std::span(instances).subspan(1, 2)),
           "L4: the pointers beside the body, the list and the item array are not followed");
  }
  begin_case("L6");
  // L6 lines: the walk itself. The range [1, 5) holds instances at 0, 56, 57 and 63 bytes into a cache line (5, 5, 6
  // and 6 lines: an instance's last byte is its byte 0x107); items 0 and 5 lie outside the range.
  {
    auto* const items = reinterpret_cast<uintptr_t*>(item_page + (PAGE_BYTES / 2));
    const std::array<size_t, 6> LINE_OFFSETS = {64 + 8, 0, 56, 57, 63, 128 + 8};
    set_instances(items, 0, LINE_OFFSETS);
    set_task(1, 5, body.data(), items);
    const bool passed_on = run();
    bool whole_lines = true;
    for (size_t index = 0; index < std::min(recorded_count, recorded_lines.size()); ++index) {
      whole_lines = whole_lines && recorded_lines[index] % 64 == 0;
    }
    Expect(passed_on && recorded_count == 5 + 5 + 6 + 6 && whole_lines
               && lines_are(std::span(instances).subspan(1, 4)) && instances[1] % 64 == 0
               && instances[2] % 64 == 56 && instances[3] % 64 == 57 && instances[4] % 64 == 63,
           "L6: 5, 5, 6 and 6 whole cache lines for instances at 0, 56, 57 and 63 bytes into a line, each once, "
           "rising, in index order; none of an instance outside the range");
  }
  begin_case("L7");
  // L7 the value key 0 (main.cpp clears list_warm_prefetches): L1's range with the body pointer without access: the
  // task is passed on, the body is not read and nothing is prefetched. Its control: the same task with the flag set
  // again prefetches L1's lines.
  {
    auto* const items = reinterpret_cast<uintptr_t*>(item_page + PAGE_BYTES) - SLOTS;
    set_instances(items, 0, ODD_OFFSETS);
    set_task(3, 9, no_access, items);
    list_warm_prefetches = false;
    Expect(run() && recorded_count == 0, "L7: with the value key 0 the task is passed on, no body read, no prefetch");
    list_warm_prefetches = true;
    set_task(3, 9, body.data(), items);
    Expect(run() && lines_are(std::span(instances).subspan(3, 6)) && recorded_count >= 6 * 5,
           "L7 control: the same range with the flag set again prefetches its 6 instances' lines");
  }
  begin_case("L8");
  // L8 the soldier runs row live: the marks read the range's instances, their meshes and, unless the range starts its
  // chunk, the one item before it; nothing else. Nothing is prefetched, with the value key 1 or 0; its control: the same
  // range with the row off again prefetches every line.
  {
    alignas(16) static std::array<uint8_t, 0x100> mesh = {};
    const auto set_marked = [&](uintptr_t* items, size_t first_item, uint32_t first, uint32_t end, uint32_t base) {
      set_instances(items, first_item, std::span(ODD_OFFSETS).first(end - first_item));
      for (size_t index = 0; index < end - first_item; ++index) {
        const void* const mesh_pointer = mesh.data();
        std::memcpy(reinterpret_cast<void*>(instances[index]), &mesh_pointer, sizeof(mesh_pointer));
        std::memset(reinterpret_cast<void*>(instances[index] + 0x60), 0, sizeof(void*));
        std::memset(reinterpret_cast<void*>(instances[index] + 0x100), 0, sizeof(uint32_t));
      }
      arena_before = arena;
      set_task(first, end, body.data(), items);
      std::memcpy(body.data() + 0x10, &base, sizeof(base));
    };
    const auto marked = [&](uint32_t base, uint64_t heads, uint32_t covered) {
      const bool as_expected = soldier_runs::marks.heads[0].exchange(0) == heads && soldier_runs::marks.covered.exchange(0) == covered
                               && soldier_runs::marks.base.load() == base && soldier_runs::marks.list.load() == list.data();
      return as_expected;
    };
    soldier_runs::state.live.store(true);
    // The items below the range's first and behind its last have no access.
    set_marked(reinterpret_cast<uintptr_t*>(item_page) - 3, 3, 3, 7, 3);
    Expect(run() && recorded_count == 0 && marked(3, 0xf, 4),
           "L8: a range that starts its chunk: four marks (each instance has its own bytes), no item below it read");
    set_marked(reinterpret_cast<uintptr_t*>(item_page + PAGE_BYTES) - 7, 0, 3, 7, 1);
    Expect(run() && recorded_count == 0 && marked(1, 0xf << 2, 4),
           "L8: a range inside its chunk: its marks at their places, no item behind it read");
    set_marked(reinterpret_cast<uintptr_t*>(item_page) - 2, 2, 3, 7, 1);
    Expect(run() && recorded_count == 0 && marked(1, 0xf << 2, 4), "L8: of the items before the range the last alone is read");
    soldier_runs::state.live.store(false);
    Expect(run() && lines_are(std::span(instances).subspan(1, 4)) && soldier_runs::marks.covered.load() == 0,
           "L8 control: the same range with the row off prefetches its 4 instances' lines and marks nothing");
    soldier_runs::state.live.store(true);
    list_warm_prefetches = false;
    set_marked(reinterpret_cast<uintptr_t*>(item_page) - 3, 3, 3, 7, 3);
    Expect(run() && recorded_count == 0 && marked(3, 0xf, 4), "L8: with the value key 0 the marks are made, nothing is prefetched");
    list_warm_prefetches = true;
    // With the unit copy live too the range is copied by the hook (body +0x0 the target, its record size at +0x74 and
    // its ring at +0x78) and the game's execute does not run; the marks, or with the row off the sweep, stay.
    {
      constexpr uint32_t RECORD_BYTES = 120;
      std::array<uint8_t, 4 * RECORD_BYTES> ring = {};
      std::array<uint8_t, 0x80> target = {};
      const void* const target_pointer = target.data();
      const void* const ring_pointer = ring.data();
      std::memcpy(target.data() + 0x74, &RECORD_BYTES, sizeof(RECORD_BYTES));
      std::memcpy(target.data() + 0x78, &ring_pointer, sizeof(ring_pointer));
      const auto copied = [&] {
        ring = {};
        recorded_count = 0;
        write_calls = {};
        std::memcpy(body.data() + 0x0, &target_pointer, sizeof(target_pointer));
        bool as_game = ListWarmEntry(task.data()) == nullptr && write_calls.calls == 0 && wrong_original_calls == 0
                       && arena == arena_before;
        for (size_t record = 0; record < 4; ++record) {
          as_game = as_game
                    && std::memcmp(ring.data() + (record * RECORD_BYTES),
                                   reinterpret_cast<const void*>(instances[record] + 0x88), RECORD_BYTES)
                           == 0;
        }
        return as_game;
      };
      unit_copy.live.store(true);
      set_marked(reinterpret_cast<uintptr_t*>(item_page) - 3, 3, 3, 7, 3);
      Expect(copied() && recorded_count == 0 && marked(3, 0xf, 4),
             "L8: with the unit copy live the range is marked and copied, nothing is prefetched");
      soldier_runs::state.live.store(false);
      Expect(copied() && lines_are(std::span(instances).first(4)) && soldier_runs::marks.covered.load() == 0,
             "L8: with the unit copy live and the row off every line is prefetched and the range copied, nothing is marked");
      soldier_runs::state.live.store(true);
      unit_copy.live.store(false);
    }
    set_task(5, 5, no_access, nullptr);
    Expect(run() && soldier_runs::marks.covered.load() == 0, "L8: an empty range reads no body and marks nothing");
    soldier_runs::state.live.store(false);
  }
  begin_case("L5");
  // L5 first call: every case above called the hook; its line came once, and no other site's.
  {
    const std::shared_lock lock(log_mutex);
    Expect(std::ranges::count_if(log_lines, [](const std::string& line) {
             return line.find("renodx_attila64: LIST_WARM_ENTRY: first call (thread ") != std::string::npos;
           }) == 1
               && std::ranges::count_if(log_lines, [](const std::string& line) {
                    return line.find(": first call (thread ") != std::string::npos;
                  }) == 1,
           "L5: exactly one first-call line over the whole run, the list warm site's");
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
