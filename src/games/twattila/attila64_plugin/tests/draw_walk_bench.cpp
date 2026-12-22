/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the soldier walk's prefetch stub and the part copy's AVX stub (game_code.hpp) cost and save, on the game's own
// loop and copy; the work around them is made up with the game's offsets and widths. Every arm runs in every round, in
// turn; ns a soldier or a part over all threads and rounds, the checksums must be equal.
// draw_walk_bench.exe <the game's Linux executable> walk <threads> <soldiers a thread> <filler> <cold | cached | sprites | touched> [stub.bin ...]
// draw_walk_bench.exe <the game's Linux executable> part <threads> <pool MB> <filler> [stub.bin ...]
// draw_walk_bench.exe <the game's Linux executable> block <threads> <pool MB> [stub.bin ...]
// A stub.bin is one more arm: raw code whose last four bytes are its jump back's distance.

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../game_code.hpp"
#include "../patcher.hpp"
#include "../plugin_block.h"
#include "fake_loader.hpp"
#include "soldier_layout.hpp"

namespace twattila::attila64_plugin::test {
namespace {

constexpr const Site& LOOP = SITES[LABEL_SOLDIERS_AHEAD_A5AA70];
constexpr const Site& COPY = SITES[LABEL_PART_COPY_33F2907];
constexpr uint32_t COPY_END = 0x33f2ae5;
constexpr uint32_t PIECE = 50;  // soldiers the game's parallel loop hands a thread at once
constexpr uint32_t ROUNDS = 40;
constexpr uint32_t SLOTS = 10;  // parts a soldier
constexpr size_t FLUSH_BYTES = size_t{24} << 20;

template <typename T>
T& At(void* base, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(base) + offset);
}
uint64_t Work(uint64_t state, uint32_t steps) {
  for (uint32_t step = 0; step < steps; ++step) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
  }
  return state;
}
double nanoseconds_a_tick = 0;
int64_t Ticks() {
  LARGE_INTEGER ticks;
  QueryPerformanceCounter(&ticks);
  return ticks.QuadPart;
}

struct Arm {
  std::string name;
  std::array<uint8_t, SITE_MAX_LENGTH> bytes = {};  // what stands on the site
  std::vector<double> samples;
  std::vector<uint64_t> sums;
};
std::vector<Arm> arms;

void AddArm(const Site& site, const std::string& name, std::vector<uint8_t> code) {
  Arm arm = {.name = name};
  std::memcpy(arm.bytes.data(), site.window.data() + SITE_MARGIN, site.length);
  if (!code.empty()) {
    auto* stub = static_cast<uint8_t*>(FakeCodeNearGame(code.size() + 64));
    const uint32_t exit = (&site == &LOOP) ? LOOP.address + LOOP.length : COPY_END;
    const auto back = static_cast<int32_t>(static_cast<intptr_t>(exit) - reinterpret_cast<intptr_t>(stub + code.size()));
    std::memcpy(code.data() + code.size() - 4, &back, 4);
    std::ranges::copy(code, stub);
    const auto there = static_cast<int32_t>(reinterpret_cast<intptr_t>(stub) - static_cast<intptr_t>(site.address + 5));
    arm.bytes.fill(0xcc);
    arm.bytes[0] = 0xe9;
    std::memcpy(arm.bytes.data() + 1, &there, 4);
  }
  arms.push_back(std::move(arm));
}
void AddFiles(const Site& site, int first, int argc, wchar_t** argv) {
  for (int index = first; index < argc; ++index) {
    std::ifstream file(argv[index], std::ios::binary);
    const std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::wstring_view name(argv[index]);
    name.remove_prefix(name.find_last_of(L"\\/") + 1);
    if (code.size() > 5) AddArm(site, std::string(name.begin(), name.end()), code);
  }
}

