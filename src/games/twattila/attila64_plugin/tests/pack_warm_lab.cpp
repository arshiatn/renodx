/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Pack Warm's offline lab cell L-FW: the bone flush row's hook as shipped (hooks.hpp PackEntry) in front of a model of
// the game's pack loop, timed with the warm off and on over memory laid out as the game's. A timing run, alone on a
// quiet PC; it is no build gate and no unit test.
// The model is the game's serial loop in its own order (read from the game's code, 0x3416d93..0x3416f7d): the row
// limit min(count - *cursor, the texture's rows); per item the instance's animation record (the first hop), the
// record's placement (the second hop) and the placed check; else the bones it needs, next-fit into the current row, a
// new row when it does not fit or the call's flag is set (without a second fit test; the call ends there when the row
// index reaches the limit, the item read and not placed), the instance's two stores, the record appended, the
// animation's three placement words; and in front of each pass the other party's prefetch of the +0x70 line of the
// item eight ahead. The caller is the game's texture loop: a call per texture until the cursor reaches count.
// Memory: instances 0x10c apart, 14 to a 0xf78-byte block, the blocks at shuffled places of a 256 MB arena; animation
// records of 0x40 bytes at shuffled places of a 64 MB arena, one for 4 instances that follow each other in memory
// (three of four items take the placed path) or one each; the list in a shuffled order; 512 rows of 256 bones and 768
// texels. Before a rep every line of a 512 MB buffer is read and written back on the main thread's core with plain
// stores (cold caches: more than five times the 96 MB L3 its core shares; a memset would not do, the C library writes
// a buffer of that size with stores that go past the caches), and its time is printed per cell; or 8 threads on other
// cores write every line the loop will write (the cell C5, no flush). One pack call with no items runs before any
// timed call: the hook's first-call line and its rows check are not in a rep.
// Arms, interleaved rep by rep: L0 the warm off, L1 on, L0' off again; L0n (C2) = L0 without the model's eight-ahead
// prefetch; L1w (C1, C5) = the warm off and a copy of its sweeps here whose instance lines are asked for with write
// intent (PREFETCHW). The statistic is the median over 9 reps of ns per item the model's loop read.
// Bars (written before any data; the runner script lab_run.ps1 holds the same text):
//   noise(X, Y) = max(|median(L0) - median(L0')|, 2 x sqrt(sdm(X)^2 + sdm(Y)^2)), sdm(Z) = 1.2533 x stdev(Z) / 3
//   F-LAB   C2: median(L0) >= 30 ns
//   F-LAB2  C2: median(L0n) / median(L0) in 1.10..1.40
//   L-FW1   C1 and C2: median(L1) < median(L0) - noise(L1, L0)
//   L-FW2   C3: median(L1) <= median(L0) + noise(L1, L0)
//   L-FW3   C4, C5, C6, C7: median(L1) <= median(L0) + noise(L1, L0)
//   L-FW4   (the prefetch kind, never a park reason) PREFETCHW iff C5: median(L1w) < median(L1) - noise(L1w, L1) and
//           C1: median(L1w) <= median(L1) + noise(L1w, L1)
//   Verdict: F-LAB or F-LAB2 fails = INVALID; L-FW2 or L-FW3 fails = FAIL; L-FW1 at both cells = PASS, at one = PASS
//   (mixed), at none = FAIL.
// pack_warm_lab.exe [-check] [main thread's logical processor, default 2]; -check runs every cell's arms once and
// compares the model's item counts with the cells' own, with the flush before each (its time is printed; no timing of
// the judged cells, no verdict), and then times the probe cell P (2048 items, one call; not a judged cell) under the
// model's layout, two layouts that scatter the list's instances (one a block; and each block at a 16-byte step of its
// own), and with a record for every instance, 5 reps each: what moves the model's ns per item. Read 12-10 on the
// probe: scattering moves L0 by under 1 ns of 19 and takes L0n / L0 out of the game's band (1.24 to 1.5), so the
// model keeps 14 of the list a block; the model's L0 is its record misses (one new record in four items), the first
// hop being hidden by the eight-ahead prefetch. Exit code: 0 PASS or PASS (mixed) (or
// the check held), 2 FAIL, 3 INVALID, 1 the check or the set-up failed.

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <random>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;

