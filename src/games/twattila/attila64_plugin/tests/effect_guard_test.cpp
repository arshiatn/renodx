/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The parallel effects row without a game: the check that an entry holds the loader's own hook (patcher.hpp
// LoaderHooked), on hooks written as the loader writes them in both of its layouts; then the walk hook as shipped
// (hooks.hpp EffectWalkEntry) on fake effect tables, with a fake walk for the game's and a fake key compare at the
// game's address: the modes, the Automatic rule, the limits, the stores of the game's flag and the log lines. Then the
// particle sum row's three hooks as shipped (hooks.hpp ParticleSumEntry and its two epochs) on fake originals: hits and
// misses by node and generation, both epochs on every thread, the sum's thread, the sentinel, check mode, the game's
// debug mode and the row's line.
// effect_guard_test.exe [-bench]; exit code = failures. -bench times the particle sum row's hooks instead (batch
// medians against the bars printed with them; a timing run, no gate).

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "../patcher.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

// A counted string as the game's compare reads it.
struct Key {
  uint32_t length;
  const char* bytes;
};
static_assert(sizeof(Key) == 16 && offsetof(Key, bytes) == 8);
constexpr Key EMPTY_KEY = {5, "empty"};
constexpr Key DELETED_KEY = {4, "dead"};

// The game's key compare: lengths first, then the bytes.
ATTILA64_GAME_CALL bool KeyEqual(const void* key, const void* other) noexcept {
  const auto* first = static_cast<const Key*>(key);
  const auto* second = static_cast<const Key*>(other);
  return first->length == second->length && std::memcmp(first->bytes, second->bytes, first->length) == 0;
}

// The game's walk: what it got, and the flag as its update would read it.
struct WalkRecord {
  uint32_t calls = 0;
  uint8_t flag = 0;
  const uint8_t* node = nullptr;
  float first_float = 0.f;
  float second_float = 0.f;
};
WalkRecord walk_record;
int64_t walk_ticks = 0;  // how long the game's walk takes at least
ATTILA64_GAME_CALL void GameWalk(uint8_t* node, float first_float, float second_float) noexcept {
  LARGE_INTEGER start = {};
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&start);
  do {
    QueryPerformanceCounter(&now);
  } while (now.QuadPart - start.QuadPart < walk_ticks);
  walk_record = {.calls = walk_record.calls + 1,
                 .flag = *reinterpret_cast<const uint8_t*>(EFFECT_FLAG),
                 .node = node,
                 .first_float = first_float,
                 .second_float = second_float};
}

// A scene node with an effect table of five slots: a type, a slot with the table's empty key, one with its deleted key
// (both with a value that points into `dead`, a page that cannot be read), a key with no type, a second type with seven
// instances. SetInstances gives the two types `instances` together. It points into itself: built in place.
struct FakeNode {
  std::array<uint8_t, EFFECT_DELETED_KEY + sizeof(Key)> node = {};
  std::array<uint8_t, 5 * EFFECT_SLOT_BYTES> slots = {};
  std::array<std::array<uint8_t, effect_calls::TYPE_EFFECTS + sizeof(void*)>, 2> types = {};

  void Build(const uint8_t* dead) {
    const std::array<Key, 5> keys = {Key{4, "fire"}, EMPTY_KEY, DELETED_KEY, Key{5, "smoke"}, Key{4, "dust"}};
    const std::array<const uint8_t*, 5> values = {types[0].data(), dead, dead + 0x100, nullptr, types[1].data()};
    for (size_t index = 0; index < keys.size(); ++index) {
      std::memcpy(slots.data() + (index * EFFECT_SLOT_BYTES), &keys[index], sizeof(Key));
      std::memcpy(slots.data() + (index * EFFECT_SLOT_BYTES) + EFFECT_SLOT_VALUE, &values[index], sizeof(void*));
    }
    const uint8_t* table = slots.data();
    std::memcpy(node.data() + EFFECT_TABLE_SLOTS, &table, sizeof(table));
    SetCapacity(static_cast<uint32_t>(keys.size()));
    std::memcpy(node.data() + EFFECT_EMPTY_KEY, &EMPTY_KEY, sizeof(Key));
    std::memcpy(node.data() + EFFECT_DELETED_KEY, &DELETED_KEY, sizeof(Key));
    SetInstances(7);
    // What the test key EffectsTimes looks at: every effect is one without an emitter.
    static constexpr std::array<uint8_t, effect_calls::EFFECT_EMITTERS + sizeof(void*)> EFFECT = {};
    static const std::vector<std::array<const uint8_t*, 2>> effects(30000, {EFFECT.data(), nullptr});
    static_assert(sizeof(effects[0]) == effect_calls::TYPE_EFFECT_BYTES);
    const auto* list = effects.data();
    for (std::array<uint8_t, effect_calls::TYPE_EFFECTS + sizeof(void*)>& type : types) {
      std::memcpy(type.data() + effect_calls::TYPE_EFFECTS, &list, sizeof(list));
    }
  }
  void SetCapacity(uint32_t capacity) { std::memcpy(node.data() + EFFECT_TABLE_CAPACITY, &capacity, sizeof(capacity)); }
  void SetInstances(uint32_t instances) {
    const std::array<uint32_t, 2> counts = {instances - 7, 7};
    std::memcpy(types[0].data() + EFFECT_TYPE_COUNT, &counts[0], sizeof(uint32_t));
    std::memcpy(types[1].data() + EFFECT_TYPE_COUNT, &counts[1], sizeof(uint32_t));
  }
};