// One worker a thread, all at a gate before each run; `prepare` is off the clock, `run` returns its checksum.
template <typename Make>
void RunArms(const Site& site, uint32_t threads, uint32_t units, Make make) {
  const auto turns = static_cast<uint32_t>(ROUNDS * arms.size());
  std::atomic<uint32_t> ready = 0;
  std::atomic<uint32_t> gate = 0;
  std::atomic<uint32_t> prepared = 0;
  std::vector<std::vector<std::pair<double, uint64_t>>> results(threads);
  std::vector<std::thread> workers;
  const auto arm_of = [](uint32_t turn) { return (turn + (turn / arms.size())) % arms.size(); };
  for (uint32_t id = 0; id < threads; ++id) {
    workers.emplace_back([&, id] {
      SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << id);
      auto worker = make(id);
      ready.fetch_add(1);
      while (ready.load() < threads) _mm_pause();
      for (uint32_t turn = 0; turn < turns; ++turn) {
        worker.Prepare();
        prepared.fetch_add(1);
        while (gate.load() <= turn) _mm_pause();
        // Another thread changed the code behind the gate.
        std::array<int, 4> cpu = {};
        __cpuid(cpu.data(), 0);
        const int64_t begin = Ticks();
        const uint64_t sum = worker.Run();
        results[id].emplace_back(static_cast<double>(Ticks() - begin) * nanoseconds_a_tick / units, sum);
      }
    });
  }
  for (uint32_t turn = 0; turn < turns; ++turn) {
    while (prepared.load() < threads * (turn + 1)) _mm_pause();
    std::memcpy(reinterpret_cast<void*>(uintptr_t{site.address}), arms[arm_of(turn)].bytes.data(), site.length);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(uintptr_t{site.address}), site.length);
    gate.store(turn + 1);
  }
  for (std::thread& worker : workers) worker.join();
  // The first round warms up.
  for (auto turn = static_cast<uint32_t>(arms.size()); turn < turns; ++turn) {
    for (const auto& result : results) {
      arms[arm_of(turn)].samples.push_back(result[turn].first);
      arms[arm_of(turn)].sums.push_back(result[turn].second);
    }
  }
}

int Report(bool net) {
  bool equal = true;
  for (Arm& arm : arms) {
    std::ranges::sort(arm.samples);
    // The arm that jumps over the block leaves the copy as it was: its sum is another.
    equal = equal && (arm.sums == arms[0].sums || (net && &arm == &arms.back()));
  }
  const auto at = [](const Arm& arm, double part) {
    return arm.samples[static_cast<size_t>(part * static_cast<double>(arm.samples.size() - 1))];
  };
  // What is not the block's time.
  const double around = net ? at(arms.back(), 0.5) : 0;
  for (const Arm& arm : arms) {
    const double median = at(arm, 0.5);
    std::printf("  %-20s p10 %8.1f  median %8.1f  p95 %8.1f ns | median %+7.1f ns, %+6.1f %%\n", arm.name.c_str(), at(arm, 0.1),
                median, at(arm, 0.95), median - at(arms[0], 0.5), 100 * ((median - around) / (at(arms[0], 0.5) - around) - 1));
  }
  std::printf("  sums %s\n", equal ? "equal" : "DIFFER");
  return equal ? 0 : 1;
}

// ---- the soldier walk ----

enum class Case : uint8_t { COLD, CACHED, SPRITES, TOUCHED };
thread_local uint64_t walk_state = 0;
thread_local uint8_t* walk_records = nullptr;
thread_local const uint32_t* walk_next = nullptr;
uint32_t walk_filler = 0;

