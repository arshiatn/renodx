/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The early soldier sort (early_sort.hpp, as shipped) on the game's own code: its pass over a scene, its node update,
// the join before the draw, the list reset, the free, the sort task with its merges and sorts and the two adds all run
// from the game's file, on made-up nodes, meshes and soldiers with the game's own tables. Stand-ins: the task start and
// wait (one signal per start, as the game's; workers of the test's run the tasks), the heap, and what the game's scene
// update does, which is each case's script. The same script runs with the hooks passing on, which is the game, and with
// the early start; the lists, the outputs, the heap and the number of starts are compared.
// early_sort_test.exe <the game's Linux executable> [rounds | dll <the plugin DLL> <variant>]; exit code = failures,
// 77 = did not run, 124 = a run hung.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <semaphore>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;

constexpr uintptr_t GAME_JOIN = 0x33f5500;
constexpr uintptr_t GAME_SORT_EXECUTE = 0x354fcb0;
constexpr uintptr_t GAME_MALLOC = 0x525f10;
constexpr uintptr_t GAME_FREE = 0x525fd0;
constexpr uintptr_t GAME_MEMCPY = 0x409c60;
constexpr uintptr_t GAME_MEMMOVE = 0x409590;
constexpr uintptr_t GAME_SETTINGS = 0x52516d0;     // a pointer: the graphics settings the pass and the node update read
constexpr uintptr_t GAME_MODELS_SHOWN = 0x526dfca;  // a byte: SOLDIER_ADD and CLOTH_ADD return at once while it is 0
// What the pass and the node update call beside the case: the lights, the specular parameters, the texture cache.
constexpr std::array<uintptr_t, 3> GAME_LEFT_OUT = {0x30b6290, 0x32a6aa0, 0x33f5c50};
constexpr uintptr_t SOLDIER_MESH_TABLE = 0x3c581e0;
constexpr uintptr_t CLOTH_MESH_TABLE = 0x3c59d70;

constexpr uint32_t NODES = 6;  // the last one joins a scene inside a window
constexpr uint32_t MESHES = 12;
constexpr uint32_t RECORDS = 400;
constexpr uint32_t PARTS = 3;  // the threads that add
constexpr size_t RECORD_BYTES = 0x80;
constexpr size_t RECORD_KEY = 0x78;  // what the game's sort compares (0x353e174)
constexpr size_t SCENE_BYTES = 0x4000;
constexpr size_t NODE_ARRAY = 0x3000;  // in the scene's memory, and once more half of the rest further on
constexpr size_t NODE_REGION = 0x80000;
constexpr size_t LISTS_AT = 0x1000;
constexpr size_t TASKS_AT = 0x1c00;
constexpr size_t LIST_PARTS_AT = 0x2400;
constexpr size_t MESH_ARRAY_AT = 0x2e00;
constexpr size_t MESHES_AT = 0x3000;
constexpr size_t MESH_REGION = 0x1000;
constexpr size_t MESH_PARTS_AT = 0x800;
constexpr size_t RECORDS_AT = 0x10000;
constexpr size_t HEAP_AT = 0x20000;
constexpr size_t TASK_BYTES = 0x80;
constexpr size_t TASK_NODE = 0x60;  // the test's own words of a task, behind what the game's execute reads
constexpr size_t TASK_LIST = 0x64;
constexpr size_t ARENA_BYTES = SCENE_BYTES + (NODES * NODE_REGION);
constexpr uint64_t HANG_MS = 5000;

using GameFn = void(ATTILA64_GAME_CALL*)(void* object, void* context) noexcept;

uint8_t* arena = nullptr;
DWORD main_thread = 0;
std::atomic<uint64_t> run_started = 0;

uint8_t* Node(uint32_t node) { return arena + SCENE_BYTES + (node * NODE_REGION); }
uint8_t* Mesh(uint32_t node, uint32_t mesh) { return Node(node) + MESHES_AT + (mesh * MESH_REGION); }
uint32_t NodeOf(const void* address) {
  return static_cast<uint32_t>((static_cast<const uint8_t*>(address) - arena - SCENE_BYTES) / NODE_REGION);
}

// What a run did wrong, whatever its lists hold.
struct Faults {
  std::atomic<uint32_t> waits_without_start = 0;  // the game would hang
  std::atomic<uint32_t> starts_over_a_start = 0;
  std::atomic<uint32_t> freed_under_task = 0;
  std::atomic<uint32_t> late = 0;   // a scene update that began with a node's sort not started
  std::atomic<uint32_t> early = 0;  // one that began with a sort nobody may have started yet
  std::atomic<uint32_t> priorities = 0;
};
Faults faults;

struct Task {
  std::counting_semaphore<> done{0};
  uint32_t in_flight = 0;  // main thread only: starts not waited for
  uint32_t starts = 0;
};
std::array<std::array<Task, node_clears::LIST_BLOCKS.size()>, NODES> tasks;
std::mutex queue_mutex;
std::condition_variable queue_filled;
std::deque<uint8_t*> queue;

// The heap: a node's own blocks behind each other, never used again, so a run's bytes can be compared. Which node: the
// one the calling thread works for.
thread_local uint32_t heap_node = 0;
std::array<std::atomic<size_t>, NODES> heap_used = {};
ATTILA64_GAME_CALL void* GameMalloc(uint64_t size, uint32_t /*heap*/) noexcept {
  const size_t at = heap_used[heap_node].fetch_add(16 + ((size + 15) & ~uint64_t{15}));
  if (HEAP_AT + at + 16 + size > NODE_REGION) std::abort();
  uint8_t* taken = Node(heap_node) + HEAP_AT + at + 16;
  At<uint64_t>(taken - 16, 0) = size;
  std::memset(taken, 0xcd, size);
  return taken;
}
ATTILA64_GAME_CALL void GameFree(uint8_t* freed) noexcept {
  if (freed == nullptr) return;
  if (GetCurrentThreadId() == main_thread && tasks[NodeOf(freed)][0].in_flight != 0) ++faults.freed_under_task;
  std::memset(freed, 0xdd, At<uint64_t>(freed - 16, 0));
}
ATTILA64_GAME_CALL void* GameMemcpy(void* to, const void* from, size_t bytes) noexcept {
  return std::memcpy(to, from, bytes);
}
ATTILA64_GAME_CALL void* GameMemmove(void* to, const void* from, size_t bytes) noexcept {
  return std::memmove(to, from, bytes);
}
ATTILA64_GAME_CALL void LeftOut(void* /*object*/, void* /*context*/) noexcept {}