// The record the game's loop appends per placement: 24 bytes.
struct ModelRecord {
  uint32_t row = 0;
  uint32_t bones_before = 0;
  void* animation = nullptr;
  uint64_t instance_word = 0;
};
// The cache: its textures where the hook reads them (+0x8); the rest is the model's own.
struct ModelCache {
  void* unused = nullptr;
  void** textures = nullptr;
  uint32_t row_bones = 256;
  uint32_t row_texels = 768;
  ModelRecord* records = nullptr;
  uint32_t record_count = 0;
  uint32_t frame = 1;
};
static_assert(offsetof(ModelCache, textures) == 0x8 && sizeof(ModelRecord) == 24);

struct Model {
  bool ahead_prefetch = true;
  uint64_t items_read = 0;
  uint32_t calls = 0;
};
Model model;

ATTILA64_GAME_CALL uint32_t ModelRows(void*) noexcept { return 512; }

ATTILA64_GAME_CALL bool ModelPack(void* self, void*, bool flag, void* list, uint32_t first, uint32_t* cursor,
                                  uint32_t count, uint32_t* written) noexcept {
  auto* cache = static_cast<ModelCache*>(self);
  void* texture = cache->textures[first];
  const uint32_t limit = std::min(count - *cursor, battle_step::Slot<TextureRowsFn>(texture, 0xd8 / 8)(texture));
  uint64_t items_read = 0;
  if (limit != 0) {
    uint32_t row = 0;
    uint32_t bones_used = 0;
    uint32_t item = *cursor;
    while (item < count) {
      uint8_t* const* const items = At<uint8_t**>(list, 0x8);
      if (model.ahead_prefetch) {
        PrefetchRead(items[item + 8] + 0x70);
      }
      uint8_t* instance = items[item];
      uint8_t* animation = At<uint8_t*>(instance, 0x70);
      ++items_read;
      if (At<uint32_t>(animation, 0x18) == cache->frame && At<uint32_t>(animation, 0x1c) != UINT32_MAX
          && At<uint32_t>(animation, 0x1c) == first && At<uint32_t>(animation, 0x20) != UINT32_MAX) {
        At<uint32_t>(instance, 0x6c) = first;
        At<float>(instance, 0xb8) = static_cast<float>(At<uint32_t>(animation, 0x20));
      } else {
        const uint64_t instance_word = At<uint64_t>(instance, 0x80);
        uint32_t need = At<uint32_t>(animation, 0x4);
        const uint32_t room = cache->row_bones - bones_used;
        if (At<uint64_t>(animation, 0x10) != 0) {
          need += (need / 12) + 1;
        }
        const bool new_row = need > room || flag;
        if (new_row) {
          ++row;
          if (row == limit) break;
          bones_used = 0;
        }
        const uint32_t texel = (cache->row_texels * row) + (3 * bones_used);
        At<uint32_t>(instance, 0x6c) = first;
        At<float>(instance, 0xb8) = static_cast<float>(texel);
        cache->records[cache->record_count] = {.row = row, .bones_before = bones_used, .animation = animation,
                                               .instance_word = instance_word};
        ++cache->record_count;
        At<uint32_t>(animation, 0x18) = cache->frame;
        At<uint32_t>(animation, 0x1c) = first;
        At<uint32_t>(animation, 0x20) = texel;
        bones_used += need;
      }
      ++*cursor;
      item = *cursor;
      if (row >= limit) break;
    }
  }
  model.items_read += items_read;
  ++model.calls;
  // The game's second half copies the records' matrices into the texture and empties the record vector: not timed
  // here beyond the count.
  *written += cache->record_count;
  cache->record_count = 0;
  return true;
}

// L1w: the warm's two sweeps (hooks.hpp PackEntry) with write intent for the instance lines, which the loop stores
// into; the record lines stay read prefetches (three of four items write no record word).
__attribute__((target("prfchw"))) void SweepsWithWriteIntent(void* list, uint32_t cursor, uint32_t count) noexcept {
  if (cursor >= count) return;
  uint8_t* const* const instances = At<uint8_t**>(list, 0x8);
  const uint32_t end = cursor + std::min(count - cursor, uint32_t{512});
  for (uint32_t index = cursor; index < end; ++index) {
    const uintptr_t start = reinterpret_cast<uintptr_t>(instances[index]) + 0x6c;
    for (uintptr_t line = start & ~uintptr_t{63}; line < start + 0x50; line += 64) {
      __builtin_prefetch(reinterpret_cast<const void*>(line), 1, 3);
    }
  }
  for (uint32_t index = cursor; index < end; ++index) {
    battle_step::PrefetchLines(At<uintptr_t>(instances[index], 0x70) + 0x4, 0x20);
  }
}