// The game's draw function by its reads and writes of a soldier's own data, `walk_filler` steps of work between them.
void ATTILA64_GAME_CALL DrawSoldier(void* /*display*/, uint8_t* tracker) {
  uint8_t* record = walk_records + (size_t{*walk_next++} * 0x120);
  At<uint8_t>(tracker, 0x2a9) &= 0xbf;
  uint64_t state = Work(walk_state, walk_filler) + At<uint64_t>(tracker, 0xf0);
  state = Work(state ^ At<uint32_t>(At<uint8_t*>(tracker, OBJECT_BODY), BODY_READ), walk_filler * 3);
  state += At<uint64_t>(tracker, 0x138) + At<uint16_t>(tracker, 0x2a8);
  At<uint64_t>(record, 8) = state;
  const uint8_t mode = At<uint8_t>(record, RECORD_MODE);
  if ((mode & 0x40) == 0) {
    state = Work(state, walk_filler);
    uint8_t* model = At<uint8_t*>(tracker, OBJECT_MODEL);
    uint8_t* slots = At<uint8_t*>(model, MODEL_LIST);
    uint8_t* definition = At<uint8_t*>(model, MODEL_DEFINITION);
    state += At<uint32_t>(definition, 0x30);
    uint8_t* parts = At<uint8_t*>(definition, 0x10);
    for (uint32_t slot = 0; slot < At<uint32_t>(definition, 0xc); ++slot) {
      if (slots[slot * 12] == 0) continue;
      uint8_t* node = At<uint8_t*>(parts, slot * 0x30);
      state = Work(state ^ At<uint32_t>(node, ((slot & 1) != 0) ? 0x20 : 0x80), walk_filler) + At<uint64_t>(node, 0x50);
    }
  }
  walk_state = state;
}
std::array<uint8_t, 0x30> scene = {};
std::array<void*, 0x108 / 8> scene_node_table = {};
void* scene_node = scene_node_table.data();
void* ATTILA64_GAME_CALL SceneOf(void* /*env*/) { return scene.data(); }
uint32_t ATTILA64_GAME_CALL SceneQuery() { return 1; }

struct Walker {
  uint32_t soldiers = 0;
  Case kind = Case::COLD;
  uint32_t passes = 1;
  std::vector<uint32_t> list;
  std::vector<uint8_t*> trackers;
  std::vector<uint8_t> records;
  std::vector<uint8_t> flush;
  std::vector<uint8_t*>* touch = nullptr;  // another thread's trackers
  std::array<uint8_t, 0x450> display = {};
  std::array<uint8_t, 0x10> holder = {};
  std::array<uint8_t, 0x30> self = {};
  uint64_t kept = 0;

  void Prepare() {
    if (kind == Case::CACHED) return;
    for (size_t offset = 0; offset < flush.size(); offset += 64) kept += flush[offset]++;
    if (kind == Case::TOUCHED) {
      for (uint8_t* tracker : *touch) At<uint8_t>(tracker, 0x2b0) += 1;
    }
  }
  uint64_t Run() {
    walk_state = 88172645463325252;
    walk_records = records.data();
    At<void*>(display.data(), 0x88) = trackers.data();
    At<void*>(display.data(), 0x448) = records.data();
    At<void*>(holder.data(), 8) = list.data();
    At<void*>(self.data(), 0) = display.data();
    At<void*>(self.data(), 8) = holder.data();
    for (uint32_t pass = 0; pass < passes; ++pass) {
      walk_next = list.data();
      for (uint32_t begin = 0; begin < soldiers; begin += PIECE) {
        const std::array<uint32_t, 2> range = {begin, std::min(begin + PIECE, soldiers)};
        reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*, const uint32_t*)>(0xa5a9b0)(self.data(), range.data());
      }
    }
    return walk_state;
  }
};