ATTILA64_GAME_CALL void TaskStart(uint8_t* task, uint32_t priority) noexcept {
  Task& state = tasks[At<uint32_t>(task, TASK_NODE)][At<uint32_t>(task, TASK_LIST)];
  if (priority != 0) ++faults.priorities;
  if (state.in_flight != 0) ++faults.starts_over_a_start;
  ++state.in_flight;
  ++state.starts;
  {
    const std::lock_guard lock(queue_mutex);
    queue.push_back(task);
  }
  queue_filled.notify_one();
}
ATTILA64_GAME_CALL void TaskWait(uint8_t* task) noexcept {
  Task& state = tasks[At<uint32_t>(task, TASK_NODE)][At<uint32_t>(task, TASK_LIST)];
  if (state.in_flight == 0) {
    ++faults.waits_without_start;
    return;
  }
  state.done.acquire();
  --state.in_flight;
}
void Work(uint32_t seed) {
  std::minstd_rand random(seed);
  for (;;) {
    std::unique_lock lock(queue_mutex);
    queue_filled.wait(lock, [] { return !queue.empty(); });
    uint8_t* task = queue.front();
    queue.pop_front();
    lock.unlock();
    for (uint32_t pause = random() % 3000; pause != 0; --pause) _mm_pause();
    heap_node = At<uint32_t>(task, TASK_NODE);
    if (At<uint32_t>(task, TASK_LIST) == 0) {
      reinterpret_cast<GameFn>(GAME_SORT_EXECUTE)(task, nullptr);
    }
    tasks[heap_node][At<uint32_t>(task, TASK_LIST)].done.release();
  }
}

// One soldier into a mesh's list, by the game's rule: a thread's part, and the mesh into the node's list with its first.
void Push(uint8_t* list, uint32_t part, uint8_t* item) {
  uint8_t* place = At<uint8_t*>(list, node_clears::LIST_PARTS) + (part * node_clears::PART_BYTES);
  uint32_t& used = At<uint32_t>(place, node_clears::PART_USED);
  if (used == At<uint32_t>(place, 0)) {
    const uint32_t capacity = std::max(4u, used * 2);
    auto* grown = static_cast<uint8_t*>(GameMalloc(uint64_t{8} * capacity, 0));
    if (used != 0) {
      std::memcpy(grown, At<uint8_t*>(place, node_clears::PART_DATA), size_t{8} * used);
      GameFree(At<uint8_t*>(place, node_clears::PART_DATA));
    }
    At<uint32_t>(place, 0) = capacity;
    At<uint8_t*>(place, node_clears::PART_DATA) = grown;
  }
  At<uint8_t**>(place, node_clears::PART_DATA)[used++] = item;
  At<uint8_t>(list, node_clears::LIST_DIRTY) = 1;
}
void AddSoldier(uint32_t node, uint32_t mesh, uint32_t view, uint32_t part, uint32_t record) {
  heap_node = node;
  uint8_t* to = Mesh(node, mesh);
  Push(to + 0x3a8 + (view * node_clears::VIEW_STRIDE), part, Node(node) + RECORDS_AT + (record * RECORD_BYTES));
  if (At<uint32_t>(to, 0x3a0)++ == 0) {
    Push(At<uint8_t*>(to, 0x358), part, to);
  }
}

enum Act : uint32_t {
  ACT_CAPTURE,  // whole passes over the scene, each with a draw behind it
  ACT_PASS,     // a whole pass alone
  ACT_ADDS,     // both of the game's adds as an effect calls them
  ACT_NODE_IN,
  ACT_NODE_OUT,
  ACT_FREE,
  ACT_RESET,
  // What the game never does in a window: a soldier enters a list, behind the end of a sort that was started early.
  ACT_SOLDIER
};
struct Action {
  Act act = ACT_PASS;
  uint32_t value = 0;
};
struct Frame {
  std::vector<Action> window;
  uint32_t passes = 1;
  bool draw_each_pass = false;
  bool register_again = false;
  bool free_after = false;
  uint32_t drawn = ~0u;  // a bit per node
};
struct Shape {
  uint32_t nodes = 3;
  uint32_t meshes = MESHES;
  uint32_t soldiers = 200;
  bool unique_keys = false;
  uint32_t seed = 1;
};

const Frame* frame_now = nullptr;
uint32_t depth = 0;
std::array<uint32_t, NODES> restarts = {};  // waits a window's action took for a sort the pass starts once more
std::array<void*, 64> other_table = {};
alignas(16) std::array<uint8_t, 0x1000> other_node = {};
uint32_t other_updates = 0;
ATTILA64_GAME_CALL void OtherUpdate(void* /*node*/, void* /*context*/) noexcept { ++other_updates; }
// The terrain's callback on a node, just before the node's starts: the two adds again.
std::array<void*, 32> visible_table = {};
void* visible_object = visible_table.data();
std::array<void*, 1> callback_table = {};
void* callback_object = callback_table.data();
alignas(16) std::array<uint8_t, 0x600> model = {};

