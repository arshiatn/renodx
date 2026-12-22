/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldier runs row as shipped (soldier_runs.hpp and its hooks in hooks.hpp).
// T-KEY: the follower test, byte by byte. T-MARK: the marks of up to 13 threads against a second writing of the rule.
// T-REAL: the game's own two loops, with their own bytes from the game file, over random chunks of soldier parts, once
// as the game runs them and once through our hooks: every call the loops make (draws, page, texture and colour changes,
// the meshes' own functions) with every argument, in order, and the tracker they leave. T-CHECK: the check of a chunk
// against the game's loop, on right marks and with one head taken out for every field of the rule.
// The layouts are the game's numbers written again as literals, so a changed constant of soldier_runs.hpp fails here.
// soldier_runs_test.exe <the game's Linux executable> [chunks]; exit code = failures, 77 without the file (T-KEY and
// T-MARK have run by then). soldier_runs_test.exe <the game's Linux executable> -bench <draw list> [starts] times the
// row instead.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using soldier_runs::marks;
using soldier_runs::state;

struct Random {
  uint64_t value = 1;
  uint32_t Next() {  // splitmix64
    value += 0x9e3779b97f4a7c15;
    uint64_t mixed = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9;
    mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111eb;
    return static_cast<uint32_t>((mixed ^ (mixed >> 31)) >> 16);
  }
  uint32_t Below(uint32_t limit) { return static_cast<uint32_t>((uint64_t{Next()} * limit) >> 32); }
  bool Chance(uint32_t percent) { return Below(100) < percent; }
};

template <typename T>
void Put(void* base, size_t offset, T value) {
  std::memcpy(static_cast<uint8_t*>(base) + offset, &value, sizeof(value));
}
template <typename T>
[[nodiscard]] T Get(const void* base, size_t offset) {
  T value;
  std::memcpy(&value, static_cast<const uint8_t*>(base) + offset, sizeof(value));
  return value;
}

// ---------------------------------------------------------------- the fake scene

constexpr size_t PART_STRIDE = 0x110;  // a part is 0x108 bytes
constexpr uint32_t LARGEST_CHUNK = 69904;
constexpr uint32_t MESH_COUNT = 12;
constexpr uint32_t LIST_PADDING = 16;  // valid entries before and behind a list: PerfFix reads 4 ahead

struct Mesh {
  alignas(16) std::array<uint8_t, 0x100> bytes = {};
  uint32_t part_limit = 0;    // what its +0xe0 returns
  bool raises_dirty = false;  // what its +0xc8 and +0xc0 return
  uint32_t stride = 0;
};
struct Technique {
  bool ready = true;
};
struct Vertices {
  void* const* table = nullptr;
  uint32_t stride = 0;
};
struct Scene {
  std::array<Mesh, MESH_COUNT> meshes;
  std::array<std::array<Technique, 3>, MESH_COUNT> techniques;
  std::array<bool, MESH_COUNT> has_technique = {};
  std::array<Vertices, MESH_COUNT> vertices;
  // Colour lists: 4 palette places, then the number both sides of the rule compare. The first two share a number.
  alignas(8) std::array<std::array<uint8_t, 8>, 4> colours = {};
  std::array<float, 64> palette = {};
  alignas(8) std::array<uint8_t, 0x10> palette_list = {};
  std::array<uint64_t, 8> pages = {};
  alignas(16) std::array<uint8_t, 0xe28> node = {};
  alignas(16) std::array<uint8_t, 0xd0> tracker = {};
  alignas(16) std::array<uint8_t, 0x8000> renderer = {};
  std::array<float, 2> constants = {};
  std::array<uint8_t, 8> texture_arrays = {};
};
Scene scene;
std::vector<uint8_t> part_memory;
std::vector<const uint8_t*> part_pointers;  // LIST_PADDING entries, the list, LIST_PADDING entries
alignas(8) std::array<uint8_t, 0x10> part_list = {};

[[nodiscard]] uint32_t MeshIndex(const void* mesh) {
  return static_cast<uint32_t>(static_cast<const Mesh*>(mesh) - scene.meshes.data());
}

// ---------------------------------------------------------------- the game's functions around the loops

// Every call the loops make: a kind, then its arguments.
enum Call : uint64_t {
  CALL_RENDERER = 0xca110001, CALL_PAGE, CALL_READY, CALL_CONSTANT, CALL_TEXTURE, CALL_BIND, CALL_COLOURS, CALL_ADD_COLOUR,
  CALL_FREE, CALL_SUBMIT, CALL_PALETTE, CALL_MESH_KIND, CALL_MESH_TECHNIQUE, CALL_MESH_VERTICES, CALL_STRIDE,
  CALL_MESH_DIRTY, CALL_MESH_FIRST_PART, CALL_MESH_LIMIT
};
std::vector<uint64_t> calls;
void Record(std::initializer_list<uint64_t> words) { calls.insert(calls.end(), words); }
[[nodiscard]] uint64_t Word(const void* pointer) { return reinterpret_cast<uintptr_t>(pointer); }

// Run once inside a page change of the loop (a draw of somebody else's, or a second loop), on the nth such call.
std::function<void()> inside_page_change;
uint32_t page_changes_before_it = 0;
bool through_hooks = false;  // arm 2

ATTILA64_GAME_CALL void RecordSubmit(void* mesh, void* context, void* view, void* technique, uint8_t* dirty, uint32_t count,
                                     void* buffer, uint32_t* start, uint32_t flags, void* draw_state, uint32_t skip_draw) {
  Record({CALL_SUBMIT, Word(mesh), Word(context), Word(view), Word(technique), Word(dirty), *dirty, count, Word(buffer),
          Word(start), *start, flags, Word(draw_state), skip_draw});
  if (count == 0) return;
  *start += static_cast<Mesh*>(mesh)->stride * count;
  *dirty = 0;
}
// What stands at the submit function's address: arm 1 the recorder, arm 2 our hook, whose original is the recorder.
ATTILA64_GAME_CALL void Submit(void* mesh, void* context, void* view, void* technique, uint8_t* dirty, uint32_t count,
                               void* buffer, uint32_t* start, uint32_t flags, void* draw_state, uint32_t skip_draw) {
  if (through_hooks) {
    [[clang::musttail]] return MeshSubmitEntry(mesh, context, view, technique, dirty, count, buffer, start, flags, draw_state,
                                               skip_draw);
  }
  [[clang::musttail]] return RecordSubmit(mesh, context, view, technique, dirty, count, buffer, start, flags, draw_state,
                                          skip_draw);
}
ATTILA64_GAME_CALL void* FakeRenderer(void*) {
  Record({CALL_RENDERER});
  return scene.renderer.data();
}
ATTILA64_GAME_CALL void FakePage(void* slot, uint64_t page) {
  Record({CALL_PAGE, Word(slot), page});
  if (inside_page_change && page_changes_before_it-- == 0) {
    const auto run = std::move(inside_page_change);
    inside_page_change = nullptr;
    run();
  }
}
uint32_t late_ready_calls = 0;  // so many of the next questions are answered with no
ATTILA64_GAME_CALL bool FakeReady(const Technique* technique) {
  Record({CALL_READY, Word(technique)});
  if (late_ready_calls != 0) {
    --late_ready_calls;
    return false;
  }
  return technique->ready;
}
ATTILA64_GAME_CALL void FakeConstant(void* constant) { Record({CALL_CONSTANT, Word(constant)}); }
ATTILA64_GAME_CALL void* FakeTexture(void* array) {
  Record({CALL_TEXTURE, Word(array)});
  return (array == &scene.texture_arrays[0]) ? nullptr : static_cast<uint8_t*>(array) + 0x1000;
}
ATTILA64_GAME_CALL void FakeBind(void* slot, void* texture) { Record({CALL_BIND, Word(slot), Word(texture)}); }
ATTILA64_GAME_CALL void FakeColours(void* slot, const uint64_t* colours) {
  Record({CALL_COLOURS, Word(slot), colours[0], colours[1], colours[2], colours[3], colours[4], colours[5]});
}
std::array<float, 64> added_colours = {};
ATTILA64_GAME_CALL void PlainAddColour(uint8_t* list, const float* colour) {
  const auto count = Get<uint32_t>(list, 4);
  std::copy_n(colour, 3, added_colours.data() + (size_t{count} * 3));
  Put(list, 4, count + 1);
  Put(list, 8, added_colours.data());
}
ATTILA64_GAME_CALL void FakeAddColour(uint8_t* list, const float* colour) {
  Record({CALL_ADD_COLOUR, Word(colour)});
  PlainAddColour(list, colour);
}
ATTILA64_GAME_CALL void FakeFree(void* memory) { Record({CALL_FREE, Word(memory)}); }
ATTILA64_GAME_CALL void FakePalette(void* node, uint32_t bank, void** list) {
  Record({CALL_PALETTE, Word(node), bank});
  *list = scene.palette_list.data();
}
ATTILA64_GAME_CALL uint32_t MeshKind(const Mesh* mesh) {
  Record({CALL_MESH_KIND, Word(mesh), Get<uint32_t>(mesh, 0x5c), Get<uint32_t>(mesh, 0x60)});
  return 0x40 + MeshIndex(mesh);
}
ATTILA64_GAME_CALL Technique* MeshTechnique(Mesh* mesh, uint32_t kind, uint32_t second) {
  const auto set = Get<uint32_t>(mesh, 0x60);
  Record({CALL_MESH_TECHNIQUE, Word(mesh), kind, second, set});
  const uint32_t index = MeshIndex(mesh);
  return scene.has_technique[index] ? &scene.techniques[index][set] : nullptr;
}
ATTILA64_GAME_CALL Vertices* MeshVertices(const Mesh* mesh) {
  Record({CALL_MESH_VERTICES, Word(mesh)});
  return &scene.vertices[MeshIndex(mesh)];
}
ATTILA64_GAME_CALL uint32_t VerticesStride(const Vertices* vertices) {
  Record({CALL_STRIDE, Word(vertices)});
  return vertices->stride;
}
ATTILA64_GAME_CALL bool MeshDirty(const Mesh* mesh, void* view, uint32_t third) {
  Record({CALL_MESH_DIRTY, Word(mesh), Word(view), third});
  return mesh->raises_dirty;
}
ATTILA64_GAME_CALL bool MeshFirstPart(const Mesh* mesh, void* context, void* view, const void* part) {
  Record({CALL_MESH_FIRST_PART, Word(mesh), Word(context), Word(view), Word(part)});
  return !mesh->raises_dirty;
}
ATTILA64_GAME_CALL uint32_t MeshLimit(const Mesh* mesh) {
  Record({CALL_MESH_LIMIT, Word(mesh)});
  return mesh->part_limit;
}
ATTILA64_GAME_CALL void* GameWrite(void*) { return nullptr; }