int BenchWalk(uint32_t threads, uint32_t soldiers, Case kind) {
  WriteJump(0xb9a1a0, reinterpret_cast<void*>(&SceneOf));
  WriteJump(0xa56ad0, reinterpret_cast<void*>(&DrawSoldier));
  scene_node_table[0x100 / 8] = reinterpret_cast<void*>(&SceneQuery);
  At<void*>(scene.data(), 0x28) = &scene_node;
  std::mt19937 random(7);
  const auto shared = [&random](uint32_t count, size_t bytes) {
    std::vector<uint8_t*> objects;
    for (uint32_t index = 0; index < count; ++index) {
      objects.push_back(static_cast<uint8_t*>(std::calloc(1, bytes)));
      std::free(std::malloc((random() % 512) + 16));
    }
    std::ranges::shuffle(objects, random);
    return objects;
  };
  const std::vector<uint8_t*> nodes = shared(5000, 0xd0);
  const std::vector<uint8_t*> definitions = shared(600, 0x70);
  for (uint8_t* definition : definitions) {
    At<uint32_t>(definition, 0xc) = SLOTS;
    auto* parts = static_cast<uint8_t*>(std::calloc(SLOTS, 0x30));
    At<uint8_t*>(definition, 0x10) = parts;
    for (uint32_t slot = 0; slot < SLOTS; ++slot) At<uint8_t*>(parts, slot * 0x30) = nodes[random() % nodes.size()];
  }
  std::vector<std::vector<uint8_t*>> touched(threads);
  RunArms(LOOP, threads, soldiers * ((kind == Case::CACHED) ? 200 : 1), [&](uint32_t id) {
    Walker walker = {.soldiers = soldiers, .kind = kind, .passes = (kind == Case::CACHED) ? 200u : 1u};
    std::mt19937 own(id + 99);
    walker.records.resize(size_t{soldiers} * 0x120);
    walker.flush.resize((kind == Case::CACHED) ? 0 : FLUSH_BYTES);
    for (uint32_t index = 0; index < soldiers; ++index) {
      auto* tracker = static_cast<uint8_t*>(std::calloc(1, 0x408));
      auto* model = static_cast<uint8_t*>(std::calloc(1, 0x28));
      auto* slots = static_cast<uint8_t*>(std::calloc(SLOTS, 12));
      for (uint32_t slot = 0; slot < SLOTS; ++slot) slots[slot * 12] = ((own() % 10) != 0) ? 1 : 0;
      At<void*>(tracker, OBJECT_BODY) = std::calloc(1, 0x500);
      At<void*>(tracker, OBJECT_MODEL) = model;
      At<void*>(model, MODEL_LIST) = slots;
      At<void*>(model, MODEL_DEFINITION) = definitions[own() % definitions.size()];
      walker.trackers.push_back(tracker);
      walker.list.push_back(index);
      walker.records[(size_t{index} * 0x120) + RECORD_MODE] = (kind == Case::SPRITES) ? 0x42 : 0x02;
    }
    std::ranges::shuffle(walker.trackers, own);
    for (uint32_t index = 0; index < soldiers; ++index) {
      At<void*>(walker.trackers[index], OBJECT_RECORD) = walker.records.data() + (size_t{index} * 0x120);
    }
    touched[id] = walker.trackers;
    walker.touch = &touched[(id + 1) % threads];
    return walker;
  });
  return Report(false);
}

// ---- the part copy ----

constexpr size_t INSTANCE_BYTES = 268;
constexpr size_t BLOCK_BYTES = 3960;  // the game's block of instances
constexpr size_t BLOCK_STRIDE = 4096;
constexpr uint32_t PARTS = 16000;
constexpr uint32_t MESHES = 600;
constexpr size_t MESH_BYTES = 0x800;

// Runs the copy at 0x33f2907 as the game does: r15 the caller's record, rsp the frame. The frame keeps our own rsp.
extern "C" __attribute__((naked)) void draw_walk_copy(const uint8_t* /*record*/, uint8_t* /*frame*/, uintptr_t /*site*/) {
  __asm__(
      ".intel_syntax noprefix\n"
      "push r15\n mov r15, rcx\n mov [rdx + 0x3e8], rsp\n mov rsp, rdx\n jmp r8\n"
      ".att_syntax\n");
}
__attribute__((naked)) void CopyEnd() {
  __asm__(
      ".intel_syntax noprefix\n"
      "mov rsp, [rsp + 0x3e8]\n pop r15\n ret\n"
      ".att_syntax\n");
}
std::vector<uint8_t> mesh_memory;
std::vector<uint32_t> append_counts;  // four a mesh and thread, a line's quarter apart as the game's

struct Parts {
  uint32_t id = 0;
  uint32_t filler = 0;
  bool whole = true;
  uint8_t* pool = nullptr;
  std::vector<uint32_t> order;
  std::vector<uint32_t> picks;
  std::vector<uint8_t*> items;
  size_t block = 0;