uint8_t* const& SceneNode(uint32_t index) { return At<uint8_t**>(arena, early_sort::SCENE_NODES)[index]; }
uint32_t SceneNodes() { return At<uint32_t>(arena, early_sort::SCENE_NODE_COUNT); }
bool IsModel(uint8_t* node) { return node != other_node.data(); }
void Pass() { reinterpret_cast<GameFn>(uintptr_t{early_sort::PASS})(arena, nullptr); }
void OnNode(uintptr_t function, uint8_t* node) {
  heap_node = NodeOf(node);
  reinterpret_cast<GameFn>(function)(node, nullptr);
}
void Draw(uint32_t drawn) {
  for (uint32_t index = 0; index < SceneNodes(); ++index) {
    if (IsModel(SceneNode(index)) && ((drawn >> NodeOf(SceneNode(index))) & 1) != 0) OnNode(GAME_JOIN, SceneNode(index));
  }
}
// The adds with an effect's parameters: no matrix list, no cloth instance, all else set.
void CallAdds() {
  std::array<uint64_t, 48> parameters = {};
  parameters.fill(0x3f8000003f800000);
  parameters[0x08 / 8] = 0;
  parameters[0x28 / 8] = 0;
  uint32_t handle = 7;
  using AddFn = void(ATTILA64_GAME_CALL*)(void* mesh, void* handle, void* matrix, void* clip, void* parameters,
                                          uint32_t flag) noexcept;
  for (const uintptr_t add : {early_sort::SOLDIER_ADD, early_sort::CLOTH_ADD}) {
    reinterpret_cast<AddFn>(add)(Mesh(0, 0), &handle, parameters.data(), parameters.data(), parameters.data(), 1);
  }
}
ATTILA64_GAME_CALL uint8_t Visible(void* /*object*/, void* /*context*/) noexcept { return 1; }
ATTILA64_GAME_CALL void TerrainCallback(void* /*object*/, void* /*context*/) noexcept { CallAdds(); }

bool expect_early = false;
// The game's scene update as the cases have it.
ATTILA64_GAME_CALL void SceneUpdate(uint8_t* scene) {
  uint8_t& again = At<uint8_t>(scene, early_sort::SCENE_REGISTER_AGAIN);
  for (uint32_t index = 0; index < SceneNodes(); ++index) {
    if (!IsModel(SceneNode(index))) continue;
    const bool started = tasks[NodeOf(SceneNode(index))][0].in_flight != 0;
    if (expect_early && again == 0 && !started) ++faults.late;
    // A sort in flight here without the early start is one of an earlier pass that nobody drew.
    if ((!expect_early || again != 0) && started && depth == 0 && frame_now->passes == 1) ++faults.early;
  }
  again = 0;
  if (depth != 0) return;
  ++depth;
  for (const Action& action : frame_now->window) {
    uint8_t* node = Node(action.value % NODES);
    switch (action.act) {
      case ACT_CAPTURE:
        for (uint32_t face = 0; face < action.value; ++face) {
          Pass();
          Draw(~0u);
        }
        break;
      case ACT_PASS: Pass(); break;
      case ACT_ADDS: CallAdds(); break;
      case ACT_NODE_IN: {
        // The array grows: the nodes move.
        auto** grown = reinterpret_cast<uint8_t**>(scene + NODE_ARRAY + 0x800);
        std::copy_n(&SceneNode(0), SceneNodes(), grown);
        grown[SceneNodes()] = Node(NODES - 1);
        std::memset(scene + NODE_ARRAY, 0xdd, 0x800);
        At<uint8_t**>(scene, early_sort::SCENE_NODES) = grown;
        ++At<uint32_t>(scene, early_sort::SCENE_NODE_COUNT);
        break;
      }
      case ACT_NODE_OUT:
      case ACT_FREE:
      case ACT_RESET: {
        restarts[NodeOf(node)] += At<uint8_t>(node, early_sort::SOLDIER_LIST.flag);
        if (action.act == ACT_FREE) {
          OnNode(early_sort::NODE_FREE, node);
        } else if (action.act == ACT_RESET) {
          OnNode(node_clears::NODE_CLEAR, node);
        } else {
          // The destructor waits for a started task as the join does.
          OnNode(GAME_JOIN, node);
          uint8_t** nodes = At<uint8_t**>(scene, early_sort::SCENE_NODES);
          At<uint32_t>(scene, early_sort::SCENE_NODE_COUNT) =
              static_cast<uint32_t>(std::remove(nodes, nodes + SceneNodes(), node) - nodes);
        }
        break;
      }
      case ACT_SOLDIER: {
        Task& sort = tasks[NodeOf(node)][0];
        if (sort.in_flight != 0) {
          sort.done.acquire();
          sort.done.release();
        }
        AddSoldier(NodeOf(node), 0, 0, 0, 0);
        break;
      }
    }
  }
  --depth;
}

