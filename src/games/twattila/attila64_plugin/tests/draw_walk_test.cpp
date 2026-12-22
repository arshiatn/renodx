/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldier walk's prefetch stub and the part copy's AVX stub (game_code.hpp SOLDIERS_AHEAD, PART_COPY_AVX) against the
// game's own code: the game's file is the referee, only the data around it is made up.
// draw_walk_test.exe <the game's Linux executable> [rounds [walk.bin | - [copy.bin | -]]]   the stubs as game_code.hpp
//   has them, or raw code from a file whose last four bytes are its jump back's distance (planted faults)
// draw_walk_test.exe <the game's Linux executable> dll <dll> <case>    the plugin DLL's own placement; cases: on, off,
//   plain, no-avx, loop-changed, copy-changed, site-taken

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../game_code.hpp"
#include "../patcher.hpp"
#include "../plugin_block.h"
#include "fake_loader.hpp"

// What the naked functions below read and write: outside the unnamed namespace, so that the compiler keeps them.
extern "C" {
void* draw_walk_call = nullptr;       // the next Call
uint64_t* draw_walk_probe = nullptr;  // the address probe's next pair
uint64_t draw_walk_rsp = 0;
uint64_t draw_walk_rax = 0;
uint64_t draw_walk_target = 0;
void* draw_walk_out = nullptr;
}

namespace twattila::attila64_plugin::test {
namespace {

constexpr size_t PAGE = 0x1000;
constexpr uintptr_t GAME_SCENE_GETTER = 0xb9a1a0;
constexpr uintptr_t GAME_WALK = 0xa5a9b0;  // the function around the soldier loop: (self, range)
constexpr uintptr_t GAME_DRAW_SOLDIER = 0xa56ad0;
constexpr const Site& LOOP = SITES[LABEL_SOLDIERS_AHEAD_A5AA70];
constexpr const Site& COPY = SITES[LABEL_PART_COPY_33F2907];
constexpr uint32_t COPY_END = 0x33f2ae5;
constexpr uintptr_t DEFAULT_RECORD = 0x526d230;  // the source when the caller hands none over
constexpr size_t RECORD_BYTES = 0x125;
constexpr size_t FRAME_BYTES = 0x400;
constexpr size_t COPY_AT = 0x2a0;  // the copy in the frame
constexpr std::array<size_t, 11> GAPS = {0x55, 0x56, 0x57, 0xb4, 0xb5, 0xb6, 0xb7, 0xdc, 0xdd, 0xde, 0xdf};

uint8_t* At(uintptr_t address) { return reinterpret_cast<uint8_t*>(address); }
template <typename T>
void Put(void* base, size_t offset, T value) {
  std::memcpy(static_cast<uint8_t*>(base) + offset, &value, sizeof(value));
}

// `bytes` bytes that end where memory ends.
uint8_t* EndsAtPage(size_t bytes) {
  const size_t pages = (bytes + PAGE - 1) & ~(PAGE - 1);
  auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, pages + PAGE, MEM_RESERVE, PAGE_NOACCESS));
  VirtualAlloc(memory, pages, MEM_COMMIT, PAGE_READWRITE);
  return memory + pages - bytes;
}

// A site's bytes for one run: the game's, or a jump to `stub`.
using SiteBytes = std::array<uint8_t, SITE_MAX_LENGTH>;
SiteBytes GameBytes(const Site& site) {
  SiteBytes bytes = {};
  std::memcpy(bytes.data(), site.window.data() + SITE_MARGIN, site.length);
  return bytes;
}
SiteBytes JumpTo(const Site& site, const uint8_t* stub) {
  SiteBytes bytes = {};
  bytes.fill(0xcc);
  bytes[0] = 0xe9;
  Put(bytes.data(), 1, static_cast<int32_t>(reinterpret_cast<intptr_t>(stub) - static_cast<intptr_t>(site.address + 5)));
  return bytes;
}
void Write(uintptr_t address, const uint8_t* bytes, size_t length) {
  std::memcpy(At(address), bytes, length);
  FlushInstructionCache(GetCurrentProcess(), At(address), length);
}
void SetSite(const Site& site, const SiteBytes& bytes) { Write(site.address, bytes.data(), site.length); }

// A stub of game_code.hpp in code memory near the game, its jump linked as main.cpp links it.
uint8_t* Place(std::span<const uint8_t> code, std::span<const game_code::StubExit> exits) {
  auto* memory = static_cast<uint8_t*>(FakeCodeNearGame(code.size() + 64));
  std::ranges::copy(code, memory);
  for (const game_code::StubExit& stub_exit : exits) {
    const auto next = reinterpret_cast<intptr_t>(memory + stub_exit.rel32_offset + 4);
    Put(memory, stub_exit.rel32_offset, static_cast<int32_t>(static_cast<intptr_t>(stub_exit.target) - next));
  }
  FlushInstructionCache(GetCurrentProcess(), memory, code.size());
  return memory;
}

