/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Main's time in the soldier pack (pack_rows.hpp behind PackEntry, as shipped) against the game's own function, on
// made-up armies shaped as the traces have them. One process is one start of the bench; its runner starts five and
// judges the medians (the bars are the runner's).
// pack_rows_bench.exe <the game's Linux executable> <seed> <frames> <busy threads> <list: 6 7 10 19 | short> <arm,arm,...>
//
// Layout as in a battle with Keep Render Core Free on: main alone on one whole core, one busy thread (the battle step)
// on a second one, everything else (the pool, the game's 12 task threads, the other busy threads) on the rest of the
// cores with the largest cache. A busy thread walks through 8 MB, as the neighbours' work does: without them the
// game's loop is too cheap. Before every frame the 12 task threads write every part and animation, so the lines lie
// in other cores' caches; the upload is those threads copying the records' bones.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;

constexpr uint32_t NONE = 0xffffffff;
constexpr uintptr_t GAME_PACK = 0x3416d50;
constexpr uintptr_t GAME_PREPARE = 0x33f5500;
constexpr uintptr_t GAME_VIEW_LOOP = 0x33f5670;
constexpr uint32_t TASK_THREADS = 12;
constexpr uint32_t WARM_FRAMES = 50;
constexpr uint32_t TEXTURES = 10;
constexpr uint32_t ROWS = 512;
constexpr uint32_t ROW_BONES = 256;
constexpr size_t BONE_BYTES = 48;
constexpr size_t ANIMATION_HEAD = 0x28;
constexpr size_t PART_BYTES = 0x10c;
constexpr size_t MESH_BLOCK_BYTES = 0xf78;  // the game's block of parts
constexpr uint32_t SHORT_CALLS = 20;        // a frame

using PrepareFn = void(ATTILA64_GAME_CALL*)(void* node, void* context, bool flag) noexcept;
using ViewLoopFn = bool(ATTILA64_GAME_CALL*)(void* cache, void* context, bool flag, void* list, uint32_t* cursor,
                                             uint32_t end) noexcept;

double microseconds_a_tick = 0;
double Microseconds() { return static_cast<double>(pack_rows::Now()) * microseconds_a_tick; }

// The game's task threads: one job at a time, main takes part.
std::atomic<uint32_t> task_job = 0;
std::atomic<uint32_t> tasks_left = 0;
std::atomic<uint32_t> task_chunk = 0;
void (*task_work)() = nullptr;
void TaskThread() {
  uint32_t seen = 0;
  for (;;) {
    for (uint32_t spins = 0; task_job.load(std::memory_order_acquire) == seen; ++spins) {
      if (spins < 200) {
        _mm_pause();
      } else {
        WaitOnAddress(&task_job, &seen, sizeof(seen), INFINITE);
      }
    }
    seen = task_job.load(std::memory_order_acquire);
    task_work();
    tasks_left.fetch_sub(1, std::memory_order_acq_rel);
  }
}
void RunTasks(void (*work)()) {
  task_work = work;
  task_chunk.store(0);
  tasks_left.store(TASK_THREADS);
  task_job.fetch_add(1, std::memory_order_acq_rel);
  WakeByAddressAll(&task_job);
  work();
  while (tasks_left.load(std::memory_order_acquire) != 0) _mm_pause();
}

struct Army {
  std::vector<uint8_t*> parts;
  std::vector<uint32_t> part_animation;
  std::vector<uint8_t*> animations;
  std::vector<uint32_t> bones;
  std::vector<uint8_t*> list;
  uint32_t count = 0;       // of the list, without its padding
  uint32_t rest_first = 0;  // the view that is packed again when the list does not fit; `count`: none
  std::vector<uint8_t> node = std::vector<uint8_t>(0xf00);
  std::array<uint8_t*, TEXTURES> textures = {};
  std::array<std::array<uint64_t, 2>, TEXTURES> texture_objects = {};
};
Army army;