void Build(const Shape& shape, std::mt19937* random) {
  std::memset(arena, 0, ARENA_BYTES);
  for (auto& used : heap_used) used = 0;
  uint32_t scene_nodes = 0;
  auto** nodes = reinterpret_cast<uint8_t**>(arena + NODE_ARRAY);
  const uint32_t other_at = (*random)() % (shape.nodes + 1);
  for (uint32_t node = 0; node < NODES; ++node) {
    uint8_t* at = Node(node);
    if (node == other_at) nodes[scene_nodes++] = other_node.data();
    if (node < shape.nodes) nodes[scene_nodes++] = at;
    At<uintptr_t>(at, 0) = early_sort::MODEL_NODE_TABLE;
    At<uint32_t>(at, 0xd7c) = 1;
    At<void*>(at, 0x50) = model.data();
    if (node == 1) At<void*>(at, 0xef8) = &callback_object;
    At<uint32_t>(at, 0xf4) = shape.meshes;
    At<void*>(at, 0xf8) = at + MESH_ARRAY_AT;
    for (uint32_t block = 0; block < node_clears::LIST_BLOCKS.size(); ++block) {
      const node_clears::ListBlock& place = node_clears::LIST_BLOCKS[block];
      uint8_t* list = at + LISTS_AT + (block * 0x100);
      uint8_t* task = at + TASKS_AT + (block * TASK_BYTES);
      At<void*>(at, place.group) = task;
      At<void*>(at, place.list) = list;
      At<uint32_t>(list, node_clears::LIST_PART_COUNT) = PARTS;
      At<void*>(list, node_clears::LIST_PARTS) = at + LIST_PARTS_AT + (block * PARTS * node_clears::PART_BYTES);
      At<void*>(task, 0x38) = at + place.group;
      At<void*>(task, 0x40) = at;
      At<uint32_t>(task, TASK_NODE) = node;
      At<uint32_t>(task, TASK_LIST) = block;
    }
    for (uint32_t mesh = 0; mesh < shape.meshes; ++mesh) {
      uint8_t* to = Mesh(node, mesh);
      At<void*>(at + MESH_ARRAY_AT, mesh * 8) = to;
      At<uintptr_t>(to, 0) = (((*random)() % 6 == 0) ? CLOTH_MESH_TABLE : SOLDIER_MESH_TABLE);
      // The sort key's fields, some meshes with equal keys.
      At<uint32_t>(to, 0x170) = (*random)() % 2;
      At<uint8_t>(to, 0x350) = (*random)() % 2;
      At<uint64_t>(to, 0x1e8) = (*random)() % 2;
      At<uint8_t>(to, 0x28b) = (*random)() % 2;
      At<uint16_t>(to, 0x7f8) = (*random)() % 5;
      At<void*>(to, 0x358) = at + LISTS_AT;
      for (uint32_t view = 0; view < node_clears::VIEW_LISTS; ++view) {
        uint8_t* list = to + 0x3a8 + (view * node_clears::VIEW_STRIDE);
        At<uint32_t>(list, node_clears::LIST_PART_COUNT) = PARTS;
        At<void*>(list, node_clears::LIST_PARTS) = to + MESH_PARTS_AT + (view * PARTS * node_clears::PART_BYTES);
      }
    }
    for (uint32_t record = 0; record < RECORDS; ++record) {
      At<uint64_t>(at + RECORDS_AT, (record * RECORD_BYTES) + RECORD_KEY) =
          (shape.unique_keys ? ((uint64_t{(*random)()} << 32) | record) : (*random)() % 40);
    }
  }
  At<uint32_t>(arena, early_sort::SCENE_NODE_COUNT) = scene_nodes;
  At<void*>(arena, early_sort::SCENE_NODES) = nodes;
}

struct Result {
  std::vector<uint8_t> bytes;    // the whole world after each draw and each reset
  std::vector<uint64_t> drawn;   // per frame and node of the scene: the lists and the output, without the heap's places
  std::array<uint32_t, NODES> starts = {};
  std::array<uint32_t, NODES> other_starts = {};
  uint32_t other_updates = 0;
  uint64_t soldiers = 0;  // in the outputs
  uint64_t listed = 0;    // in the meshes' lists at the same moment, merged or not
  bool clean = true;
};

void Digest(Result* result) {
  const auto add_list = [result](uint8_t* list, size_t count_at, size_t items_at) {
    const uint32_t count = At<uint32_t>(list, count_at);
    result->drawn.push_back(count);
    const auto* items = At<uint64_t*>(list, items_at);
    result->drawn.insert(result->drawn.end(), items, items + count);
    return count;
  };
  for (uint32_t index = 0; index < SceneNodes(); ++index) {
    if (!IsModel(SceneNode(index))) continue;
    result->listed += early_sort::CountSoldiers(SceneNode(index));
    uint8_t* list = SceneNode(index) + LISTS_AT;
    add_list(list, node_clears::LIST_COUNT, node_clears::LIST_ITEMS);
    result->soldiers += add_list(list, node_clears::LIST_MERGED, 0x38);
    const auto* offsets = reinterpret_cast<const uint32_t*>(list + 0x40);
    result->drawn.insert(result->drawn.end(), offsets, offsets + (2 * node_clears::VIEW_LISTS));
    for (uint32_t mesh = 0; mesh < At<uint32_t>(SceneNode(index), 0xf4); ++mesh) {
      for (uint32_t view = 0; view < node_clears::VIEW_LISTS; ++view) {
        add_list(Mesh(NodeOf(SceneNode(index)), mesh) + 0x3a8 + (view * node_clears::VIEW_STRIDE), node_clears::LIST_COUNT,
                 node_clears::LIST_ITEMS);
      }
    }
  }
}