// ---- the soldier walk ----

// One call of the game's draw function, as it found the registers.
struct Call {
  std::array<uint64_t, 16> gpr = {};  // rax rcx rdx rbx rsp rbp rsi rdi r8..r15
  uint64_t stack_argument = 0;
  std::array<uint64_t, 4> xmm = {};  // xmm0, xmm1
  uint64_t padding = 0;
  bool operator==(const Call& other) const {
    // rcx is the function's fourth argument; rax and r10, r11 are nobody's at a call.
    for (const size_t reg : {1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15}) {
      if (gpr[reg] != other.gpr[reg]) return false;
    }
    return static_cast<uint32_t>(stack_argument) == static_cast<uint32_t>(other.stack_argument) && xmm == other.xmm;
  }
};
static_assert(sizeof(Call) == 176);

// The stand-in for the game's draw function: writes a Call, then spoils what a callee may spoil.
__attribute__((naked)) void DrawSoldier() {
  __asm__(
      ".intel_syntax noprefix\n"
      "mov r11, qword ptr [rip + draw_walk_call]\n"
      "mov [r11], rax\n mov [r11 + 0x08], rcx\n mov [r11 + 0x10], rdx\n mov [r11 + 0x18], rbx\n"
      "mov [r11 + 0x20], rsp\n mov [r11 + 0x28], rbp\n mov [r11 + 0x30], rsi\n mov [r11 + 0x38], rdi\n"
      "mov [r11 + 0x40], r8\n mov [r11 + 0x48], r9\n mov [r11 + 0x60], r12\n mov [r11 + 0x68], r13\n"
      "mov [r11 + 0x70], r14\n mov [r11 + 0x78], r15\n"
      "mov rax, [rsp + 8]\n mov [r11 + 0x80], rax\n movups [r11 + 0x88], xmm0\n movups [r11 + 0x98], xmm1\n"
      "add r11, 176\n mov qword ptr [rip + draw_walk_call], r11\n"
      "mov rax, -1\n mov rcx, rax\n mov rdx, rax\n mov rsi, rax\n mov rdi, rax\n mov r8, rax\n mov r9, rax\n"
      "mov r10, rax\n mov r11, rax\n pcmpeqd xmm0, xmm0\n movaps xmm1, xmm0\n movaps xmm5, xmm0\n"
      "ret\n"
      ".att_syntax\n");
}
uint32_t ATTILA64_GAME_CALL SceneQuery() { return 0x1234567; }

using WalkFn = void(ATTILA64_GAME_CALL*)(void* self, const uint32_t* range) noexcept;

enum Mode : uint8_t { AS_MODEL = 0x02, AS_SPRITE = 0x42, NOT_SEEN = 0x00, SPRITE_UNSEEN = 0x40 };
// A frame's soldiers: `trackers` slots, of which the list names some; every pointer a stub may follow only under a
// condition is one that cannot be read where the condition fails.
struct World {
  uint8_t* list = nullptr;      // uint32 indices
  uint8_t* trackers = nullptr;  // pointers to objects
  uint8_t* records = nullptr;   // 0x120 bytes each: the last draw's records
  std::vector<uint32_t> indices;
  std::vector<uint8_t*> objects;  // by index; null: the list does not name it
  std::vector<uint8_t*> bodies;
  std::vector<uint8_t*> models;  // null: the soldier has none
  std::vector<std::array<uint8_t*, 2>> model_lists;
  std::vector<uint8_t> modes;
  std::array<uint8_t, 0x450> display = {};
  std::array<uint8_t, 0x10> list_holder = {};
  std::array<uint8_t, 0x30> self = {};
};
std::array<uint8_t, 0x30> scene = {};
std::array<void*, 0x108 / 8> scene_node_table = {};
void* scene_node = scene_node_table.data();
void* ATTILA64_GAME_CALL SceneOf(void* /*env*/) { return scene.data(); }

constexpr size_t OBJECT_BYTES = 0x118;  // up to the end of what a stub reads of it
constexpr size_t MODEL_BYTES = 0x20;
constexpr size_t RECORD_STRIDE = 0x120;
constexpr size_t RECORD_READ_END = 0x11d;