std::array<void*, 0x200 / 8> mesh_table = {};
std::array<void*, 0x30 / 8> vertices_table = {};
std::array<void*, 0x190 / 8> node_table = {};

void PrepareScene(Random* random) {
  mesh_table[0x98 / 8] = reinterpret_cast<void*>(&MeshVertices);
  mesh_table[0xa0 / 8] = reinterpret_cast<void*>(&MeshKind);
  mesh_table[0xb0 / 8] = reinterpret_cast<void*>(&MeshTechnique);
  mesh_table[0xc0 / 8] = reinterpret_cast<void*>(&MeshFirstPart);
  mesh_table[0xc8 / 8] = reinterpret_cast<void*>(&MeshDirty);
  mesh_table[0xe0 / 8] = reinterpret_cast<void*>(&MeshLimit);
  vertices_table[0x28 / 8] = reinterpret_cast<void*>(&VerticesStride);
  node_table[0x188 / 8] = reinterpret_cast<void*>(&FakePalette);
  for (uint32_t index = 0; index < MESH_COUNT; ++index) {
    Mesh* mesh = &scene.meshes[index];
    mesh->bytes = {};
    Put(mesh, 0x0, mesh_table.data());
    Put(mesh, 0x18, random->Chance(50) ? 0x71u : 0x10u);
    mesh->part_limit = 2 + random->Below(4);
    mesh->raises_dirty = random->Chance(30);
    mesh->stride = 112 + (8 * random->Below(3));
    scene.vertices[index] = {.table = vertices_table.data(), .stride = mesh->stride};
    scene.has_technique[index] = !random->Chance(10);
    for (Technique& technique : scene.techniques[index]) {
      technique.ready = true;
    }
    scene.techniques[index][0].ready = !random->Chance(5);
  }
  for (size_t list = 0; list < scene.colours.size(); ++list) {
    for (size_t place = 0; place < 4; ++place) {
      scene.colours[list][place] = static_cast<uint8_t>(random->Below(16));
    }
    Put(scene.colours[list].data(), 4, uint32_t{(list < 2) ? 5u : static_cast<uint32_t>(4 + list)});
  }
  for (size_t place = 0; place < scene.palette.size(); ++place) {
    scene.palette[place] = static_cast<float>(place) * 0.25f;
  }
  Put(scene.palette_list.data(), 4, random->Chance(80) ? 4u : 3u);
  Put(scene.palette_list.data(), 8, scene.palette.data());
  for (size_t page = 0; page < scene.pages.size(); ++page) {
    scene.pages[page] = 0xabc0000 + page;
  }
  Put(scene.node.data(), 0x0, node_table.data());
  Put(scene.node.data(), 0xe20, scene.pages.data());
}

// The parts of a list: `change` % of them differ from the one before in 1 or 2 fields, the others repeat it.
void MakeParts(Random* random, uint32_t count, uint32_t change, uint32_t plain_set) {
  const size_t bytes = size_t{count} * PART_STRIDE;
  if (part_memory.size() < bytes) {
    part_memory.resize(bytes);
    part_pointers.resize(size_t{count} + (2 * LIST_PADDING));
  }
  const auto field = [&](uint8_t* part, uint32_t which) {
    const auto texture = [&]() -> const void* {
      const uint32_t pick = random->Below(4);
      return (pick == 0) ? nullptr : &scene.texture_arrays[pick];
    };
    switch (which) {
      case 0: Put(part, 0x0, &scene.meshes[random->Below(MESH_COUNT)]); break;
      case 1: Put(part, 0x100, random->Chance(plain_set) ? 0u : 1 + random->Below(2)); break;
      case 2: Put(part, 0x6c, random->Below(static_cast<uint32_t>(scene.pages.size()))); break;
      case 3: Put(part, 0x38, texture()); break;
      case 4: Put(part, 0x40, texture()); break;
      case 5: Put(part, 0x68, random->Chance(50) ? 0xffffffffu : random->Below(3)); break;
      default: {
        const uint32_t pick = random->Below(5);
        Put(part, 0x60, (pick == 4) ? nullptr : scene.colours[pick].data());
        break;
      }
    }
  };
  std::array<uint8_t, PART_STRIDE> current = {};
  for (uint8_t& byte : current) {
    byte = static_cast<uint8_t>(random->Next());
  }
  for (uint32_t which = 0; which < 7; ++which) {
    field(current.data(), which);
  }
  for (uint32_t index = 0; index < count; ++index) {
    if (random->Chance(change)) {
      const uint32_t changes = 1 + random->Below(2);
      for (uint32_t done = 0; done < changes; ++done) {
        field(current.data(), random->Below(7));
      }
    }
    // What no loop compares: the place in the list, the rows the write task copies.
    Put(current.data(), 0x78, uint64_t{index} * 77);
    Put(current.data(), 0x88 + (4 * size_t{index % 16}), random->Next());
    std::memcpy(part_memory.data() + (size_t{index} * PART_STRIDE), current.data(), current.size());
  }
  for (size_t place = 0; place < size_t{count} + (2 * LIST_PADDING); ++place) {
    const size_t index = std::clamp<size_t>(place, LIST_PADDING, size_t{count} + LIST_PADDING - 1) - LIST_PADDING;
    part_pointers[place] = part_memory.data() + (index * PART_STRIDE);
  }
  Put(part_list.data(), 0x4, count);
  Put(part_list.data(), 0x8, part_pointers.data() + LIST_PADDING);
}

// Each mesh has a part limit (its byte +0x80) with this chance.
void LimitMeshes(Random* random, uint32_t percent) {
  for (Mesh& mesh : scene.meshes) {
    Put(&mesh, 0x80, static_cast<uint8_t>(random->Chance(percent) ? 1 + random->Below(255) : 0));
  }
}

// The rule a second time: whether `part` behind `before` can start a new draw.
[[nodiscard]] bool StartsDraw(const uint8_t* before, const uint8_t* part, bool merged) {
  const auto* mesh = Get<const uint8_t*>(part, 0x0);
  const auto number = [](const uint8_t* instance) {
    const auto* colours = Get<const uint8_t*>(instance, 0x60);
    return (colours == nullptr) ? 0xffffffffu : Get<uint32_t>(colours, 4);
  };
  if (Get<const uint8_t*>(before, 0x0) != mesh || mesh[0x80] != 0) return true;
  if (Get<uint32_t>(before, 0x100) != Get<uint32_t>(part, 0x100)) return true;
  if (Get<uint32_t>(part, 0x100) != 0 && !merged) return true;
  if (std::memcmp(before + 0x38, part + 0x38, 16) != 0 || std::memcmp(before + 0x68, part + 0x68, 8) != 0) return true;
  return number(before) != number(part);
}

// ---------------------------------------------------------------- the write task and its threads