Result Run(const Shape& shape, const std::vector<Frame>& frames, early_sort::Mode mode, bool with_bytes) {
  std::mt19937 random(shape.seed);
  Build(shape, &random);
  early_sort::state.mode = mode;
  expect_early = mode == early_sort::MODE_ON;
  restarts = {};
  other_updates = 0;
  for (auto& node : tasks) {
    for (Task& task : node) task.starts = 0;
  }
  for (std::atomic<uint32_t>* fault : {&faults.waits_without_start, &faults.starts_over_a_start, &faults.freed_under_task,
                                       &faults.late, &faults.early, &faults.priorities}) {
    *fault = 0;
  }
  Result result;
  const auto keep_bytes = [&] {
    if (!with_bytes) return;
    result.bytes.insert(result.bytes.end(), arena, arena + SCENE_BYTES);
    for (uint32_t node = 0; node < NODES; ++node) {
      result.bytes.insert(result.bytes.end(), Node(node), Node(node) + HEAP_AT + heap_used[node]);
    }
  };
  run_started = GetTickCount64();
  for (const Frame& frame : frames) {
    frame_now = &frame;
    for (uint32_t soldier = 0; soldier < shape.soldiers && shape.meshes != 0; ++soldier) {
      uint8_t* node = SceneNode(random() % SceneNodes());
      const uint32_t mesh = random() % shape.meshes;
      const uint32_t view = ((random() % 3 == 0) ? random() % node_clears::VIEW_LISTS : 0);
      const uint32_t part = random() % PARTS;
      const uint32_t record = random() % RECORDS;
      if (IsModel(node)) AddSoldier(NodeOf(node), mesh, view, part, (shape.unique_keys ? soldier : record));
    }
    At<uint8_t>(arena, early_sort::SCENE_REGISTER_AGAIN) = (frame.register_again ? 1 : 0);
    for (uint32_t pass = 0; pass < frame.passes; ++pass) {
      Pass();
      if (frame.draw_each_pass && pass + 1 != frame.passes) Draw(~0u);
    }
    if (frame.free_after) OnNode(early_sort::NODE_FREE, Node(0));
    Draw(frame.drawn);
    if (frame.drawn == ~0u) {
      Digest(&result);
      // The other ten lists' tasks may still run; they touch nothing.
      keep_bytes();
    }
    for (uint32_t index = 0; index < SceneNodes(); ++index) {
      if (!IsModel(SceneNode(index))) continue;
      heap_node = NodeOf(SceneNode(index));
      // The DLL's own hook does this call; here the reset has no hook.
      if (mode == early_sort::MODE_CHECK) early_sort::CheckAtReset(SceneNode(index));
      OnNode(node_clears::NODE_CLEAR, SceneNode(index));
    }
    keep_bytes();
  }
  run_started = 0;
  for (uint32_t node = 0; node < NODES; ++node) {
    result.starts[node] = tasks[node][0].starts - restarts[node];
    for (uint32_t block = 0; block < node_clears::LIST_BLOCKS.size(); ++block) {
      result.other_starts[node] += ((block == 0) ? 0 : tasks[node][block].starts);
      // A start nobody waited for: none is left after the last reset.
      result.clean = result.clean && std::exchange(tasks[node][block].in_flight, 0) == 0;
      while (tasks[node][block].done.try_acquire_for(std::chrono::milliseconds(result.clean ? 0 : 50))) {
      }
    }
  }
  result.other_updates = other_updates;
  result.clean = result.clean && faults.waits_without_start == 0 && faults.starts_over_a_start == 0
                 && faults.freed_under_task == 0 && faults.late == 0 && faults.early == 0 && faults.priorities == 0;
  return result;
}
void PrintFaults(const char* name) {
  std::printf("  %s: waits without a start %u, starts over a start %u, frees under a task %u, late %u, early %u\n", name,
              faults.waits_without_start.load(), faults.starts_over_a_start.load(), faults.freed_under_task.load(),
              faults.late.load(), faults.early.load());
}
bool SameStarts(const Result& game, const Result& ours) {
  return game.starts == ours.starts && game.other_starts == ours.other_starts && game.other_updates == ours.other_updates;
}

// Every order the game's code allows, by name: the starts the game itself makes per node, the same with ours.
void TestOrders() {
  struct Order {
    const char* name;
    std::vector<Frame> frames;
    uint32_t starts = 1;
    bool same_bytes = true;
  };
  const std::vector<Order> orders = {
      {.name = "a pass and its draw", .frames = {{}}},
      {.name = "three frames", .frames = {{}, {}, {}}, .starts = 3},
      {.name = "two passes, one draw", .frames = {{.passes = 2}}},
      {.name = "two passes, each with a draw", .frames = {{.passes = 2, .draw_each_pass = true}}, .starts = 2},
      {.name = "a capture of six faces", .frames = {{.window = {{ACT_CAPTURE, 6}}}}, .starts = 7},
      {.name = "a pass inside a pass", .frames = {{.window = {{ACT_PASS}}}}},
      {.name = "models registered again", .frames = {{.register_again = true}}},
      {.name = "models registered again, a capture", .frames = {{.window = {{ACT_CAPTURE, 6}}, .register_again = true}}, .starts = 7},
      {.name = "a node nobody draws", .frames = {{.drawn = 0b101}, {}}, .starts = 2},
      {.name = "effects and decals add models", .frames = {{.window = {{ACT_ADDS}, {ACT_ADDS}}}}},
      {.name = "a node reset in the window", .frames = {{.window = {{ACT_RESET, 1}}}, {}}, .starts = 2, .same_bytes = false},
      {.name = "a node freed in the window", .frames = {{.window = {{ACT_FREE, 1}}}, {}}, .starts = 2, .same_bytes = false},
  };
  for (const Order& order : orders) {
    const Shape shape = {.unique_keys = !order.same_bytes, .seed = 5};
    const Result game = Run(shape, order.frames, early_sort::MODE_OFF, order.same_bytes);
    const bool game_clean = game.clean;
    const Result ours = Run(shape, order.frames, early_sort::MODE_ON, order.same_bytes);
    if (!ours.clean) PrintFaults(order.name);
    const bool right = std::all_of(game.starts.begin(), game.starts.begin() + 3,
                                   [&order](uint32_t starts) { return starts == order.starts; });
    Expect(game_clean && right && game.soldiers != 0, (std::string("orders: the game: ") + order.name).c_str());
    Expect(ours.clean && SameStarts(game, ours) && game.bytes == ours.bytes && game.drawn == ours.drawn,
           (std::string("orders: ours: ") + order.name).c_str());
  }
  // Nodes that come and go inside the window. One that goes has been sorted for nothing; its destructor waits.
  const std::vector<Frame> moving = {{.window = {{ACT_NODE_IN}}}, {.window = {{ACT_NODE_OUT, 1}}}, {}};
  const Result game = Run({.seed = 6}, moving, early_sort::MODE_OFF, false);
  const bool game_clean = game.clean;
  const Result ours = Run({.seed = 6}, moving, early_sort::MODE_ON, false);
  if (!ours.clean) PrintFaults("nodes come and go");
  Expect(game_clean && ours.clean && SameStarts(game, ours) && game.drawn == ours.drawn && game.starts[NODES - 1] == 3
             && game.starts[1] == 1,
         "orders: ours: nodes come and go in the window");
}

