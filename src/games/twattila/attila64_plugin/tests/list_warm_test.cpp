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
// Then Pack Warm in the bone flush row's hook as shipped (hooks.hpp PackEntry) on a fake pack call: which items and
// records its two sweeps read and prefetch, its cap, its rows check, the call passed on, and the test key's sample.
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
#include <thread>
#include <tuple>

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

// The game's pack: what it got, and the result the case set.
struct PackCalls {
  uint32_t calls = 0;
  const void* self = nullptr;
  const void* context = nullptr;
  bool flag = false;
  const void* list = nullptr;
  uint32_t first = 0;
  const uint32_t* cursor = nullptr;
  uint32_t count = 0;
  const uint32_t* written = nullptr;
};
PackCalls pack_calls;
bool pack_result = true;
ATTILA64_GAME_CALL bool GamePack(void* self, void* context, bool flag, void* list, uint32_t first, uint32_t* cursor,
                                 uint32_t count, uint32_t* written) noexcept {
  pack_calls = {.calls = pack_calls.calls + 1, .self = self, .context = context, .flag = flag, .list = list,
                .first = first, .cursor = cursor, .count = count, .written = written};
  return pack_result;
}
// The animation texture's row getter: its calls, the texture it got, and the rows the case set.
struct RowsCalls {
  uint32_t calls = 0;
  const void* texture = nullptr;
};
RowsCalls rows_calls;
uint32_t texture_rows = 512;
ATTILA64_GAME_CALL uint32_t TextureRows(void* texture) noexcept {
  rows_calls = {.calls = rows_calls.calls + 1, .texture = texture};
  return texture_rows;
}
// The pack cases' instances: each in a slot of its own, at an offset of its own inside the slot.
constexpr size_t PACK_INSTANCES = 32;
constexpr size_t PACK_SLOT_BYTES = 0x140;
alignas(64) std::array<uint8_t, PACK_INSTANCES * PACK_SLOT_BYTES> pack_arena = {};