// Up to 12 threads beside the calling one, as the game's: each takes the next task of the running set.
class Workers {
 public:
  Workers() {
    for (uint32_t number = 0; number < threads_.size(); ++number) {
      threads_[number] = std::thread([this, number] {
        uint32_t seen = 0;
        for (uint32_t turns = 0; !stop_.load(std::memory_order_relaxed);) {
          const uint32_t round = round_.load(std::memory_order_acquire);
          if (round == seen || round % 2 == 0) {  // an even round: nothing runs
            _mm_pause();
            if (++turns % 64 == 0) {
              SwitchToThread();
            }
            continue;
          }
          seen = round;
          inside_.fetch_add(1, std::memory_order_acq_rel);
          if (round_.load(std::memory_order_acquire) == round && number < helpers_) {
            Take();
          }
          inside_.fetch_sub(1, std::memory_order_acq_rel);
        }
      });
    }
  }
  ~Workers() {
    stop_.store(true);
    for (std::thread& thread : threads_) {
      thread.join();
    }
  }
  // `threads`: how many take part, the calling one included.
  void Run(uint32_t tasks, const std::function<void(uint32_t)>& work, uint32_t threads = 13) {
    work_ = &work;
    helpers_ = threads - 1;
    tasks_ = tasks;
    done_.store(0, std::memory_order_relaxed);
    next_.store(0, std::memory_order_relaxed);
    round_.fetch_add(1, std::memory_order_acq_rel);
    Take();
    while (done_.load(std::memory_order_acquire) != tasks) {
      _mm_pause();
    }
    round_.fetch_add(1, std::memory_order_acq_rel);  // nobody comes in late
    while (inside_.load(std::memory_order_acquire) != 0) {
      _mm_pause();
    }
  }

 private:
  void Take() {
    for (uint32_t task = next_.fetch_add(1); task < tasks_; task = next_.fetch_add(1)) {
      (*work_)(task);
      done_.fetch_add(1, std::memory_order_acq_rel);
    }
  }
  const std::function<void(uint32_t)>* work_ = nullptr;
  uint32_t tasks_ = 0;
  uint32_t helpers_ = 0;
  std::atomic<uint32_t> next_ = 0;
  std::atomic<uint32_t> done_ = 0;
  std::atomic<uint32_t> round_ = 0;
  std::atomic<uint32_t> inside_ = 0;
  std::atomic<bool> stop_ = false;
  std::array<std::thread, 12> threads_;
};

// The game's write task over [begin, end) of the list, cut at `borders`, each piece through the list warm hook; the piece
// `skipped` (none: a number past the last) is written without it.
void WriteChunk(Workers* workers, uint32_t begin, std::span<const uint32_t> borders, uint32_t skipped) {
  alignas(8) std::array<uint8_t, 0x18> body = {};
  Put(body.data(), 0x8, part_list.data());
  Put(body.data(), 0x10, begin);
  const std::function<void(uint32_t)> work = [&](uint32_t piece) {
    if (piece == skipped) return;
    alignas(8) std::array<uint8_t, 0x48> task = {};
    Put(task.data(), 0x30, borders[piece]);
    Put(task.data(), 0x34, borders[piece + 1]);
    Put(task.data(), 0x40, body.data());
    ListWarmEntry(task.data());
  };
  workers->Run(static_cast<uint32_t>(borders.size()) - 1, work);
}
std::vector<uint32_t> CutChunk(Random* random, uint32_t begin, uint32_t end, uint32_t pieces) {
  std::vector<uint32_t> borders = {begin, end};
  for (uint32_t piece = 1; piece < pieces; ++piece) {
    borders.push_back(begin + random->Below(end - begin + 1));
  }
  std::ranges::sort(borders);
  borders.erase(std::ranges::unique(borders).begin(), borders.end());
  return borders;
}

// ---------------------------------------------------------------- the two arms

constexpr uintptr_t COLOUR = 0x354ba30;
constexpr uintptr_t DEPTH = 0x354b670;
constexpr uintptr_t CACHE_SWITCH = 0x4c03258;

struct Chunk {
  uint32_t begin = 0;
  uint32_t end = 0;
  uint32_t capacity = 0;       // tracker +0x9c: the chunk's parts, but in a case the row must leave alone
  std::vector<uint32_t> borders;
  uint32_t skipped = 0xffffffff;
};
// The tracker, the renderer and what the loops write into the meshes, as they were before the first chunk.
struct Start {
  decltype(Scene::tracker) tracker;
  std::array<float, 2> constants = {};
};
Start MakeStart(Random* random) {
  Start start = {};
  uint8_t* tracker = start.tracker.data();
  Put(tracker, 0x0, random->Chance(50) ? 0xffffffffu : random->Below(3));
  Put(tracker, 0x8, random->Chance(50) ? nullptr : &scene.texture_arrays[random->Below(4)]);
  Put(tracker, 0x10, random->Chance(50) ? nullptr : &scene.texture_arrays[random->Below(4)]);
  Put(tracker, 0x18, random->Chance(50) ? 0xffffffffu : 5u);
  for (size_t flag = 0x1c; flag < 0x20; ++flag) {
    Put(tracker, flag, static_cast<uint8_t>(random->Below(2)));
  }
  Put(tracker, 0x28, uintptr_t{0xc0de0028});
  Put(tracker, 0x30, uintptr_t{0xc0de0030});
  Put(tracker, 0x38, 0xc0de0038u);
  Put(tracker, 0x40, uintptr_t{0xc0de0040});
  Put(tracker, 0x94, random->Below(1000) * 16);
  Put(tracker, 0xa1, static_cast<uint8_t>(random->Below(2)));
  if (random->Chance(30)) {
    Put(tracker, 0xb0, &scene.meshes[random->Below(MESH_COUNT)]);
  }
  start.constants = {static_cast<float>(random->Below(2)), static_cast<float>(random->Below(2))};
  return start;
}
void Restore(const Start& start) {
  scene.tracker = start.tracker;
  scene.constants = start.constants;
  Put(scene.renderer.data(), 0x3810, &scene.constants[0]);
  Put(scene.renderer.data(), 0x3858, &scene.constants[1]);
  for (Mesh& mesh : scene.meshes) {
    Put(&mesh, 0x5c, uint64_t{0});
  }
}
void CallLoop(bool colour, void* tracker, void* list, uint32_t begin, uint32_t end) {
  void* const node = scene.node.data();
  void* const view = reinterpret_cast<void*>(uintptr_t{0xc0de0100});
  if (colour) {
    (through_hooks ? &SoldierColourLoopEntry : reinterpret_cast<SoldierColourFn>(COLOUR))(node, tracker, list, view, begin, end);
  } else {
    (through_hooks ? &SoldierDepthLoopEntry : reinterpret_cast<SoldierDepthFn>(DEPTH))(node, tracker, list, begin, end);
  }
}
struct ArmResult {
  std::vector<uint64_t> calls;
  decltype(Scene::tracker) tracker;
  std::array<float, 2> constants = {};
  bool operator==(const ArmResult&) const = default;
};
struct Played {
  uint32_t chunks = 0;
  uint32_t expected = 0;       // chunks that pass every condition of the short path
  uint32_t wrong_count = 0;    // chunks played (or not) against the expectation, or with another number of heads
  uint32_t marks_left = 0;     // chunks after which a mark was still there
};
// The chunks through the game's loops alone (workers null), or through our hooks.
ArmResult RunArm(Workers* workers, const Start& start, bool colour, std::span<const Chunk> chunks, bool merged, Played* played) {
  through_hooks = workers != nullptr;
  calls.clear();
  Restore(start);
  for (const Chunk& chunk : chunks) {
    Put(scene.tracker.data(), 0x9c, chunk.capacity);
    Put(scene.tracker.data(), 0x90, uint32_t{0});
    if (workers == nullptr) {
      CallLoop(colour, scene.tracker.data(), part_list.data(), chunk.begin, chunk.end);
      continue;
    }
    WriteChunk(workers, chunk.begin, chunk.borders, chunk.skipped);
    const uint32_t parts = chunk.end - chunk.begin;
    const uint8_t* const* list = part_pointers.data() + LIST_PADDING;
    uint32_t heads = 1;
    for (uint32_t index = chunk.begin + 1; index < chunk.end; ++index) {
      heads += StartsDraw(list[index - 1], list[index], merged) ? 1 : 0;
    }
    const bool expected = 2 * heads <= parts && heads <= 16384 && chunk.capacity >= parts && chunk.skipped >= chunk.borders.size()
                          && *reinterpret_cast<const uint8_t*>(CACHE_SWITCH) != 0
                          // a mesh passed over at the end of the chunk before, and first in this one
                          && (Get<uint64_t>(scene.tracker.data(), 0xb8) != 0
                              || Get<uint64_t>(scene.tracker.data(), 0xb0) != Get<uint64_t>(list[chunk.begin], 0x0));
    const uint64_t played_before = state.played + state.tally.chunks;
    CallLoop(colour, scene.tracker.data(), part_list.data(), chunk.begin, chunk.end);
    const bool was_played = state.played + state.tally.chunks != played_before;
    ++played->chunks;
    played->expected += expected ? 1 : 0;
    played->wrong_count += (was_played != expected || (was_played && state.head_count != heads)) ? 1 : 0;
    played->marks_left += (marks.covered.load() != 0 || std::ranges::any_of(marks.heads, [](const auto& word) { return word.load() != 0; }))
                              ? 1 : 0;
  }
  through_hooks = false;
  return {.calls = calls, .tracker = scene.tracker, .constants = scene.constants};
}

size_t LinesWith(std::string_view text) {
  const std::shared_lock lock(log_mutex);
  return std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
}