// `edges`: every object, list and array ends where memory ends.
World MakeWorld(uint32_t slots, uint32_t named, bool edges, std::mt19937* random) {
  static uint8_t* const no_access = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x100000, MEM_RESERVE, PAGE_NOACCESS));
  static std::vector<std::vector<uint8_t>> kept;
  const auto take = [edges](size_t bytes) {
    if (edges) return EndsAtPage(bytes);
    return kept.emplace_back(bytes + 16).data();
  };
  const auto wild = [random] { return no_access + (((*random)() % 0xff000) & ~7u); };
  World world;
  if (!edges) kept.clear();
  world.indices.resize(slots);
  for (uint32_t slot = 0; slot < slots; ++slot) world.indices[slot] = slot;
  std::ranges::shuffle(world.indices, *random);
  world.indices.resize(named);
  // The arrays end behind the last index the list names.
  const uint32_t used = (named == 0) ? 1 : (*std::ranges::max_element(world.indices) + 1);
  world.list = take(std::max<size_t>(named, 1) * 4);
  std::memcpy(world.list, world.indices.data(), named * 4);
  world.trackers = take(size_t{used} * 8);
  std::memset(world.trackers, 0, size_t{used} * 8);
  world.records = take((size_t{used - 1} * RECORD_STRIDE) + RECORD_READ_END);
  world.objects.resize(used);
  world.bodies.resize(used);
  world.models.resize(used);
  world.model_lists.resize(used);
  world.modes.resize(used);
  for (const uint32_t index : world.indices) {
    uint8_t* object = take(OBJECT_BYTES);
    world.objects[index] = object;
    Put(world.trackers, size_t{index} * 8, object);
    world.bodies[index] = wild();
    Put(object, 0x20, world.bodies[index]);
    world.modes[index] = std::array{AS_MODEL, AS_MODEL, AS_SPRITE, NOT_SEEN, SPRITE_UNSEEN}[(*random)() % 5];
    // Bits the stub must not look at.
    world.records[(size_t{index} * RECORD_STRIDE) + 0x11c] = world.modes[index] | ((*random)() & 0xbd);
    if ((*random)() % 6 != 0) {
      if (world.modes[index] == AS_MODEL) {
        world.models[index] = take(MODEL_BYTES);
        world.model_lists[index] = {wild(), wild()};
        Put(world.models[index], 0x10, world.model_lists[index][0]);
        Put(world.models[index], 0x18, world.model_lists[index][1]);
      } else {
        // A soldier not drawn as a model: his record may be gone.
        world.models[index] = wild();
      }
    }
    Put(object, 0x110, world.models[index]);
  }
  return world;
}

// The game's whole walk over [begin, end) of the world's list.
std::vector<Call> Walk(World* world, uint32_t begin, uint32_t end, const SiteBytes& site) {
  Put(world->display.data(), 0x88, world->trackers);
  Put(world->display.data(), 0x448, world->records);
  Put(world->list_holder.data(), 8, world->list);
  Put(world->self.data(), 0, world->display.data());
  Put(world->self.data(), 8, world->list_holder.data());
  Put(world->self.data(), 0x10, uint64_t{0x1111222233334444});
  Put(world->self.data(), 0x18, uint64_t{0x5555666677778888});
  Put(world->self.data(), 0x20, 1.5f);
  Put(world->self.data(), 0x24, -2.25f);
  Put(world->self.data(), 0x28, uint8_t{1});
  static std::vector<Call> calls;
  calls.assign(size_t{end - begin} + 1, Call{});
  draw_walk_call = calls.data();
  SetSite(LOOP, site);
  const std::array<uint32_t, 2> range = {begin, end};
  reinterpret_cast<WalkFn>(GAME_WALK)(world->self.data(), range.data());
  const auto made = static_cast<size_t>(static_cast<Call*>(draw_walk_call) - calls.data());
  return {calls.begin(), calls.begin() + static_cast<ptrdiff_t>(std::min(made, calls.size()))};
}

// Where the stub's prefetches are, and what each must name: the soldier `ahead` places on, his `part`, a byte of it.
enum Part : uint8_t { OBJECT, RECORD, BODY, MODEL, MODEL_LIST_0, MODEL_LIST_1 };
struct Named {
  uint32_t ahead;
  Part part;
  uint32_t offset;
};
constexpr std::array<Named, 14> NAMED = {{
    {1, MODEL_LIST_0, 0}, {1, MODEL_LIST_0, 0x40}, {1, MODEL_LIST_1, 0xc}, {1, MODEL_LIST_1, 0x34},
    {2, BODY, 0x2f0}, {2, MODEL, 8}, {2, MODEL, 0x20},
    {3, RECORD, 8}, {3, RECORD, 0x11c}, {3, OBJECT, 0x20}, {3, OBJECT, 0xf0}, {3, OBJECT, 0x110}, {3, OBJECT, 0x138},
    {3, OBJECT, 0x2a8},
}};