// The free after the pass, with the sort started and nobody at its join yet: the game itself does not wait there, so
// only ours runs. Then a free with nothing started, which must not wait.
void TestFree() {
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    const Result ours = Run({.nodes = 2, .unique_keys = true, .seed = seed}, {{.free_after = true}, {}, {.free_after = true}},
                            early_sort::MODE_ON, false);
    if (ours.clean) continue;
    PrintFaults("free after the pass");
    Expect(false, "free: after the pass");
    return;
  }
  Expect(true, "free: after the pass");
  std::mt19937 random(3);
  Build({}, &random);
  OnNode(early_sort::NODE_FREE, Node(0));
  Expect(faults.waits_without_start == 0, "free: nothing started, nothing waited for");
}

void TestRandom(uint32_t rounds) {
  std::mt19937 random(17);
  uint32_t dirty = 0;
  uint32_t starts = 0;
  uint32_t bytes = 0;
  uint32_t drawn = 0;
  uint64_t soldiers = 0;
  for (uint32_t round = 0; round < rounds; ++round) {
    const bool moves = round % 4 == 3;  // frees and resets in the window: the heap's places differ, the lists do not
    const Shape shape = {.nodes = 1 + (random() % (NODES - 1)),
                         .meshes = random() % (MESHES + 1),
                         .soldiers = random() % RECORDS,
                         .unique_keys = moves,
                         .seed = random()};
    std::vector<Frame> frames(1 + (random() % 3));
    for (Frame& frame : frames) {
      frame.register_again = random() % 5 == 0;
      if (moves) {
        frame.window.push_back({((random() % 2 == 0) ? ACT_FREE : ACT_RESET), random() % shape.nodes});
        continue;
      }
      for (uint32_t count = random() % 4; count != 0; --count) {
        frame.window.push_back({static_cast<Act>(random() % 3), 1 + (random() % 6)});
      }
      frame.passes = 1 + (random() % 2);
      frame.draw_each_pass = random() % 2 == 0;
      frame.drawn = ((random() % 4 == 0) ? random() : ~0u);
    }
    const Result game = Run(shape, frames, early_sort::MODE_OFF, !moves);
    const Result ours = Run(shape, frames, early_sort::MODE_ON, !moves);
    if (!game.clean || !ours.clean) {
      if (dirty++ == 0) PrintFaults("random");
    }
    starts += (SameStarts(game, ours) ? 0 : 1);
    bytes += ((game.bytes == ours.bytes) ? 0 : 1);
    drawn += ((game.drawn == ours.drawn) ? 0 : 1);
    soldiers += game.soldiers;
  }
  std::printf("  random: %u scripts, %llu soldiers in the outputs: %u with a fault, %u other starts, %u other bytes, %u "
              "other lists\n",
              rounds, soldiers, dirty, starts, bytes, drawn);
  Expect(dirty == 0 && starts == 0 && bytes == 0 && drawn == 0 && soldiers != 0, "random: ours is the game");
}

bool LineWith(const std::string& text) { return Logged(text.c_str()); }

// The check mode: no start of ours, both counts equal, and a soldier added in the window told.
void TestCheckMode() {
  log_lines.clear();
  early_sort::state.resets = 0;
  early_sort::state.differences = 0;
  const Shape shape = {.seed = 9};
  const std::vector<Frame> frames(4, Frame{.window = {{ACT_ADDS}, {ACT_CAPTURE, 2}}});
  const Result game = Run(shape, frames, early_sort::MODE_OFF, true);
  const Result ours = Run(shape, frames, early_sort::MODE_CHECK, true);
  Expect(ours.clean && SameStarts(game, ours) && game.bytes == ours.bytes, "check mode: starts nothing, changes nothing");
  Expect(early_sort::state.resets == 12 && early_sort::state.differences == 0 && LineWith("8 resets counted, 0 with"),
         "check mode: four frames of three nodes, no difference");
  log_lines.clear();
  Run(shape, {{.window = {{ACT_SOLDIER, 1}}}}, early_sort::MODE_CHECK, false);
  Expect(early_sort::state.resets == 15 && early_sort::state.differences == 1 && LineWith("1 with soldiers added after"),
         "check mode: a soldier added in the window is told");
}

// Why the check mode exists: the game draws a soldier that is added inside the window, the early start does not. The
// frame is then the game's without that soldier, and the next one too: nothing of it is left behind.
void TestLateSoldier() {
  // Without other soldiers the late one is also its mesh's first, which puts the mesh into the node's list.
  for (const uint32_t others : {200u, 0u}) {
    const Shape shape = {.soldiers = others, .seed = 9};
    const std::vector<Frame> frames = {{.window = {{ACT_SOLDIER, 1}}}, {}};
    const Result game = Run(shape, frames, early_sort::MODE_OFF, false);
    const Result without = Run(shape, {{}, {}}, early_sort::MODE_OFF, false);
    const Result ours = Run(shape, frames, early_sort::MODE_ON, false);
    if (!ours.clean) PrintFaults("late soldier");
    std::printf("  late soldier, %u others: drawn %llu by the game, %llu by ours; in ours' lists %llu\n", others, game.soldiers,
                ours.soldiers, ours.listed);
    Expect(game.clean && without.clean && game.soldiers == without.soldiers + 1 && game.listed == game.soldiers,
           "late soldier: the game draws it");
    Expect(ours.clean && ours.listed == ours.soldiers + 1, "late soldier: ours has it in a list and does not draw it");
    Expect(ours.drawn == without.drawn, "late soldier: ours is the game without it, the next frame too");
  }
}