// The loader's "same shader set" patch in the two loops, and the flag the row reads it into at the game's start.
void SetMerged(bool merged) {
  for (const auto& loop : soldier_runs::SET_PLACES) {
    for (const soldier_runs::CodePlace& place : loop) {
      auto* code = reinterpret_cast<uint8_t*>(uintptr_t{place.address});
      std::memcpy(code, place.bytes.data(), place.length);
      if (merged) {
        std::memset(code, 0x90, place.length);
      }
    }
  }
  FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  state.sets_merge = merged;
}
// Another party's prefetch at both loops' tops, here with real loads: the list's entry 4 parts ahead and the first byte
// of that part. The code stands in place of the driver, which no test calls.
void SetReadsAhead(bool reads_ahead) {
  struct Top {
    size_t place;  // of soldier_runs::LOOP_TOPS
    std::vector<uint8_t> code;
  };
  const std::array<Top, 2> tops = {{
      // mov rax, [rsp+0xc8]; mov rdi, [rax+8]; mov rdi, [rdi+rbx*8+0x20]; cmp byte [rdi], 0
      {0, {0x48, 0x8b, 0x84, 0x24, 0xc8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x78, 0x08, 0x48, 0x8b, 0x7c, 0xdf, 0x20, 0x80, 0x3f, 0x00}},
      // mov rax, [rsp+0x70]; mov rax, [rax+8]; mov rdi, [rax+r13*8+0x20]; cmp byte [rdi], 0
      {1, {0x48, 0x8b, 0x44, 0x24, 0x70, 0x48, 0x8b, 0x40, 0x08, 0x4a, 0x8b, 0x7c, 0xe8, 0x20, 0x80, 0x3f, 0x00}},
  }};
  uintptr_t stub = 0x34ee290;
  const auto jump = [](uintptr_t from, uintptr_t to) {
    *reinterpret_cast<uint8_t*>(from) = 0xe9;
    Put(reinterpret_cast<void*>(from), 1, static_cast<int32_t>(to - (from + 5)));
  };
  for (const Top& top : tops) {
    const soldier_runs::CodePlace& place = soldier_runs::LOOP_TOPS[top.place];
    std::memcpy(reinterpret_cast<void*>(uintptr_t{place.address}), place.bytes.data(), place.length);
    if (reads_ahead) {
      std::memcpy(reinterpret_cast<void*>(stub), top.code.data(), top.code.size());
      jump(stub + top.code.size(), uintptr_t{place.address} + place.length);
      jump(place.address, stub);
      stub += 0x40;
    }
  }
  FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

// ---------------------------------------------------------------- the tests

void TestKey() {
  Random random;
  PrepareScene(&random);
  Mesh* const mesh = &scene.meshes[0];
  Put(mesh, 0x80, uint8_t{0});
  Mesh other_mesh = *mesh;
  alignas(8) std::array<uint8_t, 0x108> before = {};
  for (uint8_t& byte : before) {
    byte = static_cast<uint8_t>(random.Next());
  }
  Put(before.data(), 0x0, mesh);
  Put(before.data(), 0x38, &scene.texture_arrays[1]);
  Put(before.data(), 0x40, static_cast<void*>(nullptr));
  Put(before.data(), 0x60, scene.colours[0].data());
  Put(before.data(), 0x100, 0u);
  std::array<uint8_t, 0x108> part = before;
  const auto follows = [&](bool merged) { return soldier_runs::Follower(before.data(), part.data(), merged); };
  Expect(follows(false) && follows(true), "T-KEY: an equal part follows, also with a null texture on both sides");
  // Every byte of the part changed, one at a time; the pointers' (mesh, colours) below, they are followed.
  bool bytes_ok = true;
  for (size_t place = 0; place < part.size(); ++place) {
    if (place < 0x8 || (place >= 0x60 && place < 0x68)) continue;
    const bool compared = (place >= 0x38 && place < 0x48) || (place >= 0x68 && place < 0x70) || (place >= 0x100 && place < 0x104);
    part[place] ^= 0x10;
    bytes_ok = bytes_ok && follows(true) == !compared && follows(false) == !compared;
    part[place] ^= 0x10;
  }
  Expect(bytes_ok, "T-KEY: a change in +0x38, +0x40, +0x68, +0x6c or +0x100 starts a draw, any other byte does not");
  Put(part.data(), 0x0, &other_mesh);
  Expect(!follows(true), "T-KEY: another mesh starts a draw, also one with the same content");
  part = before;
  const auto colours = [&](const void* first, const void* second) {
    Put(before.data(), 0x60, first);
    Put(part.data(), 0x60, second);
    return follows(false);
  };
  alignas(8) std::array<uint8_t, 8> numbered_none = {};
  Put(numbered_none.data(), 4, 0xffffffffu);
  Expect(colours(scene.colours[0].data(), scene.colours[1].data()) && !colours(scene.colours[0].data(), scene.colours[2].data())
             && !colours(scene.colours[0].data(), nullptr) && !colours(nullptr, scene.colours[0].data()) && colours(nullptr, nullptr)
             && colours(nullptr, numbered_none.data()),
         "T-KEY: colour lists compare by their number, none as ~0");
  part = before;
  for (const uint32_t set : {1u, 2u}) {
    Put(before.data(), 0x100, set);
    Put(part.data(), 0x100, set);
    Expect(!follows(false) && follows(true), "T-KEY: a part with shader set 1 or 2 follows only where the loops merge sets");
  }
  part = before;
  for (const uint8_t limited : {uint8_t{1}, uint8_t{0x80}}) {
    Put(mesh, 0x80, limited);
    Expect(!follows(true), "T-KEY: every part of a mesh with a part limit starts a draw");
  }
  Put(mesh, 0x80, uint8_t{0});
}

void TestMarks(Workers* workers) {
  Random random = {.value = 7};
  PrepareScene(&random);
  bool ok = true;
  uint32_t shared_words = 0;
  for (uint32_t round = 0; round < 3000 && ok; ++round) {
    const uint32_t count = 1 + random.Below(round % 100 == 0 ? LARGEST_CHUNK : 3000);
    LimitMeshes(&random, 10);
    MakeParts(&random, count, 30, 60);
    const uint32_t begin = random.Below(count);
    state.sets_merge = random.Chance(50);
    // Every piece count the game can have, one thread to 13; the pieces' borders fall inside words.
    const std::vector<uint32_t> borders = CutChunk(&random, begin, count, 1 + (round % 13));
    shared_words += static_cast<uint32_t>(std::ranges::count_if(borders, [&](uint32_t border) { return (border - begin) % 64 != 0; }));
    WriteChunk(workers, begin, borders, 0xffffffff);
    const uint8_t* const* list = part_pointers.data() + LIST_PADDING;
    for (uint32_t index = begin; index < count && ok; ++index) {
      const uint32_t place = index - begin;
      const bool marked = ((marks.heads[place / 64].load() >> (place % 64)) & 1) != 0;
      ok = marked == (index == begin || StartsDraw(list[index - 1], list[index], state.sets_merge));
    }
    for (uint32_t place = count - begin; place % 64 != 0 && ok; ++place) {
      ok = ((marks.heads[place / 64].load() >> (place % 64)) & 1) == 0;
    }
    ok = ok && marks.covered.load() == count - begin && marks.base.load() == begin && marks.list.load() == part_list.data();
    for (auto& word : marks.heads) {
      word.store(0);
    }
    marks.covered.store(0);
  }
  Expect(ok && shared_words > 1000, "T-MARK: 1 to 13 threads mark what the rule says, words shared between two pieces included");
  // Past the marks' room, and a range in front of its chunk: no mark, not covered.
  const std::array<const uint8_t*, 1> nothing = {};
  soldier_runs::MarkRuns(part_list.data(), nothing.data(), (1u << 17) - 1, (1u << 17) + 1, 0);
  soldier_runs::MarkRuns(part_list.data(), nothing.data(), 4, 8, 5);
  Expect(marks.covered.load() == 0, "T-MARK: a range past the marks' room or in front of its chunk marks nothing");
  // Not live: the write task's hook marks nothing.
  state.live.store(false);
  MakeParts(&random, 10, 50, 50);
  WriteChunk(workers, 0, std::array<uint32_t, 2>{0, 10}, 0xffffffff);
  Expect(marks.covered.load() == 0 && marks.heads[0].load() == 0, "T-MARK: with the row not live nothing is marked");
  state.live.store(true);
}

struct Totals {
  Played played;
  Played first_mix;
  uint32_t differ = 0;
  uint32_t differ_played = 0;  // of those, sets with a chunk on the short path
  uint32_t draws = 0;
};
// One set of up to 3 chunks through both arms.
void RunSet(Workers* workers, Random* random, bool colour, std::span<const Chunk> chunks, bool merged, bool first_mix,
            const std::function<void()>& inside, Totals* totals) {
  const Start start = MakeStart(random);
  const uint32_t inside_at = random->Below(4);
  inside_page_change = inside;
  page_changes_before_it = inside_at;
  const ArmResult game = RunArm(nullptr, start, colour, chunks, merged, nullptr);
  inside_page_change = inside;
  page_changes_before_it = inside_at;
  const uint64_t played_before = state.played;
  Played played;
  const ArmResult ours = RunArm(workers, start, colour, chunks, merged, &played);
  inside_page_change = nullptr;
  if (ours != game) {
    ++totals->differ;
    totals->differ_played += (state.played != played_before) ? 1 : 0;
  }
  for (size_t word = 0; word < game.calls.size(); ++word) {
    totals->draws += (game.calls[word] == CALL_SUBMIT) ? 1 : 0;
  }
  for (Played* sum : {&totals->played, first_mix ? &totals->first_mix : nullptr}) {
    if (sum == nullptr) continue;
    sum->chunks += played.chunks;
    sum->expected += played.expected;
    sum->wrong_count += played.wrong_count;
    sum->marks_left += played.marks_left;
  }
}

void ForeignDraw() {
  static uint32_t foreign_start = 0;
  static uint8_t foreign_dirty = 0;
  foreign_start = 0x500;
  foreign_dirty = 1;
  // Through the submit function's own address, as the game would.
  reinterpret_cast<MeshSubmitFn>(uintptr_t{0x311c230})(&scene.meshes[1], nullptr, nullptr, nullptr, &foreign_dirty, 3, nullptr,
                                                       &foreign_start, 0, nullptr, 0);
}

void TestReal(Workers* workers, uint32_t chunk_goal) {
  Random random = {.value = 11};
  Totals totals;
  state.checks_left = 0;
  auto* const cache_switch = reinterpret_cast<uint8_t*>(CACHE_SWITCH);
  Expect(*cache_switch == 1, "T-REAL: the game file has its constant cache on");
  uint32_t reads_ahead_chunks = 0;
  uint32_t unusable = 0;
  auto* const no_access = VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
  for (uint32_t batch = 0; totals.played.chunks < chunk_goal && totals.differ == 0 && totals.played.wrong_count == 0
                           && totals.played.marks_left == 0 && state.live.load(); ++batch) {
    const bool merged = (batch & 1) != 0;
    const bool reads_ahead = (batch & 2) != 0;
    SetMerged(merged);
    SetReadsAhead(reads_ahead);
    PrepareScene(&random);
    for (uint32_t set = 0; set < 100; ++set) {
      const bool first_mix = set % 5 != 0;
      const uint32_t chunk_count = 1 + random.Below(3);
      std::vector<Chunk> chunks;
      uint32_t parts = 0;
      for (uint32_t index = 0; index < chunk_count; ++index) {
        const uint32_t size = 1 + random.Below(600);
        chunks.push_back({.begin = parts, .end = parts + size, .capacity = size,
                          .borders = CutChunk(&random, parts, parts + size, 1 + random.Below(13))});
        parts += size;
      }
      LimitMeshes(&random, first_mix ? 5 : 15);
      MakeParts(&random, parts, first_mix ? 10 : 30, first_mix ? (merged ? 50 : 90) : 50);
      // Now and then the first chunk is one the row must leave to the game's loop: a piece written without marks, or a
      // ring smaller than the chunk; the chunks behind it are played.
      if (random.Chance(4) && chunk_count > 1) {
        ++unusable;
        if (random.Chance(50)) {
          chunks[0].skipped = random.Below(static_cast<uint32_t>(chunks[0].borders.size()) - 1);
        } else {
          chunks[0].capacity = 1 + (chunks[0].capacity / 2);
        }
      }
      // In one batch of 20 the game's constant cache is off for every other set.
      *cache_switch = (batch % 20 == 19 && set % 2 == 0) ? 0 : 1;
      if (reads_ahead) {
        soldier_runs::heads.fill(static_cast<const uint8_t*>(no_access));
        reads_ahead_chunks += chunk_count;
      }
      RunSet(workers, &random, (set & 1) != 0, chunks, merged,
             first_mix && *cache_switch != 0 && chunks[0].skipped == 0xffffffff && chunks[0].capacity == chunks[0].end,
             random.Chance(30) ? std::function<void()>(&ForeignDraw) : nullptr, &totals);
      *cache_switch = 1;
    }
  }
  std::printf("  T-REAL: %u chunks (%u the row must leave alone, %u with a reader ahead), %u submit calls; short path in %u of "
              "%u that qualify, %.1f %% of the first mix (%u chunks); %u sets differ (%u on the short path), %u played against the "
              "rule, %u with marks left\n",
              totals.played.chunks, unusable, reads_ahead_chunks, totals.draws, static_cast<uint32_t>(state.played),
              totals.played.expected, 100.0 * totals.first_mix.expected / std::max(totals.first_mix.chunks, 1u),
              totals.first_mix.chunks, totals.differ, totals.differ_played, totals.played.wrong_count, totals.played.marks_left);
  Expect(totals.differ == 0, "T-REAL: every call of the game's loops, every argument, their order and the tracker are the same");
  Expect(state.live.load() && LinesWith("soldier runs: ") == 0, "T-REAL: no fault");
  Expect(totals.played.wrong_count == 0 && state.played == totals.played.expected,
         "T-REAL: the short path runs in exactly the chunks that qualify, with the heads the rule gives");
  Expect(totals.played.marks_left == 0, "T-REAL: no chunk leaves a mark behind");
  Expect(totals.first_mix.expected * 5 >= totals.first_mix.chunks * 4, "T-REAL: at least 80 % of the first mix takes the short path");

  // The traced frame's sizes, on one tracker, 13 pieces each.
  SetReadsAhead(false);
  for (const bool merged : {false, true}) {
    SetMerged(merged);
    for (const bool colour : {true, false}) {
      Totals big;
      PrepareScene(&random);
      scene.has_technique.fill(true);
      std::vector<Chunk> chunks;
      uint32_t parts = 0;
      for (const uint32_t size : {LARGEST_CHUNK, LARGEST_CHUNK, 33917u}) {
        chunks.push_back({.begin = parts, .end = parts + size, .capacity = size, .borders = CutChunk(&random, parts, parts + size, 13)});
        parts += size;
      }
      MakeParts(&random, parts, 2, 90);
      RunSet(workers, &random, colour, chunks, merged, false, nullptr, &big);
      // The start state can pass over the first chunk's first mesh: that chunk is then the game's.
      Expect(big.differ == 0 && big.played.expected >= 2 && big.played.wrong_count == 0 && big.played.marks_left == 0,
             "T-REAL: the traced frame's three chunks (69,904, 69,904 and 33,917 parts) are the game's draws");
    }
  }
  // More heads than the lists hold, in a chunk that is mostly followers.
  {
    Totals many;
    PrepareScene(&random);
    MakeParts(&random, LARGEST_CHUNK, 40, 90);
    const uint8_t* const* list = part_pointers.data() + LIST_PADDING;
    uint32_t heads = 1;
    for (uint32_t index = 1; index < LARGEST_CHUNK; ++index) {
      heads += StartsDraw(list[index - 1], list[index], true) ? 1 : 0;
    }
    Expect(heads > 16384 && heads < LARGEST_CHUNK / 2, "T-REAL: the case has more heads than the lists hold, and fewer than half its parts");
    const std::vector<Chunk> chunk = {{.begin = 0, .end = LARGEST_CHUNK, .capacity = LARGEST_CHUNK,
                                       .borders = CutChunk(&random, 0, LARGEST_CHUNK, 13)}};
    SetMerged(true);
    RunSet(workers, &random, true, chunk, true, false, nullptr, &many);
    Expect(many.differ == 0 && many.played.expected == 0 && many.played.wrong_count == 0 && many.played.marks_left == 0,
           "T-REAL: more than 16,384 heads: the game's loop, no mark left");
  }

  // The loader's patch taken back between two chunks (its test setting), after marks that merged the sets.
  {
    Totals flipped;
    SetMerged(true);
    PrepareScene(&random);
    MakeParts(&random, 500, 5, 20);
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 500, .capacity = 500, .borders = {0, 500}}};
    SetMerged(false);
    state.sets_merge = true;
    const uint64_t played_before = state.played;
    RunSet(workers, &random, true, chunk, true, false, nullptr, &flipped);
    Expect(flipped.differ == 0 && state.played == played_before,
           "T-REAL: marks that merge shader sets are not used once the loops send them apart");
    SetMerged(false);
  }

  // The row on another thread than the first player's, and inside itself: the game's loop, the same calls, no mark left.
  {
    MakeParts(&random, 400, 5, 100);
    const std::array<uint32_t, 2> borders = {0, 400};
    const Start start = MakeStart(&random);
    Restore(start);
    Put(scene.tracker.data(), 0x9c, 400u);
    const auto run = [&](bool hooked) {
      calls.clear();
      Restore(start);
      Put(scene.tracker.data(), 0x9c, 400u);
      through_hooks = hooked;
      if (hooked) {
        WriteChunk(workers, 0, borders, 0xffffffff);
      }
      CallLoop(true, scene.tracker.data(), part_list.data(), 0, 400);
      through_hooks = false;
      return calls;
    };
    const std::vector<uint64_t> game = run(false);
    uint64_t played_before = state.played;
    std::vector<uint64_t> ours;
    std::thread([&] { ours = run(true); }).join();
    Expect(ours == game && state.played == played_before && marks.covered.load() == 0 && marks.heads[0].load() == 0,
           "T-REAL: on a second thread the game's loop runs, with no mark left");
    ours = run(true);
    Expect(ours == game && state.played == played_before + 1, "T-REAL: and the first thread still plays");

    // Inside: at a page change of the outer loop a second loop over the same parts, with a tracker of its own.
    alignas(16) static decltype(Scene::tracker) inner_tracker;
    const auto inner = [&] {
      inner_tracker = start.tracker;
      Put(inner_tracker.data(), 0x9c, 400u);
      if (through_hooks) {
        WriteChunk(workers, 0, borders, 0xffffffff);
      }
      CallLoop(false, inner_tracker.data(), part_list.data(), 0, 400);
    };
    inside_page_change = inner;
    page_changes_before_it = 0;
    const std::vector<uint64_t> game_nested = run(false);
    inside_page_change = inner;
    page_changes_before_it = 0;
    played_before = state.played;
    ours = run(true);
    Expect(game_nested.size() > game.size() && ours == game_nested && state.played == played_before + 1 && state.live.load(),
           "T-REAL: a loop inside our own call of a loop is the game's, and the outer one goes on right");
  }
}