struct Cell {
  const char* name = "";
  uint32_t items = 0;
  uint32_t textures = 1;
  bool flag = false;
  uint32_t need = 40;
  uint32_t instances_a_record = 4;
  bool workers = false;       // C5: other cores write the loop's lines before a rep, and nothing is flushed
  bool no_ahead_arm = false;  // L0n
  bool write_arm = false;     // L1w
  uint64_t items_read = 0;    // what the model's loop reads in one rep (the cell's own arithmetic)
};
constexpr std::array<Cell, 7> CELLS = {{
    {.name = "C1", .items = 512, .write_arm = true, .items_read = 512},
    {.name = "C2", .items = 4096, .no_ahead_arm = true, .items_read = 4096},
    {.name = "C3", .items = 64, .items_read = 64},
    // 16 calls: one placement a row, so a call places 512 items and reads the 513th; the last call's 512 end the list.
    {.name = "C4", .items = 8192, .textures = 16, .need = 200, .instances_a_record = 1, .items_read = (15 * 513) + 512},
    {.name = "C5", .items = 512, .workers = true, .write_arm = true, .items_read = 512},
    // The flag forces a new row at once and the row limit is 1: each of the two calls reads the item and places none.
    {.name = "C6", .items = 1, .textures = 2, .flag = true, .items_read = 2},
    {.name = "C7", .items = 12288, .items_read = 12288},
}};
enum Arm : uint8_t { ARM_L0, ARM_L1, ARM_L0_AGAIN, ARM_L0N, ARM_L1W, ARM_COUNT };
constexpr std::array<const char*, ARM_COUNT> ARM_NAMES = {"L0", "L1", "L0'", "L0n", "L1w"};
constexpr size_t REPS = 9;
constexpr size_t INSTANCE_ARENA_BYTES = size_t{256} << 20;
constexpr size_t RECORD_ARENA_BYTES = size_t{64} << 20;
constexpr size_t FLUSH_BYTES = size_t{512} << 20;
constexpr size_t BLOCK_PLACE_BYTES = 0x1000;  // a 0xf78-byte block of 14 instances per place
constexpr size_t WORKERS = 8;
// The probe: not a judged cell; -check times it under each layout.
constexpr Cell PROBE = {.name = "P", .items = 2048, .no_ahead_arm = true, .items_read = 2048};
constexpr Cell PROBE_OWN_RECORDS = {.name = "P1", .items = 2048, .instances_a_record = 1, .no_ahead_arm = true,
                                    .items_read = 2048};
// A cell's layout: how many of the list's instances share a block, and whether a block lies at a step of its own
// inside its place. The model's is LAYOUTS.front(); the others are the probe's.
struct Layout {
  const char* name = "";
  uint32_t list_instances_a_block = 1;
  bool block_steps = true;
};
constexpr std::array<Layout, 3> LAYOUTS = {{
    {.name = "14 of the list a block, blocks page-aligned (the model)", .list_instances_a_block = 14, .block_steps = false},
    {.name = "1 of the list a block, blocks page-aligned", .block_steps = false},
    {.name = "1 of the list a block, blocks at their own 16-byte step"},
}};

// Every line of the buffer read and written back, one after the other: each takes a place in the core's caches and in
// the L3, in the cache's own way (a plain load and store), so the lines of the cell's memory leave them.
void FlushCaches(uint8_t* buffer) noexcept {
  for (size_t offset = 0; offset < FLUSH_BYTES; offset += 64) {
    auto* line = reinterpret_cast<volatile uint8_t*>(buffer + offset);
    *line = static_cast<uint8_t>(*line + 1);
  }
}