constexpr size_t PAGE_BYTES = 0x1000;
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

  // Pack Warm (hooks.hpp PackEntry). Six pages: the middle four hold the item arrays, the first and the last have no
  // access; the first also stands for every animation record (a record may be prefetched, never loaded) and for every
  // pointer nothing may load through. The fake's layout is the game's numbers as literals: the cache's textures at
  // cache +0x8, the texture's row getter in slot 0xd8 / 8 of its table, the item array at list +0x8, an instance's
  // animation record at +0x70; the sweeps' lines are those of instance bytes 0x6c..0xbb and record bytes 0x4..0x23.
  originals[LABEL_PACK_ENTRY] = reinterpret_cast<void*>(&GamePack);
  auto* const pack_pages =
      static_cast<uint8_t*>(VirtualAlloc(nullptr, 6 * PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  if (pack_pages == nullptr || VirtualProtect(pack_pages + PAGE_BYTES, 4 * PAGE_BYTES, PAGE_READWRITE, &protection_before) == 0) {
    std::printf("FAIL: no memory for the pack's item pages\n");
    return 1;
  }
  auto* const pack_items = reinterpret_cast<uintptr_t*>(pack_pages + PAGE_BYTES);  // 2048 slots with access
  constexpr size_t SLOTS_A_PAGE = 512;
  std::array<void*, 0xd8 / 8 + 1> texture_table = {};
  texture_table.fill(reinterpret_cast<void*>(&WrongOriginal));
  texture_table[0xd8 / 8] = reinterpret_cast<void*>(&TextureRows);
  std::array<void*, 2> texture = {texture_table.data(), pack_pages};
  // The pack takes texture 2 of the cache; the textures beside it, and the words beside the cache's texture pointer
  // and the list's item pointer, are decoys without access.
  std::array<void*, 4> textures = {pack_pages, pack_pages, texture.data(), pack_pages};
  std::array<void*, 3> cache = {pack_pages, textures.data(), pack_pages};
  std::array<std::array<void*, 3>, 2> pack_lists = {};
  int pack_context = 0;
  // Instance `index`: its address, and its animation record's (in the page without access; 0 = a null record is not a
  // case here, every instance has one).
  const auto pack_instance = [&](size_t index) {
    return reinterpret_cast<uintptr_t>(pack_arena.data()) + (index * PACK_SLOT_BYTES) + ((index * 13) % 64);
  };
  const auto pack_record = [&](size_t index) {
    return reinterpret_cast<uintptr_t>(pack_pages) + 16 + (index * 37);
  };
  for (size_t index = 0; index < PACK_INSTANCES; ++index) {
    const uintptr_t record = pack_record(index);
    std::memcpy(reinterpret_cast<void*>(pack_instance(index) + 0x70), &record, sizeof(record));
  }
  // The hook once on list `list_index` with the item array at `items`: the game's pack called once with every
  // argument as it came, its result passed back, *cursor and *written as they were.
  const auto pack = [&](size_t list_index, const void* items, uint32_t cursor_value, uint32_t count) {
    pack_lists[list_index] = {pack_pages, const_cast<void*>(items), pack_pages};
    recorded_count = 0;
    pack_calls = {};
    uint32_t cursor = cursor_value;
    uint32_t written = 0x3717;
    const bool result = PackEntry(cache.data(), &pack_context, true, pack_lists[list_index].data(), 2, &cursor, count, &written);
    return result == pack_result && pack_calls.calls == 1 && pack_calls.self == cache.data()
           && pack_calls.context == &pack_context && pack_calls.flag && pack_calls.list == pack_lists[list_index].data()
           && pack_calls.first == 2 && pack_calls.cursor == &cursor && pack_calls.count == count
           && pack_calls.written == &written && cursor == cursor_value && written == 0x3717 && wrong_original_calls == 0;
  };
  // The prefetched addresses are exactly: per item of `swept` in order the lines of instance bytes 0x6c..0xbb, then per
  // item that is not null in order the lines of its record's bytes 0x4..0x23, each rising.
  const auto pack_lines_are = [&](std::span<const uintptr_t> swept) {
    size_t count = 0;
    bool as_expected = true;
    const auto expect_lines = [&](uintptr_t first_byte, uintptr_t last_byte) {
      for (uintptr_t line = first_byte - (first_byte % 64); line <= last_byte; line += 64) {
        as_expected = as_expected && (count >= recorded_lines.size() || recorded_lines[count] == line);
        ++count;
      }
    };
    for (const uintptr_t instance : swept) {
      expect_lines(instance + 0x6c, instance + 0xbb);
    }
    for (const uintptr_t instance : swept) {
      if (instance == 0) continue;
      uintptr_t record = 0;
      std::memcpy(&record, reinterpret_cast<void*>(instance + 0x70), sizeof(record));
      expect_lines(record + 0x4, record + 0x23);
    }
    return as_expected && count == recorded_count;
  };
  const auto lines_with = [](std::string_view text) {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  // Items [first_item, first_item + count) at `items` point at the arena's instances, one after the other.
  const auto set_pack_items = [&](uintptr_t* items, size_t first_item, size_t count) {
    for (size_t index = 0; index < count; ++index) {
      items[first_item + index] = pack_instance(index % PACK_INSTANCES);
    }
  };
  const auto clear_log = [] {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  };
  constexpr const char* ROWS_LINE = "renodx_attila64: pack warm: the animation texture has ";
  constexpr const char* SAMPLE_LINE = "renodx_attila64: pack warm sample: ";

  begin_case("FW0");
  // FW0 the default (no value key, no test key): every pointer argument in the page without access (a read through
  // one faults in this case); the hook passes the pack on as it came, calls no getter, prefetches nothing and logs
  // nothing. Then the sample armed with the warm off, the items in the page without access: the rows are asked for
  // once, with their line, and still nothing is prefetched or loaded.
  {
    Expect(!pack_warm.prefetches && !pack_warm.rows_checked && !pack_sample.armed,
           "FW0: the warm and the sample are off until main.cpp reads their keys");
    auto* const no_access_word = reinterpret_cast<uint32_t*>(pack_pages);
    recorded_count = 0;
    pack_calls = {};
    Expect(PackEntry(pack_pages, &pack_context, true, pack_pages, 2, no_access_word, 8, no_access_word) == pack_result
               && pack_calls.calls == 1 && pack_calls.self == pack_pages && pack_calls.context == &pack_context
               && pack_calls.flag && pack_calls.list == pack_pages && pack_calls.first == 2
               && pack_calls.cursor == no_access_word && pack_calls.count == 8 && pack_calls.written == no_access_word
               && recorded_count == 0 && rows_calls.calls == 0 && !pack_warm.rows_checked && lines_with("pack warm") == 0,
           "FW0: by default the pack is passed on as it came, nothing read through its arguments, no getter, no line");
    for (size_t index = 0; index < 8; ++index) {
      pack_items[index] = reinterpret_cast<uintptr_t>(pack_pages) + (index * 0x110);
    }
    pack_sample = {.armed = true, .start_tick = 2798};
    Expect(pack(0, pack_items, 0, 8) && pack(0, pack_items, 0, 8) && recorded_count == 0 && rows_calls.calls == 1
               && pack_warm.rows_checked && !pack_warm.prefetches && lines_with(ROWS_LINE) == 1,
           "FW0: the sample armed with the warm off: the rows asked for once, nothing prefetched");
    pack_sample = {};
    pack_warm = {.prefetches = true};
    rows_calls = {};
    clear_log();
  }
  begin_case("FW7");
  // FW7 rows check: the first pack call of the process asks texture 2 for its rows through slot 0xd8 / 8, once. 512:
  // the warm stays on. Then, the check forgotten, 511 with every instance without access: the warm is off before any
  // sweep runs (a check behind the sweeps would load an instance's record pointer).
  {
    Expect(!pack_warm.rows_checked && pack_warm.prefetches, "FW7: before the first pack call nothing is checked");
    set_pack_items(pack_items, 0, 8);
    const bool first_call = pack(0, pack_items, 0, 8);
    const bool warmed = recorded_count != 0;
    const bool second_call = pack(0, pack_items, 0, 8);
    Expect(first_call && second_call && warmed && recorded_count != 0 && pack_warm.prefetches && rows_calls.calls == 1
               && rows_calls.texture == texture.data()
               && lines_with("renodx_attila64: pack warm: the animation texture has 512 rows") == 1
               && lines_with(ROWS_LINE) == 1 && lines_with("below 512") == 0,
           "FW7: 512 rows: the getter called once on the pack's texture, its line once, the warm on");
    pack_warm.rows_checked = false;
    texture_rows = 511;
    for (size_t index = 0; index < 8; ++index) {
      pack_items[index] = reinterpret_cast<uintptr_t>(pack_pages) + (index * 0x110);
    }
    const bool third_call = pack(0, pack_items, 0, 8);
    Expect(third_call && recorded_count == 0 && !pack_warm.prefetches && rows_calls.calls == 2
               && lines_with("renodx_attila64: pack warm: the animation texture has 511 rows") == 1
               && lines_with("renodx_attila64: pack warm: 511 rows, below 512: off for this session") == 1,
           "FW7: 511 rows: the warm is off before any sweep, with its line");
    Expect(pack(0, pack_items, 0, 8) && recorded_count == 0 && rows_calls.calls == 2, "FW7: no second check, the warm stays off");
    pack_warm.prefetches = true;
    texture_rows = 512;
  }
  begin_case("FW1");
  // FW1 reach: 40 items, *cursor 5, count 37. Items [5, 37) are instances, 3 of them null; items [0, 5) and [37, 40)
  // point into the page without access, as every record does.
  {
    uintptr_t* const items = pack_items + SLOTS_A_PAGE + 100;
    std::array<uintptr_t, 40> swept = {};
    for (size_t index = 0; index < 40; ++index) {
      const bool inside = index >= 5 && index < 37;
      const bool null = index == 9 || index == 20 || index == 36;
      items[index] = (inside ? (null ? 0 : pack_instance(index - 5)) : reinterpret_cast<uintptr_t>(pack_pages) + (index * 0x40));
      swept[index] = items[index];
    }
    const bool passed_on = pack(0, items, 5, 37);
    Expect(passed_on, "FW1: the pack passed on once with its arguments, its result back, the cursor as it was");
    Expect(pack_lines_are(std::span(swept).subspan(5, 32)) && recorded_count >= (32 * 2) + 29,
           "FW1: the lines of items [5, 37): each instance's bytes 0x6c..0xbb, then each record's bytes 0x4..0x23 of "
           "the ones that are not null; no other address");
    // FW4 pass-through: the game's other result comes back too.
    pack_result = false;
    Expect(pack(0, items, 5, 37), "FW4: the game's result false is passed back, the arguments unchanged");
    pack_result = true;
    // FW3 the value key 0 (main.cpp clears the flag): the same call with every instance without access.
    for (size_t index = 5; index < 37; ++index) {
      items[index] = reinterpret_cast<uintptr_t>(pack_pages) + (index * 0x40);
    }
    pack_warm.prefetches = false;
    Expect(pack(0, items, 5, 37) && recorded_count == 0, "FW3: with the value key 0 the pack is passed on, nothing read or prefetched");
    pack_warm.prefetches = true;
  }
  begin_case("FW1b");
  // FW1b array end: the item array's 64 slots end at a page end, the next page has no access; *cursor 56, count 64.
  {
    uintptr_t* const items = pack_items + (4 * SLOTS_A_PAGE) - 64;
    set_pack_items(items, 56, 8);
    std::array<uintptr_t, 8> swept = {};
    std::copy_n(items + 56, 8, swept.begin());
    Expect(pack(0, items, 56, 64) && pack_lines_are(swept), "FW1b: no slot past count is read by either sweep");
  }
  begin_case("FW1c");
  // FW1c array start: slots [0, 512) lie in the page without access; *cursor 512, count 540.
  {
    auto* const items = reinterpret_cast<uintptr_t*>(pack_pages);
    set_pack_items(items, 512, 28);
    std::array<uintptr_t, 28> swept = {};
    std::copy_n(items + 512, 28, swept.begin());
    Expect(pack(0, items, 512, 540) && pack_lines_are(swept), "FW1c: no slot below *cursor is read by either sweep");
  }
  begin_case("FW6");
  // FW6 cap: 512 slots fill the last page with access; *cursor 0, count 612: both sweeps stop at 512 items.
  {
    uintptr_t* const items = pack_items + (3 * SLOTS_A_PAGE);
    set_pack_items(items, 0, 512);
    const bool passed_on = pack(0, items, 0, 612);
    size_t lines = 0;
    for (size_t index = 0; index < 512; ++index) {
      const uintptr_t instance = pack_instance(index % PACK_INSTANCES);
      const uintptr_t record = pack_record(index % PACK_INSTANCES);
      lines += (((instance + 0xbb) / 64) - ((instance + 0x6c) / 64) + 1) + (((record + 0x23) / 64) - ((record + 0x4) / 64) + 1);
    }
    Expect(passed_on && recorded_count == lines, "FW6: 512 items' lines and no more for a call with 612 items left");
  }
  begin_case("FW2");
  // FW2 empty: *cursor == count, and *cursor > count; the item array has no access.
  {
    Expect(pack(0, pack_pages, 7, 7) && recorded_count == 0, "FW2: *cursor == count reads no item and prefetches nothing");
    Expect(pack(0, pack_pages, 9, 7) && recorded_count == 0, "FW2: *cursor > count reads no item and prefetches nothing");
  }
  begin_case("FW5");
  // FW5 line walk: a range that ends inside the page without access, one that starts 1 byte before a line, and FW5b,
  // a range in the address space's top 64 bytes (on a second thread: a walk by address would never end there).
  {
    recorded_count = 0;
    battle_step::PrefetchLines(reinterpret_cast<uintptr_t>(pack_pages) + (5 * PAGE_BYTES) - 8, 0x40);
    const bool page_end = recorded_count == 2 && recorded_lines[0] == reinterpret_cast<uintptr_t>(pack_pages) + (5 * PAGE_BYTES) - 64
                          && recorded_lines[1] == reinterpret_cast<uintptr_t>(pack_pages) + (5 * PAGE_BYTES);
    recorded_count = 0;
    const uintptr_t line_start = reinterpret_cast<uintptr_t>(pack_arena.data()) + 64;
    battle_step::PrefetchLines(line_start - 1, 2);
    Expect(page_end && recorded_count == 2 && recorded_lines[0] == line_start - 64 && recorded_lines[1] == line_start,
           "FW5: a range into a page without access, and one from a line's last byte into the next: two lines each");
    recorded_count = 0;
    const HANDLE walked = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread walker([&] {
      battle_step::PrefetchLines(UINTPTR_MAX - 31, 16);
      SetEvent(walked);
    });
    if (WaitForSingleObject(walked, 5000) != WAIT_OBJECT_0) {
      // The walker cannot be joined: the test ends here, with a failure.
      std::printf("FAIL: FW5b: a walk at the top of the address space did not end in 5 s\n");
      std::fflush(stdout);
      ExitProcess(static_cast<UINT>(failures + 1));
    }
    walker.join();
    CloseHandle(walked);
    Expect(recorded_count == 1 && recorded_lines[0] == UINTPTR_MAX - 63, "FW5b: 16 bytes in the top line: one line, and the walk ends");
  }
  // The test key's sample (hooks.hpp PackSample), as main.cpp arms it; the game's tick number as TickEntry stores it.
  // Field by field: a byte compare would read the padding after the two flags, which no assignment has to copy (/Od
  // leaves stack bytes there).
  static_assert(sizeof(PackSample) == 48, "a new PackSample field needs its place in sample_state_is");
  const auto sample_state_is = [&](const PackSample& expected) {
    const auto fields = [](const PackSample& sample) {
      return std::tie(sample.armed, sample.started, sample.start_tick, sample.tick, sample.first_tick, sample.last_tick,
                      sample.calls, sample.lists, sample.most_items, sample.items, sample.reached);
    };
    return fields(pack_sample) == fields(expected);
  };
  set_pack_items(pack_items, 0, 4 * SLOTS_A_PAGE);
  begin_case("FW8");
  // FW8 sample: start tick 2798. 10 calls at tick 2797; then 1025 runs of 4 calls on one list of 2048 items (cursor 0,
  // 512, 1024, 1536), odd runs on the other list object, even runs on the same list as the run before; between runs
  // one call with no item left and one with the cursor past count, both on the run's list. Then the closing call.
  {
    pack_sample = {.armed = true, .start_tick = 2798};
    bool passed_on = true;
    pack_sample.tick = 2797;
    for (int call = 0; call < 10; ++call) {
      passed_on = pack(0, pack_items, 0, 2048) && passed_on;
    }
    Expect(passed_on && !pack_sample.started && pack_sample.calls == 0, "FW8: no call before the start tick is counted");
    for (uint32_t run = 0; run < 1025; ++run) {
      pack_sample.tick = 2798 + (run / 5);
      const size_t list_index = ((run + 1) / 2) % 2;
      for (uint32_t cursor = 0; cursor < 2048; cursor += 512) {
        passed_on = pack(list_index, pack_items, cursor, 2048) && passed_on;
      }
      passed_on = pack(list_index, pack_items, 2048, 2048) && pack(list_index, pack_items, 2049, 2048) && passed_on;
    }
    Expect(passed_on && pack_sample.armed && lines_with(SAMPLE_LINE) == 0, "FW8: no line inside the span, however many calls");
    pack_sample.tick = 3048;
    passed_on = pack(0, pack_items, 0, 2048);
    const PackSample closed = pack_sample;
    Expect(passed_on && !closed.armed && closed.calls == 4100 && closed.lists == 1025 && closed.items == 1025 * 2048
               && closed.reached == 4100 * 512 && closed.most_items == 2048
               && lines_with("renodx_attila64: pack warm sample: ticks 2798..3002, 4100 calls, 1025 lists, Sn 2099200, "
                             "S512 2099200, max n 2048, reach c = 1.000") == 1
               && lines_with(SAMPLE_LINE) == 1,
           "FW8: the first call at tick 3048 closes the sample: 4100 calls, 1025 lists, c 1.000; no call without "
           "items and none before the start counted");
    pack_sample.tick = 3049;
    for (int call = 0; call < 4; ++call) {
      passed_on = pack(0, pack_items, 0, 2048) && passed_on;
    }
    pack_sample.tick = 3048;
    Expect(passed_on && sample_state_is(closed) && lines_with(SAMPLE_LINE) == 1, "FW8: after the close the sample's state and the log stay as they are");
  }
  begin_case("FW8b");
  // FW8b sample off: no key, 5000 calls across the same ticks.
  {
    clear_log();
    pack_sample = {};
    bool passed_on = true;
    for (uint32_t call = 0; call < 5000; ++call) {
      passed_on = pack(0, pack_items, 0, 64) && passed_on;
    }
    Expect(passed_on && sample_state_is({}) && lines_with(SAMPLE_LINE) == 0, "FW8b: without the key no line, and the sample's state never changes");
  }
  begin_case("FW8c");
  // FW8c span end: ticks 2798..3100, 10 calls a tick, each a list of 1024 items from cursor 0.
  {
    clear_log();
    pack_sample = {.armed = true, .start_tick = 2798};
    bool passed_on = true;
    PackSample closed = {};
    for (uint32_t tick = 2798; tick <= 3100; ++tick) {
      pack_sample.tick = tick;
      for (int call = 0; call < 10; ++call) {
        passed_on = pack(0, pack_items, 0, 1024) && passed_on;
        if (tick == 3048 && call == 0) {
          closed = pack_sample;
          Expect(lines_with("renodx_attila64: pack warm sample: ticks 2798..3047, 2500 calls, 2500 lists, Sn 2560000, "
                            "S512 1280000, max n 1024, reach c = 0.500") == 1,
                 "FW8c: the first call at tick 3048 writes the line: 2500 calls, c 0.500");
        }
      }
    }
    pack_sample.tick = closed.tick;
    Expect(passed_on && !closed.armed && sample_state_is(closed) && lines_with(SAMPLE_LINE) == 1,
           "FW8c: one line, and the sample's state unchanged by the 529 calls after it");
  }
  begin_case("FW8d");
  // FW8d tick back: 100 counted calls at tick 2900, then tick 100 (a new battle). With the warm off (the value key
  // 0): the sample counts all the same.
  {
    clear_log();
    pack_sample = {.armed = true, .start_tick = 2798, .tick = 2900};
    pack_warm.prefetches = false;
    bool passed_on = true;
    for (int call = 0; call < 100; ++call) {
      passed_on = pack(0, pack_items, 0, 1024) && passed_on;
    }
    Expect(passed_on && recorded_count == 0 && pack_sample.calls == 100 && pack_sample.lists == 100, "FW8d: the sample counts with the warm off");
    pack_sample.tick = 100;
    passed_on = pack(0, pack_items, 0, 1024);
    const PackSample closed = pack_sample;
    for (uint32_t tick : {100u, 2900u, 3048u, 3300u}) {
      pack_sample.tick = tick;
      passed_on = pack(0, pack_items, 0, 1024) && passed_on;
    }
    pack_sample.tick = closed.tick;
    pack_warm.prefetches = true;
    Expect(passed_on && !closed.armed && sample_state_is(closed)
               && lines_with("renodx_attila64: pack warm sample: tick went back (2900 -> 100): no sample") == 1
               && lines_with(SAMPLE_LINE) == 1,
           "FW8d: a tick below the last one closes the sample with its own line, no sample line, the state unchanged after");
  }
  begin_case("FW8e");
  // FW8e no list start: only calls that continue a list (cursor 512), then the closing call: no division, its own line.
  {
    clear_log();
    pack_sample = {.armed = true, .start_tick = 2798, .tick = 2800};
    bool passed_on = true;
    for (int call = 0; call < 20; ++call) {
      passed_on = pack(0, pack_items, 512, 1024) && passed_on;
    }
    pack_sample.tick = 3050;
    passed_on = pack(0, pack_items, 0, 1024) && passed_on;
    Expect(passed_on && !pack_sample.armed && pack_sample.calls == 20 && pack_sample.lists == 0
               && lines_with("renodx_attila64: pack warm sample: no list start in ticks 2800..2800: no sample") == 1
               && lines_with(SAMPLE_LINE) == 1,
           "FW8e: a span without a call at cursor 0 closes with the no-list-start line");
    // A span no pack call fell into: the same line, from the closing call's own tick.
    clear_log();
    pack_sample = {.armed = true, .start_tick = 2798, .tick = 3048};
    Expect(pack(0, pack_items, 0, 1024) && !pack_sample.armed && pack_sample.calls == 0
               && lines_with("renodx_attila64: pack warm sample: no list start in ticks 3048..3048: no sample") == 1
               && lines_with(SAMPLE_LINE) == 1,
           "FW8e: a span without any pack call closes with the no-list-start line");
    pack_sample = {};
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