void TestCheck(Workers* workers) {
  Random random = {.value = 23};
  // Right marks: thousands of chunks checked, none differs.
  {
    Totals totals;
    state.tally = {};
    state.checks_left = 0x7fffffff;
    state.check_parts = 0;
    for (uint32_t set = 0; set < 6000 && state.live.load(); ++set) {
      const bool merged = (set / 50) % 2 != 0;
      if (set % 50 == 0) {
        SetMerged(merged);
        PrepareScene(&random);
      }
      const uint32_t size = 2 + random.Below(600);
      LimitMeshes(&random, 5);
      MakeParts(&random, size, 10, merged ? 50 : 90);
      const std::vector<Chunk> chunk = {{.begin = 0, .end = size, .capacity = size, .borders = CutChunk(&random, 0, size, 4)}};
      RunSet(workers, &random, (set & 1) != 0, chunk, merged, false, random.Chance(30) ? std::function<void()>(&ForeignDraw) : nullptr,
             &totals);
    }
    Expect(state.live.load() && totals.differ == 0 && totals.played.wrong_count == 0 && state.tally.chunks > 4000
               && LinesWith(", 1 differ") == 0 && LinesWith("soldier runs: check: 64 chunks, ") == 1
               && LinesWith("soldier runs: check: 4096 chunks, ") == 1,
           "T-CHECK: with right marks thousands of checked chunks raise no alarm, and the line comes now and then");
  }
  // A count of checks, and the smallest chunk: the 2nd chunk of 2,048 parts ends them with one line; then the row plays.
  {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  }
  {
    Totals totals;
    SetMerged(false);
    state.tally = {};
    state.checks_left = 2;
    state.check_parts = 2048;
    const uint64_t played_before = state.played;
    for (const uint32_t size : {2047u, 2048u, 2048u, 2048u}) {
      MakeParts(&random, size, 1, 100);
      const std::vector<Chunk> chunk = {{.begin = 0, .end = size, .capacity = size, .borders = {0, size}}};
      RunSet(workers, &random, true, chunk, false, false, nullptr, &totals);
    }
    Expect(state.played == played_before + 2 && state.tally.chunks == 2 && state.checks_left == 0 && totals.differ == 0
               && LinesWith("soldier runs: check: 2 chunks, 4096 parts, ") == 1 && LinesWith("soldier runs: ") == 1,
           "T-CHECK: a start checks its first big chunks, says so once and plays the rest");
  }
  // One head taken out, for every field of the rule: what a follower test without that field would leave. The check
  // finds it, draws the chunk right, ends the row with one line; without the check the same marks draw it wrong. The
  // last case has all its heads and a shader that gets ready inside the chunk: its mesh is passed over, then a mesh
  // without a shader, then the first mesh again is drawn. That is drawn wrong once, and the row ends itself.
  const std::array<const char*, 10> fields = {"mesh", "shader set", "bones page", "first textures", "second textures",
                                              "colour bank", "colours", "sets not merged", "any head in the middle",
                                              "none, a shader gets ready in between"};
  for (uint32_t field = 0; field < fields.size(); ++field) {
    for (const bool checked : {true, false}) {
      SetMerged(field != 7);
      PrepareScene(&random);
      for (uint32_t index = 0; index < MESH_COUNT; ++index) {
        Put(&scene.meshes[index], 0x80, uint8_t{0});
        scene.has_technique[index] = true;
        scene.techniques[index][0].ready = true;
      }
      MakeParts(&random, 100, 0, 100);
      for (uint32_t index = 0; index < 100; ++index) {
        uint8_t* part = part_memory.data() + (size_t{index} * PART_STRIDE);
        const bool late = index >= 40;
        Put(part, 0x0, &scene.meshes[((field == 0 && late) || (field == 9 && late && index < 70)) ? 1 : 0]);
        Put(part, 0x100, (field == 7) ? 1u : ((field == 1 && late) ? 2u : 0u));
        Put(part, 0x6c, ((field == 2 || field == 8) && late) ? 3u : 1u);
        Put(part, 0x38, &scene.texture_arrays[(field == 3 && late) ? 2 : 1]);
        Put(part, 0x40, &scene.texture_arrays[(field == 4 && late) ? 2 : 1]);
        Put(part, 0x68, (field == 5 && late) ? 2u : 1u);
        Put(part, 0x60, scene.colours[(field == 6 && late) ? 2 : 0].data());
      }
      {
        const std::scoped_lock lock(log_mutex);
        log_lines.clear();
      }
      state.live.store(true);
      state.tally = {};
      state.checks_left = checked ? 10 : 0;
      state.check_parts = 0;
      scene.has_technique[1] = field != 9;
      Start start = MakeStart(&random);
      Put(start.tracker.data(), 0xb0, uint64_t{0});
      const std::vector<Chunk> chunk = {{.begin = 0, .end = 100, .capacity = 100, .borders = {0, 100}}};
      late_ready_calls = (field == 9) ? 1 : 0;
      const ArmResult game = RunArm(nullptr, start, true, chunk, state.sets_merge, nullptr);
      late_ready_calls = (field == 9) ? 1 : 0;
      Restore(start);
      calls.clear();
      through_hooks = true;
      Put(scene.tracker.data(), 0x9c, 100u);
      WriteChunk(workers, 0, chunk[0].borders, 0xffffffff);
      if (field == 7) {
        marks.heads[0].store(1);  // all 100 are heads: a rule that merges sets leaves the first
        marks.heads[1].store(0);
      } else if (field != 9) {
        const uint64_t before = marks.heads[0].fetch_and(~(uint64_t{1} << 40));
        Expect(before == ((uint64_t{1} << 40) | 1), "T-CHECK: the case's marks are its first part and the change");
      }
      CallLoop(true, scene.tracker.data(), part_list.data(), 0, 100);
      through_hooks = false;
      const ArmResult ours = {.calls = calls, .tracker = scene.tracker, .constants = scene.constants};
      if (checked) {
        Expect(ours == game && !state.live.load()
                   && LinesWith((field == 9) ? "check: 1 chunks, 100 parts, 3 heads, " : "check: 1 chunks, 100 parts, 1 heads, ") == 1
                   && LinesWith(", 1 differ, the game's loops run") == 1 && LinesWith("soldier runs: ") == 1,
               (std::string("T-CHECK: a missing head (") + fields[field] + ") is found, the chunk drawn right, the row off").c_str());
      } else {
        Expect(ours != game && (field != 9 || (!state.live.load() && LinesWith("a draw did not match its heads") == 1)),
               (std::string("T-CHECK: the same marks unchecked draw it wrong (") + fields[field] + ")").c_str());
      }
    }
  }
  // Off for the session: the next chunk is neither marked nor played.
  {
    state.live.store(false);
    Totals totals;
    MakeParts(&random, 300, 1, 100);
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 300, .capacity = 300, .borders = {0, 300}}};
    const uint64_t played_before = state.played;
    RunSet(workers, &random, true, chunk, false, false, nullptr, &totals);
    Expect(totals.differ == 0 && state.played == played_before && marks.covered.load() == 0, "T-CHECK: a row that is off stays off");
  }
}