  void Prepare() { block = (block + 7) % order.size(); }
  uint64_t Run() {
    alignas(64) std::array<uint8_t, 0x140> record = {};
    alignas(64) std::array<uint8_t, 0x440> frame_memory = {};
    // rsp at a call's inside, as the game's frame.
    uint8_t* frame = frame_memory.data();
    uint8_t* copy = frame + 0x2a0;
    uint64_t state = 0x9e3779b97f4a7c15;
    uint64_t sum = 0;
    size_t at = 0;
    size_t used = 0;
    uint8_t* memory = pool + (size_t{order[at]} * BLOCK_STRIDE);
    for (uint32_t part = 0; part < PARTS; ++part) {
      // The caller's nine small stores into its record.
      __asm__ volatile(
          "movq %[v], 0x8(%[p])\nmovups 0x20(%[p]), %%xmm0\nmovups %%xmm0, 0x108(%[p])\nmovq $0, 0x68(%[p])\n"
          "movq %[v], 0xb8(%[p])\nmovq %[v], 0xc0(%[p])\nmovl %k[v], 0xc8(%[p])\nmovl %k[v], 0xcc(%[p])\n"
          "movl %k[v], 0xd0(%[p])\nmovq %[v], 0xd4(%[p])\n"
          : : [p] "r"(record.data()), [v] "r"(state) : "xmm0", "memory");
      draw_walk_copy(record.data(), frame, COPY.address);
      if (whole) state = Work(state, filler);
      sum += At<uint64_t>(copy, 0xb8) + At<uint32_t>(copy, 0xcc) + At<uint64_t>(copy, 0x68);
      if (used + INSTANCE_BYTES > BLOCK_BYTES) {
        at = (at + 1) % order.size();
        memory = pool + (size_t{order[(block + at) % order.size()]} * BLOCK_STRIDE);
        used = 0;
      }
      uint8_t* instance = memory + used;
      used += INSTANCE_BYTES;
      // The new instance's 40 stores, by the game's widths and offsets.
      __asm__ volatile(
          "movups 0x0(%[l]), %%xmm0\nmovups 0x20(%[l]), %%xmm1\nmovss 0xd4(%[l]), %%xmm2\nmovq %[v], 0x0(%[q])\n"
          "movups %%xmm0, 0x28(%[q])\nmovups %%xmm0, 0x18(%[q])\nmovups %%xmm0, 0x8(%[q])\nmovups 0xb8(%[l]), %%xmm4\n"
          "movups 0xc4(%[l]), %%xmm5\nmovups %%xmm5, 0x44(%[q])\nmovups %%xmm4, 0x38(%[q])\nmovss %%xmm2, 0x54(%[q])\n"
          "movss %%xmm2, 0x58(%[q])\nmovq $0, 0x60(%[q])\nmovl $-1, 0x68(%[q])\nmovl $-1, 0x6c(%[q])\nmovq %[v], 0x70(%[q])\n"
          "movq %[v], 0x80(%[q])\nmovups %%xmm1, 0x88(%[q])\nmovups %%xmm1, 0x98(%[q])\nmovups %%xmm1, 0xa8(%[q])\n"
          "movl $0, 0xb8(%[q])\nmovss %%xmm2, 0xbc(%[q])\nmovss %%xmm2, 0xc0(%[q])\nmovss %%xmm2, 0xc4(%[q])\n"
          "movss %%xmm2, 0xc8(%[q])\nmovss %%xmm2, 0xcc(%[q])\nmovss %%xmm2, 0xd0(%[q])\nmovss %%xmm2, 0xd4(%[q])\n"
          "movss %%xmm2, 0xd8(%[q])\nmovss %%xmm2, 0xdc(%[q])\nmovss %%xmm2, 0xe0(%[q])\nmovss %%xmm2, 0xe4(%[q])\n"
          "movups %%xmm1, 0xe8(%[q])\nmovq %[v], 0xf8(%[q])\nmovl $1, 0x100(%[q])\nmovl $-1, 0x104(%[q])\nmovq %[v], 0x78(%[q])\n"
          : : [l] "r"(copy), [q] "r"(instance), [v] "r"(state) : "xmm0", "xmm1", "xmm2", "xmm4", "xmm5", "memory");
      if (!whole) continue;
      const uint32_t mesh = picks[part % picks.size()];
      for (uint32_t view = 0; view < 4; ++view) {
        uint8_t* head = mesh_memory.data() + (size_t{mesh} * MESH_BYTES) + 0x3a8 + (size_t{view} * 0x30);
        uint32_t& count = append_counts[((((size_t{mesh} * 4) + view) * 32) + id) * 4];
        items[((((size_t{mesh} * 4) + view) % 4096) * 512) + (count++ & 511)] = instance;
        *reinterpret_cast<volatile uint8_t*>(head + 0x28) = 1;
        state = Work(state, 4);
      }
      state = Work(state, 12);
    }
    return sum + state;
  }
};