void TestNamed(std::span<const uint8_t> code, std::mt19937* random) {
  std::vector<size_t> prefetches;
  for (size_t offset = 0; offset + 3 < code.size(); ++offset) {
    if (code[offset] == 0x0f && code[offset + 1] == 0x18) prefetches.push_back(offset);
  }
  Expect(prefetches.size() == NAMED.size(), "soldiers ahead: the stub has the table's number of prefetches");
  if (prefetches.size() != NAMED.size()) return;
  // One prefetch at a time as `lea rcx, [the same address]` (the same length: no prefix on any of them), and right
  // behind it a jump to a probe that keeps rcx and the index and goes on as the stub's end does.
  auto* copy = static_cast<uint8_t*>(FakeCodeNearGame(code.size() + 64));
  auto* probe = static_cast<uint8_t*>(FakeCodeNearGame(128));
  {
    std::vector<uint8_t> bytes = {0x48, 0xba};  // mov rdx, imm64: &draw_walk_probe
    const auto cursor = reinterpret_cast<uintptr_t>(&draw_walk_probe);
    bytes.insert(bytes.end(), reinterpret_cast<const uint8_t*>(&cursor), reinterpret_cast<const uint8_t*>(&cursor) + 8);
    for (const uint8_t byte : {0x4c, 0x8b, 0x02,                    // mov r8, [rdx]
                               0x49, 0x89, 0x08,                    // mov [r8], rcx
                               0x49, 0x89, 0x68, 0x08,              // mov [r8 + 8], rbp
                               0x49, 0x83, 0xc0, 0x10,              // add r8, 16
                               0x4c, 0x89, 0x02,                    // mov [rdx], r8
                               0x89, 0xe9, 0xe9, 0, 0, 0, 0}) {     // mov ecx, ebp; jmp behind the site
      bytes.push_back(byte);
    }
    std::ranges::copy(bytes, probe);
    Put(probe, bytes.size() - 4,
        static_cast<int32_t>(static_cast<intptr_t>(LOOP.address + LOOP.length) - reinterpret_cast<intptr_t>(probe + bytes.size())));
  }
  uint32_t wrong = 0;
  uint32_t seen = 0;
  for (uint32_t round = 0; round < 60; ++round) {
    World world = MakeWorld(40, 24, false, random);
    const uint32_t begin = (*random)() % 8;
    const uint32_t end = begin + (*random)() % 17;
    for (size_t index = 0; index < NAMED.size(); ++index) {
      const Named& named = NAMED[index];
      std::ranges::copy(code, copy);
      Put(copy, code.size() - 4,
          static_cast<int32_t>(static_cast<intptr_t>(LOOP.address + LOOP.length) - reinterpret_cast<intptr_t>(copy + code.size())));
      const size_t at = prefetches[index];
      const size_t length = 3 + ((copy[at + 2] >> 6 == 1) ? 1 : ((copy[at + 2] >> 6 == 2) ? 4 : 0));
      copy[at] = 0x48;
      copy[at + 1] = 0x8d;
      copy[at + length] = 0xe9;
      Put(copy, at + length + 1, static_cast<int32_t>(probe - (copy + at + length + 5)));
      FlushInstructionCache(GetCurrentProcess(), copy, code.size());
      std::vector<uint64_t> found(64);
      draw_walk_probe = found.data();
      Walk(&world, begin, end, JumpTo(LOOP, copy));
      found.resize(static_cast<size_t>(draw_walk_probe - found.data()));
      // A branch over the prefetch to the byte behind it meets the jump too, with the index still in rcx.
      for (size_t pair = 0; pair < found.size();) {
        if (found[pair] == found[pair + 1]) {
          found.erase(found.begin() + static_cast<ptrdiff_t>(pair), found.begin() + static_cast<ptrdiff_t>(pair + 2));
        } else {
          pair += 2;
        }
      }
      std::vector<uint64_t> expected;
      for (uint32_t place = begin; place < end; ++place) {
        if (end - place <= named.ahead) continue;
        const uint32_t soldier = world.indices[place + named.ahead];
        const bool model = world.modes[soldier] == AS_MODEL && world.models[soldier] != nullptr;
        const uint8_t* base = nullptr;
        switch (named.part) {
          case OBJECT:       base = world.objects[soldier]; break;
          case RECORD:       base = world.records + (size_t{soldier} * RECORD_STRIDE); break;
          case BODY:         base = world.bodies[soldier]; break;
          case MODEL:        base = (model ? world.models[soldier] : nullptr); break;
          case MODEL_LIST_0: base = (model ? world.model_lists[soldier][0] : nullptr); break;
          case MODEL_LIST_1: base = (model ? world.model_lists[soldier][1] : nullptr); break;
        }
        if (base == nullptr) continue;
        expected.push_back(reinterpret_cast<uintptr_t>(base) + named.offset);
        expected.push_back(place);
      }
      wrong += ((found == expected) ? 0 : 1);
      seen += static_cast<uint32_t>(expected.size() / 2);
    }
  }
  Expect(wrong == 0 && seen > 1000, "soldiers ahead: each prefetch names the table's byte of the right soldier, and only "
                                    "where there is one");
}