ATTILA64_GAME_CALL void NoUpdate(uint8_t* /*scene*/) {}
// What the entry costs a pass with nothing to start: 20 nodes with their flag set.
void TestCost() {
  std::mt19937 random(3);
  Build({.nodes = NODES}, &random);
  auto** nodes = reinterpret_cast<uint8_t**>(arena + NODE_ARRAY);
  for (uint32_t index = 0; index < 20; ++index) nodes[index] = Node(index % NODES);
  for (uint32_t node = 0; node < NODES; ++node) At<uint8_t>(Node(node), early_sort::SOLDIER_LIST.flag) = 1;
  At<uint32_t>(arena, early_sort::SCENE_NODE_COUNT) = 20;
  early_sort::state.mode = early_sort::MODE_ON;
  const early_sort::SceneUpdateFn update = std::exchange(early_sort::state.scene_update, &NoUpdate);
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  std::array<double, 501> times = {};
  for (double& time : times) {
    LARGE_INTEGER begin = {};
    LARGE_INTEGER end = {};
    QueryPerformanceCounter(&begin);
    for (uint32_t call = 0; call < 1000; ++call) early_sort::SceneUpdateEntry(arena);
    QueryPerformanceCounter(&end);
    time = static_cast<double>(end.QuadPart - begin.QuadPart) * 1e3 / static_cast<double>(frequency.QuadPart);
  }
  early_sort::state.scene_update = update;
  std::ranges::sort(times);
  std::printf("  cost: median %.4f us per entry with 20 nodes and nothing to start (bar 0.2)\n", times[times.size() / 2]);
  Expect(times[times.size() / 2] <= 0.2, "cost: an entry's median");
}

// The code check and the two sites' windows on the game's bytes.
void TestCode(const LoaderApi& api) {
  Expect(CheckSite(early_sort::UPDATE_SITE, FOREIGN).refusal == REFUSAL_NONE
             && CheckSite(early_sort::FREE_SITE, FOREIGN).refusal == REFUSAL_NONE,
         "code: both sites hold the game's bytes");
  Expect(early_sort::CheckGameCode(api), "code: the game's code passes");
  uint32_t passed = 0;
  for (const battle_step::CodeRange& range : early_sort::CODE_RANGES) {
    for (const uint32_t offset : {0u, range.length - 1}) {
      auto* byte = reinterpret_cast<uint8_t*>(uintptr_t{range.address} + offset);
      *byte ^= 1;
      passed += (early_sort::CheckGameCode(api) ? 1 : 0);
      *byte ^= 1;
    }
  }
  for (const battle_step::TableWord& word : early_sort::TABLE_WORDS) {
    ++*reinterpret_cast<uint64_t*>(uintptr_t{word.address});
    passed += (early_sort::CheckGameCode(api) ? 1 : 0);
    --*reinterpret_cast<uint64_t*>(uintptr_t{word.address});
  }
  Expect(passed == 0 && early_sort::CheckGameCode(api), "code: a changed first or last byte of any range, or table word, fails");
}

uintptr_t refused_hook = 0;
void* RefusingHook(uintptr_t at, const uint8_t* expect, int length, void* replacement) noexcept {
  return ((at == refused_hook) ? nullptr : FakeHook(at, expect, length, replacement));
}

