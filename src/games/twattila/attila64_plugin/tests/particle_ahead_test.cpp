/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The particle sums counted ahead (particle_ahead.hpp and the particle sum row's hooks, as shipped) on the game's own
// code: the game's sum is the referee, its per-type count and its emitter tables are what the thread runs, on made-up
// effects. Only its two string functions are stand-ins (its heap does not run here), and the view pass and the node
// update are the cases' own.
// particle_ahead_test.exe <the game's Linux executable> [rounds | -bench]; exit code = failures, 77 = did not run.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using particle_ahead::At;

constexpr uint32_t SCENE_NODES_TOTAL = 2000;
constexpr size_t ARENA_BYTES = size_t{16} << 20;
constexpr uintptr_t COUNTED_EMITTER = 0x3c5f750;
constexpr std::array<uintptr_t, 6> EMITTER_TABLES = {0x3c5f6e0, COUNTED_EMITTER, 0x3c5f7c0, 0x3c5f830, 0x3c5f8a0, 0x3c5f910};

// Memory for the cases' effects that can be taken away whole: a read after that ends the test.
struct Arena {
  uint8_t* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  size_t used = 0;
  uint8_t* Take(size_t bytes) {
    uint8_t* taken = memory + used;
    used += (bytes + 15) & ~size_t{15};
    if (used > ARENA_BYTES) std::abort();
    std::memset(taken, 0, bytes);
    return taken;
  }
  void Protect(DWORD protect) const {
    DWORD old = 0;
    VirtualProtect(memory, ARENA_BYTES, protect, &old);
  }
};

struct Key {
  uint32_t length;
  const char* bytes;
};
constexpr Key EMPTY_KEY = {5, "empty"};
constexpr Key DELETED_KEY = {4, "dead"};
constexpr Key TYPE_KEY = {4, "fire"};
ATTILA64_GAME_CALL void CopyString(Key* to, const Key* from) noexcept { *to = *from; }
ATTILA64_GAME_CALL void EndString(Key* /*string*/) noexcept {}

// The pass, the update and the walk: what the case wants done inside.
std::function<void()> in_pass;
ATTILA64_GAME_CALL void GamePass(void* /*render*/, void* /*context*/, const void* /*viewport*/, uintptr_t /*face*/) noexcept {
  if (in_pass) {
    in_pass();
  }
}
std::function<void()> in_update;
ATTILA64_GAME_CALL void GameUpdate(uint8_t* /*node*/, float /*step*/) noexcept {
  if (in_update) {
    in_update();
  }
}
ATTILA64_GAME_CALL void GameWalk(uint8_t* /*node*/, float /*first_float*/, float /*second_float*/) noexcept {
  if (in_update) {
    in_update();
  }
}

// An emitter table of the cases' own: its count runs `emitter_hook` on every thread, then answers 3.
std::function<void()> emitter_hook;
ATTILA64_GAME_CALL uint32_t HookedCount(const uint8_t* /*emitter*/) noexcept {
  emitter_hook();
  return 3;
}
std::array<void*, 16> hooked_table = {};

DWORD main_thread = 0;
const auto game_sum = reinterpret_cast<ParticleSumFn>(uintptr_t{0x32fba50});

uint8_t* AddEmitter(Arena* arena, std::mt19937* random, uintptr_t table) {
  std::uniform_real_distribution<float> number(0.01f, 40.f);
  uint8_t* emitter = arena->Take(0x120);
  uint8_t* definition = arena->Take(0x100);
  At<uintptr_t>(emitter, 0) = table;
  At<uint32_t>(emitter, 0xc0) = ((*random)() % 8 != 0) ? 1 : 0;
  At<uint8_t>(emitter, 0x85) = ((*random)() % 8 == 0) ? 1 : 0;
  At<float>(emitter, 0xc) = number(*random);
  At<float>(emitter, 0x11c) = number(*random);
  At<uint8_t*>(emitter, 0x10) = definition;
  At<float>(definition, 0xfc) = number(*random);
  At<float>(definition, 0x94) = number(*random) * 0.1f;
  return emitter;
}
uint8_t* AddType(Arena* arena, std::mt19937* random, uint32_t effects, uint32_t emitters, uintptr_t table) {
  uint8_t* type = arena->Take(0x40);
  At<uint32_t>(type, EFFECT_TYPE_COUNT) = effects;
  uint8_t* entries = arena->Take(size_t{16} * std::max(1u, effects));
  At<uint8_t*>(type, 0x30) = entries;
  for (uint32_t index = 0; index < effects; ++index) {
    uint8_t* effect = arena->Take(0x90);
    At<uint8_t*>(entries, size_t{16} * index) = effect;
    const uint32_t count = ((emitters != 0) ? (*random)() % (emitters + 1) : 0);
    At<uint32_t>(effect, 0x7c) = count;
    At<uint8_t*>(effect, 0x80) = arena->Take(size_t{8} * std::max(1u, count));
    for (uint32_t emitter = 0; emitter < count; ++emitter) {
      At<uint8_t*>(At<uint8_t*>(effect, 0x80), size_t{8} * emitter) =
          AddEmitter(arena, random, ((table != 0) ? table : EMITTER_TABLES[(*random)() % EMITTER_TABLES.size()]));
    }
  }
  return type;
}
// An effects node with `slots` slots: about one in eight never used, one in eight given up (its value points at memory
// that cannot be read), one in eight without a type.
uint8_t* AddNode(Arena* arena, std::mt19937* random, uint32_t slots, uint32_t effects, uint32_t emitters, uintptr_t table = 0) {
  static uint8_t* const dead = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  uint8_t* node = arena->Take(0x240);
  At<uintptr_t>(node, 0) = particle_ahead::EFFECTS_NODE_TABLE;
  At<Key>(node, EFFECT_EMPTY_KEY) = EMPTY_KEY;
  At<Key>(node, EFFECT_DELETED_KEY) = DELETED_KEY;
  At<uint32_t>(node, EFFECT_TABLE_CAPACITY) = slots;
  uint8_t* table_slots = arena->Take(size_t{EFFECT_SLOT_BYTES} * std::max(1u, slots));
  At<uint8_t*>(node, EFFECT_TABLE_SLOTS) = table_slots;
  for (uint32_t index = 0; index < slots; ++index) {
    uint8_t* slot = table_slots + (index * EFFECT_SLOT_BYTES);
    const uint32_t kind = (table != 0) ? 7 : (*random)() % 8;
    At<Key>(slot, 0) = ((kind == 0) ? EMPTY_KEY : ((kind == 1) ? DELETED_KEY : TYPE_KEY));
    At<uint8_t*>(slot, EFFECT_SLOT_VALUE) =
        ((kind <= 1) ? dead : ((kind == 2) ? nullptr : AddType(arena, random, effects, emitters, table)));
  }
  return node;
}

// A node of `types` types with one effect each, whose one emitter (written to `emitters`) is of `table` and counted.
uint8_t* AddPlainNode(Arena* arena, std::mt19937* random, uint32_t types, uintptr_t table, std::vector<uint8_t*>* emitters) {
  uint8_t* node = AddNode(arena, random, types, 1, 0, table);
  for (uint32_t index = 0; index < types; ++index) {
    uint8_t* type = At<uint8_t*>(At<uint8_t*>(node, EFFECT_TABLE_SLOTS) + (index * EFFECT_SLOT_BYTES), EFFECT_SLOT_VALUE);
    uint8_t* effect = At<uint8_t*>(At<uint8_t*>(type, 0x30), 0);
    uint8_t* emitter = AddEmitter(arena, random, table);
    At<uint32_t>(emitter, 0xc0) = 1;
    At<uint8_t>(emitter, 0x85) = 0;
    At<float>(emitter, 0xc) = 100.f;
    At<uint32_t>(effect, 0x7c) = 1;
    At<uint8_t*>(effect, 0x80) = arena->Take(8);
    At<uint8_t*>(At<uint8_t*>(effect, 0x80), 0) = emitter;
    emitters->push_back(emitter);
  }
  return node;
}

// The live scene: a list of other nodes with the case's own at random places. Every Set is another scene, the one
// before it is gone: a read of it ends the test.
struct Scene {
  std::array<uint8_t, 0x20> render = {};
  std::array<uint8_t*, 2> pages = {
      static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)),
      static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))};
  std::array<uint64_t, 4> other_kind = {0x3c3c000};
  std::vector<uint8_t*> nodes;

  void Set(std::span<uint8_t* const> effect_nodes, std::mt19937* random) {
    nodes.assign(SCENE_NODES_TOTAL, reinterpret_cast<uint8_t*>(other_kind.data()));
    for (uint8_t* node : effect_nodes) {
      size_t place = 0;
      do {
        place = (*random)() % nodes.size();
      } while (nodes[place] != reinterpret_cast<uint8_t*>(other_kind.data()));
      nodes[place] = node;
    }
    std::swap(pages[0], pages[1]);
    DWORD old = 0;
    VirtualProtect(pages[0], 0x1000, PAGE_READWRITE, &old);
    VirtualProtect(pages[1], 0x1000, PAGE_NOACCESS, &old);
    At<uint8_t*>(render.data(), particle_ahead::RENDER_SCENE) = pages[0];
    At<uint32_t>(pages[0], particle_ahead::SCENE_NODE_COUNT) = static_cast<uint32_t>(nodes.size());
    At<uint8_t**>(pages[0], particle_ahead::SCENE_NODES) = nodes.data();
  }
};
Scene scene;