void TestWalk(const SiteBytes& ours, uint64_t soldiers, std::mt19937* random) {
  const SiteBytes game = GameBytes(LOOP);
  uint64_t differ = 0;
  uint64_t walked = 0;
  uint64_t calls = 0;
  const auto compare = [&](World* world, uint32_t begin, uint32_t end) {
    const std::vector<Call> first = Walk(world, begin, end, game);
    const std::vector<Call> second = Walk(world, begin, end, ours);
    bool right = first.size() == end - begin;
    for (size_t index = 0; right && index < first.size(); ++index) {
      right = first[index].gpr[6] == reinterpret_cast<uintptr_t>(world->objects[world->indices[begin + index]]);
    }
    differ += ((right && first == second) ? 0 : 1);
    walked += end - begin;
    calls += second.size();
  };
  // Memory ends behind everything; the piece ends where the list ends, and in front of it.
  for (uint32_t named = 1; named <= 10; ++named) {
    for (uint32_t turn = 0; turn < 12; ++turn) {
      World world = MakeWorld(named + turn, named, true, random);
      for (uint32_t begin = 0; begin <= named; ++begin) {
        for (uint32_t end = begin; end <= named; ++end) compare(&world, begin, end);
      }
    }
  }
  Expect(differ == 0 && calls == walked,
         "soldiers ahead: pieces of 0 to 10 soldiers, memory ending behind every object: the game's calls");
  while (walked < soldiers) {
    World world = MakeWorld(2048, 1500, false, random);
    for (uint32_t begin = 0; begin < 1500;) {
      const uint32_t end = std::min<uint32_t>(1500, begin + (*random)() % 64);
      compare(&world, begin, end);
      begin = std::max(end, begin + 1);
    }
  }
  Expect(differ == 0 && calls == walked, "soldiers ahead: random pieces: the same calls, arguments, order and registers");
  std::printf("  soldiers walked: %llu, pieces that differ: %llu\n", walked, differ);
  SetSite(LOOP, game);
}

// ---- the part copy ----