int BenchParts(uint32_t threads, size_t pool_mb, uint32_t filler, bool whole) {
  WriteJump(COPY_END, reinterpret_cast<void*>(&CopyEnd));
  mesh_memory.resize(MESHES * MESH_BYTES);
  append_counts.resize(size_t{MESHES} * 4 * 32 * 4);
  RunArms(COPY, threads, PARTS, [&](uint32_t id) {
    Parts parts = {.id = id, .filler = filler, .whole = whole};
    std::mt19937 own(id + 1);
    const size_t blocks = (pool_mb << 20) / BLOCK_STRIDE / threads;
    parts.pool = static_cast<uint8_t*>(VirtualAlloc(nullptr, blocks * BLOCK_STRIDE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    std::memset(parts.pool, 1, blocks * BLOCK_STRIDE);
    for (uint32_t index = 0; index < blocks; ++index) parts.order.push_back(index);
    std::ranges::shuffle(parts.order, own);
    for (uint32_t index = 0; index < PARTS; ++index) parts.picks.push_back(own() % MESHES);
    parts.items.resize(size_t{4096} * 512);
    return parts;
  });
  return Report(!whole);
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  const std::wstring_view what = (argc > 4) ? argv[2] : L"";
  if ((what != L"walk" || argc < 7) && (what != L"part" || argc < 6) && what != L"block") {
    std::printf("SKIPPED: see the head of draw_walk_bench.cpp for the arguments\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  if (!HasGameLayout()) {
    std::printf("FAIL: the made-up soldiers do not have the game's layout\n");
    return 1;
  }
  LARGE_INTEGER frequency;
  QueryPerformanceFrequency(&frequency);
  nanoseconds_a_tick = 1e9 / static_cast<double>(frequency.QuadPart);
  const auto threads = std::clamp<uint32_t>(_wtoi(argv[3]), 1, 32);
  for (int index = 2; index < argc && index < 7; ++index) std::printf("%ls ", argv[index]);
  std::printf("\n");
  if (what == L"walk") {
    constexpr std::array<std::pair<std::wstring_view, Case>, 4> CASES = {
        {{L"cold", Case::COLD}, {L"cached", Case::CACHED}, {L"sprites", Case::SPRITES}, {L"touched", Case::TOUCHED}}};
    const auto found = std::ranges::find(CASES, std::wstring_view(argv[6]), &std::pair<std::wstring_view, Case>::first);
    if (found == CASES.end()) return EXIT_SKIPPED;
    walk_filler = _wtoi(argv[5]);
    AddArm(LOOP, "the game's", {});
    AddArm(LOOP, "soldiers ahead", {game_code::SOLDIERS_AHEAD.begin(), game_code::SOLDIERS_AHEAD.end()});
    AddFiles(LOOP, 7, argc, argv);
    return BenchWalk(threads, _wtoi(argv[4]), found->second);
  }
  const bool whole = what == L"part";
  AddArm(COPY, "the game's", {});
  AddArm(COPY, "part copy avx", {game_code::PART_COPY_AVX.begin(), game_code::PART_COPY_AVX.end()});
  AddFiles(COPY, whole ? 6 : 5, argc, argv);
  if (!whole) AddArm(COPY, "no copy", {0xe9, 0, 0, 0, 0});
  return BenchParts(threads, _wtoi(argv[4]), whole ? _wtoi(argv[5]) : 0, whole);
}