// ---------------------------------------------------------------- the bench (-bench <draw list>)

// What the drawing thread and the write task's threads spend on one frame's soldier parts: the game's loop with its own
// bytes behind the write task, with the row and without it. The draw list is a traced frame's (a tab separated file:
// shader pair, mesh, triangles, parts of each draw, in order). Every part is written by the other threads before each
// frame, so the drawing thread finds it as it does in the game. The functions around the loop are empty.
constexpr size_t BENCH_PART_STRIDE = 0x10c;  // the game's blocks
constexpr size_t BENCH_RECORD_BYTES = 120;
constexpr uint32_t BENCH_FRAMES = 400;
constexpr uint32_t BENCH_WARM_UP = 50;
struct BenchScene {
  std::vector<Mesh> meshes;
  std::vector<uint8_t> parts;
  std::vector<const uint8_t*> pointers;
  std::vector<uint8_t> ring;
  uint32_t part_count = 0;
};
BenchScene bench;

ATTILA64_GAME_CALL void EmptySubmit(void*, void*, void*, void*, uint8_t*, uint32_t, void*, uint32_t*, uint32_t, void*, uint32_t) {}
ATTILA64_GAME_CALL void* PlainRenderer(void*) { return scene.renderer.data(); }
ATTILA64_GAME_CALL void EmptyCall(void*, void*) {}
ATTILA64_GAME_CALL bool AlwaysReady(void*) { return true; }
ATTILA64_GAME_CALL void* SameTexture(void* array) { return array; }
ATTILA64_GAME_CALL uint32_t PlainKind(const void*) { return 0x40; }
ATTILA64_GAME_CALL void* PlainTechnique(void* mesh, uint32_t, uint32_t) { return mesh; }
ATTILA64_GAME_CALL void* PlainVertices(void*) { return &scene.vertices[0]; }
ATTILA64_GAME_CALL uint32_t PlainStride(const void*) { return 120; }
ATTILA64_GAME_CALL bool NotDirty(const void*, void*, uint32_t) { return false; }
ATTILA64_GAME_CALL void PlainPalette(void*, uint32_t, void** list) { *list = scene.palette_list.data(); }
// The game's copy of each part's record into the ring.
ATTILA64_GAME_CALL void* BenchWrite(void* task) {
  const auto first = Get<uint32_t>(task, 0x30);
  const auto end = Get<uint32_t>(task, 0x34);
  const auto base = Get<uint32_t>(Get<const void*>(task, 0x40), 0x10);
  for (uint32_t index = first; index < end; ++index) {
    std::memcpy(bench.ring.data() + (size_t{index - base} * BENCH_RECORD_BYTES), bench.pointers[LIST_PADDING + index] + 0x88,
                BENCH_RECORD_BYTES);
  }
  return nullptr;
}