struct alignas(32) Machine {
  std::array<uint64_t, 16> gpr = {};  // rax rcx rdx rbx rsp rbp rsi rdi r8..r15
  std::array<std::array<uint8_t, 32>, 16> ymm = {};
};
static_assert(offsetof(Machine, ymm) == 0x80);
// Jumps to `target` with `in`'s registers; the code there ends at a jump to RunEnd, which writes `out`.
__attribute__((naked)) void Run(const Machine* /*in*/, uintptr_t /*target*/, Machine* /*out*/) {
  __asm__(
      ".intel_syntax noprefix\n"
      "push rbx\n push rbp\n push rdi\n push rsi\n push r12\n push r13\n push r14\n push r15\n sub rsp, 168\n"
      "movups [rsp], xmm6\n movups [rsp + 0x10], xmm7\n movups [rsp + 0x20], xmm8\n movups [rsp + 0x30], xmm9\n"
      "movups [rsp + 0x40], xmm10\n movups [rsp + 0x50], xmm11\n movups [rsp + 0x60], xmm12\n movups [rsp + 0x70], xmm13\n"
      "movups [rsp + 0x80], xmm14\n movups [rsp + 0x90], xmm15\n"
      "mov qword ptr [rip + draw_walk_rsp], rsp\n mov qword ptr [rip + draw_walk_target], rdx\n"
      "mov qword ptr [rip + draw_walk_out], r8\n mov rax, rcx\n"
      "vmovups ymm0, [rax + 0x80]\n vmovups ymm1, [rax + 0xa0]\n vmovups ymm2, [rax + 0xc0]\n vmovups ymm3, [rax + 0xe0]\n"
      "vmovups ymm4, [rax + 0x100]\n vmovups ymm5, [rax + 0x120]\n vmovups ymm6, [rax + 0x140]\n vmovups ymm7, [rax + 0x160]\n"
      "vmovups ymm8, [rax + 0x180]\n vmovups ymm9, [rax + 0x1a0]\n vmovups ymm10, [rax + 0x1c0]\n vmovups ymm11, [rax + 0x1e0]\n"
      "vmovups ymm12, [rax + 0x200]\n vmovups ymm13, [rax + 0x220]\n vmovups ymm14, [rax + 0x240]\n vmovups ymm15, [rax + 0x260]\n"
      "mov rcx, [rax + 0x08]\n mov rdx, [rax + 0x10]\n mov rbx, [rax + 0x18]\n mov rsp, [rax + 0x20]\n mov rbp, [rax + 0x28]\n"
      "mov rsi, [rax + 0x30]\n mov rdi, [rax + 0x38]\n mov r8, [rax + 0x40]\n mov r9, [rax + 0x48]\n mov r10, [rax + 0x50]\n"
      "mov r11, [rax + 0x58]\n mov r12, [rax + 0x60]\n mov r13, [rax + 0x68]\n mov r14, [rax + 0x70]\n mov r15, [rax + 0x78]\n"
      "mov rax, [rax]\n jmp qword ptr [rip + draw_walk_target]\n"
      ".att_syntax\n");
}
__attribute__((naked)) void RunEnd() {
  __asm__(
      ".intel_syntax noprefix\n"
      "mov qword ptr [rip + draw_walk_rax], rax\n mov rax, qword ptr [rip + draw_walk_out]\n"
      "mov [rax + 0x08], rcx\n mov [rax + 0x10], rdx\n mov [rax + 0x18], rbx\n mov [rax + 0x20], rsp\n mov [rax + 0x28], rbp\n"
      "mov [rax + 0x30], rsi\n mov [rax + 0x38], rdi\n mov [rax + 0x40], r8\n mov [rax + 0x48], r9\n mov [rax + 0x50], r10\n"
      "mov [rax + 0x58], r11\n mov [rax + 0x60], r12\n mov [rax + 0x68], r13\n mov [rax + 0x70], r14\n mov [rax + 0x78], r15\n"
      "mov rcx, qword ptr [rip + draw_walk_rax]\n mov [rax], rcx\n"
      "vmovups [rax + 0x80], ymm0\n vmovups [rax + 0xa0], ymm1\n vmovups [rax + 0xc0], ymm2\n vmovups [rax + 0xe0], ymm3\n"
      "vmovups [rax + 0x100], ymm4\n vmovups [rax + 0x120], ymm5\n vmovups [rax + 0x140], ymm6\n vmovups [rax + 0x160], ymm7\n"
      "vmovups [rax + 0x180], ymm8\n vmovups [rax + 0x1a0], ymm9\n vmovups [rax + 0x1c0], ymm10\n vmovups [rax + 0x1e0], ymm11\n"
      "vmovups [rax + 0x200], ymm12\n vmovups [rax + 0x220], ymm13\n vmovups [rax + 0x240], ymm14\n vmovups [rax + 0x260], ymm15\n"
      "vzeroupper\n mov rsp, qword ptr [rip + draw_walk_rsp]\n"
      "movups xmm6, [rsp]\n movups xmm7, [rsp + 0x10]\n movups xmm8, [rsp + 0x20]\n movups xmm9, [rsp + 0x30]\n"
      "movups xmm10, [rsp + 0x40]\n movups xmm11, [rsp + 0x50]\n movups xmm12, [rsp + 0x60]\n movups xmm13, [rsp + 0x70]\n"
      "movups xmm14, [rsp + 0x80]\n movups xmm15, [rsp + 0x90]\n"
      "add rsp, 168\n pop r15\n pop r14\n pop r13\n pop r12\n pop rsi\n pop rdi\n pop rbp\n pop rbx\n ret\n"
      ".att_syntax\n");
}