// The game's own call of the frame's pass, with the pass hook behind it.
void Frame(std::function<void()> inside) {
  in_pass = std::move(inside);
  reinterpret_cast<ViewPassFn>(FRAME_PASS_RETURN - 16)(scene.render.data(), nullptr, nullptr, 0);
  in_pass = nullptr;
}
void ResetRow(bool check) {
  particle_sum = {};
  particle_generation.store(1);
  particle_sum_thread.store(0);
  particle_ahead::state.count = 0;
  particle_ahead::state.generation = 0;
  particle_ahead::state.answered = 0;
  particle_ahead::state.late = 0;
  particle_ahead::state.cancelled.store(0);
  particle_ahead::state.fence_waits.store(0);
  particle_ahead::state.fence_longest_qpc.store(0);
  ApplyParticleSumKey(true, check);
  log_lines.clear();
}
bool WaitForJob(uint32_t state) {
  for (const uint64_t end = GetTickCount64() + 20000; GetTickCount64() < end;) {
    if (particle_ahead::state.job.load(std::memory_order_acquire) == state) return true;
    _mm_pause();
  }
  return false;
}
void SetModes(uint32_t mxcsr, uint16_t x87) {
  _mm_setcsr(mxcsr);
  __asm__ volatile("fldcw %0" : : "m"(x87));
}
bool LineWith(std::string_view text) {
  return std::ranges::any_of(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

// Random effects and float modes, against the game's own sum: every node's first and second question of every frame.
// `load`: busy threads beside it.
void TestRandom(uint64_t rounds, uint32_t load) {
  std::atomic<bool> stop = false;
  std::vector<std::thread> busy;
  for (uint32_t index = 0; index < load; ++index) {
    busy.emplace_back([&] {
      while (!stop.load(std::memory_order_relaxed)) _mm_pause();
    });
  }
  ResetRow(false);
  Arena arena;
  std::mt19937 random(1222 + load);
  std::vector<uint8_t*> nodes;
  uint64_t asked = 0;
  uint64_t wrong = 0;
  uint64_t jobs_not_done = 0;
  uint64_t answered = 0;
  const uint64_t game_total_before = particle_sum.misses;
  const uint64_t waits = wait_count::particle_fence.waits.load();
  const uint64_t past = wait_count::particle_fence.past_pauses.load();
  const int64_t past_ticks = wait_count::particle_fence.past_ticks.load();
  wait_count::particle_fence.past_longest.store(0);
  while (asked < rounds) {
    if (particle_sum.frames % 64 == 0) {
      // Another battle: other nodes at other places.
      arena.used = 0;
      nodes.clear();
      for (uint32_t count = 1 + (random() % EFFECT_NODE_LIMIT); count != 0; --count) {
        nodes.push_back(AddNode(&arena, &random, random() % 24, random() % 5, random() % 4));
      }
      scene.Set(nodes, &random);
    }
    // An update between two frames changes some effects.
    ParticleEpochEntry(nodes[0], 0.f);
    for (uint32_t change = 0; change < 4; ++change) {
      uint8_t* node = nodes[random() % nodes.size()];
      if (const uint32_t slots = At<uint32_t>(node, EFFECT_TABLE_CAPACITY); slots != 0) {
        uint8_t* slot = At<uint8_t*>(node, EFFECT_TABLE_SLOTS) + ((random() % slots) * EFFECT_SLOT_BYTES);
        At<Key>(slot, 0) = TYPE_KEY;
        if (arena.used < ARENA_BYTES - 0x40000) {
          At<uint8_t*>(slot, EFFECT_SLOT_VALUE) = AddType(&arena, &random, random() % 5, random() % 4, 0);
        }
      }
    }
    const uint32_t mxcsr = 0x1f80 | ((random() % 4) << 13);
    const uint16_t x87 = static_cast<uint16_t>(0x37f | ((random() % 4) << 10));
    const bool wait = random() % 4 != 0;
    const auto x87_default = uint16_t{0x37f};
    SetModes(mxcsr, x87);
    Frame([&] {
      const bool out = particle_ahead::state.generation == particle_generation.load();
      if (out && wait && !WaitForJob(particle_ahead::DONE)) {
        ++jobs_not_done;
      }
      for (uint8_t* node : nodes) {
        const uint32_t right = game_sum(node);
        wrong += (ParticleSumEntry(node) == right ? 0 : 1);
        wrong += (ParticleSumEntry(node) == right ? 0 : 1);
        ++asked;
      }
    });
    SetModes(0x1f80, x87_default);
  }
  answered = particle_ahead::state.answered;
  stop.store(true);
  for (std::thread& thread : busy) thread.join();
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  std::printf("  random, %u busy threads: %llu questions, %llu wrong, %llu answered ahead, late %llu, cancelled %llu, "
              "game sums %llu, fence waits %llu (longest %lld us)\n",
              load, asked, wrong, answered, particle_ahead::state.late, particle_ahead::state.cancelled.load(),
              particle_sum.misses - game_total_before, particle_ahead::state.fence_waits.load(),
              particle_ahead::state.fence_longest_qpc.load() * 1000000 / frequency.QuadPart);
  Expect(wrong == 0 && jobs_not_done == 0 && !particle_sum.ended && particle_sum.mismatches == 0,
         "random effects: every answer is the game's own sum");
  Expect(answered * 2 > asked, "random effects: most first questions are answered ahead");
  if constexpr (wait_count::ON) {
    const wait_count::Totals& fence = wait_count::particle_fence;
    const auto milliseconds = [&](int64_t counted) {
      return static_cast<double>(counted) * 1000.0 / static_cast<double>(frequency.QuadPart);
    };
    std::printf("  wait count, %u busy threads: %llu fences, past the pauses %llu (%.3f ms, longest %.4f ms)\n", load,
                fence.waits.load() - waits, fence.past_pauses.load() - past,
                milliseconds(fence.past_ticks.load() - past_ticks), milliseconds(fence.past_longest.load()));
    Expect(fence.waits.load() - waits == particle_ahead::state.fence_waits.load(),
           "wait count: as many fences as the row's own count");
  }
}

// Tables at and over the slot limit.
void TestLimit() {
  Arena arena;
  std::mt19937 random(1);
  for (const uint32_t slots : {1u, TABLE_SLOT_LIMIT, TABLE_SLOT_LIMIT + 1}) {
    arena.used = 0;
    uint8_t* node = AddNode(&arena, &random, slots, 2, 2);
    scene.Set(std::span<uint8_t* const>(&node, 1), &random);
    ResetRow(false);
    const uint32_t right = game_sum(node);
    Frame([&] { Expect(ParticleSumEntry(node) == right, "limit: the first frame's sum is the game's"); });
    Expect(particle_ahead::state.answered == 0 && particle_ahead::state.count == 0, "limit: no job before a node was asked for");
    const bool in = slots <= TABLE_SLOT_LIMIT;
    Frame([&] {
      Expect(!in || WaitForJob(particle_ahead::DONE), "limit: the job is done");
      Expect(ParticleSumEntry(node) == right && particle_ahead::state.answered == (in ? 1u : 0u)
                 && particle_ahead::state.count == (in ? 1u : 0u),
             "limit: a table up to the limit is counted ahead, a bigger one by the game");
    });
  }
}

// A node that must not be read, by our thread or by the hand-out: its memory is taken away before the frame.
void TestDeadNodes() {
  std::mt19937 random(2);
  Arena live;
  Arena dying;
  uint8_t* stays = AddNode(&live, &random, 8, 2, 2, COUNTED_EMITTER);
  uint8_t* dies = AddNode(&dying, &random, 8, 2, 2, COUNTED_EMITTER);
  const std::array both = {stays, dies};
  scene.Set(both, &random);
  ResetRow(false);
  const uint32_t right = game_sum(stays);
  Frame([&] {
    ParticleSumEntry(stays);
    ParticleSumEntry(dies);
  });
  // An update outside the frame, then the node's end: it leaves the scene's list, its memory is gone.
  ParticleEpochEntry(dies, 0.f);
  scene.Set(std::span<uint8_t* const>(&stays, 1), &random);
  dying.Protect(PAGE_NOACCESS);
  Frame([&] {
    Expect(particle_ahead::state.count == 1 && WaitForJob(particle_ahead::DONE) && ParticleSumEntry(stays) == right
               && particle_ahead::state.answered == 1,
           "dead node: not handed out, not read; the live one is counted ahead");
  });
  dying.Protect(PAGE_READWRITE);
  // Another kind of node at the dead one's address, in the live list: its table word is read, nothing else is.
  scene.Set(both, &random);
  Frame([&] {
    ParticleSumEntry(stays);
    ParticleSumEntry(dies);
  });
  At<uintptr_t>(dies, 0) = 0x3c3c000;
  uint8_t* gone = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  At<uint8_t*>(dies, EFFECT_TABLE_SLOTS) = gone;
  Frame([&] {
    Expect(particle_ahead::state.count == 1 && WaitForJob(particle_ahead::DONE), "another kind of node: not handed out");
  });
}

// The job's float modes are the asking thread's, and the check that must see a change does.
void TestCheckMode() {
  std::mt19937 random(3);
  Arena arena;
  uint8_t* node = AddNode(&arena, &random, 4, 2, 2, reinterpret_cast<uintptr_t>(hooked_table.data()));
  scene.Set(std::span<uint8_t* const>(&node, 1), &random);
  ResetRow(false);
  std::atomic<uint32_t> job_mxcsr = 0;
  std::atomic<uint32_t> job_x87 = 0;
  emitter_hook = [&] {
    if (GetCurrentThreadId() == main_thread) return;
    uint16_t x87 = 0;
    __asm__ volatile("fnstcw %0" : "=m"(x87));
    job_mxcsr = _mm_getcsr();
    job_x87 = x87;
  };
  Frame([&] { ParticleSumEntry(node); });
  SetModes(0x5f80, 0x77f);
  Frame([&] { WaitForJob(particle_ahead::DONE); });
  SetModes(0x1f80, 0x37f);
  Expect((job_mxcsr & 0x7f80) == 0x5f80 && (job_x87 & 0xf3f) == 0x73f, "modes: the job runs in the asking thread's");
  emitter_hook = [] {};

  // An emitter changed inside the pass, behind the job: check mode counts it and gives the game's number.
  arena.used = 0;
  std::vector<uint8_t*> emitters;
  node = AddPlainNode(&arena, &random, 1, COUNTED_EMITTER, &emitters);
  uint8_t* emitter = emitters[0];
  scene.Set(std::span<uint8_t* const>(&node, 1), &random);
  ResetRow(true);
  Frame([&] { ParticleSumEntry(node); });
  Frame([&] {
    Expect(WaitForJob(particle_ahead::DONE), "check mode: the job is done");
    Expect(ParticleSumEntry(node) == game_sum(node) && particle_sum.mismatches == 0 && particle_sum.hits == 1
               && particle_ahead::state.answered == 1,
           "check mode: the number counted ahead is compared with the game's");
  });
  Frame([&] {
    WaitForJob(particle_ahead::DONE);
    At<float>(emitter, 0xc) = 900.f;
    Expect(ParticleSumEntry(node) == game_sum(node) && particle_sum.mismatches == 1 && !particle_sum.ended,
           "check mode: an emitter changed inside the pass is a mismatch, the game's number is returned");
  });
  // The same change with an update around it: the finished job is of an older generation, so no answer and no mismatch.
  Frame([&] {
    WaitForJob(particle_ahead::DONE);
    ParticleEpochEntry(node, 0.f);
    At<float>(emitter, 0xc) = 400.f;
    const uint64_t answered = particle_ahead::state.answered;
    Expect(ParticleSumEntry(node) == game_sum(node) && particle_sum.mismatches == 1
               && particle_ahead::state.answered == answered && particle_sum.misses == 2,
           "an update behind a finished job: the game's own sum");
  });
  while (particle_sum.frames < CHECK_LINE_FRAMES) {
    Frame([&] {
      WaitForJob(particle_ahead::DONE);
      ParticleSumEntry(node);
    });
  }
  Expect(LineWith("hits 253, misses 2, mismatches 1, nodes 1, saved ") && LineWith(" ms/f, ahead 253, late 0, cancelled 0, fence waits 0 (longest 0 us)"),
         "check mode: the line has the thread's counters");
  // The line is written at its frame's start, that frame's own hit comes behind it. One sum of the game's can end within
  // one tick of the clock (100 ns), 254 can not.
  Expect(particle_sum.hits == 254, "check mode: the last frame's hit is counted behind the line");
  Expect(particle_sum.saved_qpc > 0, "check mode: the game's sums behind a hit are timed");
  if (failures != 0) {
    for (const std::string& line : log_lines) std::printf("  log: %s\n", line.c_str());
  }
}

// The sentinel in a player's session: one node's number counted ahead is wrong in every frame. Whatever its place among
// the frame's nodes and however often each is asked, the row ends within SENTINEL_HITS frames.
void TestSentinel() {
  std::mt19937 random(8);
  Arena arena;
  uint32_t found = 0;
  uint32_t cases = 0;
  for (uint32_t count = 1; count <= EFFECT_NODE_LIMIT; ++count) {
    for (uint32_t wrong = 0; wrong < count; ++wrong) {
      for (uint32_t questions = 1; questions <= 3; ++questions) {
        arena.used = 0;
        std::vector<uint8_t*> emitters;
        std::vector<uint8_t*> nodes;
        while (nodes.size() < count) nodes.push_back(AddPlainNode(&arena, &random, 1, COUNTED_EMITTER, &emitters));
        scene.Set(nodes, &random);
        ResetRow(false);
        for (uint64_t frame = 0; frame <= SENTINEL_HITS && !particle_sum.ended; ++frame) {
          Frame([&] {
            if (frame != 0) {
              WaitForJob(particle_ahead::DONE);
              At<float>(emitters[wrong], 0xc) = 900.f;
            }
            for (uint32_t question = 0; question < questions; ++question) {
              for (const uint8_t* node : nodes) ParticleSumEntry(node);
            }
            At<float>(emitters[wrong], 0xc) = 100.f;
          });
        }
        ++cases;
        found += (particle_sum.ended && particle_sum.mismatches == 1) ? 1 : 0;
      }
    }
  }
  Expect(found == cases, "sentinel: a number that is wrong in every frame ends the row, whichever node's it is");
}

// A question that comes too late tells the thread to stop and does not wait: the thread is out at its next type, inside
// the pass, and the job has no number for the other node either.
void TestLate() {
  std::mt19937 random(9);
  Arena arena;
  HANDLE inside = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE go_on = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::atomic<uint32_t> visits = 0;
  std::vector<uint8_t*> emitters;
  const auto table = reinterpret_cast<uintptr_t>(hooked_table.data());
  const std::array nodes = {AddPlainNode(&arena, &random, 40, table, &emitters),
                            AddPlainNode(&arena, &random, 7, table, &emitters)};
  scene.Set(nodes, &random);
  ResetRow(false);
  Frame([&] {
    for (const uint8_t* node : nodes) ParticleSumEntry(node);
  });
  emitter_hook = [&] {
    if (GetCurrentThreadId() == main_thread) return;
    if (visits.fetch_add(1) == 5) {
      SetEvent(inside);
      WaitForSingleObject(go_on, INFINITE);
    }
  };
  Frame([&] {
    WaitForSingleObject(inside, INFINITE);
    Expect(ParticleSumEntry(nodes[0]) == 3 * 40 && particle_ahead::state.late == 1
               && particle_ahead::state.job.load() == particle_ahead::STOPPING,
           "late: the game's own sum at once, and the thread is told to stop");
    SetEvent(go_on);
    Expect(WaitForJob(particle_ahead::IDLE) && visits.load() == 6, "late: the thread is out at its next type, inside the pass");
    Expect(ParticleSumEntry(nodes[1]) == 3 * 7 && ParticleSumEntry(nodes[1]) == 3 * 7 && particle_ahead::state.late == 2
               && particle_ahead::state.answered == 0,
           "late: the other node's number is the game's own too, counted once");
  });
  Expect(particle_ahead::state.fence_waits.load() == 0 && particle_ahead::state.cancelled.load() == 0,
         "late: nobody waited");
  emitter_hook = [] {};
  CloseHandle(inside);
  CloseHandle(go_on);
}

// The thread held back inside a job at a random type: the question gets the game's sum at once, the pass's end waits,
// and after it nothing of the game's is read (its memory is gone; for an update or a walk already when the game's
// function is entered).
void TestFence() {
  std::mt19937 random(4);
  Arena arena;
  HANDLE inside = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE go_on = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::atomic<uint32_t> visits = 0;
  std::atomic<uint32_t> hold_at = 0;
  constexpr uint32_t TYPES = 40;
  std::vector<uint8_t*> emitters;
  uint8_t* node = AddPlainNode(&arena, &random, TYPES, reinterpret_cast<uintptr_t>(hooked_table.data()), &emitters);
  // Keys that differ in their last byte only: a thread that goes on walking the table is still in it when the memory goes.
  constexpr uint32_t KEY_BYTES = 0x8000;
  std::array<std::string, 3> keys;
  for (size_t kind = 0; kind < keys.size(); ++kind) {
    keys[kind].assign(KEY_BYTES, 'k');
    keys[kind].back() = static_cast<char>('0' + kind);
  }
  At<Key>(node, EFFECT_EMPTY_KEY) = {KEY_BYTES, keys[0].data()};
  At<Key>(node, EFFECT_DELETED_KEY) = {KEY_BYTES, keys[1].data()};
  for (uint32_t index = 0; index < TYPES; ++index) {
    At<Key>(At<uint8_t*>(node, EFFECT_TABLE_SLOTS), index * EFFECT_SLOT_BYTES) = {KEY_BYTES, keys[2].data()};
  }
  scene.Set(std::span<uint8_t* const>(&node, 1), &random);
  emitter_hook = [&] {
    if (GetCurrentThreadId() == main_thread) return;
    if (visits.fetch_add(1) == hold_at.load()) {
      SetEvent(inside);
      WaitForSingleObject(go_on, INFINITE);
    }
  };
  const uint64_t waits = wait_count::particle_fence.waits.load();
  const uint64_t past = wait_count::particle_fence.past_pauses.load();
  const uint64_t waits_elsewhere = wait_count::particle_fence_elsewhere.waits.load();
  const uint64_t past_elsewhere = wait_count::particle_fence_elsewhere.past_pauses.load();
  // The way out: 0 the pass's end, 1 a node update inside the pass, 2 an effect walk inside it, 3 an update on another
  // thread. In every second set of four nobody asks first, so the way out finds the job running and not told to stop.
  for (uint32_t round = 0; round < 40; ++round) {
    ResetRow(false);
    visits = 1000;
    Frame([&] { ParticleSumEntry(node); });
    visits = 0;
    hold_at = random() % TYPES;
    std::thread later;
    bool right = false;
    uint64_t released = 0;
    uint64_t fenced = 0;
    const uint32_t way = round % 4;
    Frame([&] {
      WaitForSingleObject(inside, INFINITE);
      const bool asks = round / 4 % 2 == 0;
      right = (!asks || ParticleSumEntry(node) == 3 * TYPES) && particle_ahead::state.late == (asks ? 1u : 0u)
              && particle_ahead::state.answered == 0 && particle_ahead::state.fence_waits.load() == 0;
      later = std::thread([&] {
        Sleep(50);
        released = GetTickCount64();
        SetEvent(go_on);
      });
      in_update = [&] { arena.Protect(PAGE_NOACCESS); };
      if (way == 1) {
        ParticleEpochEntry(node, 0.f);
      } else if (way == 2) {
        EffectWalkEntry(node, 0.f, 0.f);
      } else if (way == 3) {
        std::thread([&] { ParticleEpochEntry(node, 0.f); }).join();
      }
      in_update = nullptr;
      if (way != 0) {
        fenced = GetTickCount64();
        arena.Protect(PAGE_NOACCESS);
      }
    });
    if (way == 0) {
      fenced = GetTickCount64();
      arena.Protect(PAGE_NOACCESS);
    }
    later.join();
    Sleep(2);
    arena.Protect(PAGE_READWRITE);
    Expect(right, "fence: a sum asked for while the job runs is the game's own, at once");
    Expect(released != 0 && fenced >= released && particle_ahead::state.fence_waits.load() == 1
               && particle_ahead::state.fence_longest_qpc.load() > 0,
           "fence: it ends only when the thread has gone on");
    Expect(visits.load() == hold_at.load() + 1 && particle_ahead::state.job.load() == particle_ahead::IDLE,
           "fence: a stopped job counts no further type and is not a finished one");
  }
  // The lab build's count: each of the 40 held fences is past the pauses, a quarter of them on another thread.
  if constexpr (wait_count::ON) {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    Expect(wait_count::particle_fence.waits.load() == waits + 30 && wait_count::particle_fence.past_pauses.load() == past + 30
               && wait_count::particle_fence_elsewhere.waits.load() == waits_elsewhere + 10
               && wait_count::particle_fence_elsewhere.past_pauses.load() == past_elsewhere + 10
               && wait_count::particle_fence.past_longest.load() > frequency.QuadPart / 100,
           "wait count: 30 fences on the main thread and 10 on others, all past the pauses, the longest over 10 ms");
  }
  emitter_hook = [] {};
}

// Two threads close one job, at every point of it: both return with the job over and no emitter being read.
void TestTwoClosers(uint32_t rounds) {
  std::mt19937 random(5);
  Arena arena;
  uint8_t* node = AddNode(&arena, &random, 3, 1, 2, reinterpret_cast<uintptr_t>(hooked_table.data()));
  scene.Set(std::span<uint8_t* const>(&node, 1), &random);
  ResetRow(false);
  std::atomic<uint32_t> reading = 0;
  std::atomic<uint32_t> go = 0;
  std::atomic<uint32_t> closed = 0;
  std::atomic<uint32_t> bad = 0;
  std::atomic<bool> done = false;
  emitter_hook = [&] {
    if (GetCurrentThreadId() == main_thread) return;
    reading.store(1, std::memory_order_relaxed);
    for (uint32_t spins = 0; spins < 20; ++spins) _mm_pause();
    reading.store(0, std::memory_order_relaxed);
  };
  const auto close = [&] {
    ParticleEpochEntry(node, 0.f);
    const uint32_t job = particle_ahead::state.job.load();
    bad += ((reading.load() != 0 || (job != particle_ahead::IDLE && job != particle_ahead::DONE)) ? 1 : 0);
  };
  std::thread other([&] {
    for (uint32_t round = 1;; ++round) {
      while (go.load(std::memory_order_acquire) != round) {
        if (done.load(std::memory_order_relaxed)) return;
        _mm_pause();
      }
      for (uint32_t spins = round * 7 % 64; spins != 0; --spins) _mm_pause();
      close();
      closed.store(round, std::memory_order_release);
    }
  });
  Frame([&] { ParticleSumEntry(node); });
  uint32_t jobs = 0;
  for (uint32_t round = 1; round <= rounds; ++round) {
    Frame([&] {
      jobs += ((particle_ahead::state.count == 1) ? 1 : 0);
      go.store(round, std::memory_order_release);
      for (uint32_t spins = round * 13 % 512; spins != 0; --spins) _mm_pause();
      close();
      while (closed.load(std::memory_order_acquire) != round) _mm_pause();
      // Asked for behind the fences, so the next frame hands it out again.
      ParticleSumEntry(node);
    });
  }
  done = true;
  other.join();
  emitter_hook = [] {};
  std::printf("  two closers: %u rounds, %u jobs, cancelled %llu, fence waits %llu, %u bad\n", rounds, jobs,
              particle_ahead::state.cancelled.load(), particle_ahead::state.fence_waits.load(), bad.load());
  Expect(jobs == rounds && bad.load() == 0 && particle_ahead::state.fence_waits.load() != 0,
         "two closers: both leave with the job over");
}

// A job the thread has not started (here there is no thread yet): the question takes it back, or the pass's end does.
void TestNotStarted() {
  std::mt19937 random(6);
  Arena arena;
  uint8_t* node = AddNode(&arena, &random, 4, 2, 2, COUNTED_EMITTER);
  scene.Set(std::span<uint8_t* const>(&node, 1), &random);
  ResetRow(false);
  const uint32_t right = game_sum(node);
  Frame([&] { ParticleSumEntry(node); });
  Frame([&] { ParticleSumEntry(node); });
  Expect(particle_ahead::state.count == 0 && particle_ahead::state.job.load() == particle_ahead::IDLE && particle_sum.misses == 2,
         "no thread: no job, the row as it was");
  particle_ahead::state.thread_up = true;
  Frame([&] {
    Expect(particle_ahead::state.job.load() == particle_ahead::READY && ParticleSumEntry(node) == right
               && particle_ahead::state.job.load() == particle_ahead::IDLE && particle_ahead::state.cancelled.load() == 1
               && particle_sum.misses == 3,
           "not started: the question takes the job back and gets the game's sum");
  });
  Frame([] {});
  Expect(particle_ahead::state.job.load() == particle_ahead::IDLE && particle_ahead::state.cancelled.load() == 2,
         "not started: the pass's end takes the job back");
  Frame([&] { Expect(particle_ahead::state.count == 0, "a node nobody asked for in the last frame: not handed out"); });
  // Not in the game's debug mode, not after a mismatch, not on another thread's frame.
  const auto no_job = [&](const char* what) {
    particle_ahead::state.cancelled.store(0);
    Frame([&] { ParticleSumEntry(node); });
    Expect(particle_ahead::state.job.load() == particle_ahead::IDLE && particle_ahead::state.cancelled.load() == 0, what);
  };
  Frame([&] { ParticleSumEntry(node); });
  *reinterpret_cast<uint8_t*>(PARTICLE_DEBUG_FLAG) = 1;
  At<uint8_t*>(node, 0x228) = arena.Take(0x20);
  no_job("the game's debug mode: no job");
  *reinterpret_cast<uint8_t*>(PARTICLE_DEBUG_FLAG) = 0;
  Frame([&] { ParticleSumEntry(node); });
  particle_sum.ended = true;
  no_job("after a mismatch: no job");
  particle_sum.ended = false;
  Frame([&] { ParticleSumEntry(node); });
  std::thread([&] { no_job("another thread's frame: no job"); }).join();
  particle_ahead::state.thread_up = false;
}

// The code the thread runs: every byte range and table word changed once, and every byte of the rounding block, of
// which the game's form and ours are taken.
void TestCode(const LoaderApi& api) {
  log_lines.clear();
  Expect(particle_ahead::CheckGameCode(api) && log_lines.empty(), "code: the game's file is the code that was read");
  size_t seen = 0;
  const auto changed = [&](uintptr_t address) {
    uint8_t* byte = reinterpret_cast<uint8_t*>(address);
    *byte ^= 1;
    log_lines.clear();
    seen += ((!particle_ahead::CheckGameCode(api) && log_lines.size() == 1
              && log_lines[0].starts_with("renodx_attila64: particles ahead: game code differs ("))
                 ? 1
                 : 0);
    *byte ^= 1;
  };
  for (const battle_step::CodeRange& range : particle_ahead::CODE_RANGES) {
    changed(range.address);
    changed(range.address + range.length - 1);
  }
  for (const battle_step::TableWord& word : particle_ahead::TABLE_WORDS) changed(word.address);
  constexpr PfxBlock BLOCK = particle_ahead::ROUNDING_BLOCK;
  for (uint32_t offset = 0; offset < BLOCK.length; ++offset) changed(BLOCK.fld + offset);
  Expect(seen == (2 * particle_ahead::CODE_RANGES.size()) + particle_ahead::TABLE_WORDS.size() + BLOCK.length,
         "code: a changed byte in any range, table word or the rounding block is seen, one line");
  auto* rounding = reinterpret_cast<uint8_t*>(uintptr_t{BLOCK.fld});
  std::array<uint8_t, BLOCK.length> games = {};
  std::memcpy(games.data(), rounding, games.size());
  std::memcpy(rounding, game_code::EncodePfxBlock(BLOCK).bytes.data(), games.size());
  log_lines.clear();
  Expect(std::memcmp(rounding, games.data(), games.size()) != 0 && particle_ahead::CheckGameCode(api) && log_lines.empty(),
         "code: the game code row's own rounding block is taken");
  std::memcpy(rounding, games.data(), games.size());
}

// Bars written before data (cpu_small 1.7): the hand-out with the list search and the wake <= 5 us, taking a finished
// number <= 1 us; medians of 20,000 frames.
int Bench() {
  std::mt19937 random(7);
  Arena arena;
  uint8_t* node = AddNode(&arena, &random, 200, 6, 6);
  scene.Set(std::span<uint8_t* const>(&node, 1), &random);
  ResetRow(false);
  Frame([&] { ParticleSumEntry(node); });
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  constexpr size_t FRAMES = 20000;
  std::vector<int64_t> hand_out(FRAMES);
  std::vector<int64_t> take(FRAMES);
  std::vector<int64_t> game(FRAMES);
  for (size_t frame = 0; frame < FRAMES; ++frame) {
    LARGE_INTEGER start = {};
    LARGE_INTEGER end = {};
    QueryPerformanceCounter(&start);
    Frame([&] {
      QueryPerformanceCounter(&end);
      hand_out[frame] = end.QuadPart - start.QuadPart;
      WaitForJob(particle_ahead::DONE);
      QueryPerformanceCounter(&start);
      ParticleSumEntry(node);
      QueryPerformanceCounter(&end);
      take[frame] = end.QuadPart - start.QuadPart;
      QueryPerformanceCounter(&start);
      game_sum(node);
      QueryPerformanceCounter(&end);
      game[frame] = end.QuadPart - start.QuadPart;
    });
    Sleep((frame % 64 == 0) ? 1 : 0);
  }
  const auto median_us = [&](std::vector<int64_t>* times) {
    std::ranges::nth_element(*times, times->begin() + (FRAMES / 2));
    return static_cast<double>((*times)[FRAMES / 2]) * 1e6 / static_cast<double>(frequency.QuadPart);
  };
  const double hand_out_us = median_us(&hand_out);
  const double take_us = median_us(&take);
  const bool pass = hand_out_us <= 5. && take_us <= 1.;
  std::printf("%s: hand out and wake %.2f us (bar 5), take a finished number %.2f us (bar 1); the game's sum of this "
              "table %.2f us\n",
              (pass ? "PASS" : "FAIL"), hand_out_us, take_us, median_us(&game));
  return pass ? 0 : 1;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 2) {
    std::printf("SKIPPED: particle_ahead_test needs the game's Linux executable\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  main_thread = GetCurrentThreadId();
  TestCode(api);
  WriteJump(0x512fb0, reinterpret_cast<void*>(&CopyString));
  WriteJump(0x512d00, reinterpret_cast<void*>(&EndString));
  hooked_table.fill(reinterpret_cast<void*>(&HookedCount));
  emitter_hook = [] {};
  originals[LABEL_PARTICLE_PASS] = reinterpret_cast<void*>(&GamePass);
  originals[LABEL_PARTICLE_EPOCH] = reinterpret_cast<void*>(&GameUpdate);
  originals[LABEL_EFFECT_WALK_ENTRY] = reinterpret_cast<void*>(&GameWalk);
  originals[LABEL_PARTICLE_SUM] = reinterpret_cast<void*>(game_sum);
  // A caller whose call returns to FRAME_PASS_RETURN: sub rsp, 8; mov rax, the pass hook; call rax; add rsp, 8; ret.
  WriteJump(FRAME_PASS_RETURN - 12, reinterpret_cast<void*>(&ParticlePassEntry));
  *reinterpret_cast<uint8_t*>(FRAME_PASS_RETURN - 1) = 0xd0;  // call rax for jmp rax
  std::memcpy(reinterpret_cast<void*>(FRAME_PASS_RETURN - 16), "\x48\x83\xec\x08", 4);
  std::memcpy(reinterpret_cast<void*>(FRAME_PASS_RETURN), "\x48\x83\xc4\x08\xc3", 5);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(FRAME_PASS_RETURN - 16), 21);

  const bool bench = argc > 2 && std::wstring_view(argv[2]) == L"-bench";
  if (!bench) {
    TestNotStarted();
  }
  log_lines.clear();
  particle_ahead::StartThread(api);
  Expect(particle_ahead::state.thread_up && log_lines.size() == 1 && log_lines[0] == "renodx_attila64: particles ahead: on",
         "the thread is up, its line");
  if (bench) return Bench();
  const uint32_t rounds = (argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 1000000;
  TestLimit();
  TestDeadNodes();
  TestCheckMode();
  TestSentinel();
  TestLate();
  TestFence();
  TestTwoClosers(rounds);
  TestRandom(rounds, 0);
  TestRandom(rounds / 20, 2 * std::thread::hardware_concurrency());
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