enum Arm : uint32_t {
  ARM_TODAY, ARM_TODAY_NO_SWEEP, ARM_RUNS, ARM_RUNS_OWN_PREFETCH, ARM_TODAY_AGAIN, ARM_SUBMIT_HOOK_ALONE, ARM_COUNT
};
constexpr std::array<const char*, ARM_COUNT> ARM_WORDS = {"today", "today, no List Warm", "Soldier Runs + List Warm",
                                                          "Soldier Runs, own prefetch", "today again",
                                                          "today + our submit hook"};

[[nodiscard]] int64_t Now() {
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}
[[nodiscard]] double Median(std::vector<double> values) {
  const auto middle = values.begin() + static_cast<ptrdiff_t>(values.size() / 2);
  std::nth_element(values.begin(), middle, values.end());
  return *middle;
}

struct FrameTimes {
  double loop = 0;     // the drawing thread in the loop (with its hooks), ms
  double write = 0;    // the write phase on the drawing thread's clock, ms
  double workers = 0;  // thread time in the write task over all threads, ms
};
// `every_part_a_head`: the worst case. The colour loop, as the traced frame.
FrameTimes BenchFrame(Workers* workers, Arm arm, uint32_t threads, double tick_ms) {
  FrameTimes times;
  const std::function<void(uint32_t)> touch = [&](uint32_t piece) {
    const size_t bytes = bench.parts.size() / 64;
    for (size_t place = bytes * piece / threads * 64; place < bytes * (piece + 1) / threads * 64; place += 64) {
      auto* word = reinterpret_cast<volatile uint32_t*>(bench.parts.data() + place);
      *word = *word;
    }
  };
  workers->Run(threads, touch, threads);
  scene.tracker = {};
  Put(scene.tracker.data(), 0x0, 0xffffffffu);
  Put(scene.tracker.data(), 0x18, 0xffffffffu);
  const bool runs = arm == ARM_RUNS || arm == ARM_RUNS_OWN_PREFETCH;
  state.live.store(runs);
  list_warm_prefetches = arm != ARM_TODAY_NO_SWEEP && arm != ARM_RUNS_OWN_PREFETCH;
  std::atomic<int64_t> worker_ticks = 0;
  for (uint32_t begin = 0; begin < bench.part_count; begin += LARGEST_CHUNK) {
    const uint32_t end = std::min(begin + LARGEST_CHUNK, bench.part_count);
    alignas(8) std::array<uint8_t, 0x18> body = {};
    Put(body.data(), 0x8, part_list.data());
    Put(body.data(), 0x10, begin);
    // The game cuts a range finer than its threads: four pieces a thread.
    const uint32_t pieces = threads * 4;
    const std::function<void(uint32_t)> write = [&](uint32_t piece) {
      const int64_t start = Now();
      alignas(8) std::array<uint8_t, 0x48> task = {};
      const uint32_t first = begin + static_cast<uint32_t>(uint64_t{end - begin} * piece / pieces);
      const uint32_t last = begin + static_cast<uint32_t>(uint64_t{end - begin} * (piece + 1) / pieces);
      Put(task.data(), 0x30, first);
      Put(task.data(), 0x34, last);
      Put(task.data(), 0x40, body.data());
      if (arm == ARM_RUNS_OWN_PREFETCH) {
        // The lines the marks read and no other: the mesh, the textures to the page, the shader set.
        for (uint32_t index = first; index < last; ++index) {
          const uint8_t* part = bench.pointers[LIST_PADDING + index];
          PrefetchRead(part);
          PrefetchRead(part + 0x38);
          PrefetchRead(part + 0x6c);
          PrefetchRead(part + 0x100);
        }
      }
      ListWarmEntry(task.data());
      worker_ticks.fetch_add(Now() - start, std::memory_order_relaxed);
    };
    const int64_t write_start = Now();
    workers->Run(pieces, write, threads);
    const int64_t loop_start = Now();
    Put(scene.tracker.data(), 0x9c, end - begin);
    Put(scene.tracker.data(), 0x90, uint32_t{0});
    void* const view = reinterpret_cast<void*>(uintptr_t{0xc0de0100});
    if (runs) {
      SoldierColourLoopEntry(scene.node.data(), scene.tracker.data(), part_list.data(), view, begin, end);
    } else {
      reinterpret_cast<SoldierColourFn>(COLOUR)(scene.node.data(), scene.tracker.data(), part_list.data(), view, begin, end);
    }
    const int64_t loop_end = Now();
    times.write += static_cast<double>(loop_start - write_start) * tick_ms;
    times.loop += static_cast<double>(loop_end - loop_start) * tick_ms;
  }
  times.workers = static_cast<double>(worker_ticks.load()) * tick_ms;
  return times;
}