uint8_t* TakeMemory(size_t bytes, size_t align) {
  constexpr size_t BLOCK = size_t{256} << 10;
  static uint8_t* block = nullptr;
  static size_t used = BLOCK;
  used = (used + align - 1) & ~(align - 1);
  if (used + bytes > BLOCK) {
    block = static_cast<uint8_t*>(VirtualAlloc(nullptr, BLOCK, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    used = 0;
  }
  uint8_t* taken = block + used;
  used += bytes;
  return taken;
}

// Soldier types whose runs in the list have the trace's lengths: log-normal with a mean of 320 parts and half of all
// parts in runs of 937 or more (sigma^2 = 2 ln(937 / 320), mu = ln 320 - sigma^2 / 2), at most 6,274. Every soldier has 12
// parts among its type's 14 meshes and one animation; a view sees 55 % of the soldiers.
void MakeArmy(const std::vector<uint32_t>& views, uint32_t rest_views, uint32_t seed) {
  constexpr uint32_t MESHES = 14;
  constexpr uint32_t PARTS = 12;
  constexpr double SEEN = 0.55;
  std::mt19937 random(seed);
  const double sigma = std::sqrt(2 * std::log(937. / 320.));
  std::lognormal_distribution<double> run_length(std::log(320.) - (sigma * sigma / 2), sigma);
  std::vector<std::vector<uint32_t>> meshes;
  const uint32_t view_parts = *std::ranges::max_element(views);
  double seen_parts = 0;
  while (seen_parts < view_parts * 1.02) {
    const double run = std::clamp(run_length(random), 4., 6274.);
    const auto soldiers = static_cast<uint32_t>(std::ceil(run * MESHES / (PARTS * SEEN)));
    const size_t first_mesh = meshes.size();
    meshes.resize(first_mesh + MESHES);
    for (uint32_t soldier = 0; soldier < soldiers; ++soldier) {
      constexpr std::array<uint32_t, 3> NEEDS = {40, 56, 64};
      const auto animation = static_cast<uint32_t>(army.animations.size());
      army.bones.push_back(NEEDS[random() % NEEDS.size()]);
      army.animations.push_back(TakeMemory(ANIMATION_HEAD + (army.bones.back() * BONE_BYTES), 16));
      std::array<uint32_t, MESHES> order = {};
      std::iota(order.begin(), order.end(), 0);
      std::ranges::shuffle(order, random);
      for (uint32_t part = 0; part < PARTS; ++part) {
        meshes[first_mesh + order[part]].push_back(static_cast<uint32_t>(army.part_animation.size()));
        army.part_animation.push_back(animation);
      }
    }
    seen_parts += soldiers * PARTS * SEEN;
  }
  // A mesh's parts lie one behind the other in its own blocks.
  army.parts.resize(army.part_animation.size());
  for (const std::vector<uint32_t>& mesh : meshes) {
    uint8_t* block = nullptr;
    size_t used = MESH_BLOCK_BYTES;
    for (const uint32_t part : mesh) {
      if (used + PART_BYTES > MESH_BLOCK_BYTES) {
        block = TakeMemory(MESH_BLOCK_BYTES, 8);
        used = 0;
      }
      army.parts[part] = block + used;
      used += PART_BYTES;
    }
  }
  std::vector<uint32_t> firsts;
  for (const uint32_t wanted : views) {
    firsts.push_back(static_cast<uint32_t>(army.list.size()));
    std::vector<bool> seen(army.animations.size());
    for (size_t animation = 0; animation < seen.size(); ++animation) {
      seen[animation] = std::uniform_real_distribution<double>(0, 1)(random) < SEEN;
    }
    for (std::vector<uint32_t> mesh : meshes) {
      std::ranges::shuffle(mesh, random);
      for (const uint32_t part : mesh) {
        if (seen[army.part_animation[part]] && army.list.size() - firsts.back() < wanted) army.list.push_back(army.parts[part]);
      }
    }
  }
  army.count = static_cast<uint32_t>(army.list.size());
  army.rest_first = ((rest_views != 0) ? firsts[firsts.size() - rest_views] : army.count);
  for (uint32_t padding = 0; padding < 64; ++padding) army.list.push_back(army.parts[0]);
}

void WriteArmy() {
  constexpr uint32_t CHUNK = 256;
  const auto animations = static_cast<uint32_t>(army.animations.size());
  const auto total = static_cast<uint32_t>(animations + army.parts.size());
  for (;;) {
    const uint32_t chunk = task_chunk.fetch_add(CHUNK);
    if (chunk >= total) return;
    for (uint32_t index = chunk; index < std::min(chunk + CHUNK, total); ++index) {
      if (index < animations) {
        uint8_t* animation = army.animations[index];
        std::memset(animation + ANIMATION_HEAD, static_cast<int>(index), army.bones[index] * BONE_BYTES);
        At<uint32_t>(animation, 4) = army.bones[index];
        At<uint8_t*>(animation, 8) = animation + ANIMATION_HEAD;
        At<uint64_t>(animation, 0x10) = 0;
        At<std::array<uint32_t, 3>>(animation, 0x18) = {0, NONE, NONE};
      } else {
        const uint32_t part_index = index - animations;
        uint8_t* part = army.parts[part_index];
        std::memset(part, 0, PART_BYTES);
        At<uint32_t>(part, 0x6c) = NONE;
        At<uint8_t*>(part, 0x70) = army.animations[army.part_animation[part_index]];
        At<uint8_t*>(part, 0x80) = part;
      }
    }
  }
}

// The upload: every record's bones into one texture's worth of memory.
std::vector<uint8_t> texture_memory(size_t{ROWS} * ROW_BONES * BONE_BYTES);
double upload_us = 0;
uint64_t records_uploaded = 0;
uint64_t uploads = 0;
// Ours: each call's join, read at the next upload and at the frame's end.
std::vector<double>* joins = nullptr;
int64_t joined = 0;
void NoteJoin() {
  if (joins != nullptr && pack_rows::times.join != joined) {
    joins->push_back(static_cast<double>(pack_rows::times.join - joined) * microseconds_a_tick);
  }
  joined = pack_rows::times.join;
}
void CopyRecords() {
  constexpr uint32_t CHUNK = 32;
  const uint8_t* cache = army.node.data() + pack_window::NODE_CACHE;
  const uint32_t count = *reinterpret_cast<const uint32_t*>(cache + 0x24);
  const auto* records = *reinterpret_cast<const pack_rows::Record* const*>(cache + 0x28);
  for (;;) {
    const uint32_t chunk = task_chunk.fetch_add(CHUNK);
    if (chunk >= count) return;
    for (uint32_t index = chunk; index < std::min(chunk + CHUNK, count); ++index) {
      const pack_rows::Record& record = records[index];
      auto* animation = static_cast<uint8_t*>(record.animation);
      std::memcpy(texture_memory.data() + (((size_t{record.row} * ROW_BONES) + record.used) * BONE_BYTES),
                  At<const void*>(animation, 8), At<uint32_t>(animation, 4) * BONE_BYTES);
      At<uint8_t>(animation, 1) = 1;
    }
  }
}
ATTILA64_GAME_CALL void UploadBody(uint8_t* closure, void* /*range*/) noexcept {
  const double start = Microseconds();
  records_uploaded += At<uint32_t>(At<uint8_t*>(closure, 8), 0x24);
  ++uploads;
  NoteJoin();
  RunTasks(&CopyRecords);
  upload_us += Microseconds() - start;
}
ATTILA64_GAME_CALL bool Map(void*, void*, uint32_t, uint32_t, void** data, uint32_t* pitch) noexcept {
  *data = texture_memory.data();
  *pitch = ROW_BONES * BONE_BYTES;
  return true;
}
ATTILA64_GAME_CALL void Unmap(void*, void*, uint32_t) noexcept {}
ATTILA64_GAME_CALL uint32_t TextureRows(void*) noexcept { return ROWS; }
std::array<void*, 32> texture_table = {};
std::array<void*, 16> device_table = {};
void* device_texture = device_table.data();
ATTILA64_GAME_CALL void* DeviceTexture(void*) noexcept { return &device_texture; }
ATTILA64_GAME_CALL void* GameMalloc(uint64_t size, uint32_t) noexcept { return HeapAlloc(GetProcessHeap(), 0, size); }
ATTILA64_GAME_CALL void GameFree(void* freed) noexcept { HeapFree(GetProcessHeap(), 0, freed); }

// What a frame wrote: both words of every part, the place of every animation, where the loops stopped.
uint64_t FrameHash(uint64_t cursors) {
  uint64_t hash = cursors;
  const auto add = [&hash](uint64_t value) { hash = (hash ^ value) * 0x9e3779b97f4a7c15u; hash ^= hash >> 29; };
  for (uint8_t* part : army.parts) add((uint64_t{At<uint32_t>(part, 0x6c)} << 32) | At<uint32_t>(part, 0xb8));
  for (uint8_t* animation : army.animations) add((uint64_t{At<uint32_t>(animation, 0x1c)} << 32) | At<uint32_t>(animation, 0x20));
  return hash;
}

// The arms by name: game (PerfFix's look-ahead of 8 in its loop), again (the same once more: the noise), bare (the game's
// file as it is), and ours: s or k (simple, keep), the helpers, w and the wait arm, n for the nearer prefetches.
struct Arm {
  std::string name;
  bool ours = false;
  bool look_ahead = false;
  uint32_t helpers = 0;
  bool keep = false;
  bool near_prefetch = false;
  pack_rows::WaitArm wait = pack_rows::WAIT_ARM_DEFAULT;
  std::vector<double> main_us;
  std::vector<double> upload_us;
  std::vector<double> wait_us;
  std::vector<double> join_us;
  uint64_t different = 0;
};
Arm ParseArm(std::string_view name) {
  Arm arm = {.name = std::string(name)};
  if (name == "game" || name == "again") {
    arm.look_ahead = true;
  } else if (name != "bare") {
    arm.ours = true;
    arm.keep = name[0] == 'k';
    arm.helpers = static_cast<uint32_t>(name[1] - '0');
    if (const size_t wait = name.find('w'); wait != std::string_view::npos) {
      arm.wait = static_cast<pack_rows::WaitArm>(name[wait + 1] - '0');
    }
    arm.near_prefetch = name.ends_with('n');
  }
  return arm;
}

DWORD main_thread = 0;
std::array<uint8_t, 7> loop_top = {};
uint8_t* look_ahead_block = nullptr;
void SetArm(const Arm& arm) {
  // PerfFix's form: a jump behind the loop's first instruction to a block that prefetches 8 parts ahead.
  auto* top = reinterpret_cast<uint8_t*>(uintptr_t{pack_rows::LOOP_TOP});
  std::memcpy(top, loop_top.data(), loop_top.size());
  if (arm.look_ahead) {
    const auto distance = static_cast<int32_t>(look_ahead_block - (top + 7));
    top[2] = 0xe9;
    std::memcpy(top + 3, &distance, sizeof(distance));
  }
  FlushInstructionCache(GetCurrentProcess(), top, loop_top.size());
  pack_rows::state.main_tid.store(arm.ours ? main_thread : 0);
  pack_rows::state.helper_count = arm.helpers;
  pack_rows::state.keep = arm.keep;
  pack_rows::state.key = {};
  pack_rows::state.list_ahead = (arm.near_prefetch ? 32 : 64);
  pack_rows::state.animation_ahead = (arm.near_prefetch ? 16 : 32);
  if (pack_rows::state.wait_arm != arm.wait) {
    pack_rows::state.wait_arm = arm.wait;
    for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
      SetThreadPriority(node_clears::state.threads[index],
                        ((arm.wait == pack_rows::WAIT_RAISED) ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL));
    }
  }
  pack_rows::times = {};
  uint8_t* cache = army.node.data() + pack_window::NODE_CACHE;
  At<uint32_t>(cache, 0x30) = 7;  // the same generation and first texture for every arm
  At<uint32_t>(cache, 0x34) = 0;
  At<uint8_t>(army.node.data(), 0xd70) = 0;
  upload_us = 0;
}

void RunFrame(Arm* arm, uint64_t* hash) {
  RunTasks(&WriteArmy);
  SetArm(*arm);
  joins = (arm->ours ? &arm->join_us : nullptr);
  joined = 0;
  const double start = Microseconds();
  reinterpret_cast<PrepareFn>(GAME_PREPARE)(army.node.data(), nullptr, false);
  uint32_t cursor = At<uint32_t>(army.node.data(), 0xe10);
  uint64_t cursors = cursor;
  if (army.rest_first < army.count) {
    cursor = std::max(cursor, army.rest_first);
    reinterpret_cast<ViewLoopFn>(GAME_VIEW_LOOP)(army.node.data() + pack_window::NODE_CACHE, nullptr, false,
                                                 army.node.data() + 0x140, &cursor, army.count);
    cursors = (cursors << 32) | cursor;
  }
  arm->main_us.push_back(Microseconds() - start - upload_us);
  arm->upload_us.push_back(upload_us);
  arm->wait_us.push_back(static_cast<double>(pack_rows::times.wait) * microseconds_a_tick);
  NoteJoin();
  *hash = FrameHash(cursors);
}

double Quantile(std::vector<double> values, double share) {
  if (values.empty()) return 0;
  std::ranges::sort(values);
  return values[static_cast<size_t>(share * static_cast<double>(values.size() - 1))];
}

int Bench(std::vector<Arm> arms, uint32_t frames, uint32_t seed) {
  std::mt19937 random(seed);
  std::vector<size_t> order(arms.size());
  std::iota(order.begin(), order.end(), 0);
  std::vector<uint64_t> hashes(arms.size());
  uint64_t calls = 0;
  for (uint32_t frame = 0; frame < WARM_FRAMES + frames; ++frame) {
    std::ranges::shuffle(order, random);
    if (frame == WARM_FRAMES) {
      for (Arm& arm : arms) {
        arm.main_us.clear();
        arm.upload_us.clear();
        arm.wait_us.clear();
        arm.join_us.clear();
      }
    }
    for (const size_t index : order) {
      const uint64_t before = uploads;
      RunFrame(&arms[index], &hashes[index]);
      calls = uploads - before;
    }
    for (size_t index = 1; index < arms.size(); ++index) arms[index].different += ((hashes[index] != hashes[0]) ? 1 : 0);
  }
  // The control: two parts of one block swapped have to show.
  uint64_t control = 0;
  if (const auto ours = std::ranges::find(arms, true, &Arm::ours); ours != arms.end()) {
    Arm swapped = *ours;
    pack_rows::state.pause = [](pack_rows::PausePoint point, uint32_t block) {
      if (point != pack_rows::PAUSE_WRITE || block != 1) return;
      auto& places = pack_rows::ring.places[1];
      const auto other = std::ranges::find_if(places, [&](uint32_t place) { return place != places[0]; });
      std::swap(places[0], *other);
    };
    RunFrame(&swapped, &control);
    pack_rows::state.pause = nullptr;
    std::printf("control: a swapped part is %s\n", ((control != hashes[0]) ? "seen" : "NOT SEEN"));
  }
  std::printf("frame: %llu calls, %u parts listed, %.0f records a call\n", calls, army.count,
              static_cast<double>(records_uploaded) / static_cast<double>(uploads));
  for (const Arm& arm : arms) {
    std::printf("row %s main %.1f p95 %.1f ns %.2f upload %.1f wait %.1f join50 %.2f join99 %.2f joinmax %.1f different %llu\n",
                arm.name.c_str(), Quantile(arm.main_us, .5), Quantile(arm.main_us, .95), Quantile(arm.main_us, .5) * 1000 / army.count,
                Quantile(arm.upload_us, .5), Quantile(arm.wait_us, .5), Quantile(arm.join_us, .5), Quantile(arm.join_us, .99), Quantile(arm.join_us, 1),
                arm.different);
  }
  return 0;
}

// Short lists: single calls over distinct cold places of the list, the arms by turns.
int BenchShort(std::vector<Arm> arms, uint32_t frames, uint32_t seed) {
  constexpr std::array<uint32_t, 5> SIZES = {2048, 3000, 4096, 6000, 8000};
  std::mt19937 random(seed);
  std::vector<std::array<std::vector<double>, SIZES.size()>> times(arms.size());
  std::array<uint32_t, SHORT_CALLS> places = {};
  std::iota(places.begin(), places.end(), 0);
  const uint32_t stride = army.count / SHORT_CALLS;
  if (stride < SIZES.back()) return 1;
  for (uint32_t frame = 0; frame < WARM_FRAMES + frames; ++frame) {
    RunTasks(&WriteArmy);
    std::ranges::shuffle(places, random);
    for (uint32_t call = 0; call < SHORT_CALLS; ++call) {
      const size_t arm = (call + frame) % arms.size();
      const size_t size = (call / arms.size()) % SIZES.size();
      SetArm(arms[arm]);
      uint32_t cursor = places[call] * stride;
      const uint32_t end = cursor + SIZES[size];
      uint32_t written = 0;
      const double start = Microseconds();
      reinterpret_cast<PackFn>(GAME_PACK)(army.node.data() + pack_window::NODE_CACHE, nullptr, false, army.node.data() + 0x140,
                                          0, &cursor, end, &written);
      if (frame >= WARM_FRAMES) times[arm][size].push_back(Microseconds() - start - upload_us);
    }
  }
  for (size_t arm = 0; arm < arms.size(); ++arm) {
    for (size_t size = 0; size < SIZES.size(); ++size) {
      std::printf("short %s %u main %.2f p95 %.2f calls %zu\n", arms[arm].name.c_str(), SIZES[size], Quantile(times[arm][size], .5),
                  Quantile(times[arm][size], .95), times[arm][size].size());
    }
  }
  return 0;
}

// The logical CPUs of the largest third-level cache, core by core.
std::vector<uint64_t> CoresOfLargestCache() {
  const auto entries = [](LOGICAL_PROCESSOR_RELATIONSHIP relation, auto&& visit) {
    DWORD length = 0;
    GetLogicalProcessorInformationEx(relation, nullptr, &length);
    std::vector<uint8_t> buffer(length);
    GetLogicalProcessorInformationEx(relation, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length);
    for (DWORD offset = 0; offset < length;) {
      const auto* entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
      visit(*entry);
      offset += entry->Size;
    }
  };
  uint64_t cache_mask = 0;
  DWORD largest = 0;
  entries(RelationCache, [&](const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX& entry) {
    if (entry.Cache.Level == 3 && entry.Cache.CacheSize > largest) {
      largest = entry.Cache.CacheSize;
      cache_mask = entry.Cache.GroupMask.Mask;
    }
  });
  std::vector<uint64_t> cores;
  entries(RelationProcessorCore, [&](const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX& entry) {
    if (const uint64_t mask = entry.Processor.GroupMask[0].Mask & cache_mask; mask != 0) cores.push_back(mask);
  });
  std::printf("cores: %zu of the %lu MB cache, mask %#llx\n", cores.size(), largest >> 20, cache_mask);
  return cores;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 7) {
    std::printf("pack_rows_bench.exe <game file> <seed> <frames> <busy> <6|7|10|19|short> <arms>\n");
    return 1;
  }
  const auto seed = static_cast<uint32_t>(_wtoi(argv[2]));
  const auto frames = static_cast<uint32_t>(_wtoi(argv[3]));
  const auto busy = static_cast<uint32_t>(_wtoi(argv[4]));
  const std::wstring_view list = argv[5];
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  microseconds_a_tick = 1e6 / static_cast<double>(frequency.QuadPart);
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  main_thread = GetCurrentThreadId();

  const std::vector<uint64_t> cores = CoresOfLargestCache();
  if (cores.size() < 8) {
    std::printf("SKIPPED: fewer than 8 cores on one cache\n");
    return EXIT_SKIPPED;
  }
  const uint64_t all = std::accumulate(cores.begin(), cores.end(), uint64_t{0}, std::bit_or<>());
  const uint64_t others = all & ~cores[0] & ~cores[1];
  SetProcessAffinityMask(GetCurrentProcess(), all);
  SetThreadAffinityMask(GetCurrentThread(), cores[0]);
  const auto start_thread = [](auto&& work, uint64_t mask) {
    std::thread thread(work);
    SetThreadAffinityMask(thread.native_handle(), mask);
    thread.detach();
  };
  for (uint32_t index = 0; index < TASK_THREADS; ++index) start_thread(&TaskThread, others);
  for (uint32_t index = 0; index < busy; ++index) {
    start_thread([index] {
      std::vector<uint64_t> memory(size_t{1} << 20, 1);
      uint64_t state = index;
      static std::atomic<uint64_t> sink = 0;
      for (;;) {
        for (uint32_t step = 0; step < 4096; ++step) {
          state = (state * 6364136223846793005u) + 1;
          memory[state >> 44] += state;
        }
        sink.store(memory[state >> 44], std::memory_order_relaxed);
      }
    }, ((index == 0) ? cores[1] : others));
  }

  const auto jump = [](uintptr_t address, auto* function) { WriteJump(address, reinterpret_cast<void*>(function)); };
  jump(0x525f10, &GameMalloc);
  jump(0x525fd0, &GameFree);
  jump(0x30a9c90, &DeviceTexture);
  jump(0x34175e0, &UploadBody);
  texture_table[0xd8 / 8] = reinterpret_cast<void*>(&TextureRows);
  device_table[0x50 / 8] = reinterpret_cast<void*>(&Map);
  device_table[0x58 / 8] = reinterpret_cast<void*>(&Unmap);
  *reinterpret_cast<uint8_t*>(0x526e102) = 1;
  *reinterpret_cast<uint8_t*>(0x526e1d2) = 0;
  std::memcpy(loop_top.data(), reinterpret_cast<const void*>(uintptr_t{pack_rows::LOOP_TOP}), loop_top.size());
  // mov rcx, [rsp + 0x58]; mov rcx, [rcx + 8]; mov rcx, [rcx + rax * 8 + 64]; prefetcht0 [rcx + 0x70];
  // mov rcx, [rsp + 0x58]; jmp back
  constexpr std::array<uint8_t, 23> LOOK_AHEAD = {0x48, 0x8b, 0x4c, 0x24, 0x58, 0x48, 0x8b, 0x49, 0x08, 0x48, 0x8b, 0x4c,
                                                  0xc1, 0x40, 0x0f, 0x18, 0x49, 0x70, 0x48, 0x8b, 0x4c, 0x24, 0x58};
  look_ahead_block = static_cast<uint8_t*>(FakeCodeNearGame(LOOK_AHEAD.size() + 5));
  std::memcpy(look_ahead_block, LOOK_AHEAD.data(), LOOK_AHEAD.size());
  look_ahead_block[LOOK_AHEAD.size()] = 0xe9;
  const auto back = static_cast<int32_t>(reinterpret_cast<uint8_t*>(uintptr_t{pack_rows::LOOP_TOP} + 7)
                                         - (look_ahead_block + LOOK_AHEAD.size() + 5));
  std::memcpy(look_ahead_block + LOOK_AHEAD.size() + 1, &back, sizeof(back));
  constexpr std::array<uint8_t, 5> ENTRY = {0x55, 0x41, 0x57, 0x41, 0x56};
  originals[LABEL_PACK_ENTRY] = FakeHook(GAME_PACK, ENTRY.data(), static_cast<int>(ENTRY.size()), reinterpret_cast<void*>(&PackEntry));

  node_clears::state.help = &pack_rows::Help;
  node_clears::StartPool(api);
  pack_rows::state.times_on = true;
  pack_rows::Start(reinterpret_cast<PackFn>(originals[LABEL_PACK_ENTRY]), api);
  pack_rows::state.loader = nullptr;  // no line of the times
  for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
    SetThreadAffinityMask(node_clears::state.threads[index], others);
  }

  if (list == L"10") {
    MakeArmy({185500, 172000}, 0, 1);
  } else if (list == L"19") {
    MakeArmy({178500, 178500, 178500, 178500}, 1, 1);
  } else if (list == L"7") {
    MakeArmy({105000, 105000}, 0, 1);
  } else if (list == L"short") {
    MakeArmy({180000}, 0, 1);  // one view: no part twice, so every call's are cold
  } else {
    MakeArmy({90000, 90000}, 0, 1);
  }
  uint8_t* node = army.node.data();
  At<uint32_t>(node, 0x11c) = 1;
  At<uint32_t>(node, 0x140) = At<uint32_t>(node, 0x144) = army.count;
  At<uint8_t**>(node, 0x148) = army.list.data();
  uint8_t* cache = node + pack_window::NODE_CACHE;
  At<uint32_t>(cache, 0) = At<uint32_t>(cache, 4) = TEXTURES;
  At<uint8_t**>(cache, 8) = army.textures.data();
  for (uint32_t index = 0; index < TEXTURES; ++index) {
    army.texture_objects[index][0] = reinterpret_cast<uintptr_t>(texture_table.data());
    army.textures[index] = reinterpret_cast<uint8_t*>(&army.texture_objects[index]);
  }
  At<uint32_t>(cache, 0x10) = ROW_BONES;
  At<uint32_t>(cache, 0x14) = ROW_BONES * 3;

  std::vector<Arm> arms;
  for (std::wstring_view rest = argv[6]; !rest.empty();) {
    const size_t comma = std::min(rest.find(L','), rest.size());
    const std::string name(rest.begin(), rest.begin() + static_cast<ptrdiff_t>(comma));
    arms.push_back(ParseArm(name));
    rest.remove_prefix(std::min(comma + 1, rest.size()));
  }
  const int result = ((list == L"short") ? BenchShort(std::move(arms), frames, seed) : Bench(std::move(arms), frames, seed));
  // The threads never end.
  TerminateProcess(GetCurrentProcess(), static_cast<UINT>(result));
  return result;
}