// The built DLL on the game's image. on: EarlySoldierSort=1; no-key: without it, on too; check: 2; off: 0; code: a byte of
// the pass changed before init; late: the same between init and the start; site: a byte of a hooked site changed there;
// hook: the loader refuses the second hook; row: the node clears row is out.
int TestDll(LoaderApi api, const wchar_t* dll_path, std::wstring_view variant) {
  std::array<wchar_t, MAX_PATH> ini = {};
  GetModuleFileNameW(nullptr, ini.data(), MAX_PATH);
  std::wstring ini_path(ini.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  const bool on = variant == L"on" || variant == L"no-key";
  if (variant != L"no-key") {
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_EARLY_SOLDIER_SORT,
                               ((variant == L"off") ? L"0" : ((variant == L"check") ? L"2" : L"1")), ini_path.c_str());
  }
  if (variant == L"check") {
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PARALLEL_NODE_CLEARS, L"0", ini_path.c_str());
  }
  const auto byte = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  if (variant == L"code") *byte(early_sort::PASS + 0x20) ^= 1;
  if (variant == L"row") *byte(node_clears::NODE_CLEAR + node_clears::HOOK_BYTES + 2) ^= 1;
  if (variant == L"hook") {
    refused_hook = early_sort::SCENE_UPDATE;
    api.hook = &RefusingHook;
  }
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  Expect(plugin.init(&api) == 0, "DLL: init");
  DeleteFileW(ini_path.c_str());
  const bool update_hooked = *byte(early_sort::SCENE_UPDATE) == 0xe9;
  const bool free_hooked = *byte(early_sort::NODE_FREE) == 0xe9;
  const bool applied = on || variant == L"check" || variant == L"late" || variant == L"site";
  Expect(update_hooked == applied && free_hooked == (applied || variant == L"hook"), "DLL: the two hooks");
  Expect(LineWith("early soldier sort: sites 0x30b5e20, 0x33f9840: applied") == applied
             && LineWith("early soldier sort: off (key)") == (variant == L"off")
             && LineWith("early soldier sort: off (node clears row out)") == (variant == L"row")
             && LineWith("early soldier sort: not used (DIFFERS)") == (variant == L"code")
             && LineWith("early soldier sort: not used (NO_MEMORY)") == (variant == L"hook"),
         "DLL: init's line");
  // The game's scene update behind the five bytes of its hook (its three pushes): the case's own, or the whole
  // function where it has no hook.
  const auto stand_in = [&](bool behind_the_hook) {
    uint8_t* code = byte(early_sort::SCENE_UPDATE + (behind_the_hook ? early_sort::HOOK_BYTES : 0));
    if (behind_the_hook) {
      constexpr std::array<uint8_t, 5> POPS = {0x41, 0x5e, 0x41, 0x5f, 0x5d};
      std::memcpy(code, POPS.data(), POPS.size());
      code += POPS.size();
    }
    WriteJump(reinterpret_cast<uintptr_t>(code), reinterpret_cast<void*>(&SceneUpdate));
  };
  const std::vector<Frame> frames = {{}, {.window = {{ACT_CAPTURE, 6}, {ACT_ADDS}}}, {.passes = 2}};
  const auto run = [&](early_sort::Mode mode) { return Run({.seed = 12}, frames, mode, true); };
  if (variant == L"late") *byte(early_sort::PASS + 0x20) ^= 1;
  std::array<uint8_t, early_sort::HOOK_BYTES> free_site = {};
  std::memcpy(free_site.data(), byte(early_sort::NODE_FREE), free_site.size());
  if (variant == L"site") *byte(early_sort::NODE_FREE + 1) ^= 1;
  plugin.game_started(&api);
  std::memcpy(byte(early_sort::NODE_FREE), free_site.data(), free_site.size());
  if (variant == L"late" || variant == L"code") *byte(early_sort::PASS + 0x20) ^= 1;
  if (variant == L"row") *byte(node_clears::NODE_CLEAR + node_clears::HOOK_BYTES + 2) ^= 1;
  Expect(Logged("early soldier sort: on") == on
             && LineWith("early soldier sort: check only") == (variant == L"check")
             && LineWith("early soldier sort: off (site changed after we patched it)") == (variant == L"site")
             && LineWith("early soldier sort: game code differs (0x30b6170+0x11a)")
                    == (variant == L"late" || variant == L"code"),
         "DLL: the start's line");
  stand_in(update_hooked);
  // The test's own copy of the header is not hooked in: its mode only tells the script what to expect of the DLL.
  const Result ours = run(on ? early_sort::MODE_ON : early_sort::MODE_OFF);
  if (!ours.clean) PrintFaults("DLL");
  Expect(ours.clean && ours.starts[0] == 9 && ours.starts[0] == ours.starts[1] && ours.soldiers != 0,
         "DLL: every order's starts, early only when on");
  Expect(LineWith("early soldier sort: first early start (3 lists)") == on
             && LineWith("early soldier sort: 8 resets counted, 0 with") == (variant == L"check"),
         "DLL: the lines of the frames");
  if (on) {
    const Result freed = Run({.unique_keys = true, .seed = 13}, {{.window = {{ACT_FREE, 1}}}}, early_sort::MODE_ON, false);
    Expect(freed.clean && LineWith("early soldier sort: a node was emptied while its sort ran: waited"),
           "DLL: a free in the window waits");
  }
  for (const std::string& line : log_lines) {
    if (line.find("early soldier sort") != std::string::npos) std::printf("  %s\n", line.c_str());
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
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
    if (error->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
      // The first word on the stack too: the caller, for a call to nowhere.
      std::printf("FAIL: access violation at %#llx, code at %#llx (exe %+lld), stack %#llx\n",
                  static_cast<unsigned long long>(error->ExceptionRecord->ExceptionInformation[1]),
                  static_cast<unsigned long long>(error->ContextRecord->Rip),
                  static_cast<long long>(error->ContextRecord->Rip - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))),
                  *reinterpret_cast<const unsigned long long*>(error->ContextRecord->Rsp));
      TerminateProcess(GetCurrentProcess(), EXCEPTION_ACCESS_VIOLATION);
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
  if (argc < 2) {
    std::printf("SKIPPED: no game file\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  early_sort::state.loader = &api;
  main_thread = GetCurrentThreadId();
  arena = static_cast<uint8_t*>(VirtualAlloc(nullptr, ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  TestCode(api);
  if (failures != 0) return failures;

  std::vector<uint8_t> settings(0x72000);
  *reinterpret_cast<void**>(GAME_SETTINGS) = settings.data();
  *reinterpret_cast<uint8_t*>(GAME_MODELS_SHOWN) = 1;
  WriteJump(GAME_MALLOC, reinterpret_cast<void*>(&GameMalloc));
  WriteJump(GAME_FREE, reinterpret_cast<void*>(&GameFree));
  WriteJump(GAME_MEMCPY, reinterpret_cast<void*>(&GameMemcpy));
  WriteJump(GAME_MEMMOVE, reinterpret_cast<void*>(&GameMemmove));
  WriteJump(early_sort::TASK_START, reinterpret_cast<void*>(&TaskStart));
  WriteJump(node_clears::GROUP_WAIT, reinterpret_cast<void*>(&TaskWait));
  for (const uintptr_t left_out : GAME_LEFT_OUT) WriteJump(left_out, reinterpret_cast<void*>(&LeftOut));
  other_table[0x68 / 8] = reinterpret_cast<void*>(&OtherUpdate);
  At<void*>(other_node.data(), 0) = other_table.data();
  visible_table[0x88 / 8] = reinterpret_cast<void*>(&Visible);
  callback_table[0] = reinterpret_cast<void*>(&TerrainCallback);
  At<void*>(model.data(), 0x5c0) = &visible_object;
  At<void*>(model.data(), 0x5c8) = &visible_object;
  for (uint32_t worker = 1; worker <= 3; ++worker) std::thread(&Work, worker).detach();
  std::thread([] {
    for (;;) {
      Sleep(100);
      const uint64_t started = run_started.load();
      if (started == 0 || GetTickCount64() - started <= HANG_MS) continue;
      std::printf("FAIL: a run did not end in %llu ms\n", HANG_MS);
      ExitProcess(124);
    }
  }).detach();
  if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(api, argv[3], argv[4]);

  // The hooks as main.cpp's step puts them in, the free's first.
  void* const node_free = FakeHook(early_sort::NODE_FREE, early_sort::FREE_SITE.window.data() + SITE_MARGIN,
                                   early_sort::HOOK_BYTES, reinterpret_cast<void*>(&early_sort::NodeFreeEntry));
  void* const scene_update = FakeHook(early_sort::SCENE_UPDATE, early_sort::UPDATE_SITE.window.data() + SITE_MARGIN,
                                      early_sort::HOOK_BYTES, reinterpret_cast<void*>(&early_sort::SceneUpdateEntry));
  Expect(node_free != nullptr && scene_update != nullptr && early_sort::CheckGameCode(api), "code: passes with our hooks in");
  if (node_free == nullptr || scene_update == nullptr) return failures;
  early_sort::state.node_free = reinterpret_cast<early_sort::NodeFreeFn>(node_free);
  early_sort::state.scene_update = &SceneUpdate;
  TestOrders();
  TestFree();
  TestCheckMode();
  TestLateSoldier();
  TestRandom((argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 1000);
  TestCost();
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