void TestCopy(const SiteBytes& ours, uint32_t rounds, std::mt19937_64* random) {
  const SiteBytes game = GameBytes(COPY);
  std::array<uint8_t, 5> game_end = {};
  std::memcpy(game_end.data(), At(COPY_END), game_end.size());
  WriteJump(COPY_END, reinterpret_cast<void*>(&RunEnd));
  FlushInstructionCache(GetCurrentProcess(), At(COPY_END), 5);

  alignas(64) static std::array<uint8_t, FRAME_BYTES + 0x100> frame_memory = {};
  uint8_t* const frame = frame_memory.data() + 0x40;
  static std::array<uint8_t, FRAME_BYTES + 0x100> first_frame = {};
  static std::array<uint8_t, FRAME_BYTES + 0x100> game_frame = {};
  alignas(64) static std::array<uint8_t, 0x200> record_memory = {};
  uint8_t* const last_record = EndsAtPage(RECORD_BYTES);  // memory ends behind its last byte
  uint64_t frames = 0;
  uint64_t registers = 0;
  uint64_t gaps = 0;
  uint64_t upper = 0;
  uint64_t game_moved_gaps = 0;
  const auto fill = [random](void* memory, size_t bytes) {
    for (size_t offset = 0; offset < bytes; offset += 8) {
      const uint64_t value = (*random)();
      std::memcpy(static_cast<uint8_t*>(memory) + offset, &value, std::min<size_t>(8, bytes - offset));
    }
  };
  fill(first_frame.data(), first_frame.size());
  for (uint32_t round = 0; round < rounds; ++round) {
    uint8_t* record = record_memory.data() + (round % 64);
    if (round % 16 == 5) {
      record = last_record;
    } else if (round % 16 == 9) {
      record = At(DEFAULT_RECORD);
    }
    fill(record, RECORD_BYTES);
    if (round % 256 == 0) fill(first_frame.data(), first_frame.size());
    Machine in;
    fill(&in, ((round % 64 == 0) ? sizeof(in) : sizeof(in.gpr)));
    in.gpr[4] = reinterpret_cast<uintptr_t>(frame);
    in.gpr[15] = reinterpret_cast<uintptr_t>(record);
    Machine game_out;
    Machine our_out;
    SetSite(COPY, game);
    frame_memory = first_frame;
    Run(&in, COPY.address, &game_out);
    game_frame = frame_memory;
    SetSite(COPY, ours);
    frame_memory = first_frame;
    Run(&in, COPY.address, &our_out);
    for (const size_t gap : GAPS) {
      const size_t at = 0x40 + COPY_AT + gap;
      gaps += ((frame_memory[at] == record[gap]) ? 0 : 1);
      game_moved_gaps += ((game_frame[at] == first_frame[at]) ? 0 : 1);
      frame_memory[at] = game_frame[at];
    }
    frames += ((frame_memory == game_frame) ? 0 : 1);
    // All but rax, rcx and xmm0 to 3, which the copy leaves dead.
    bool same = std::equal(game_out.gpr.begin() + 2, game_out.gpr.end(), our_out.gpr.begin() + 2);
    for (size_t reg = 0; reg < 16; ++reg) {
      same = same && (reg < 4 || std::equal(game_out.ymm[reg].begin(), game_out.ymm[reg].begin() + 16, our_out.ymm[reg].begin()));
      upper += (std::ranges::all_of(std::span(our_out.ymm[reg]).subspan(16), [](uint8_t byte) { return byte == 0; }) ? 0 : 1);
    }
    registers += (same ? 0 : 1);
  }
  Expect(frames == 0, "part copy: the frame is the game's but for the record's three gaps");
  Expect(gaps == 0 && game_moved_gaps == 0, "part copy: the gaps hold the caller's bytes, and the game leaves them");
  Expect(registers == 0, "part copy: every register the function still uses is the game's");
  Expect(upper == 0, "part copy: the upper halves of the vector registers are zero at its end");
  std::printf("  part copies: %u, frames that differ: %llu\n", rounds, frames);
  SetSite(COPY, game);
  Write(COPY_END, game_end.data(), game_end.size());
}

// ---- the plugin's own placement ----