// The particle sum row's three game functions: what each got. The sum is `base` plus the node's first byte (the
// cases' nodes are bytes holding their index), so a kept sum of another node or of an older `base` shows; `slow` has it
// take longer than the clock's step, as the game's walk does.
struct SumRecord {
  uint32_t calls = 0;
  uint32_t base = 0;
  bool slow = false;
};
SumRecord sum_record;
ATTILA64_GAME_CALL uint32_t GameSum(const uint8_t* node) noexcept {
  ++sum_record.calls;
  if (sum_record.slow) {
    LARGE_INTEGER start = {};
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&start);
    do {
      QueryPerformanceCounter(&now);
    } while (now.QuadPart - start.QuadPart < 4);
  }
  return sum_record.base + *node;
}
struct PassRecord {
  uint32_t calls = 0;
  const void* render = nullptr;
  const void* context = nullptr;
  const void* viewport = nullptr;
  uintptr_t face = 0;
};
PassRecord pass_record;
ATTILA64_GAME_CALL void GamePass(void* render, void* context, const void* viewport, uintptr_t face) noexcept {
  pass_record = {.calls = pass_record.calls + 1, .render = render, .context = context, .viewport = viewport, .face = face};
}
struct UpdateRecord {
  uint32_t calls = 0;
  const uint8_t* node = nullptr;
  float step = 0.f;
};
UpdateRecord update_record;
ATTILA64_GAME_CALL void GameUpdate(uint8_t* node, float step) noexcept {
  update_record = {.calls = update_record.calls + 1, .node = node, .step = step};
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };

  // `mov rax, target; jmp rax` at `code`.
  const auto write_jump = [](uint8_t* code, uint64_t target) {
    code[0] = 0x48;
    code[1] = 0xb8;
    std::memcpy(code + 2, &target, sizeof(target));
    code[10] = 0xff;
    code[11] = 0xe0;
  };
  // The loader's entry hook at `entry`: a jmp rel32 to its way in (`way_in_offset` bytes into a 32-byte block near the
  // game), which is that jump. Returns the way in.
  const auto write_hook = [&](uintptr_t entry, size_t way_in_offset, uint64_t target) {
    uint8_t* way_in = static_cast<uint8_t*>(FakeCodeNearGame(32)) + way_in_offset;
    write_jump(way_in, target);
    const auto displacement = static_cast<int32_t>(reinterpret_cast<intptr_t>(way_in) - static_cast<intptr_t>(entry + 5));
    *at(entry) = 0xe9;
    std::memcpy(at(entry + 1), &displacement, sizeof(displacement));
    return way_in;
  };
  // A fake loader image: the hooks' targets lie inside it, a plugin's outside.
  constexpr uintptr_t IMAGE_LO = 0x140000000;
  constexpr uintptr_t IMAGE_HI = 0x140200000;
  std::array<uint8_t*, EFFECT_GUARD_ENTRIES.size()> ways_in = {};
  for (const size_t way_in_offset : {size_t{16}, size_t{0}}) {
    for (size_t index = 0; index < EFFECT_GUARD_ENTRIES.size(); ++index) {
      ways_in[index] = write_hook(EFFECT_GUARD_ENTRIES[index], way_in_offset, IMAGE_LO + 0x1000 + (index * 0x40));
    }
    Expect(LoaderHooked(EFFECT_GUARD_ENTRIES, IMAGE_LO, IMAGE_HI), "guards: five loader hooks, in either layout of its block");
  }
  Expect(!LoaderHooked({}, IMAGE_LO, IMAGE_HI), "guards: no entries is not offered");
  Expect(LoaderHooked(std::span(EFFECT_GUARD_ENTRIES).first(1), IMAGE_LO, IMAGE_HI), "guards: one entry alone");
  for (size_t index = 0; index < EFFECT_GUARD_ENTRIES.size(); ++index) {
    *at(EFFECT_GUARD_ENTRIES[index]) = 0xe8;
    Expect(!LoaderHooked(EFFECT_GUARD_ENTRIES, IMAGE_LO, IMAGE_HI), "guards: one entry without the jump");
    *at(EFFECT_GUARD_ENTRIES[index]) = 0xe9;
    for (const size_t byte : {size_t{0}, size_t{1}, size_t{10}, size_t{11}}) {
      ways_in[index][byte] ^= 1;
      Expect(!LoaderHooked(EFFECT_GUARD_ENTRIES, IMAGE_LO, IMAGE_HI), "guards: a way in that is not mov rax, imm64; jmp rax");
      ways_in[index][byte] ^= 1;
    }
    // A plugin's hook through the loader has the same shape and targets its own DLL.
    uint64_t target = 0;
    std::memcpy(&target, ways_in[index] + 2, sizeof(target));
    for (const uint64_t outside : {uint64_t{IMAGE_HI}, uint64_t{IMAGE_LO} - 1, uint64_t{0x7ff800001000}}) {
      std::memcpy(ways_in[index] + 2, &outside, sizeof(outside));
      Expect(!LoaderHooked(EFFECT_GUARD_ENTRIES, IMAGE_LO, IMAGE_HI), "guards: a target outside the loader's image");
    }
    for (const uint64_t inside : {uint64_t{IMAGE_LO}, uint64_t{IMAGE_HI} - 1}) {
      std::memcpy(ways_in[index] + 2, &inside, sizeof(inside));
      Expect(LoaderHooked(EFFECT_GUARD_ENTRIES, IMAGE_LO, IMAGE_HI), "guards: the image's first and last byte are inside");
    }
    std::memcpy(ways_in[index] + 2, &target, sizeof(target));
  }
  Expect(LoaderHooked(EFFECT_GUARD_ENTRIES, IMAGE_LO, IMAGE_HI), "guards: all five again");

  // The walk hook. The game's walk is GameWalk, its key compare (at the game's address) jumps to KeyEqual.
  static_assert(EffectsModeOf(0) == EFFECTS_OFF && EffectsModeOf(CORE_EFFECTS | CORE_EFFECTS_AUTO) == EFFECTS_AUTOMATIC
                && EffectsModeOf(CORE_EFFECTS) == EFFECTS_ON && EffectsModeOf(CORE_EFFECTS_AUTO) == EFFECTS_OFF
                && EffectsModeOf(~(CORE_EFFECTS | CORE_EFFECTS_AUTO)) == EFFECTS_OFF
                && (CORE_WANTED_DEFAULT & (CORE_EFFECTS | CORE_EFFECTS_AUTO)) == 0);
  constexpr uint32_t OTHER_BITS = CORE_BATTLE | CORE_RENDER | CORE_STEP | CORE_SPLIT;
  constexpr uint32_t AUTOMATIC_BITS = CORE_EFFECTS | CORE_EFFECTS_AUTO;
  constexpr uint8_t UNTOUCHED = 0x5a;  // a value no store writes
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals[LABEL_EFFECT_WALK_ENTRY] = reinterpret_cast<void*>(&GameWalk);
  write_jump(at(EFFECT_KEY_EQUAL), reinterpret_cast<uint64_t>(&KeyEqual));
  auto* dead =
      static_cast<const uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  uint8_t* flag = at(EFFECT_FLAG);
  std::array<FakeNode, EFFECT_NODE_LIMIT + 1> nodes = {};
  for (FakeNode& node : nodes) {
    node.Build(dead);
  }
  // A fresh start of the game: the loader left `loader_value`, the flag holds UNTOUCHED (so that a store shows).
  const auto start = [&](uint32_t wanted, uint8_t loader_value) {
    effect_walk = {.loader_value = loader_value, .stored = loader_value};
    effect_walk_thread.store(0);
    effect_thread_logged.store(false);
    effects_offered.store(true);
    block.core_wanted.store(wanted);
    log_lines.clear();
    *flag = UNTOUCHED;
    for (FakeNode& node : nodes) {
      node.SetCapacity(5);
      node.SetInstances(7);
    }
  };
  // One walk of nodes[index]; true when the game's walk ran once with the hook's arguments. walk_record.flag is the
  // flag the game's update would then read.
  const auto walk = [&](size_t index) {
    const uint32_t calls_before = walk_record.calls;
    EffectWalkEntry(nodes[index].node.data(), 1.25f, -7.5f);
    return walk_record.calls == calls_before + 1 && walk_record.node == nodes[index].node.data()
           && walk_record.first_float == 1.25f && walk_record.second_float == -7.5f;
  };
  const auto walk_with = [&](size_t index, uint32_t instances) {
    nodes[index].SetInstances(instances);
    return walk(index);
  };

  // Not offered: the game's walk alone, in every mode.
  for (const uint32_t wanted : {OTHER_BITS, OTHER_BITS | AUTOMATIC_BITS, OTHER_BITS | CORE_EFFECTS}) {
    start(wanted, 0);
    effects_offered.store(false);
    Expect(walk_with(0, 30000) && *flag == UNTOUCHED && effect_walk.walks == 0
               && LoggedCount("renodx_attila64: EFFECT_WALK_ENTRY: first call (thread ") == ((wanted == OTHER_BITS) ? 1u : 0u)
               && log_lines.size() == ((wanted == OTHER_BITS) ? 1u : 0u),
           "walk: not offered, the game's walk alone and no store; its first call's line once");
  }

  // Off (no bit, or the qualifier alone): never a store, also after the loader's own switch flips the byte.
  for (const uint32_t wanted : {OTHER_BITS, OTHER_BITS | CORE_EFFECTS_AUTO}) {
    start(wanted, 1);
    Expect(walk_with(0, 30000) && *flag == UNTOUCHED && walk_record.flag == UNTOUCHED, "walk: Off stores nothing");
    *flag = 0;
    Expect(walk(0) && walk(1) && *flag == 0 && log_lines.empty(), "walk: Off leaves another writer's flip alone");
  }

  // On: 1 at the first walk even when the plugin's last store equals it (the byte may have been changed meanwhile),
  // then no store while nothing changes. Off after On: the loader's value once.
  for (const uint8_t loader_value : {uint8_t{0}, uint8_t{1}}) {
    start(OTHER_BITS | CORE_EFFECTS, loader_value);
    Expect(walk(0) && walk_record.flag == 1 && *flag == 1, "walk: On stores 1 at its first walk");
    *flag = UNTOUCHED;
    Expect(walk(0) && walk(1) && *flag == UNTOUCHED, "walk: On stores once");
    block.core_wanted.fetch_and(~CORE_EFFECTS);
    Expect(walk(0) && walk_record.flag == ((loader_value == 1) ? UNTOUCHED : 0), "walk: Off after On puts the loader's value back");
    *flag = UNTOUCHED;
    Expect(walk(0) && *flag == UNTOUCHED && log_lines.empty() && block.core_wanted.load() == OTHER_BITS,
           "walk: Off after On stores at most once");
  }

  // A walk on another thread than the first offered walk's: the game's walk alone, the flag and the state as they
  // are, one line. The first thread's walks go on as before.
  for (const uint32_t wanted : {OTHER_BITS | CORE_EFFECTS, OTHER_BITS | AUTOMATIC_BITS}) {
    start(wanted, 0);
    Expect(walk_with(0, 30000) && walk_record.flag == 1 && effect_walk_thread.load() == GetCurrentThreadId(),
           "thread: the first offered walk's thread is the walks' thread");
    block.core_wanted.fetch_and(~CORE_EFFECTS);
    const EffectWalk before = effect_walk;
    *flag = UNTOUCHED;
    bool other_walks = false;
    std::thread([&] { other_walks = walk(0) && walk(1) && walk_record.flag == UNTOUCHED; }).join();
    Expect(other_walks && *flag == UNTOUCHED && effect_walk.walks == before.walks && effect_walk.mode == before.mode
               && effect_walk.stored == 1
               && LoggedCount("renodx_attila64: parallel effects: the effect update ran on thread ") == 1
               && LoggedCount(": left to the game there") == 1,
           "thread: a walk on another thread is the game's alone, with one line");
    Expect(walk(0) && walk_record.flag == 0, "thread: the walks' thread goes on (Off after On here)");
  }
  // Not offered, no thread is taken.
  start(OTHER_BITS | CORE_EFFECTS, 0);
  effects_offered.store(false);
  std::thread([&] { walk(0); }).join();
  effects_offered.store(true);
  Expect(effect_walk_thread.load() == 0 && walk(0) && walk_record.flag == 1 && effect_walk_thread.load() == GetCurrentThreadId(),
         "thread: only an offered walk sets the walks' thread");

  // Entries age by Automatic's walks only: after a long stretch in On, a new node does not take a live node's entry.
  start(OTHER_BITS | AUTOMATIC_BITS, 0);
  Expect(walk(0) && walk(1) && walk(2) && walk(3), "ageing: four nodes in Automatic");
  block.core_wanted.fetch_and(~CORE_EFFECTS_AUTO);
  bool on_walks = true;
  for (uint64_t count = 0; count < 2 * EFFECT_NODE_STALE_WALKS; ++count) {
    on_walks = on_walks && walk(0);
  }
  block.core_wanted.fetch_or(CORE_EFFECTS_AUTO);
  *flag = UNTOUCHED;
  Expect(on_walks && walk(4) && *flag == UNTOUCHED && effect_walk.nodes[0].node == nodes[0].node.data()
             && Logged("more than 4 nodes"),
         "ageing: walks in On age no entry");

  // Automatic, the sum on the fake table: the two types' instances, without a read of the empty and the deleted
  // slot's values (they would fault) or of the null one's.
  start(OTHER_BITS | AUTOMATIC_BITS, 0);
  Expect(walk_with(0, 19999) && walk_record.flag == 0 && log_lines.empty(),
         "walk: Automatic stores at its first walk even when the target is the last store; 19999 is serial");
  *flag = UNTOUCHED;
  Expect(walk(0) && *flag == UNTOUCHED, "walk: Automatic, nothing changed, no store");
  Expect(walk_with(0, 20000) && walk_record.flag == 1
             && Logged("renodx_attila64: parallel effects: node 0 on (20000 instances, from 20000), table capacity 5, sum ")
             && log_lines.size() == 1 && log_lines[0].ends_with(" us"),
         "walk: 20000 instances turn the node on; the first change's line has the capacity and the sum's time");
  // The same node again in the same frame: the same sum, no second store and no line.
  *flag = UNTOUCHED;
  Expect(walk(0) && *flag == UNTOUCHED && log_lines.size() == 1 && effect_walk.nodes[0].parallel,
         "walk: a node walked twice in a frame, no second store and no line");
  *flag = 1;
  Expect(walk_with(0, 16000) && *flag == 1 && walk_with(0, 19999) && *flag == 1 && log_lines.size() == 1,
         "walk: on stays on from 16000");
  Expect(walk_with(0, 15999) && walk_record.flag == 0
             && Logged("renodx_attila64: parallel effects: node 0 off (15999, below 16000)") && log_lines.size() == 2
             && LoggedCount("table capacity") == 1,
         "walk: below 16000 turns the node off; only the first change's line has the capacity");
  Expect(walk_with(0, 16000) && walk_record.flag == 0 && walk_with(0, 19999) && walk_record.flag == 0 && log_lines.size() == 2,
         "walk: off stays off below 20000");
  Expect(walk_with(0, 20001) && walk_record.flag == 1 && LoggedCount("node 0 on (20001 instances, from 20000)") == 1
             && log_lines.size() == 3,
         "walk: on again from 20000");
  // The floor: with these numbers it lies below both thresholds, so 255 and 256 are both serial.
  static_assert(AUTO_FLOOR == 256 && AUTO_FLOOR < AUTO_OFF && AUTO_OFF < AUTO_ON);
  Expect(walk_with(0, 256) && walk_record.flag == 0 && walk_with(0, 255) && walk_record.flag == 0 && log_lines.size() == 4,
         "walk: 256 and 255 instances are serial");

  // A table above the slot limit: no sum (its slots are the dead page here), the node's state and the flag kept, one
  // line. Back under the limit the node decides again.
  start(OTHER_BITS | AUTOMATIC_BITS, 0);
  Expect(walk_with(0, 20000) && walk_record.flag == 1 && effect_walk.nodes[0].parallel, "walk: a node that is on");
  std::memcpy(nodes[0].node.data() + EFFECT_TABLE_SLOTS, &dead, sizeof(dead));
  nodes[0].SetCapacity(TABLE_SLOT_LIMIT + 1);
  *flag = UNTOUCHED;
  Expect(walk(0) && walk(0) && *flag == UNTOUCHED && effect_walk.nodes[0].parallel
             && LoggedCount("renodx_attila64: parallel effects: a table of 4097 slots (above 4096) is not summed") == 1
             && log_lines.size() == 2,
         "walk: 4097 slots, no sum, the state and the flag kept, one line");
  nodes[0].Build(dead);
  Expect(walk_with(0, 100) && walk_record.flag == 0 && Logged("node 0 off (100, below 16000)"),
         "walk: a table back under the limit is summed again");
  // A mode's first store waits for a walk that decides.
  start(OTHER_BITS | AUTOMATIC_BITS, 1);
  nodes[0].SetCapacity(TABLE_SLOT_LIMIT + 1);
  Expect(walk(0) && *flag == UNTOUCHED && effect_walk.mode == EFFECTS_OFF, "walk: a walk that cannot decide stores nothing");
  nodes[0].SetCapacity(TABLE_SLOT_LIMIT);
  std::array<uint8_t, TABLE_SLOT_LIMIT * EFFECT_SLOT_BYTES> big_table = {};
  for (size_t index = 0; index < TABLE_SLOT_LIMIT; ++index) {
    std::memcpy(big_table.data() + (index * EFFECT_SLOT_BYTES), ((index % 2 == 0) ? &EMPTY_KEY : &DELETED_KEY), sizeof(Key));
  }
  const uint8_t* big_slots = big_table.data();
  std::memcpy(nodes[0].node.data() + EFFECT_TABLE_SLOTS, &big_slots, sizeof(big_slots));
  Expect(walk(0) && walk_record.flag == 0 && effect_walk.mode == EFFECTS_AUTOMATIC && log_lines.size() == 1,
         "walk: 4096 slots are summed; the mode's first store comes with the first walk that decides");
  nodes[0].Build(dead);

  // Two nodes on opposite sides of the threshold: each walk sets its node's arm, one line per node's change.
  start(OTHER_BITS | AUTOMATIC_BITS, 0);
  nodes[0].SetInstances(25000);
  nodes[1].SetInstances(300);
  bool arms = true;
  for (int frame = 0; frame < 8; ++frame) {
    arms = arms && walk(0) && walk_record.flag == 1 && walk(1) && walk_record.flag == 0;
  }
  Expect(arms && log_lines.size() == 1 && Logged("node 0 on (25000 instances, from 20000), table capacity 5"),
         "walk: two nodes, each walk with its own arm, one line");
  Expect(walk_with(1, 20000) && walk_record.flag == 1 && walk(0) && walk_record.flag == 1 && log_lines.size() == 2
             && Logged("renodx_attila64: parallel effects: node 1 on (20000 instances, from 20000)") && LoggedCount("capacity") == 1,
         "walk: the second node's own change, its own line");

  // A fifth node: its flag is left as it is, one line; the four keep their arms. After EFFECT_NODE_STALE_WALKS walks
  // without the first node, the fifth takes its entry (a node dies with its battle).
  start(OTHER_BITS | AUTOMATIC_BITS, 0);
  nodes[4].SetInstances(30000);
  Expect(walk(0) && walk(1) && walk(2) && walk(3) && walk_record.flag == 0, "walk: four nodes");
  *flag = UNTOUCHED;
  Expect(walk(4) && walk(4) && *flag == UNTOUCHED
             && LoggedCount("renodx_attila64: parallel effects: more than 4 nodes, the others' flag is left as it is") == 1
             && log_lines.size() == 1,
         "walk: a fifth node, the flag untouched and one line");
  Expect(walk_with(3, 20000) && walk_record.flag == 1 && Logged("node 3 on"), "walk: the four nodes still decide");
  bool others = true;
  while (effect_walk.walks - effect_walk.nodes[0].walked <= EFFECT_NODE_STALE_WALKS) {
    *flag = UNTOUCHED;
    others = others && walk(4) && *flag == UNTOUCHED && walk(1) && walk(2);
  }
  Expect(others && walk(4) && walk_record.flag == 1 && effect_walk.nodes[0].node == nodes[4].node.data()
             && Logged("node 0 on (30000 instances, from 20000)") && LoggedCount("more than 4 nodes") == 1,
         "walk: an entry no walk used for long goes to the next new node");

  // The stops' changes, each one atomic operation on a word that holds the other parts' bits: only bits 4 and 5 move,
  // and the mode is the new stop's at once.
  start(OTHER_BITS, 0);
  const auto wanted_is = [&](uint32_t effect_bits, EffectsMode mode) {
    return block.core_wanted.load() == (OTHER_BITS | effect_bits) && EffectsModeOf(block.core_wanted.load()) == mode;
  };
  block.core_wanted.fetch_or(CORE_EFFECTS | CORE_EFFECTS_AUTO);
  Expect(wanted_is(AUTOMATIC_BITS, EFFECTS_AUTOMATIC) && walk(0) && effect_walk.mode == EFFECTS_AUTOMATIC, "stops: Off to Automatic");
  block.core_wanted.fetch_and(~CORE_EFFECTS_AUTO);
  Expect(wanted_is(CORE_EFFECTS, EFFECTS_ON) && walk(0) && walk_record.flag == 1, "stops: Automatic to On");
  block.core_wanted.fetch_or(CORE_EFFECTS_AUTO);
  Expect(wanted_is(AUTOMATIC_BITS, EFFECTS_AUTOMATIC) && walk(0) && walk_record.flag == 0, "stops: On to Automatic");
  block.core_wanted.fetch_and(~(CORE_EFFECTS | CORE_EFFECTS_AUTO));
  Expect(wanted_is(0, EFFECTS_OFF) && walk(0) && walk_record.flag == 0, "stops: Automatic to Off");
  block.core_wanted.fetch_or(CORE_EFFECTS);
  Expect(wanted_is(CORE_EFFECTS, EFFECTS_ON) && walk(0) && walk_record.flag == 1, "stops: Off to On");
  block.core_wanted.fetch_and(~CORE_EFFECTS);
  Expect(wanted_is(0, EFFECTS_OFF) && walk(0) && walk_record.flag == 0, "stops: On to Off");

  // The test key EffectsTimes (effect_times.hpp). The span's start is moved back instead of a wait of 5 s.
  {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    effect_times::State& state = effect_times::state;
    effect_times::NodeTimes& times = state.nodes[0];
    const auto end_span = [&] { times.line_start -= effect_times::LINE_SECONDS * frequency.QuadPart; };
    start(OTHER_BITS | CORE_EFFECTS, 0);
    Expect(walk(0) && times.walks == 0 && times.line_start == 0, "times: without the key nothing is counted");
    state.on = true;
    walk_ticks = frequency.QuadPart / 500;  // 2 ms
    log_lines.clear();
    Expect(walk_with(0, 100) && walk_with(0, 5000) && walk_with(0, 300) && walk_record.flag == 1 && times.walks == 3
               && log_lines.empty(),
           "times: the game's walk runs once with its arguments; no line before the span's end");
    end_span();
    double all_median = 0.0;
    double all_highest = 0.0;
    constexpr char ON_LINE_START[] =
        "renodx_attila64: effects times: On, node 0, 5.0 s, 4 walks, table of 5 slots, particles a walk lowest 100, median 300, highest 5000; all cores 4 walks, ";
    Expect(walk_with(0, 200) && log_lines.size() == 2 && log_lines[0].starts_with(ON_LINE_START)
               && sscanf_s(log_lines[0].c_str() + sizeof(ON_LINE_START) - 1, "median %lf ms, highest %lf ms", &all_median,
                              &all_highest)
                      == 2
               && all_median >= 2.0 && all_highest >= all_median
               && log_lines[0].ends_with("; one thread 0 walks, median 0.000 ms, highest 0.000 ms"),
           "times: On, one line at the span's end with the particles and the time on all cores");
    // The fake walk updates no type and adds nothing (effect_calls_test does both).
    Expect(log_lines[1] == "renodx_attila64: effects types: On, node 0, 5.0 s, a walk: 2.0 types with 2 or more effects, 0.8 with 128 "
                           "or more, 0 effects in types that update one at a time; 0.0 types on all cores with 0 effects; new "
                           "particles 0, highest 0, room 0",
           "times: the line of the types");
    Expect(times.walks == 0 && times.counted == 0 && times.timed == std::array<size_t, 2>{} && walk(0) && log_lines.size() == 2,
           "times: the next span starts empty");
    // A pause as long as a span: the node's own entry starts empty, the span before it gives no line.
    times.line_start -= effect_times::LINE_SECONDS * frequency.QuadPart;
    times.last_walk -= effect_times::LINE_SECONDS * frequency.QuadPart;
    Expect(walk_with(0, 77) && log_lines.size() == 2 && times.walks == 1 && times.counted == 1 && times.particles[0] == 77
               && times.timed[1] == 1 && times.last_walk - times.line_start < effect_times::LINE_SECONDS * frequency.QuadPart,
           "times: after a pause a node's span starts again, empty");

    // Automatic below its limit prints too, and the side is the one the game's flag gave each walk.
    start(OTHER_BITS | AUTOMATIC_BITS, 0);
    state = {.on = true};
    Expect(walk_with(0, 19000) && walk_with(0, 21000) && walk_with(0, 1000) && log_lines.size() == 2, "times: Automatic");
    end_span();
    Expect(walk_with(0, 1000)
               && LoggedCount("effects times: Automatic, node 0, 5.0 s, 4 walks, table of 5 slots, particles a walk lowest 1000, median "
                              "19000, highest 21000; "
                              "all cores 1 walks, median ")
                      == 1
               && LoggedCount("; one thread 3 walks, median ") == 1,
           "times: Automatic, each walk on the side the flag gave it");

    // A walk on another thread stays the game's alone; a table above the limit is timed, not counted; past the samples
    // the walks are still counted.
    const uint32_t walks_before = times.walks;
    std::thread([&] { walk(0); }).join();
    Expect(times.walks == walks_before, "times: a walk on another thread is not counted");
    walk_ticks = 0;
    nodes[0].SetCapacity(TABLE_SLOT_LIMIT + 1);
    Expect(walk(0) && times.walks == walks_before + 1 && times.counted == 0, "times: 4097 slots, timed without a count");
    nodes[0].SetCapacity(TABLE_SLOT_LIMIT);
    std::memcpy(nodes[0].node.data() + EFFECT_TABLE_SLOTS, &big_slots, sizeof(big_slots));
    Expect(walk(0) && times.walks == walks_before + 2 && times.counted == 1, "times: 4096 slots are counted");
    nodes[0].Build(dead);
    nodes[0].SetInstances(7);
    bool all_walked = true;
    for (size_t index = 0; index < effect_times::SAMPLE_LIMIT + 10; ++index) {
      all_walked = all_walked && walk(0);
    }
    Expect(all_walked && times.counted == effect_times::SAMPLE_LIMIT && times.walks == effect_times::SAMPLE_LIMIT + 12
               && times.timed[0] == effect_times::SAMPLE_LIMIT,
           "times: more walks than samples");
    // Each node has its own line; a fifth one is the game's alone with one line, until an entry had no walk for a span.
    // Off prints the same line.
    start(OTHER_BITS, 0);
    state = {.on = true};
    Expect(walk_with(0, 400) && walk_with(1, 9000) && walk_with(2, 50) && walk_with(3, 60) && walk_with(0, 500)
               && times.walks == 2 && state.nodes[1].walks == 1 && log_lines.empty(),
           "times: nodes are counted apart");
    Expect(walk(4) && walk(4) && LoggedCount("effects times: more than 4 nodes, the others are not counted") == 1
               && log_lines.size() == 1 && times.node == nodes[0].node.data(),
           "times: a fifth node takes no live node's entry");
    state.nodes[1].line_start -= effect_times::LINE_SECONDS * frequency.QuadPart;
    Expect(walk_with(1, 8000)
               && LoggedCount("effects times: Off, node 1, 5.0 s, 2 walks, table of 5 slots, particles a walk lowest 8000, "
                              "median 9000, highest 9000; all cores 2 walks, ")
                      == 1
               && log_lines.size() == 3 && times.walks == 2,
           "times: Off prints the node's own line, the other nodes' spans go on");
    times.line_start -= effect_times::LINE_SECONDS * frequency.QuadPart;
    times.last_walk -= effect_times::LINE_SECONDS * frequency.QuadPart;
    Expect(walk_with(4, 70) && times.node == nodes[4].node.data() && times.walks == 1 && times.counted == 1
               && times.particles[0] == 70 && times.timed[0] + times.timed[1] == 1 && log_lines.size() == 3,
           "times: an entry without a walk for a span is taken by a new node, empty");
    state = {};
  }

  // The test key EffectsLimit at init: another limit for Automatic, off below 80 % of it; a value outside 256 to 1000000
  // changes nothing.
  start(OTHER_BITS | AUTOMATIC_BITS, 0);
  ApplyEffectsLimitKey(-1);
  Expect(effect_walk.auto_on == AUTO_ON && effect_walk.auto_off == AUTO_OFF && log_lines.empty(), "limit: no key, the build's number and no line");
  for (const int wrong : {0, 255, 1000001, -5}) {
    log_lines.clear();
    ApplyEffectsLimitKey(wrong);
    Expect(effect_walk.auto_on == AUTO_ON && log_lines.size() == 1 && Logged(" is not 256 to 1000000 (no change)"),
           "limit: a value outside the range changes nothing and says so");
  }
  for (const int edge : {256, 1000000}) {
    ApplyEffectsLimitKey(edge);
    Expect(effect_walk.auto_on == static_cast<uint32_t>(edge), "limit: the range's ends count");
  }
  ApplyEffectsLimitKey(static_cast<int>(AUTO_FLOOR));
  Expect(effect_walk.auto_off == AUTO_FLOOR, "limit: the off number stays at 256, below which no node runs parallel");
  ApplyEffectsLimitKey(static_cast<int>(AUTO_ON));
  Expect(effect_walk.auto_off == AUTO_OFF, "limit: the build's own number as a key gives its own pair");
  log_lines.clear();
  ApplyEffectsLimitKey(3000);
  Expect(log_lines.size() == 1
             && log_lines[0] == "renodx_attila64: parallel effects: Automatic on from 3000, off below 2400 (test key EffectsLimit, only with EffectKindLimit 0)",
         "limit: the key's line");
  Expect(walk_with(0, 2999) && walk_record.flag == 0 && walk_with(0, 3000) && walk_record.flag == 1
             && Logged("node 0 on (3000 instances, from 3000)") && walk_with(0, 2400) && walk_record.flag == 1
             && walk_with(0, 2399) && walk_record.flag == 0 && Logged("node 0 off (2399, below 2400)"),
         "limit: on from 3000, off below 2400");
  // The plugin's EffectsMode key at init.
  const auto key_gives = [&](uint32_t before, int key, uint32_t after, const char* mode_line) {
    block.core_wanted.store(OTHER_BITS | before);
    log_lines.clear();
    ApplyEffectsModeKey(&block, key);
    return block.core_wanted.load() == (OTHER_BITS | after) && Logged(mode_line)
           && log_lines.size() == ((key == 7) ? 2u : 1u);
  };
  // Without a key that sets the mode, the line says the add-on's row sets it (lr13_: a start at Automatic read as Off).
  constexpr char ADDON_SETS_IT[] = " until the add-on's Effects on All Cores sets it";
  Expect(key_gives(0, -1, 0, (std::string("renodx_attila64: parallel effects mode Off (ini EffectsMode)") + ADDON_SETS_IT).c_str())
             && key_gives(AUTOMATIC_BITS, -1, AUTOMATIC_BITS,
                          (std::string("renodx_attila64: parallel effects mode Automatic (ini EffectsMode)") + ADDON_SETS_IT).c_str()),
         "key: absent, no change, the add-on's row sets the mode");
  Expect(key_gives(AUTOMATIC_BITS, 0, 0, "parallel effects mode Off (ini EffectsMode)")
             && log_lines.back() == "renodx_attila64: parallel effects mode Off (ini EffectsMode)",
         "key: 0 clears both bits, the line without the add-on's part");
  // The line a64_ab matches whole (-ceq) for its EffectsMode=1 arms.
  Expect(key_gives(0, 1, AUTOMATIC_BITS, "parallel effects mode Automatic (ini EffectsMode)")
             && log_lines.back() == "renodx_attila64: parallel effects mode Automatic (ini EffectsMode)",
         "key: 1 sets both bits, the line without the add-on's part");
  constexpr std::string_view ON_LINE = "renodx_attila64: parallel effects mode On (ini EffectsMode)";
  Expect(key_gives(0, 2, CORE_EFFECTS, ON_LINE.data()) && log_lines.back() == ON_LINE
             && key_gives(AUTOMATIC_BITS, 2, CORE_EFFECTS, ON_LINE.data()) && log_lines.back() == ON_LINE,
         "key: 2 sets the wanted bit alone, the line without the add-on's part");
  Expect(key_gives(0, 7, 0, (std::string("parallel effects mode Off (ini EffectsMode)") + ADDON_SETS_IT).c_str())
             && Logged("renodx_attila64: parallel effects: EffectsMode=7 is not 0, 1 or 2 (no change)"),
         "key: an unknown value changes nothing and says so");

  // The particle sum row. The game's view pass, node update and sum are the fakes above. The frame's own call of the
  // pass is a caller written into the fake game so that its call returns to FRAME_PASS_RETURN: sub rsp, 8;
  // mov rax, the pass hook; call rax; (FRAME_PASS_RETURN:) add rsp, 8; ret.
  originals[LABEL_PARTICLE_PASS] = reinterpret_cast<void*>(&GamePass);
  originals[LABEL_PARTICLE_EPOCH] = reinterpret_cast<void*>(&GameUpdate);
  originals[LABEL_PARTICLE_SUM] = reinterpret_cast<void*>(&GameSum);
  constexpr std::array<uint8_t, 4> CALLER_HEAD = {0x48, 0x83, 0xec, 0x08};
  constexpr std::array<uint8_t, 5> CALLER_TAIL = {0x48, 0x83, 0xc4, 0x08, 0xc3};
  constexpr size_t CALLER_JUMP_BYTES = 12;  // write_jump's mov rax, imm64 and its two-byte jmp rax, here a call rax
  uint8_t* frame_caller = at(FRAME_PASS_RETURN - CALLER_JUMP_BYTES - CALLER_HEAD.size());
  std::memcpy(frame_caller, CALLER_HEAD.data(), CALLER_HEAD.size());
  write_jump(frame_caller + CALLER_HEAD.size(), reinterpret_cast<uint64_t>(&ParticlePassEntry));
  *at(FRAME_PASS_RETURN - 1) = 0xd0;  // call rax
  std::memcpy(at(FRAME_PASS_RETURN), CALLER_TAIL.data(), CALLER_TAIL.size());
  FlushInstructionCache(GetCurrentProcess(), frame_caller, CALLER_HEAD.size() + CALLER_JUMP_BYTES + CALLER_TAIL.size());
  std::array<uint8_t, 8> sum_nodes = {0, 1, 2, 3, 4, 5, 6, 7};
  std::array<uint8_t, 4> pass_arguments = {};
  // A pass with the frame's return address, or (other_pass) with one inside this test; true when the game's pass ran
  // once with the hook's arguments.
  const auto pass_from = [&](ViewPassFn caller) {
    const uint32_t calls_before = pass_record.calls;
    caller(&pass_arguments[0], &pass_arguments[1], &pass_arguments[2], 0x1234567800000005);
    return pass_record.calls == calls_before + 1 && pass_record.render == &pass_arguments[0]
           && pass_record.context == &pass_arguments[1] && pass_record.viewport == &pass_arguments[2]
           && pass_record.face == 0x1234567800000005;
  };
  const auto frame = [&] { return pass_from(reinterpret_cast<ViewPassFn>(frame_caller)); };
  const auto other_pass = [&] { return pass_from(reinterpret_cast<ViewPassFn>(&ParticlePassEntry)); };
  const auto node_update = [&](size_t index) {
    const uint32_t calls_before = update_record.calls;
    ParticleEpochEntry(&sum_nodes[index], 0.125f);
    return update_record.calls == calls_before + 1 && update_record.node == &sum_nodes[index] && update_record.step == 0.125f;
  };
  // The hook's answer for sum_nodes[index] while the game's sum would be base + index.
  const auto sum_at = [&](size_t index, uint32_t base) {
    sum_record.base = base;
    return ParticleSumEntry(&sum_nodes[index]);
  };
  // A fresh start of the game with the row's hooks in: the value key and the check mode as init applies them.
  const auto sum_start = [&](bool wanted, bool check) {
    particle_sum = {};
    particle_generation.store(1);
    particle_sum_thread.store(0);
    particle_thread_logged.store(false);
    sum_record = {};
    *at(PARTICLE_DEBUG_FLAG) = 0;
    log_lines.clear();
    ApplyParticleSumKey(wanted, check);
  };
  const auto counters_are = [&](uint64_t hits, uint64_t misses, uint64_t mismatches) {
    return particle_sum.hits == hits && particle_sum.misses == misses && particle_sum.mismatches == mismatches;
  };
  constexpr std::string_view SUM_ON_LINE =
      "renodx_attila64: cached particle count: on (CachedParticleCount in [Attila64Plugin.Values])";
  constexpr std::string_view SUM_OFF_LINE =
      "renodx_attila64: cached particle count: off, the game's own sum runs (CachedParticleCount in [Attila64Plugin.Values])";

  if (argc > 1 && std::wcscmp(argv[1], L"-bench") == 0) {
    // C17 (bars written before data, d_pkgg17_1210.md 7.4): batch medians, BENCH_BATCHES batches of BENCH_CALLS
    // calls, the clock read per batch; the hooks through pointers the compiler cannot see through, their originals the
    // fakes above (they return at once), as in the game but for the site's own jump. Floor: the hit path timed twice.
    constexpr size_t BENCH_BATCHES = 1000;
    constexpr size_t BENCH_CALLS = 1000;
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    volatile ParticleSumFn sum_hook = reinterpret_cast<ParticleSumFn>(&ParticleSumEntry);
    volatile NodeUpdateFn update_hook = reinterpret_cast<NodeUpdateFn>(&ParticleEpochEntry);
    volatile ViewPassFn pass_hook = reinterpret_cast<ViewPassFn>(&ParticlePassEntry);
    volatile ViewPassFn frame_hook = reinterpret_cast<ViewPassFn>(frame_caller);
    volatile uint32_t sink = 0;
    // The median batch's nanoseconds per call of `call(index)`.
    const auto median_ns = [&](auto&& call) {
      std::array<int64_t, BENCH_BATCHES> batches = {};
      for (int64_t& batch : batches) {
        LARGE_INTEGER start = {};
        LARGE_INTEGER end = {};
        QueryPerformanceCounter(&start);
        for (size_t index = 0; index < BENCH_CALLS; ++index) {
          call(index);
        }
        QueryPerformanceCounter(&end);
        batch = end.QuadPart - start.QuadPart;
      }
      std::ranges::nth_element(batches, batches.begin() + (BENCH_BATCHES / 2));
      return static_cast<double>(batches[BENCH_BATCHES / 2]) * 1e9 / static_cast<double>(frequency.QuadPart)
             / static_cast<double>(BENCH_CALLS);
    };
    int failed_bars = 0;
    const auto bar = [&](const char* what, double ns, double limit) {
      const bool pass = ns <= limit;
      failed_bars += (pass ? 0 : 1);
      std::printf("C17 %s: %.2f ns a call (bar <= %.0f): %s\n", what, ns, limit, (pass ? "PASS" : "FAIL"));
    };
    sum_start(true, false);
    frame();
    for (size_t index = 0; index < EFFECT_NODE_LIMIT; ++index) {
      sum_at(index, 100);
    }
    const auto hit = [&](size_t index) { sink = sink + sum_hook(&sum_nodes[index % EFFECT_NODE_LIMIT]); };
    const double first_hits = median_ns(hit);
    const double second_hits = median_ns(hit);
    bar("B1 hit path, 4 nodes (every 256th hit runs the fake sum)", first_hits, 30.);
    std::printf("C17 floor: the hit path again %.2f ns a call (A/A difference %.2f ns)\n", second_hits,
                second_hits - first_hits);
    // A miss needs a new generation: a plain store before each call, in the timed loop (it is part of neither path).
    uint64_t bench_generation = particle_generation.load();
    bar("B2 miss: lookup, store and the call around a fake sum (with one generation store)",
        median_ns([&](size_t index) {
          particle_generation.store(++bench_generation, std::memory_order_relaxed);
          sink = sink + sum_hook(&sum_nodes[index % EFFECT_NODE_LIMIT]);
        }),
        30.);
    bar("B3 node-update epoch", median_ns([&](size_t /*index*/) { update_hook(&sum_nodes[0], 0.f); }), 10.);
    bar("B3 pass epoch, a pass that is not the frame's",
        median_ns([&](size_t /*index*/) { pass_hook(nullptr, nullptr, nullptr, 0); }), 10.);
    log_lines.clear();
    const double frame_ns = median_ns([&](size_t /*index*/) { frame_hook(nullptr, nullptr, nullptr, 0); });
    std::printf("C17 report only: the frame's pass (its caller here, the thread compare, the frame count and %zu log "
                "lines in the run) %.2f ns a call\n",
                LoggedCount("cached particle count: epochs"), frame_ns);
    sum_start(false, false);
    std::printf("C17 report only: the key off, the sum hook passing on %.2f ns a call\n",
                median_ns([&](size_t index) { sink = sink + sum_hook(&sum_nodes[index % EFFECT_NODE_LIMIT]); }));
    std::printf("%s: C17, %d failed bar(s) (B4, the game's bytes with the row's install key 0: patcher_test's row "
                "loop)\n",
                ((failed_bars == 0) ? "PASS" : "FAIL"), failed_bars);
    return failed_bars;
  }

  // The value key at init: its line, the check mode only with the key on.
  sum_start(true, false);
  Expect(particle_sum.on && !particle_sum.check && log_lines.size() == 1 && log_lines[0] == SUM_ON_LINE,
         "sum key: on, its line");
  sum_start(false, true);
  Expect(!particle_sum.on && !particle_sum.check && log_lines.size() == 1 && log_lines[0] == SUM_OFF_LINE,
         "sum key: off, its line; the check mode is not taken without the key");
  sum_start(true, true);
  Expect(particle_sum.on && particle_sum.check && log_lines.size() == 1
             && log_lines[0] == std::string(SUM_ON_LINE) + ", check mode (RENODX_TW_COUNT_CHECK)",
         "sum key: on in check mode, its line");
  // The key off: every call is the game's, nothing is counted or kept, and no thread is taken.
  sum_start(false, false);
  Expect(frame() && sum_at(0, 10) == 10 && sum_at(0, 20) == 20 && sum_record.calls == 2 && counters_are(0, 0, 0)
             && particle_sum.frames == 0 && particle_sum_thread.load() == 0 && particle_sum.sums[0].node == nullptr,
         "sum key off: the game's own sum at every call, no frame counted, nothing kept");

  // T1: two more sums of one node in one generation are answered from the first; the line at FIRST_LINE_FRAMES frames
  // reads the counters (2 hits and 1 miss: a line with the two swapped differs).
  sum_start(true, false);
  Expect(frame() && particle_sum_thread.load() == GetCurrentThreadId() && sum_at(3, 10) == 13 && sum_at(3, 20) == 13
             && sum_at(3, 30) == 13 && sum_record.calls == 1 && counters_are(2, 1, 0),
         "T1 sum: three sums of a node in one generation, one call of the game's sum and its value");
  bool frames_pass = true;
  while (particle_sum.frames < FIRST_LINE_FRAMES - 1) {
    frames_pass = frames_pass && frame();
  }
  Expect(frames_pass && LoggedCount("cached particle count: epochs") == 0, "T15 line: none before its first frame count");
  // Epochs: the key's own bump and one per pass.
  Expect(frame() && particle_sum.frames == FIRST_LINE_FRAMES
             && log_lines.back()
                    == "renodx_attila64: cached particle count: epochs 1025, frames 1024, hits 2, misses 1, mismatches 0, nodes 1",
         "T1 sum: the line at 1024 frames reads epochs, frames, hits 2, misses 1, mismatches 0, nodes 1");
  while (particle_sum.frames < (2 * FIRST_LINE_FRAMES) - 1) {
    frames_pass = frames_pass && frame();
  }
  Expect(frames_pass && LoggedCount("cached particle count: epochs") == 1 && frame()
             && LoggedCount("cached particle count: epochs") == 2
             && log_lines.back().starts_with("renodx_attila64: cached particle count: epochs 2049, frames 2048, hits 2,"),
         "T15 line: the next one at the doubled frame count, none between");
  // Check mode: the line every CHECK_LINE_FRAMES frames, with the saved time, so a killed run's last line is near its end.
  sum_start(true, true);
  frames_pass = true;
  while (particle_sum.frames < CHECK_LINE_FRAMES - 1) {
    frames_pass = frames_pass && frame();
  }
  Expect(frames_pass && LoggedCount("cached particle count: epochs") == 0 && frame()
             && log_lines.back()
                    == "renodx_attila64: cached particle count: epochs 257, frames 256, hits 0, misses 0, mismatches 0, nodes 0, "
                       "saved 0.0000 ms/f",
         "T15 line: check mode writes it at 256 frames, with the saved time");
  while (particle_sum.frames < 2 * CHECK_LINE_FRAMES) {
    frames_pass = frames_pass && frame();
  }
  Expect(frames_pass && LoggedCount("cached particle count: epochs") == 2
             && log_lines.back().starts_with("renodx_attila64: cached particle count: epochs 513, frames 512, "),
         "T15 line: check mode writes it every 256 frames");

  // T2: a node update between two sums starts a generation.
  sum_start(true, false);
  Expect(frame() && sum_at(0, 10) == 10 && node_update(0) && sum_at(0, 20) == 20 && sum_record.calls == 2
             && counters_are(0, 2, 0),
         "T2 sum: a node update between two sums, the game's sum again");
  // T3: each node has its own entry.
  sum_start(true, false);
  Expect(frame() && sum_at(1, 10) == 11 && sum_at(2, 20) == 22 && sum_at(1, 30) == 11 && sum_at(2, 40) == 22
             && sum_record.calls == 2 && counters_are(2, 2, 0),
         "T3 sum: two nodes in turn in one generation, each answered from its own sum");
  // T4: a new node takes an entry of an older generation, never one of this generation while an older one is left.
  // With more nodes in one generation than entries, the line once and never another node's sum.
  sum_start(true, false);
  Expect(frame() && sum_at(0, 100) == 100 && sum_at(1, 100) == 101 && node_update(0) && sum_at(2, 200) == 202
             && sum_at(3, 200) == 203 && sum_record.calls == 4,
         "T4 sum: two nodes kept in one generation, two in the next");
  Expect(sum_at(4, 300) == 304 && sum_record.calls == 5 && particle_sum.sums[0].node == &sum_nodes[4]
             && sum_at(2, 300) == 202 && sum_at(3, 300) == 203 && sum_record.calls == 5 && log_lines.size() == 1,
         "T4 sum: a fifth node takes the first entry of the older generation; this generation's two still answer, no line");
  Expect(sum_at(1, 400) == 401 && sum_record.calls == 6 && particle_sum.sums[1].node == &sum_nodes[1] && log_lines.size() == 1,
         "T4 sum: a kept node of an older generation is summed again into its own entry");
  // Nodes 1, 2 and 3 answer from this generation's sums (bases 400, 300 and 200); 0 and 4 take each other's entry.
  constexpr std::array<uint32_t, 5> FIVE_SUMS = {500, 401, 202, 203, 504};
  bool five_right = true;
  for (int round = 0; round < 3; ++round) {
    for (size_t index = 0; index < FIVE_SUMS.size(); ++index) {
      five_right = five_right && sum_at(index, 500) == FIVE_SUMS[index];
    }
  }
  Expect(five_right && sum_record.calls == 6 + 6
             && LoggedCount("renodx_attila64: cached particle count: more than 4 nodes in one pass, the others are summed again") == 1
             && log_lines.size() == 2,
         "T4 sum: five nodes in one generation, three answered, two summed again, never another node's sum; one line");

  // T5: a sum on another thread than the frame's is the game's own and keeps nothing.
  sum_start(true, false);
  Expect(frame() && sum_at(0, 10) == 10, "T5 sum: the frame's thread keeps a sum");
  uint32_t other_value = 0;
  std::thread([&] { other_value = sum_at(0, 20); }).join();
  Expect(other_value == 20 && sum_record.calls == 2 && counters_are(0, 1, 0) && sum_at(0, 30) == 10 && sum_record.calls == 2,
         "T5 sum: another thread's sum is the game's, not counted and not kept; the frame's thread still answers its own");
  // The sum's thread is the thread of the frame's own pass: a pass that is not the frame's (a load-time thread's
  // render-target pass) and its sums take no thread, and the frames' thread keeps its sums afterwards.
  sum_start(true, false);
  bool load_pass = false;
  std::thread([&] { load_pass = other_pass() && sum_at(0, 20) == 20 && sum_at(0, 30) == 30; }).join();
  Expect(load_pass && particle_sum_thread.load() == 0 && particle_sum.frames == 0 && counters_are(0, 0, 0)
             && sum_at(0, 40) == 40 && sum_record.calls == 3,
         "T5 sum: a pass that is not the frame's, on another thread before any frame, takes no thread and keeps nothing");
  Expect(frame() && particle_sum_thread.load() == GetCurrentThreadId() && particle_sum.frames == 1 && sum_at(0, 50) == 50
             && sum_at(0, 60) == 50 && sum_record.calls == 4,
         "T5 sum: the first frame's thread is the sum's thread and keeps its sums");
  bool other_frame = false;
  std::thread([&] { other_frame = frame() && sum_at(0, 70) == 70 && frame(); }).join();
  Expect(other_frame && particle_sum_thread.load() == GetCurrentThreadId() && particle_sum.frames == 1,
         "T5 sum: a frame on another thread afterwards is not counted and takes no thread");
  Expect(LoggedCount("renodx_attila64: cached particle count: a frame's pass ran on thread ") == 1
             && LoggedCount(": sums on other threads are the game's own") == 1,
         "T5 line: frames on another thread write one line");

  // T6: check mode runs the game's sum on every hit, returns it, counts a difference and times the sum; one line for
  // the first difference, the cache stays on.
  sum_start(true, true);
  Expect(frame() && sum_at(0, 10) == 10 && particle_sum.saved_qpc == 0, "T6 check: a miss is not timed");
  sum_record.slow = true;
  Expect(sum_at(0, 10) == 10 && sum_record.calls == 2 && counters_are(1, 1, 0) && particle_sum.saved_qpc > 0
             && log_lines.size() == 1,
         "T6 check: a hit runs the game's sum too and adds its time; equal values are no mismatch");
  Expect(sum_at(0, 20) == 20 && sum_record.calls == 3 && counters_are(2, 1, 1) && !particle_sum.ended
             && log_lines.back() == "renodx_attila64: cached particle count: the game's sum is 20, the kept one 10",
         "T6 check: a changed value is a counted mismatch, the game's value is returned, one line");
  Expect(sum_at(0, 20) == 20 && counters_are(3, 1, 2) && log_lines.size() == 2,
         "T6 check: the next mismatch is counted without a second line");

  // T7: going into the row starts a generation.
  sum_start(true, false);
  Expect(frame() && sum_at(0, 10) == 10, "T7 sum: a kept sum");
  ApplyParticleSumKey(true, false);
  Expect(sum_at(0, 20) == 20 && sum_record.calls == 2, "T7 sum: going into the row again, the kept sum does not answer");

  // T10: a node update on another thread starts a generation too.
  sum_start(true, false);
  Expect(frame() && sum_at(0, 10) == 10, "T10 sum: a kept sum");
  bool other_update = false;
  std::thread([&] { other_update = node_update(0); }).join();
  Expect(other_update && sum_at(0, 20) == 20 && sum_record.calls == 2,
         "T10 sum: a node update on another thread between two sums, the game's sum again");

  // T11: every view pass starts a generation; only the frame's own (its return address) counts a frame.
  sum_start(true, false);
  Expect(frame() && sum_at(0, 10) == 10 && other_pass() && particle_sum.frames == 1 && sum_at(0, 20) == 20
             && sum_record.calls == 2,
         "T11 sum: a pass that is not the frame's between two sums, the game's sum again and no frame counted");
  Expect(frame() && particle_sum.frames == 2 && sum_at(0, 30) == 30 && sum_record.calls == 3,
         "T11 sum: the frame's pass counts a frame and starts a generation");

  // T12: the sentinel. Every SENTINEL_HITS-th hit runs the game's sum too; equal, nothing changes and no clock is
  // read; different, the mismatch is counted, the game's value returned, one line, and the cache is off for good.
  sum_start(true, false);
  bool hits_kept = frame() && sum_at(0, 10) == 10;
  for (uint64_t hit = 1; hit < SENTINEL_HITS; ++hit) {
    hits_kept = hits_kept && sum_at(0, 20) == 10;
  }
  Expect(hits_kept && sum_record.calls == 1 && counters_are(SENTINEL_HITS - 1, 1, 0),
         "T12 sentinel: SENTINEL_HITS - 1 hits without the game's sum");
  Expect(sum_at(0, 10) == 10 && sum_record.calls == 2 && counters_are(SENTINEL_HITS, 1, 0) && !particle_sum.ended
             && particle_sum.saved_qpc == 0 && log_lines.size() == 1,
         "T12 sentinel: the SENTINEL_HITS-th hit runs the game's sum; equal, the cache stays on and no time is taken");
  for (uint64_t hit = 1; hit < SENTINEL_HITS; ++hit) {
    hits_kept = hits_kept && sum_at(0, 20) == 10;
  }
  Expect(hits_kept && sum_record.calls == 2 && sum_at(0, 20) == 20 && sum_record.calls == 3
             && counters_are(2 * SENTINEL_HITS, 1, 1) && particle_sum.ended
             && log_lines.back()
                    == "renodx_attila64: cached particle count: the game's sum is 20, the kept one 10: off for this session"
             && log_lines.size() == 2,
         "T12 sentinel: a changed value at the sentinel's second turn is a counted mismatch, the game's value, one line");
  Expect(sum_at(0, 30) == 30 && sum_at(0, 40) == 40 && frame() && sum_at(0, 50) == 50 && sum_at(0, 60) == 60
             && sum_record.calls == 7 && counters_are(2 * SENTINEL_HITS, 1, 1) && log_lines.size() == 2,
         "T12 sentinel: every later call is the game's own sum");

  // T13: the game's debug mode (its byte set) is the game's own sum, nothing kept or counted.
  sum_start(true, false);
  *at(PARTICLE_DEBUG_FLAG) = 1;
  Expect(frame() && sum_at(0, 10) == 10 && sum_at(0, 20) == 20 && sum_record.calls == 2 && counters_are(0, 0, 0)
             && particle_sum.sums[0].node == nullptr,
         "T13 sum: with the debug byte set, the game's sum at every call and nothing kept");
  *at(PARTICLE_DEBUG_FLAG) = 0;
  Expect(sum_at(0, 30) == 30 && sum_at(0, 40) == 30 && sum_record.calls == 3, "T13 sum: the byte clear again, sums are kept");

  // T14: the effect walk's hook starts a generation too (the walk's second way in passes no node update's entry).
  sum_start(true, false);
  effects_offered.store(false);
  Expect(frame() && sum_at(0, 10) == 10 && walk(0) && sum_at(0, 20) == 20 && sum_record.calls == 2,
         "T14 sum: an effect walk between two sums, the game's sum again");
  start(OTHER_BITS | CORE_EFFECTS, 0);
  effects_offered.store(true);
  Expect(sum_at(0, 30) == 20 && walk(0) && sum_at(0, 30) == 30 && sum_record.calls == 3,
         "T14 sum: an offered effect walk between two sums, the game's sum again");

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