int Bench(Workers* workers, const wchar_t* draws_path, uint32_t starts) {
  std::vector<std::array<uint32_t, 4>> draws;
  FILE* file = _wfopen(draws_path, L"r");
  if (file == nullptr) return 1;
  std::array<char, 256> line = {};
  std::array<uint32_t, 4> draw = {};
  while (std::fgets(line.data(), static_cast<int>(line.size()), file) != nullptr) {
    if (std::sscanf(line.data(), "%u\t%u\t%u\t%u", &draw[0], &draw[1], &draw[2], &draw[3]) == 4) {
      draws.push_back(draw);
    }
  }
  std::fclose(file);
  uint32_t mesh_count = 0;
  for (const auto& entry : draws) {
    bench.part_count += entry[3];
    mesh_count = std::max(mesh_count, entry[1] + 1);
  }
  Random random;
  PrepareScene(&random);
  mesh_table[0x98 / 8] = reinterpret_cast<void*>(&PlainVertices);
  mesh_table[0xa0 / 8] = reinterpret_cast<void*>(&PlainKind);
  mesh_table[0xb0 / 8] = reinterpret_cast<void*>(&PlainTechnique);
  mesh_table[0xc8 / 8] = reinterpret_cast<void*>(&NotDirty);
  vertices_table[0x28 / 8] = reinterpret_cast<void*>(&PlainStride);
  node_table[0x188 / 8] = reinterpret_cast<void*>(&PlainPalette);
  bench.meshes.resize(mesh_count);
  for (Mesh& mesh : bench.meshes) {
    Put(&mesh, 0x0, mesh_table.data());
  }
  Put(scene.renderer.data(), 0x3810, &scene.constants[0]);
  Put(scene.renderer.data(), 0x3858, &scene.constants[1]);
  WriteJump(0x308b550, reinterpret_cast<void*>(&PlainRenderer));
  WriteJump(0x354c3e0, reinterpret_cast<void*>(&EmptyCall));
  WriteJump(0x32a9cc0, reinterpret_cast<void*>(&AlwaysReady));
  WriteJump(0x3317ff0, reinterpret_cast<void*>(&EmptyCall));
  WriteJump(0x3114c40, reinterpret_cast<void*>(&SameTexture));
  WriteJump(0x32b1a90, reinterpret_cast<void*>(&EmptyCall));
  WriteJump(0x3392970, reinterpret_cast<void*>(&EmptyCall));
  WriteJump(0xabb640, reinterpret_cast<void*>(&PlainAddColour));
  WriteJump(0x525fd0, reinterpret_cast<void*>(&EmptyCall));
  originals[LABEL_LIST_WARM_ENTRY] = reinterpret_cast<void*>(&BenchWrite);
  originals[LABEL_MESH_SUBMIT] = reinterpret_cast<void*>(&EmptySubmit);
  state.checks_left = 0;

  // The parts in memory as the soldiers added them: soldier after soldier, each with one part of every draw that has
  // still one for him; a draw's parts lie as far apart as his other parts are many.
  bench.parts.resize((size_t{bench.part_count} * BENCH_PART_STRIDE) + 64);
  bench.pointers.assign(size_t{bench.part_count} + (2 * LIST_PADDING), nullptr);
  bench.ring.resize(size_t{LARGEST_CHUNK} * BENCH_RECORD_BYTES);
  std::vector<uint32_t> firsts;
  uint32_t first = 0;
  for (const auto& entry : draws) {
    firsts.push_back(first);
    first += entry[3];
  }
  size_t slot = 0;
  for (uint32_t soldier = 0; slot < bench.part_count; ++soldier) {
    for (size_t index = 0; index < draws.size(); ++index) {
      if (soldier >= draws[index][3]) continue;
      uint8_t* part = bench.parts.data() + (slot * BENCH_PART_STRIDE);
      ++slot;
      Put(part, 0x0, &bench.meshes[draws[index][1]]);
      Put(part, 0x38, &scene.texture_arrays[1]);
      Put(part, 0x60, scene.colours[0].data());
      Put(part, 0x68, 1u);
      Put(part, 0x6c, static_cast<uint32_t>(index % scene.pages.size()));  // two draws in a row never share their page
      bench.pointers[LIST_PADDING + firsts[index] + soldier] = part;
    }
  }
  std::fill_n(bench.pointers.begin(), LIST_PADDING, bench.pointers[LIST_PADDING]);
  std::fill_n(bench.pointers.end() - LIST_PADDING, LIST_PADDING, bench.pointers[LIST_PADDING]);
  Put(part_list.data(), 0x4, bench.part_count);
  Put(part_list.data(), 0x8, bench.pointers.data() + LIST_PADDING);

  // The threads with the largest level 3 cache.
  std::vector<uint8_t> buffer(1 << 16);
  auto buffer_bytes = static_cast<DWORD>(buffer.size());
  DWORD_PTR best_mask = 0;
  DWORD best_size = 0;
  if (GetLogicalProcessorInformationEx(RelationCache, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data()),
                                       &buffer_bytes)) {
    for (size_t place = 0; place < buffer_bytes;) {
      const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + place);
      if (info->Cache.Level == 3 && info->Cache.CacheSize > best_size) {
        best_size = info->Cache.CacheSize;
        best_mask = info->Cache.GroupMask.Mask;
      }
      place += info->Size;
    }
  }
  SetProcessAffinityMask(GetCurrentProcess(), best_mask);
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  const double tick_ms = 1000.0 / static_cast<double>(frequency.QuadPart);
  std::printf("  bench: %zu draws, %u parts, thread mask %#llx, level 3 cache %lu MB, %u starts of %u frames\n", draws.size(),
              bench.part_count, static_cast<unsigned long long>(best_mask), best_size >> 20, starts, BENCH_FRAMES);
  for (const bool worst : {false, true}) {
    if (worst) {
      // Every part a head: neighbours in the list never share their page.
      for (uint32_t index = 0; index < bench.part_count; ++index) {
        Put(const_cast<uint8_t*>(bench.pointers[LIST_PADDING + index]), 0x6c, index % 2);
      }
    }
    for (const uint32_t threads : (worst ? std::vector<uint32_t>{13} : std::vector<uint32_t>{13, 8, 4})) {
      std::array<std::vector<double>, ARM_COUNT> loops;
      std::array<std::vector<double>, ARM_COUNT> writes;
      std::array<std::vector<double>, ARM_COUNT> worker_sums;
      const uint64_t played_before = state.played;
      for (uint32_t start = 0; start < starts; ++start) {
        std::array<uint32_t, ARM_COUNT> order = {0, 1, 2, 3, 4, 5};
        for (uint32_t place = ARM_COUNT - 1; place > 0; --place) {
          std::swap(order[place], order[random.Below(place + 1)]);
        }
        for (const uint32_t arm : order) {
          const bool hooked = arm == ARM_RUNS || arm == ARM_RUNS_OWN_PREFETCH || arm == ARM_SUBMIT_HOOK_ALONE;
          WriteJump(0x311c230, hooked ? reinterpret_cast<void*>(&MeshSubmitEntry) : reinterpret_cast<void*>(&EmptySubmit));
          FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
          std::vector<double> loop;
          std::vector<double> write;
          std::vector<double> sum;
          for (uint32_t frame = 0; frame < BENCH_FRAMES; ++frame) {
            const FrameTimes times = BenchFrame(workers, static_cast<Arm>(arm), threads, tick_ms);
            if (frame < BENCH_WARM_UP) continue;
            loop.push_back(times.loop);
            write.push_back(times.write);
            sum.push_back(times.workers);
          }
          loops[arm].push_back(Median(loop));
          writes[arm].push_back(Median(write));
          worker_sums[arm].push_back(Median(sum));
        }
      }
      std::printf("  %s, %u threads (%llu chunks played)\n", (worst ? "every part a head" : "the traced list"), threads,
                  state.played - played_before);
      std::printf("    arm                          main loop ms (min..max of the starts)  ns a part  write phase ms  threads ms\n");
      for (uint32_t arm = 0; arm < ARM_COUNT; ++arm) {
        const auto [low, high] = std::ranges::minmax(loops[arm]);
        const double loop = Median(loops[arm]);
        std::printf("    %-28s %6.3f (%.3f..%.3f)                  %6.2f     %6.3f          %6.3f\n", ARM_WORDS[arm], loop, low, high,
                    loop * 1e6 / bench.part_count, Median(writes[arm]), Median(worker_sums[arm]));
      }
    }
  }
  return 0;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals[LABEL_LIST_WARM_ENTRY] = reinterpret_cast<void*>(&GameWrite);
  originals[LABEL_SOLDIER_COLOUR_LOOP] = reinterpret_cast<void*>(COLOUR);
  originals[LABEL_SOLDIER_DEPTH_LOOP] = reinterpret_cast<void*>(DEPTH);
  originals[LABEL_MESH_SUBMIT] = reinterpret_cast<void*>(&RecordSubmit);
  Expect(ROW_SOLDIER_RUNS == 25 && ROW_COUNT == 26 && std::wstring_view(ROW_INI_KEYS[ROW_SOLDIER_RUNS]) == L"SoldierRuns"
             && SITES[LABEL_SOLDIER_COLOUR_LOOP].address == COLOUR && SITES[LABEL_SOLDIER_DEPTH_LOOP].address == DEPTH
             && SITES[LABEL_MESH_SUBMIT].address == 0x311c230 && SOLDIER_RUNS_DEFAULT == 1
             && (ROWS_OFF_BY_DEFAULT & RowBit(ROW_SOLDIER_RUNS)) == 0,
         "the soldier runs row's number, key and sites");
  state.live.store(true);
  const auto workers = std::make_unique<Workers>();
  TestKey();
  TestMarks(workers.get());

  if (argc < 2) {
    std::printf("SKIPPED: T-REAL and T-CHECK need the game's Linux executable\n");
    return (failures != 0) ? failures : EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return (failures != 0) ? failures : EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return (failures != 0) ? failures : mapped;
  bool sets_merge = true;
  Expect(soldier_runs::CheckGameCode(false, &sets_merge, api) && !sets_merge, "the loops under test are the ones the row was written for");
  if (argc > 3 && std::wstring_view(argv[2]) == L"-bench") {
    return Bench(workers.get(), argv[3], (argc > 4) ? static_cast<uint32_t>(_wtoi(argv[4])) : 5);
  }
  WriteJump(0x308b550, reinterpret_cast<void*>(&FakeRenderer));
  WriteJump(0x354c3e0, reinterpret_cast<void*>(&FakePage));
  WriteJump(0x32a9cc0, reinterpret_cast<void*>(&FakeReady));
  WriteJump(0x3317ff0, reinterpret_cast<void*>(&FakeConstant));
  WriteJump(0x3114c40, reinterpret_cast<void*>(&FakeTexture));
  WriteJump(0x32b1a90, reinterpret_cast<void*>(&FakeBind));
  WriteJump(0x3392970, reinterpret_cast<void*>(&FakeColours));
  WriteJump(0xabb640, reinterpret_cast<void*>(&FakeAddColour));
  WriteJump(0x525fd0, reinterpret_cast<void*>(&FakeFree));
  WriteJump(0x311c230, reinterpret_cast<void*>(&Submit));
  {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  }
  TestReal(workers.get(), (argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 200000);
  TestCheck(workers.get());
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