bool LineWith(std::string_view text) {
  return std::ranges::any_of(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
}

// The bytes that stand on a site now.
SiteBytes Standing(const Site& site) {
  SiteBytes bytes = {};
  std::memcpy(bytes.data(), At(site.address), site.length);
  return bytes;
}

int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view name) {
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  std::wstring ini_path(exe.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  const auto key = [&](const wchar_t* key_name, const wchar_t* value) {
    WritePrivateProfileStringW(INI_VALUES_SECTION, key_name, value, ini_path.c_str());
  };
  const bool off = name == L"off";
  if (!off) {
    key(INI_SOLDIERS_AHEAD, L"1");
    key(INI_PART_COPY, L"1");
  }
  if (name == L"plain") key(INI_FASTER_GAME_CODE, L"0");
  if (name == L"no-avx") key(INI_GAME_CODE_AVX2, L"0");
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  Expect(plugin.init(&api) == 0, "DLL: init");
  DeleteFileW(ini_path.c_str());
  const bool loop_on = !off && name != L"plain";
  const bool copy_on = loop_on && name != L"no-avx";
  Expect((Standing(LOOP) != GameBytes(LOOP)) == loop_on && (Standing(COPY) != GameBytes(COPY)) == copy_on,
         "DLL: a site holds our jump with its key, the game's bytes without");
  const std::string loop_line = loop_on ? "soldiers ahead: on, 1 of 1 places" : "soldiers ahead: off, 0 of 1 places";
  const std::string copy_line = copy_on ? "part copy: on, 1 of 1 places" : "part copy: off, 0 of 1 places";
  Expect(LineWith(loop_line) && LineWith(copy_line) && LineWith("(its key is 0)") == off
             && LineWith("(Faster Game CPU Code is 0)") == (name == L"plain") && LineWith("(no AVX2)") == (name == L"no-avx"),
         "DLL: the on / off lines and their reasons");

  // A byte of the game's code behind a site changes after our init, as another party's patch would.
  const uint32_t changed = ((name == L"loop-changed") ? 0xa5aab5 : ((name == L"copy-changed") ? 0x33f2ad0 : 0));
  if (changed != 0) *At(changed) ^= 0x01;
  const SiteBytes taken = {0xe9, 0x10, 0x20, 0x30, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
  if (name == L"site-taken") {
    SetSite(COPY, taken);
    *At(0x33f2ad0) ^= 0x01;
  }
  log_lines.clear();
  plugin.game_started(&api);
  const bool loop_left = name == L"loop-changed";
  const bool copy_left = name == L"copy-changed";
  Expect((Standing(LOOP) != GameBytes(LOOP)) == (loop_on && !loop_left), "DLL: the loop's site after the game's start");
  Expect((name == L"site-taken") ? (Standing(COPY) == [&] {
           SiteBytes bytes = {};
           std::memcpy(bytes.data(), taken.data(), COPY.length);
           return bytes;
         }())
                                 : ((Standing(COPY) != GameBytes(COPY)) == (copy_on && !copy_left)),
         "DLL: the copy's site after the game's start");
  Expect(LineWith("soldiers ahead: off, the game code at 0xa5aa70..0xa5aac3 changed after our init: the game's bytes are back")
                 == loop_left
             && LineWith("part copy avx: off, the game code at 0x33f2907..0x33f2ae5 changed after our init: the game's bytes "
                         "are back")
                    == copy_left
             && LineWith("changed after we patched it") == (name == L"site-taken")
             && ((plugin.block->rows_changed.load() & RowBit(ROW_GAME_CODE)) != 0) == (name == L"site-taken"),
         "DLL: the start's line where a stub was taken out, and the row unchanged then");
  if (changed != 0) *At(changed) ^= 0x01;
  if (name == L"on") {
    std::mt19937 random(5);
    std::mt19937_64 random64(6);
    const SiteBytes loop = Standing(LOOP);
    const SiteBytes copy = Standing(COPY);
    TestWalk(loop, 50000, &random);
    TestCopy(copy, 20000, &random64);
  }
  for (const std::string& line : log_lines) {
    if (line.find("soldiers ahead") != std::string::npos || line.find("part copy") != std::string::npos) {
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
  AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* error) -> LONG {
    const DWORD code = error->ExceptionRecord->ExceptionCode;
    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_BREAKPOINT || code == EXCEPTION_ILLEGAL_INSTRUCTION) {
      std::printf("FAIL: exception %#lx at %#llx (address %#llx)\n", code, error->ContextRecord->Rip,
                  static_cast<unsigned long long>(error->ExceptionRecord->ExceptionInformation[1]));
      TerminateProcess(GetCurrentProcess(), code);
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
  if (argc < 2) {
    std::printf("SKIPPED: draw_walk_test.exe <game ELF> [rounds | dll <dll> <case>]\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  if (argc > 4 && std::wstring_view(argv[2]) == L"dll") {
    // The plugin checks the game's code before the stand-ins below change it.
    if (std::wstring_view(argv[4]) != L"on") {
      TestDll(api, argv[3], argv[4]);
      std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
      return failures;
    }
  }
  WriteJump(GAME_SCENE_GETTER, reinterpret_cast<void*>(&SceneOf));
  WriteJump(GAME_DRAW_SOLDIER, reinterpret_cast<void*>(&DrawSoldier));
  scene_node_table[0x100 / 8] = reinterpret_cast<void*>(&SceneQuery);
  Put(scene.data(), 0x28, &scene_node);
  if (argc > 4) {
    TestDll(api, argv[3], argv[4]);
  } else {
    const uint32_t rounds = (argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 1000000;
    std::mt19937 random(1222);
    std::mt19937_64 random64(1222);
    const auto code_of = [argc, argv](int index, std::span<const uint8_t> shipped) {
      std::vector<uint8_t> code(shipped.begin(), shipped.end());
      if (argc > index && std::wstring_view(argv[index]) != L"-") {
        std::ifstream file(argv[index], std::ios::binary);
        code.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
      }
      return code;
    };
    const auto place = [](std::vector<uint8_t> code, uint32_t target) {
      const game_code::StubExit back = {.rel32_offset = static_cast<uint16_t>(code.size() - 4), .target = target};
      return Place(code, std::span(&back, 1));
    };
    Expect(game_code::SOLDIERS_AHEAD_EXITS[0].target == LOOP.address + LOOP.length
               && game_code::SOLDIERS_AHEAD_EXITS[0].rel32_offset == game_code::SOLDIERS_AHEAD.size() - 4
               && game_code::PART_COPY_AVX_EXITS[0].target == COPY_END
               && game_code::PART_COPY_AVX_EXITS[0].rel32_offset == game_code::PART_COPY_AVX.size() - 4,
           "both stubs end with a jump behind the code they stand for");
    const std::vector<uint8_t> walk = code_of(3, game_code::SOLDIERS_AHEAD);
    TestWalk(JumpTo(LOOP, place(walk, LOOP.address + LOOP.length)), rounds, &random);
    TestNamed(walk, &random);
    SetSite(LOOP, GameBytes(LOOP));
    if (IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != FALSE) {
      TestCopy(JumpTo(COPY, place(code_of(4, game_code::PART_COPY_AVX), COPY_END)), rounds, &random64);
    } else {
      std::printf("  no AVX2 here: the part copy is not run\n");
    }
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