struct Stats {
  double median = 0;
  double median_sd = 0;
};
Stats StatsOf(std::vector<double> values) {
  std::ranges::sort(values);
  const double mean = std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
  double squares = 0;
  for (const double value : values) {
    squares += (value - mean) * (value - mean);
  }
  const double deviation = ((values.size() > 1) ? std::sqrt(squares / static_cast<double>(values.size() - 1)) : 0.0);
  return {.median = values[values.size() / 2],
          .median_sd = 1.2533 * deviation / std::sqrt(static_cast<double>(values.size()))};
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  bool check_only = false;
  DWORD main_processor = 2;
  for (int argument = 1; argument < argc; ++argument) {
    if (std::wstring_view(argv[argument]) == L"-check") {
      check_only = true;
    } else {
      main_processor = std::wcstoul(argv[argument], nullptr, 10);
    }
  }
  LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals.fill(nullptr);
  originals[LABEL_PACK_ENTRY] = reinterpret_cast<void*>(&ModelPack);

  auto* const instance_arena =
      static_cast<uint8_t*>(VirtualAlloc(nullptr, INSTANCE_ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  auto* const record_arena =
      static_cast<uint8_t*>(VirtualAlloc(nullptr, RECORD_ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  auto* const flush_buffer =
      static_cast<uint8_t*>(VirtualAlloc(nullptr, FLUSH_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  DWORD_PTR process_mask = 0;
  DWORD_PTR system_mask = 0;
  GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask);
  if (instance_arena == nullptr || record_arena == nullptr || flush_buffer == nullptr
      || SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << main_processor) == 0) {
    std::printf("FAIL: no memory for the arenas, or logical processor %lu is not this process's\n", main_processor);
    return 1;
  }
  // The workers' processors: the even ones the process may use, without the main thread's (one a core with SMT on).
  std::vector<DWORD> worker_processors;
  for (DWORD processor = 0; processor < 64 && worker_processors.size() < WORKERS; processor += 2) {
    if (processor != main_processor && ((process_mask >> processor) & 1) != 0) {
      worker_processors.push_back(processor);
    }
  }
  if (!check_only) {
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  }
  // The buffer's pages are taken here, not in the first rep's flush.
  FlushCaches(flush_buffer);
  // The time-stamp counter's rate against the performance counter, over 200 ms.
  LARGE_INTEGER counter_rate = {};
  LARGE_INTEGER counter_start = {};
  LARGE_INTEGER counter_end = {};
  QueryPerformanceFrequency(&counter_rate);
  QueryPerformanceCounter(&counter_start);
  const uint64_t stamp_start = __rdtsc();
  Sleep(200);
  QueryPerformanceCounter(&counter_end);
  const double ns_a_stamp = (static_cast<double>(counter_end.QuadPart - counter_start.QuadPart) * 1e9
                             / static_cast<double>(counter_rate.QuadPart))
                            / static_cast<double>(__rdtsc() - stamp_start);

  std::array<void*, (0xd8 / 8) + 1> texture_table = {};
  texture_table[0xd8 / 8] = reinterpret_cast<void*>(&ModelRows);
  std::array<void*, 1> texture = {texture_table.data()};
  std::array<void*, 16> textures = {};
  textures.fill(texture.data());
  std::vector<ModelRecord> records(CELLS.back().items + 1);
  ModelCache cache = {.textures = textures.data(), .records = records.data()};
  int context = 0;

  // The hook's first call (its line, the rows check), before any timed call: a pack with no items, the warm on.
  {
    pack_warm.prefetches = true;
    std::array<void*, 2> empty_list = {};
    uint32_t cursor = 0;
    uint32_t written = 0;
    PackEntry(&cache, &context, false, empty_list.data(), 0, &cursor, 0, &written);
  }

  bool counts_hold = true;
  bool flushes_ran = true;
  // One cell under one layout, `reps` reps of each of its arms: the arms' statistics.
  const auto run_cell = [&](const Cell& cell, uint64_t seed, const Layout& layout, size_t reps) {
    // The cell's memory, from a seed of its own: block places and record places without repeats, the list shuffled.
    std::mt19937_64 random(seed);
    std::vector<uint32_t> block_places(INSTANCE_ARENA_BYTES / BLOCK_PLACE_BYTES);
    std::iota(block_places.begin(), block_places.end(), 0u);
    std::ranges::shuffle(block_places, random);
    std::vector<uint32_t> record_places(RECORD_ARENA_BYTES / 0x40);
    std::iota(record_places.begin(), record_places.end(), 0u);
    std::ranges::shuffle(record_places, random);
    // Eight more slots than items: the model's eight-ahead prefetch reads past the last item, as the game's does.
    std::vector<uint8_t*> items(cell.items + 8);
    std::vector<uint8_t*> animations((cell.items + cell.instances_a_record - 1) / cell.instances_a_record);
    for (size_t record = 0; record < animations.size(); ++record) {
      animations[record] = record_arena + (size_t{record_places[record]} * 0x40);
      std::memset(animations[record], 0, 0x40);
      At<uint32_t>(animations[record], 0x4) = cell.need;
      At<uint32_t>(animations[record], 0x1c) = UINT32_MAX;
      At<uint32_t>(animations[record], 0x20) = UINT32_MAX;
    }
    for (uint32_t index = 0; index < cell.items; ++index) {
      const uint32_t block = index / layout.list_instances_a_block;
      // A 0xf78-byte block leaves 0x88 bytes of its place: a step of 0..0x80, by the block's own place.
      const size_t block_step = (layout.block_steps ? size_t{block_places[block] % 9} * 16 : 0);
      items[index] = instance_arena + (size_t{block_places[block]} * BLOCK_PLACE_BYTES) + block_step + ((index % 14) * 0x10c);
      std::memset(items[index], 0, 0x10c);
      At<uint8_t*>(items[index], 0x70) = animations[index / cell.instances_a_record];
      At<uint64_t>(items[index], 0x80) = index;
    }
    std::ranges::shuffle(items.begin(), items.begin() + cell.items, random);
    std::fill(items.begin() + cell.items, items.end(), items.front());
    std::array<void*, 2> list = {nullptr, items.data()};

    std::array<std::vector<double>, ARM_COUNT> ns_an_item;
    uint64_t flush_stamps = 0;
    uint64_t longest_flush = 0;
    uint64_t shortest_flush = UINT64_MAX;
    uint32_t flushes = 0;
    for (size_t rep = 0; rep < reps; ++rep) {
      for (const Arm arm : {ARM_L0, ARM_L1, ARM_L0_AGAIN, ARM_L0N, ARM_L1W}) {
        if ((arm == ARM_L0N && !cell.no_ahead_arm) || (arm == ARM_L1W && !cell.write_arm)) continue;
        // A new frame: no animation is placed yet.
        ++cache.frame;
        if (cell.workers) {
          std::vector<std::thread> workers;
          for (size_t worker = 0; worker < worker_processors.size(); ++worker) {
            workers.emplace_back([&, worker] {
              SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << worker_processors[worker]);
              // Each word written back as it is: the store takes the line for this core.
              const auto write_words = [](uint8_t* base, size_t first_byte, size_t end_byte) {
                for (size_t offset = first_byte; offset < end_byte; offset += sizeof(uint32_t)) {
                  auto* word = reinterpret_cast<volatile uint32_t*>(base + offset);
                  *word = *word;
                }
              };
              for (size_t index = worker; index < cell.items; index += worker_processors.size()) {
                write_words(items[index], 0x6c, 0xbc);
              }
              for (size_t record = worker; record < animations.size(); record += worker_processors.size()) {
                write_words(animations[record], 0x4, 0x24);
              }
            });
          }
          for (std::thread& worker : workers) {
            worker.join();
          }
        } else {
          const uint64_t flush_start = __rdtsc();
          FlushCaches(flush_buffer);
          const uint64_t stamps = __rdtsc() - flush_start;
          flush_stamps += stamps;
          longest_flush = std::max(longest_flush, stamps);
          shortest_flush = std::min(shortest_flush, stamps);
          ++flushes;
        }
        pack_warm.prefetches = arm == ARM_L1;
        model = {.ahead_prefetch = arm != ARM_L0N};
        uint32_t cursor = 0;
        uint32_t written = 0;
        const uint64_t start = __rdtsc();
        for (uint32_t texture_index = 0; texture_index < cell.textures && cursor < cell.items; ++texture_index) {
          if (arm == ARM_L1W) {
            SweepsWithWriteIntent(list.data(), cursor, cell.items);
          }
          PackEntry(&cache, &context, cell.flag, list.data(), texture_index, &cursor, cell.items, &written);
        }
        const uint64_t stamps = __rdtsc() - start;
        counts_hold = counts_hold && model.items_read == cell.items_read;
        ns_an_item[arm].push_back(static_cast<double>(stamps) * ns_a_stamp / static_cast<double>(model.items_read));
        if (rep == 0) {
          std::printf("  %s %-3s first rep: %u calls, %llu items read (the cell's own count %llu), cursor %u of %u, "
                      "%u records\n",
                      cell.name, ARM_NAMES[arm], model.calls, model.items_read, cell.items_read, cursor, cell.items,
                      written);
        }
      }
    }
    std::array<Stats, ARM_COUNT> cell_stats = {};
    for (size_t arm = 0; arm < ARM_COUNT; ++arm) {
      if (!ns_an_item[arm].empty()) {
        cell_stats[arm] = StatsOf(ns_an_item[arm]);
      }
    }
    if (flushes == 0) {
      std::printf("  %s flush: none (the workers write the loop's lines)\n", cell.name);
    } else {
      std::printf("  %s flush: %zu MB read and written before each of %u reps, mean %.1f ms (shortest %.1f, longest %.1f)\n",
                  cell.name, FLUSH_BYTES >> 20, flushes, static_cast<double>(flush_stamps) * ns_a_stamp / 1e6 / flushes,
                  static_cast<double>(shortest_flush) * ns_a_stamp / 1e6,
                  static_cast<double>(longest_flush) * ns_a_stamp / 1e6);
      // A flush that takes no time did not run: 512 MB cannot pass through a core in under 5 ms.
      if (static_cast<double>(shortest_flush) * ns_a_stamp / 1e6 < 5.0) {
        std::printf("FAIL: %s: a flush took under 5 ms: the caches were not flushed\n", cell.name);
        flushes_ran = false;
      }
    }
    return cell_stats;
  };
  std::array<std::array<Stats, ARM_COUNT>, CELLS.size()> stats = {};
  for (size_t cell_index = 0; cell_index < CELLS.size() && flushes_ran; ++cell_index) {
    stats[cell_index] = run_cell(CELLS[cell_index], 0x5eed0000 + cell_index, LAYOUTS.front(), (check_only ? 1 : REPS));
  }
  if (!flushes_ran) return 1;
  if (!counts_hold) {
    std::printf("FAIL: the model's loop read another number of items than a cell's own count\n");
    return 1;
  }
  if (check_only) {
    std::printf("CHECK: every cell's arms ran once and the model read each cell's own item count; no timing, no verdict\n");
    // The probe, a step a line: the same seed, so the same shuffles, under each layout.
    for (const Layout& layout : LAYOUTS) {
      const std::array<Stats, ARM_COUNT> probe = run_cell(PROBE, 0x5eedf00d, layout, 5);
      std::printf("PROBE P (2048 items, one call, 5 reps, median ns per item read): L0 %.2f, L0' %.2f, L0n %.2f, L1 %.2f, "
                  "L0n / L0 %.3f: %s\n",
                  probe[ARM_L0].median, probe[ARM_L0_AGAIN].median, probe[ARM_L0N].median, probe[ARM_L1].median,
                  probe[ARM_L0N].median / probe[ARM_L0].median, layout.name);
    }
    const std::array<Stats, ARM_COUNT> own_records = run_cell(PROBE_OWN_RECORDS, 0x5eedf00d, LAYOUTS.front(), 5);
    std::printf("PROBE P1 (as P, a record for every instance: 342 rows): L0 %.2f, L0' %.2f, L0n %.2f, L1 %.2f, L0n / L0 "
                "%.3f: %s\n",
                own_records[ARM_L0].median, own_records[ARM_L0_AGAIN].median, own_records[ARM_L0N].median,
                own_records[ARM_L1].median, own_records[ARM_L0N].median / own_records[ARM_L0].median, LAYOUTS.front().name);
    return ((flushes_ran && counts_hold) ? 0 : 1);
  }

  std::printf("\ncell arm   median ns/item   sd of the median   (9 reps, main thread on logical processor %lu, %zu "
              "workers)\n",
              main_processor, worker_processors.size());
  for (size_t cell_index = 0; cell_index < CELLS.size(); ++cell_index) {
    for (size_t arm = 0; arm < ARM_COUNT; ++arm) {
      if (stats[cell_index][arm].median == 0) continue;
      std::printf("%-4s %-4s %15.2f %18.2f\n", CELLS[cell_index].name, ARM_NAMES[arm], stats[cell_index][arm].median,
                  stats[cell_index][arm].median_sd);
    }
  }
  // The bars, as the heading states them.
  const auto median = [&](size_t cell_index, Arm arm) { return stats[cell_index][arm].median; };
  const auto noise = [&](size_t cell_index, Arm left, Arm right) {
    return std::max(std::abs(median(cell_index, ARM_L0) - median(cell_index, ARM_L0_AGAIN)),
                    2 * std::hypot(stats[cell_index][left].median_sd, stats[cell_index][right].median_sd));
  };
  const auto gains = [&](size_t cell_index) {
    return median(cell_index, ARM_L1) < median(cell_index, ARM_L0) - noise(cell_index, ARM_L1, ARM_L0);
  };
  const auto not_slower = [&](size_t cell_index) {
    return median(cell_index, ARM_L1) <= median(cell_index, ARM_L0) + noise(cell_index, ARM_L1, ARM_L0);
  };
  enum CellIndex : uint8_t { C1, C2, C3, C4, C5, C6, C7 };
  const bool floor_holds = median(C2, ARM_L0) >= 30.0;
  const double ahead_ratio = median(C2, ARM_L0N) / median(C2, ARM_L0);
  const bool ratio_holds = ahead_ratio >= 1.10 && ahead_ratio <= 1.40;
  const int gain_cells = (gains(C1) ? 1 : 0) + (gains(C2) ? 1 : 0);
  const bool small_holds = not_slower(C3);
  const bool others_hold = not_slower(C4) && not_slower(C5) && not_slower(C6) && not_slower(C7);
  const bool write_intent =
      median(C5, ARM_L1W) < median(C5, ARM_L1) - noise(C5, ARM_L1W, ARM_L1)
      && median(C1, ARM_L1W) <= median(C1, ARM_L1) + noise(C1, ARM_L1W, ARM_L1);
  std::printf("\n");
  for (size_t cell_index = 0; cell_index < CELLS.size(); ++cell_index) {
    std::printf("%s: L1 - L0 = %+.2f ns/item (%+.1f %%), noise %.2f, reach c = %.3f\n", CELLS[cell_index].name,
                median(cell_index, ARM_L1) - median(cell_index, ARM_L0),
                100.0 * (median(cell_index, ARM_L1) - median(cell_index, ARM_L0)) / median(cell_index, ARM_L0),
                noise(cell_index, ARM_L1, ARM_L0),
                std::min(1.0, 512.0 * CELLS[cell_index].textures / static_cast<double>(CELLS[cell_index].items_read)));
  }
  std::printf("F-LAB  (C2 L0 >= 30 ns): %s (%.2f)\n", (floor_holds ? "holds" : "FAILS"), median(C2, ARM_L0));
  std::printf("F-LAB2 (C2 L0n / L0 in 1.10..1.40): %s (%.3f)\n", (ratio_holds ? "holds" : "FAILS"), ahead_ratio);
  std::printf("L-FW1  (gain at C1 and C2): C1 %s, C2 %s\n", (gains(C1) ? "passes" : "fails"),
              (gains(C2) ? "passes" : "fails"));
  std::printf("L-FW2  (C3 not slower): %s\n", (small_holds ? "passes" : "FAILS"));
  std::printf("L-FW3  (C4, C5, C6, C7 not slower): C4 %s, C5 %s, C6 %s, C7 %s\n", (not_slower(C4) ? "passes" : "FAILS"),
              (not_slower(C5) ? "passes" : "FAILS"), (not_slower(C6) ? "passes" : "FAILS"),
              (not_slower(C7) ? "passes" : "FAILS"));
  std::printf("L-FW4  (prefetch kind, no park reason): %s (C5 L1w - L1 = %+.2f, noise %.2f; C1 L1w - L1 = %+.2f, noise "
              "%.2f)\n",
              (write_intent ? "PREFETCHW for the instance lines" : "prefetcht0 stays"),
              median(C5, ARM_L1W) - median(C5, ARM_L1), noise(C5, ARM_L1W, ARM_L1),
              median(C1, ARM_L1W) - median(C1, ARM_L1), noise(C1, ARM_L1W, ARM_L1));
  if (!floor_holds || !ratio_holds) {
    std::printf("VERDICT L-FW: INVALID (the model does not miss as the game does: fix the model, never the bar)\n");
    return 3;
  }
  if (!small_holds || !others_hold || gain_cells == 0) {
    std::printf("VERDICT L-FW: FAIL (%s)\n", ((small_holds && others_hold) ? "no gain at C1 and C2" : "slower in a cell"));
    return 2;
  }
  std::printf("VERDICT L-FW: %s\n", ((gain_cells == 2) ? "PASS" : (gains(C1) ? "PASS (mixed: no gain at C2)" : "PASS (mixed: no gain at C1)")));
  return 0;
}
