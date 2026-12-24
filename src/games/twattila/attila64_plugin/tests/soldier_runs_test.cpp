/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldier runs row as shipped (soldier_runs.hpp and its hooks in hooks.hpp).
// T-KEY: the follower test, byte by byte. T-MARK: the marks of up to 13 threads against a second writing of the rule.
// T-COPY: the copies of the game's two loops: every byte and every operand that leaves a loop against a list of its own,
// and the calls they make, against the game's loops. T-REAL: the game's own two loops, with their own bytes from the game
// file, over random chunks of soldier parts, once as the game runs them and once through our hooks: every call the loops
// make (draws, page, texture and colour changes, the meshes' own functions) with every argument, in order, and the
// tracker they leave. T-CHECK: the check of a chunk against the game's list, on right marks and with one head taken out
// for every field of the rule. T-LEAVE: each reason to leave a chunk to the game's loop.
// The layouts are the game's numbers written again as literals, so a changed constant of soldier_runs.hpp fails here.
// soldier_runs_test.exe <the game's Linux executable> [chunks]; exit code = failures, 77 without the file (T-KEY and
// T-MARK have run by then). soldier_runs_test.exe <the game's Linux executable> -bench <draw list> [starts] times the
// row instead.

#include <windows.h>
#include <winternl.h>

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
// The game's arm of RunSet, in a chunk the row plays: the rest of the chunk's parts, for RecordSubmit to put a draw's
// ring offset behind the records of passed-over parts, as ExpandRuns does and the game does not. Else empty.
bool counts_passed_over = false;
std::span<const uint8_t* const> parts_to_draw = {};

ATTILA64_GAME_CALL void RecordSubmit(void* mesh, void* context, void* view, void* technique, uint8_t* dirty, uint32_t count,
                                     void* buffer, uint32_t* start, uint32_t flags, void* draw_state, uint32_t skip_draw) {
  if (count != 0 && !parts_to_draw.empty() && Word(start) == Word(scene.tracker.data() + 0x94)) {
    const auto drawn = std::ranges::find_if(parts_to_draw, [mesh](const uint8_t* part) { return Get<const void*>(part, 0x0) == mesh; });
    const auto passed_over = static_cast<uint32_t>(drawn - parts_to_draw.begin());
    if (drawn != parts_to_draw.end()) {
      *start += passed_over * Get<uint32_t>(scene.tracker.data(), 0x88);
    }
    parts_to_draw = parts_to_draw.subspan(std::min<size_t>(size_t{passed_over} + count, parts_to_draw.size()));
  }
  Record({CALL_SUBMIT, Word(mesh), Word(context), Word(view), Word(technique), Word(dirty), *dirty, count, Word(buffer),
          Word(start), *start, flags, Word(draw_state), skip_draw});
  if (count == 0) return;
  *start += static_cast<Mesh*>(mesh)->stride * count;
  *dirty = 0;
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
    if (workers == nullptr) {
      if (counts_passed_over && expected && state.live.load()) {
        parts_to_draw = {list + chunk.begin, parts};
      }
      CallLoop(colour, scene.tracker.data(), part_list.data(), chunk.begin, chunk.end);
      parts_to_draw = {};
      continue;
    }
    WriteChunk(workers, chunk.begin, chunk.borders, chunk.skipped);
    state.head_count = 0;  // Begin finds one head at least in a chunk it takes, to play or to check
    CallLoop(colour, scene.tracker.data(), part_list.data(), chunk.begin, chunk.end);
    const bool was_played = state.head_count != 0;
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
void ClearLines() {
  const std::scoped_lock lock(log_mutex);
  log_lines.clear();
}
// So many big chunks checked, then so many small ones; a big one has at least `parts` parts.
void SetChecks(uint32_t big, uint32_t small_ones, uint32_t parts) {
  state.checks = {};
  state.checks[0].left = big;
  state.checks[1].left = small_ones;
  state.check_parts = parts;
}
// The loops' copies as the game's start makes them, their draws to `count_submit`.
bool Copy(void* count_submit = reinterpret_cast<void*>(&CountedSubmit)) {
  const bool copied = soldier_runs::PlaceCopies(count_submit, *loader);
  FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  return copied;
}

// The loader's "same shader set" patch in the two loops.
void PatchSets(bool merged) {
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
}
// And what the row makes of it at the game's start: the flag and the copies.
void SetMerged(bool merged) {
  PatchSets(merged);
  state.sets_merge = merged;
  Copy();
}
// Another party's prefetch at both loops' tops: the list's entry 4 parts ahead and, with `loads`, the first byte of that
// part as a real load, then the prefetch, the game's bytes and the way back. The code stands in place of the driver,
// which no test calls.
void SetReadsAhead(bool reads_ahead, bool loads = true) {
  struct Top {
    size_t place;  // of soldier_runs::LOOP_TOPS
    std::vector<uint8_t> code;
  };
  std::array<Top, 2> tops = {{
      // mov rdi, [rsp+0xc8]; mov rdi, [rdi+8]; mov rdi, [rdi+rbx*8+0x20]; cmp byte [rdi], 0; prefetcht0 [rdi]
      {0, {0x48, 0x8b, 0xbc, 0x24, 0xc8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x7f, 0x08, 0x48, 0x8b, 0x7c, 0xdf, 0x20, 0x80, 0x3f, 0x00,
           0x0f, 0x18, 0x0f}},
      // mov rdi, [rsp+0x70]; mov rdi, [rdi+8]; mov rdi, [rdi+r13*8+0x20]; cmp byte [rdi], 0; prefetcht0 [rdi]
      {1, {0x48, 0x8b, 0x7c, 0x24, 0x70, 0x48, 0x8b, 0x7f, 0x08, 0x4a, 0x8b, 0x7c, 0xef, 0x20, 0x80, 0x3f, 0x00, 0x0f, 0x18, 0x0f}},
  }};
  uintptr_t stub = 0x34ee290;
  const auto jump = [](uintptr_t from, uintptr_t to) {
    *reinterpret_cast<uint8_t*>(from) = 0xe9;
    Put(reinterpret_cast<void*>(from), 1, static_cast<int32_t>(to - (from + 5)));
  };
  for (Top& top : tops) {
    if (!loads) top.code.erase(top.code.end() - 6, top.code.end() - 3);  // the cmp
    const soldier_runs::CodePlace& place = soldier_runs::LOOP_TOPS[top.place];
    std::memcpy(reinterpret_cast<void*>(uintptr_t{place.address}), place.bytes.data(), place.length);
    if (reads_ahead) {
      std::memcpy(reinterpret_cast<void*>(stub), top.code.data(), top.code.size());
      std::memcpy(reinterpret_cast<void*>(stub + top.code.size()), place.bytes.data(), place.length);
      jump(stub + top.code.size() + place.length, uintptr_t{place.address} + place.length);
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
  const auto follows = [&](bool merged) {
    return soldier_runs::Follower(soldier_runs::ReadKey(before.data()), soldier_runs::ReadKey(part.data()), merged);
  };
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
  // Short ranges and ranges around a mark word's end, at every place in a word, cut in two at every place: the marks of
  // the rule, on lists where each kind of change is common.
  bool short_ok = true;
  for (const uint32_t length : {0u, 1u, 2u, 3u, 4u, 15u, 16u, 17u, 63u, 64u, 65u, 127u, 128u, 129u}) {
    for (uint32_t lead = 0; lead < 66 && short_ok; ++lead) {
      LimitMeshes(&random, 10);
      MakeParts(&random, lead + length + 1, 30, 40);
      state.sets_merge = random.Chance(50);
      const uint8_t* const* list = part_pointers.data() + LIST_PADDING;
      const uint32_t cut = lead + random.Below(length + 1);
      // The chunk starts at `base`; a task of the chunk's front, when there is one, is not run.
      const uint32_t base = random.Chance(50) ? lead : 0;
      WriteChunk(workers, base, std::array<uint32_t, 3>{lead, cut, lead + length}, 0xffffffff);
      for (uint32_t place = 0; place < 256; ++place) {
        const uint32_t index = base + place;
        const bool inside = index >= lead && index < lead + length;
        const bool head = inside && (index == base || StartsDraw(list[index - 1], list[index], state.sets_merge));
        short_ok = short_ok && ((marks.heads[place / 64].load() >> (place % 64)) & 1) == (head ? 1u : 0u);
      }
      short_ok = short_ok && marks.covered.load() == length;
      for (uint32_t word = 0; word < 4; ++word) {
        marks.heads[word].store(0);
      }
      marks.covered.store(0);
    }
  }
  Expect(short_ok, "T-MARK: ranges of 0 to 129 parts at every place of a mark word, cut anywhere, mark what the rule says");
  // Nothing outside the parts, the list and the part before the range is read: parts and pointers against pages without
  // access, in front and behind.
  {
    constexpr size_t PAGE = 4096;
    auto* const pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, 5 * PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    DWORD protection_before = 0;
    for (const size_t page : {0, 2, 4}) {
      VirtualProtect(pages + (page * PAGE), PAGE, PAGE_NOACCESS, &protection_before);
    }
    uint8_t* const parts_page = pages + PAGE;
    uint8_t* const list_page = pages + (3 * PAGE);
    const std::array<uint8_t*, 2> edges = {parts_page, parts_page + PAGE - 0x108};  // a part's 0x108 bytes at either end
    for (uint8_t* part : edges) {
      Put(part, 0x0, &scene.meshes[0]);
    }
    LimitMeshes(&random, 0);
    bool guarded_ok = true;
    for (uint32_t length = 1; length <= 3; ++length) {
      for (const bool behind : {false, true}) {
        // The list's entries end at its page's end, or start at its start.
        auto* const entries = reinterpret_cast<const uint8_t**>(behind ? (list_page + PAGE) : list_page) - (behind ? length : 0);
        for (uint32_t index = 0; index < length; ++index) {
          entries[index] = edges[(index + length) % 2];
        }
        soldier_runs::MarkRuns(part_list.data(), entries, 0, length, 0);
        // And from its second entry on, the first being the part before the range.
        if (length > 1) {
          soldier_runs::MarkRuns(part_list.data(), entries, 1, length, 0);
        }
        guarded_ok = guarded_ok && marks.heads[0].exchange(0) == 1 && marks.covered.exchange(0) == (2 * length) - 1;
      }
    }
    VirtualFree(pages, 0, MEM_RELEASE);
    Expect(guarded_ok, "T-MARK: lists and parts between pages without access are marked, nothing outside them is read");
  }
  // Past the marks' room, and a range in front of its chunk: no mark, not covered.
  const std::vector<const uint8_t*> same_part((1u << 17) + 1, part_memory.data());
  soldier_runs::MarkRuns(part_list.data(), same_part.data(), (1u << 17) - 1, (1u << 17) + 1, 0);
  soldier_runs::MarkRuns(part_list.data(), same_part.data(), 4, 8, 5);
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
  counts_passed_over = true;
  const ArmResult game = RunArm(nullptr, start, colour, chunks, merged, nullptr);
  counts_passed_over = false;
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

// Every operand of the two loops that leaves its loop, from a disassembler: the instruction's place, where in it the
// displacement is, its length, the address it reaches. mov r64, [rip + d]; cmp byte [rip + d], 0 (a byte behind the
// displacement); movss xmm0, [rip + d]; call rel32.
struct Outside {
  uint32_t instruction = 0;
  uint32_t displacement = 0;
  uint32_t length = 0;
  uintptr_t target = 0;
};
constexpr std::array<Outside, 26> COLOUR_OPERANDS = {{
    {0x36, 3, 7, 0x52516d0}, {0x3d, 1, 5, 0x308b550}, {0x212, 1, 5, 0x311c230}, {0x297, 1, 5, 0x32a9cc0},
    {0x38d, 1, 5, 0x311c230}, {0x57a, 1, 5, 0x311c230}, {0x5df, 1, 5, 0x354c3e0}, {0x5ed, 2, 7, 0x4c03258},
    {0x618, 1, 5, 0x3317ff0}, {0x623, 4, 8, 0x3785900}, {0x640, 2, 7, 0x4c03258}, {0x65e, 1, 5, 0x3317ff0},
    {0x685, 1, 5, 0x3317ff0}, {0x69b, 1, 5, 0x3114c40}, {0x6b6, 1, 5, 0x32b1a90}, {0x6d2, 1, 5, 0x3114c40},
    {0x6ed, 1, 5, 0x32b1a90}, {0x7ce, 1, 5, 0x3392970}, {0x83b, 1, 5, 0xabb640}, {0x874, 1, 5, 0x3392970},
    {0x886, 1, 5, 0x525fd0}, {0x950, 1, 5, 0x311c230}, {0x992, 1, 5, 0x525fd0}, {0x99a, 1, 5, 0x409820},
    {0x9a2, 1, 5, 0x52b0d0}, {0x9aa, 1, 5, 0x52b0d0}}};
constexpr std::array<Outside, 7> DEPTH_OPERANDS = {{
    {0x2a, 3, 7, 0x52516d0}, {0x31, 1, 5, 0x308b550}, {0x142, 1, 5, 0x311c230}, {0x1bc, 1, 5, 0x32a9cc0},
    {0x29e, 1, 5, 0x311c230}, {0x2d3, 1, 5, 0x354c3e0}, {0x38d, 1, 5, 0x311c230}}};
constexpr std::array<uintptr_t, 2> LOOP_ADDRESSES = {COLOUR, DEPTH};
constexpr std::array<size_t, 2> LOOP_LENGTHS = {0x9af, 0x3b5};
constexpr std::array<size_t, 2> COPY_PLACES = {0, 0x9c0};
constexpr size_t COUNT_JUMP = 0xd80;

// The copies in `block` against the two loops' bytes in the game file, `games`: each operand of the lists reaches what it
// reaches in the game, the submit function's calls the jump behind the copies, and no other byte differs.
[[nodiscard]] bool CopiesAreTheGames(const uint8_t* block, const std::array<std::vector<uint8_t>, 2>& games, const void* count_submit) {
  bool right = true;
  uint32_t counted = 0;
  const std::array<std::span<const Outside>, 2> operands = {std::span<const Outside>(COLOUR_OPERANDS), std::span<const Outside>(DEPTH_OPERANDS)};
  for (size_t loop = 0; loop < 2; ++loop) {
    const uint8_t* const copy = block + COPY_PLACES[loop];
    std::vector<uint8_t> rest(copy, copy + LOOP_LENGTHS[loop]);
    for (const Outside& operand : operands[loop]) {
      const size_t place = operand.instruction + operand.displacement;
      const auto reached = reinterpret_cast<uintptr_t>(copy) + operand.instruction + operand.length + Get<int32_t>(copy, place);
      const auto game_reached = LOOP_ADDRESSES[loop] + operand.instruction + operand.length + Get<int32_t>(games[loop].data(), place);
      const bool draws = operand.target == 0x311c230;
      counted += draws ? 1 : 0;
      right = right && game_reached == operand.target
              && reached == (draws ? reinterpret_cast<uintptr_t>(block) + COUNT_JUMP : operand.target);
      std::memcpy(rest.data() + place, games[loop].data() + place, sizeof(int32_t));
    }
    right = right && rest == games[loop];
  }
  const uint8_t* const jump = block + COUNT_JUMP;  // mov r11, count_submit; jmp r11
  return right && counted == 7 && jump[0] == 0x49 && jump[1] == 0xbb && Get<const void*>(jump, 2) == count_submit && jump[10] == 0x41
         && jump[11] == 0xff && jump[12] == 0xe3;
}

// `games`: both loops' bytes as the game file holds them, taken before anything was written into them.
void TestCopy(const std::array<std::vector<uint8_t>, 2>& games) {
  uint8_t* const block = state.code;
  void* const counted = reinterpret_cast<void*>(&CountedSubmit);
  Expect(Copy() && CopiesAreTheGames(block, games, counted) && state.copies[0] == block && state.copies[1] == block + 0x9c0,
         "T-COPY: every byte of both copies is the game's, each of the 33 operands that leave a loop reaches what it did, and "
         "the seven draws reach the count function");
  // The list above finds each of them when it was left as it was.
  bool found = true;
  for (size_t loop = 0; loop < 2; ++loop) {
    for (const uint16_t place : soldier_runs::LOOPS[loop].outside) {
      uint8_t* const at = block + COPY_PLACES[loop] + place;
      const auto moved = Get<int32_t>(at, 0);
      std::memcpy(at, games[loop].data() + place, sizeof(int32_t));
      found = found && !CopiesAreTheGames(block, games, counted);
      Put(at, 0, moved);
    }
  }
  Expect(found && CopiesAreTheGames(block, games, counted), "T-COPY control: each operand not moved is found");
  // With our hooks' and PerfFix's jumps in the loops the copies hold the game's bytes there.
  SetReadsAhead(true);
  std::array<std::array<uint8_t, 5>, 2> entries = {};
  for (size_t loop = 0; loop < 2; ++loop) {
    auto* const entry = reinterpret_cast<uint8_t*>(LOOP_ADDRESSES[loop]);
    std::memcpy(entries[loop].data(), entry, 5);
    std::memset(entry, 0xe9, 5);
  }
  std::memset(block, 0, 0xd80);
  Expect(Copy() && CopiesAreTheGames(block, games, counted), "T-COPY: jumps at the entries and at the loops' tops are not copied");
  for (size_t loop = 0; loop < 2; ++loop) {
    std::memcpy(reinterpret_cast<void*>(LOOP_ADDRESSES[loop]), entries[loop].data(), 5);
  }
  SetReadsAhead(false);
  // The loader's patch goes along as it is.
  PatchSets(true);
  auto patched = games;
  std::memset(patched[0].data() + 0x173, 0x90, 2);
  std::memset(patched[0].data() + 0x2f0, 0x90, 8);
  std::memset(patched[1].data() + 0xb8, 0x90, 2);
  std::memset(patched[1].data() + 0x211, 0x90, 7);
  Expect(Copy() && CopiesAreTheGames(block, patched, counted), "T-COPY: the loader's four patched places are copied as they are");
  PatchSets(false);

  // The copies run on the game's own list, their draws to the recorder: the game's calls, for both loops, both states of
  // the loader's patch and of the constant cache, every one of the loops' callees reached.
  Random random = {.value = 5};
  auto* const cache_switch = reinterpret_cast<uint8_t*>(CACHE_SWITCH);
  uint32_t differ = 0;
  std::array<uint64_t, 18> seen = {};
  for (uint32_t set = 0; set < 4000 && differ == 0; ++set) {
    if (set % 100 == 0) {
      PatchSets(set % 200 != 0);
      Copy(reinterpret_cast<void*>(&RecordSubmit));
      PrepareScene(&random);
    }
    *cache_switch = (set % 3 == 0) ? 0 : 1;
    LimitMeshes(&random, 15);
    const uint32_t size = 1 + random.Below(300);
    MakeParts(&random, size, 30, 50);
    const Start start = MakeStart(&random);
    const std::vector<Chunk> chunk = {{.begin = 0, .end = size, .capacity = 1 + random.Below(2 * size)}};
    const bool colour = (set & 1) != 0;
    const ArmResult game = RunArm(nullptr, start, colour, chunk, false, nullptr);
    calls.clear();
    Restore(start);
    Put(scene.tracker.data(), 0x9c, chunk[0].capacity);
    Put(scene.tracker.data(), 0x90, uint32_t{0});
    void* const view = reinterpret_cast<void*>(uintptr_t{0xc0de0100});
    if (colour) {
      reinterpret_cast<SoldierColourFn>(state.copies[0])(scene.node.data(), scene.tracker.data(), part_list.data(), view, 0, size);
    } else {
      reinterpret_cast<SoldierDepthFn>(state.copies[1])(scene.node.data(), scene.tracker.data(), part_list.data(), 0, size);
    }
    differ += (ArmResult{.calls = calls, .tracker = scene.tracker, .constants = scene.constants} == game) ? 0 : 1;
    for (const uint64_t word : calls) {
      if (word >= CALL_RENDERER && word <= CALL_MESH_LIMIT) {
        ++seen[word - CALL_RENDERER];
      }
    }
  }
  *cache_switch = 1;
  PatchSets(false);
  Expect(differ == 0 && std::ranges::all_of(seen, [](uint64_t count) { return count != 0; }),
         "T-COPY: 4,000 random chunks through the copies are the game's calls, with every function the loops call among them");

  // Out of a displacement's reach, and memory that is not there: one line each, no copies.
  ClearLines();
  auto* const far_block = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(uintptr_t{0x200000000}), 0x1000, MEM_RESERVE | MEM_COMMIT,
                                                             PAGE_EXECUTE_READWRITE));
  state.code = far_block;
  Expect(far_block != nullptr && !Copy() && far_block[0] == 0 && LinesWith("soldier runs: off (the loops' copies are out of reach of the game's code)") == 1,
         "T-COPY: a block out of reach: nothing written, one line");
  uint8_t* reserved = nullptr;
  for (uintptr_t place = 0x60000000; reserved == nullptr && place < 0x70000000; place += 0x10000) {
    reserved = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(place), 0x1000, MEM_RESERVE, PAGE_NOACCESS));
  }
  state.code = reserved;
  Expect(reserved != nullptr && !Copy() && LinesWith("soldier runs: off (the loops' copies could not be written)") == 1,
         "T-COPY: memory that can not be written: one line");
  state.code = block;
  Expect(Copy(), "T-COPY: and the block in reach again");
}

void TestReal(Workers* workers, uint32_t chunk_goal) {
  Random random = {.value = 11};
  Totals totals;
  SetChecks(0, 0, 2048);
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
      soldier_runs::heads.fill(static_cast<const uint8_t*>(no_access));  // nothing reads behind the short list
      if (reads_ahead) {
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
      LimitMeshes(&random, 0);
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

  // Inside itself: at a page change of the outer loop a second loop over the same parts, with a tracker of its own.
  {
    MakeParts(&random, 400, 5, 100);
    scene.has_technique.fill(true);
    for (auto& techniques : scene.techniques) {
      techniques[0].ready = true;
    }
    const auto page = Get<uint32_t>(part_pointers[LIST_PADDING + 199], 0x6c);
    Put(const_cast<uint8_t*>(part_pointers[LIST_PADDING + 200]), 0x6c, page ^ 1);  // one page change at least
    const std::array<uint32_t, 2> borders = {0, 400};
    const Start start = MakeStart(&random);
    alignas(16) static decltype(Scene::tracker) inner_tracker;
    const auto run = [&](bool hooked) {
      calls.clear();
      Restore(start);
      Put(scene.tracker.data(), 0x9c, 400u);
      through_hooks = hooked;
      if (hooked) {
        WriteChunk(workers, 0, borders, 0xffffffff);
      }
      inside_page_change = [&] {
        inner_tracker = start.tracker;
        Put(inner_tracker.data(), 0x9c, 400u);
        if (through_hooks) {
          WriteChunk(workers, 0, borders, 0xffffffff);
        }
        CallLoop(false, inner_tracker.data(), part_list.data(), 0, 400);
      };
      page_changes_before_it = 0;
      CallLoop(true, scene.tracker.data(), part_list.data(), 0, 400);
      through_hooks = false;
      const bool ran_inside = !inside_page_change;
      inside_page_change = nullptr;
      Expect(ran_inside, "T-REAL: the inner loop ran");
      return calls;
    };
    const std::vector<uint64_t> game_nested = run(false);
    const uint64_t played_before = state.played;
    const std::vector<uint64_t> ours = run(true);
    Expect(ours == game_nested && state.played == played_before + 1 && state.live.load() && marks.covered.load() == 0
               && marks.heads[0].load() == 0,
           "T-REAL: a loop inside our own call of a loop is the game's, and the outer one goes on right");
  }
  // 40 parts of a mesh, 30 of one without a technique, 30 of a third: the write task has written 100 records, so the
  // third mesh's draw starts at record 70. The game's own loop starts it at record 40.
  for (const bool checked : {false, true}) {
    SetChecks(checked ? 1 : 0, 0, 0);
    MakeParts(&random, 100, 0, 100);
    for (uint32_t mesh = 0; mesh < 3; ++mesh) {
      Put(&scene.meshes[mesh], 0x80, uint8_t{0});
      scene.meshes[mesh].stride = 120;
      scene.vertices[mesh].stride = 120;
      scene.has_technique[mesh] = mesh != 1;
      scene.techniques[mesh][0].ready = true;
    }
    for (uint32_t index = 0; index < 100; ++index) {
      Put(const_cast<uint8_t*>(part_pointers[LIST_PADDING + index]), 0x0, &scene.meshes[(index < 40) ? 0 : ((index < 70) ? 1 : 2)]);
    }
    Start start = MakeStart(&random);
    Put(start.tracker.data(), 0xb0, uint64_t{0});
    const auto first = Get<uint32_t>(start.tracker.data(), 0x94);
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 100, .capacity = 100, .borders = {0, 100}}};
    const auto starts = [](const ArmResult& arm) {
      std::vector<uint32_t> offsets;
      for (size_t word = 0; word < arm.calls.size(); ++word) {
        if (arm.calls[word] == CALL_SUBMIT) offsets.push_back(static_cast<uint32_t>(arm.calls[word + 10]));
      }
      return offsets;
    };
    Played played;
    Expect(starts(RunArm(nullptr, start, false, chunk, state.sets_merge, nullptr)) == std::vector<uint32_t>{first, first + (40 * 120)}
               && starts(RunArm(workers, start, false, chunk, state.sets_merge, &played)) == std::vector<uint32_t>{first, first + (70 * 120)}
               && played.wrong_count == 0,
           "T-REAL: the draw behind passed-over parts starts at its own records, in a check too");
  }
}

// One big chunk for each reason of Begin's to leave it to the game's loop: the calls are the game's, no mark is left, and
// as the 64th in a row it writes the line with that reason. Then the count itself, and the second thread.
void TestLeave(Workers* workers) {
  Random random = {.value = 31};
  SetMerged(false);
  SetReadsAhead(false);
  SetChecks(0, 0, 2048);
  PrepareScene(&random);
  scene.has_technique.fill(true);
  for (auto& techniques : scene.techniques) {
    techniques[0].ready = true;
  }
  LimitMeshes(&random, 0);
  MakeParts(&random, 6000, 1, 100);
  Start start = MakeStart(&random);
  // The mesh before the chunk is another one than its first, and has a technique.
  const uint32_t before = (MeshIndex(Get<const void*>(part_pointers[LIST_PADDING + 1000], 0x0)) + 1) % MESH_COUNT;
  Put(start.tracker.data(), 0xa8, &scene.meshes[before]);
  Put(start.tracker.data(), 0xb0, &scene.meshes[before]);
  Put(start.tracker.data(), 0xb8, &scene.techniques[before][0]);
  alignas(8) std::array<uint8_t, 0x10> other_list = part_list;
  constexpr uint32_t BEGIN = 1000;
  constexpr uint32_t END = 4000;
  auto* const cache_switch = reinterpret_cast<uint8_t*>(CACHE_SWITCH);
  struct Case {
    const char* reason;                  // null: the chunk is played
    std::function<void()> after_marks;   // between the write task and the loop, both arms
    std::function<void()> undo;
  };
  void* loop_list = part_list.data();
  uint32_t loop_begin = BEGIN;
  const std::array<Case, 10> cases = {{
      {nullptr, [] {}, [] {}},
      {"its parts are not all marked", [&] { loop_begin = BEGIN - 1; }, [&] { loop_begin = BEGIN; }},
      {"the marks are another list's", [&] { loop_list = other_list.data(); }, [&] { loop_list = part_list.data(); }},
      {"the marks are another list's", [] { marks.base.store(marks.base.load() == BEGIN ? BEGIN + 1 : BEGIN); }, [] {}},
      {"parts wait from before it", [] { Put(scene.tracker.data(), 0x90, 1u); }, [] {}},
      {"the loop would draw in between", [] { Put(scene.tracker.data(), 0x9c, END - BEGIN - 1); }, [] {}},
      {"its first mesh is passed over",
       [] {
         Put(scene.tracker.data(), 0xb8, uint64_t{0});
         Put(scene.tracker.data(), 0xb0, Get<uint64_t>(part_pointers[LIST_PADDING + BEGIN], 0x0));
       },
       [] {}},
      {"the constant cache is off", [&] { *cache_switch = 0; }, [&] { *cache_switch = 1; }},
      {"the loader's patch changed", [] { PatchSets(true); }, [] { PatchSets(false); }},
      {"mostly draw starts",
       [] {
         for (auto& word : std::span(marks.heads).first(46)) {
           word.store(~uint64_t{0});
         }
       },
       [] {}},
  }};
  for (const Case& leave : cases) {
    const auto run = [&](bool hooked) {
      calls.clear();
      Restore(start);
      Put(scene.tracker.data(), 0x9c, END - BEGIN);
      through_hooks = hooked;
      if (hooked) {
        WriteChunk(workers, BEGIN, std::array<uint32_t, 3>{BEGIN, 2222, END}, 0xffffffff);
      }
      leave.after_marks();
      CallLoop(true, scene.tracker.data(), loop_list, loop_begin, END);
      through_hooks = false;
      leave.undo();
      return ArmResult{.calls = calls, .tracker = scene.tracker, .constants = scene.constants};
    };
    ClearLines();
    state.left_in_a_row = 63;
    state.left_logged = false;
    const uint64_t played_before = state.played;
    const ArmResult game = run(false);
    const ArmResult ours = run(true);
    const bool no_mark = marks.covered.load() == 0 && std::ranges::all_of(marks.heads, [](const auto& word) { return word.load() == 0; });
    const bool as_expected =
        (leave.reason == nullptr)
            ? (state.played == played_before + 1 && LinesWith("soldier runs: ") == 0 && state.left_in_a_row == 0)
            : (state.played == played_before && LinesWith("soldier runs: ") == 1
               && LinesWith(std::string("64 big chunks in a row were left to the game's loops, the last one: ") + leave.reason) == 1);
    Expect(ours == game && no_mark && as_expected && state.live.load(),
           (std::string("T-LEAVE: ") + (leave.reason != nullptr ? leave.reason : "a chunk that qualifies is played")).c_str());
  }
  // The other direction of the loader's patch: in at the game's start, taken back while the game runs.
  {
    SetMerged(true);
    PatchSets(false);
    Totals totals;
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 3000, .capacity = 3000, .borders = {0, 3000}}};
    const uint64_t played_before = state.played;
    MakeParts(&random, 3000, 1, 0);
    RunSet(workers, &random, true, chunk, true, false, nullptr, &totals);
    Expect(totals.differ == 0 && state.played == played_before,
           "T-LEAVE: marks that merge shader sets are not used once the loops send them apart");
    SetMerged(false);
  }
  // One loop's place changed alone, and a row that went off while this chunk's marks were made.
  {
    MakeParts(&random, 3000, 1, 100);
    const auto played = [&](const std::function<void()>& after_marks) {
      const uint64_t played_before = state.played;
      Restore(start);
      Put(scene.tracker.data(), 0x9c, 3000u);
      through_hooks = true;
      WriteChunk(workers, 0, std::array<uint32_t, 2>{0, 3000}, 0xffffffff);
      after_marks();
      CallLoop(false, scene.tracker.data(), part_list.data(), 0, 3000);
      through_hooks = false;
      return state.played != played_before;
    };
    bool seen = played([] {});
    for (const uintptr_t place : {uintptr_t{0x354bba3}, uintptr_t{0x354b728}}) {
      auto* const code = reinterpret_cast<uint8_t*>(place);
      const uint8_t games = *code;
      seen = seen && !played([&] { std::memset(code, 0x90, 2); });
      Put(code, 0, (place == 0x354bba3) ? uint16_t{0x1b75} : uint16_t{0x2675});
      seen = seen && *code == games;
    }
    Expect(seen, "T-LEAVE: a change in either loop's place alone is seen, whichever loop runs");
    seen = !played([] { state.live.store(false); });
    Expect(seen, "T-LEAVE: marks made before the row went off are not used");
    for (auto& word : marks.heads) {
      word.store(0);
    }
    marks.covered.store(0);
    state.live.store(true);
  }
  // The count: big chunks alone, in a row, one line.
  {
    ClearLines();
    state.left_in_a_row = 0;
    state.left_logged = false;
    MakeParts(&random, 2048, 1, 100);
    const auto one = [&](uint32_t parts, bool marked) {
      Restore(start);
      Put(scene.tracker.data(), 0x9c, parts);
      calls.clear();
      through_hooks = true;
      if (marked) {
        WriteChunk(workers, 0, std::array<uint32_t, 2>{0, parts}, 0xffffffff);
      }
      CallLoop(true, scene.tracker.data(), part_list.data(), 0, parts);
      through_hooks = false;
    };
    for (uint32_t chunk = 0; chunk < 63; ++chunk) {
      one(2048, false);
      one(2047, false);
    }
    const bool quiet = LinesWith("soldier runs: ") == 0;
    one(2048, true);
    for (uint32_t chunk = 0; chunk < 63; ++chunk) {
      one(2048, false);
    }
    const bool still_quiet = LinesWith("soldier runs: ") == 0;
    for (uint32_t chunk = 0; chunk < 200; ++chunk) {
      one(2048, false);
    }
    Expect(quiet && still_quiet && LinesWith("64 big chunks in a row were left to the game's loops, the last one: its parts are not all marked") == 1
               && LinesWith("soldier runs: ") == 1 && state.live.load(),
           "T-LEAVE: 64 chunks of 2,048 parts in a row write one line; smaller ones do not count, a played one starts again");
  }
  // A draw of more heads than are left: its count stays as it came, and the row ends itself.
  {
    ClearLines();
    MakeParts(&random, 3000, 0, 100);  // one head
    Restore(start);
    Put(scene.tracker.data(), 0x9c, 3000u);
    WriteChunk(workers, 0, std::array<uint32_t, 2>{0, 3000}, 0xffffffff);
    const bool begun = soldier_runs::Begin(scene.tracker.data(), part_list.data(), 0, 3000, *loader);
    const uint32_t parts = soldier_runs::ExpandRuns(Get<const void*>(part_pointers[LIST_PADDING], 0x0), 2,
                                                    reinterpret_cast<uint32_t*>(scene.tracker.data() + 0x94));
    soldier_runs::End(*loader);
    Expect(begun && state.head_count == 1 && parts == 2 && !state.live.load()
               && LinesWith("soldier runs: a draw did not match its heads, the game's loops run") == 1,
           "T-LEAVE: a draw of more heads than are left ends the row");
    state.live.store(true);
  }
  // On a second thread: the game's loop, the row off for the session with one line.
  {
    ClearLines();
    MakeParts(&random, 400, 5, 100);
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 400, .capacity = 400, .borders = {0, 400}}};
    const uint64_t played_before = state.played;
    const ArmResult game = RunArm(nullptr, start, true, chunk, false, nullptr);
    ArmResult ours;
    Played played;
    std::thread([&] { ours = RunArm(workers, start, true, chunk, false, &played); }).join();
    Expect(ours == game && state.played == played_before && !state.live.load()
               && LinesWith("soldier runs: a second thread draws soldiers, the game's loops run") == 1 && LinesWith("soldier runs: ") == 1,
           "T-LEAVE: soldiers drawn on a second thread: the game's loop runs, the row is off with one line");
    for (auto& word : marks.heads) {
      word.store(0);
    }
    marks.covered.store(0);
    state.live.store(true);
  }
}

void TestCheck(Workers* workers) {
  Random random = {.value = 23};
  // Right marks: thousands of chunks checked, none differs.
  {
    Totals totals;
    SetChecks(0x7fffffff, 0, 0);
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
    Expect(state.live.load() && totals.differ == 0 && totals.played.wrong_count == 0 && state.checks[0].chunks > 4000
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
    SetChecks(2, 0, 2048);
    const uint64_t played_before = state.played;
    for (const uint32_t size : {2047u, 2048u, 2048u, 2048u}) {
      MakeParts(&random, size, 1, 100);
      const std::vector<Chunk> chunk = {{.begin = 0, .end = size, .capacity = size, .borders = {0, size}}};
      RunSet(workers, &random, true, chunk, false, false, nullptr, &totals);
    }
    Expect(state.played == played_before + 2 && state.checks[0].chunks == 2 && state.checks[0].left == 0 && totals.differ == 0
               && LinesWith("soldier runs: check: 2 chunks, 4096 parts, ") == 1 && LinesWith("soldier runs: ") == 1,
           "T-CHECK: a start checks its first big chunks, says so once and plays the rest");
  }
  // What a start checks by itself: the state as the DLL has it, 64 chunks of 2,048 parts and 64 smaller ones, each with a
  // line; none of them played, every one behind them is.
  {
    ClearLines();
    const soldier_runs::State fresh;
    state.checks = fresh.checks;
    state.check_parts = fresh.check_parts;
    Totals totals;
    MakeParts(&random, 2048, 1, 100);
    const uint64_t played_before = state.played;
    bool in_order = true;
    for (uint32_t index = 0; index < 130; ++index) {
      for (const uint32_t size : {2047u, 2048u}) {
        const std::vector<Chunk> chunk = {{.begin = 0, .end = size, .capacity = size, .borders = {0, size}}};
        RunSet(workers, &random, true, chunk, false, false, nullptr, &totals);
      }
      in_order = in_order && ((index < 64) ? state.played == played_before : state.played > played_before);
    }
    Expect(in_order && totals.differ == 0 && state.live.load() && state.checks[0].chunks == 64 && state.checks[1].chunks == 64
               && LinesWith("soldier runs: check: 64 chunks, 131072 parts, ") == 1
               && LinesWith("soldier runs: check: 64 small chunks, 131008 parts, ") == 1 && LinesWith("soldier runs: ") == 2
               && LinesWith(", 0 differ, ") == 0,
           "T-CHECK: a start checks its first 64 chunks of 2,048 parts and its first 64 smaller ones, says so and plays the rest");
  }
  // The draws do not come to the count function (somebody else's code in a copy's way): a checked chunk is drawn right and
  // ends the row, a played one is drawn wrong once and ends it. A chunk that draws nothing at all is no fault and counts
  // towards no check, however many there are; the first one behind them whose draws are not counted is found.
  {
    MakeParts(&random, 300, 5, 100);
    scene.has_technique.fill(true);
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 300, .capacity = 300, .borders = {0, 300}}};
    for (const bool checked : {true, false}) {
      Copy(reinterpret_cast<void*>(&RecordSubmit));
      ClearLines();
      SetChecks(checked ? 64 : 0, 0, 0);
      Totals totals;
      RunSet(workers, &random, true, chunk, false, false, nullptr, &totals);
      Expect(!state.live.load() && totals.differ == (checked ? 0u : 1u) && LinesWith("soldier runs: ") == 1
                 && LinesWith(checked ? " 0 draws, 1 differ, FAIL: no draw was counted, the game's loops run"
                                      : "a draw did not match its heads, the game's loops run") == 1,
             (checked ? "T-CHECK: draws that are not counted: the first checked chunk ends the row, drawn right"
                      : "T-CHECK: draws that are not counted: the first played chunk ends the row"));
      state.live.store(true);
    }
    Copy();
    ClearLines();
    SetChecks(3, 0, 0);
    Totals totals;
    for (const bool draws : {false, true, false, true, true}) {
      scene.has_technique.fill(draws);
      RunSet(workers, &random, true, chunk, false, false, nullptr, &totals);
    }
    Expect(state.live.load() && totals.differ == 0 && state.checks[0].left == 0 && LinesWith("check: 3 chunks, 900 parts, ") == 1
               && LinesWith("FAIL") == 0 && LinesWith("soldier runs: ") == 1,
           "T-CHECK: a chunk without a draw is no fault between chunks that draw and is not counted");
    // A battle's start as the DLL has it, no shader ready in its first chunks. Some start states pass over the chunk's
    // first mesh: those chunks are the game's and not checked, so more than 64 run here.
    const soldier_runs::State fresh;
    MakeParts(&random, 2048, 1, 100);
    const std::vector<Chunk> big_chunk = {{.begin = 0, .end = 2048, .capacity = 2048, .borders = {0, 2048}}};
    for (const bool counted : {true, false}) {
      Copy();
      ClearLines();
      state.checks = fresh.checks;
      state.check_parts = fresh.check_parts;
      const uint64_t played_before = state.played;
      scene.has_technique.fill(false);
      Totals empty;
      for (uint32_t index = 0; index < 300; ++index) {
        RunSet(workers, &random, true, big_chunk, false, false, nullptr, &empty);
      }
      Expect(empty.played.expected > 64 && empty.played.wrong_count == 0 && empty.differ == 0 && state.live.load() && state.checks[0].chunks == 0
                 && state.checks[0].left == 64 && state.played == played_before && LinesWith("soldier runs: ") == 0,
             "T-CHECK: more than 64 chunks without a draw: the check stays open, the row stays on, no line");
      scene.has_technique.fill(true);
      Totals drawn;
      if (counted) {
        for (uint32_t index = 0; index < 70; ++index) {
          RunSet(workers, &random, true, big_chunk, false, false, nullptr, &drawn);
        }
        Expect(drawn.differ == 0 && state.live.load() && state.played > played_before && state.checks[0].left == 0
                   && LinesWith("check: 64 chunks, 131072 parts, ") == 1 && LinesWith(", 0 differ") == 1
                   && LinesWith("soldier runs: ") == 1,
               "T-CHECK: the 64 chunks behind them that draw are checked, then the row plays");
      } else {
        Copy(reinterpret_cast<void*>(&RecordSubmit));
        RunSet(workers, &random, true, big_chunk, false, false, nullptr, &drawn);
        Expect(drawn.differ == 0 && !state.live.load() && state.checks[0].chunks == 1
                   && LinesWith(" 0 draws, 1 differ, FAIL: no draw was counted, the game's loops run") == 1
                   && LinesWith("soldier runs: ") == 1,
               "T-CHECK: behind them the first chunk whose draws are not counted ends the row, drawn right");
        Copy();
        state.live.store(true);
      }
    }
  }
  // The calls with no parts (a mesh whose first part has a shader set) are no draws: not counted.
  {
    SetMerged(true);
    PrepareScene(&random);
    scene.has_technique.fill(true);
    LimitMeshes(&random, 0);
    MakeParts(&random, 300, 5, 0);
    SetChecks(10, 0, 0);
    Totals totals;
    const std::vector<Chunk> chunk = {{.begin = 0, .end = 300, .capacity = 300, .borders = {0, 300}}};
    RunSet(workers, &random, true, chunk, true, false, nullptr, &totals);
    uint32_t draws = 0;
    uint32_t empty_calls = 0;
    for (size_t word = 0; word < calls.size(); ++word) {
      if (calls[word] != CALL_SUBMIT) continue;
      const bool has_parts = calls[word + 7] != 0;
      draws += has_parts ? 1 : 0;
      empty_calls += has_parts ? 0 : 1;
    }
    Expect(state.checks[0].chunks == 1 && state.checks[0].draws == draws && draws != 0 && empty_calls != 0,
           "T-CHECK: a check counts the draws with parts, not the calls without");
    SetMerged(false);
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
      SetChecks(checked ? 10 : 0, 0, 0);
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
// The parts and the ring fit into a 96 MB cache, where the game has a whole frame between the two. The colder blocks
// (information, no bar) come closer: other memory read and written by all threads between the parts' writing and the
// write task, a write-combined ring, and a prefetch 4 parts ahead at the top of the game's loop, as with PerfFix. The
// amount of other memory comes from the write phase alone, never from the loop's time: at 13 threads the game's drawing
// thread spends 0.75 to 0.94 ms in the soldiers' tasks (12-20 rides), 0.12 to 0.15 ms of it in List Warm's sweep. With
// 64 MB the bench reads 0.84 and 0.14 ms. 0 and 32 MB are under the range, 128 and 256 MB over it, 96 and 192 MB inside
// it with a longer sweep (0.17 ms).
constexpr size_t BENCH_PART_STRIDE = 0x10c;  // the game's blocks
constexpr size_t BENCH_RECORD_BYTES = 120;
constexpr uint32_t BENCH_FRAMES = 400;
constexpr uint32_t BENCH_WARM_UP = 50;
constexpr uint32_t COLDER_FRAMES = 100;
constexpr uint32_t COLDER_WARM_UP = 20;
constexpr size_t COLDER_OTHER_MB = 64;
struct BenchBlock {
  bool every_part_a_head;
  bool colder;
  uint32_t threads;
};
constexpr std::array<BenchBlock, 7> BENCH_BLOCKS = {{{false, false, 13},
                                                     {false, false, 8},
                                                     {false, false, 4},
                                                     {true, false, 13},
                                                     {false, true, 13},
                                                     {false, true, 8},
                                                     {true, true, 13}}};
struct BenchScene {
  std::vector<Mesh> meshes;
  std::vector<uint8_t> parts;
  std::vector<const uint8_t*> pointers;
  std::vector<uint8_t> ring;
  uint8_t* ring_memory = nullptr;  // the ring's, or the colder blocks' write-combined memory
  std::vector<uint8_t> other;      // the colder blocks' other memory, else empty
  uint32_t part_count = 0;
  DWORD drawing_thread = 0;
  std::atomic<uint64_t> drawing_cpus = 0;  // the logical CPUs the drawing thread was seen on, and the other threads
  std::atomic<uint64_t> worker_cpus = 0;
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
    std::memcpy(bench.ring_memory + (size_t{index - base} * BENCH_RECORD_BYTES), bench.pointers[LIST_PADDING + index] + 0x88,
                BENCH_RECORD_BYTES);
  }
  return nullptr;
}

// Today's arms run the game's loop with no hook in it, as a start with SoldierRuns 0 does; the row's go through the
// loader's hook as it is (fake_loader.hpp FakeHook: the site's jump, its block, our hook, the pushes and the way back).
// With both rows on the hook marks and prefetches nothing; the arm with a sweep puts List Warm's prefetch in front of it.
enum Arm : uint32_t { ARM_TODAY, ARM_TODAY_NO_SWEEP, ARM_RUNS, ARM_RUNS_SWEEP, ARM_TODAY_AGAIN, ARM_COUNT };
constexpr std::array<const char*, ARM_COUNT> ARM_WORDS = {"today", "today, no List Warm", "Soldier Runs + List Warm",
                                                          "Soldier Runs, with a sweep", "today again"};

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
    std::atomic<uint64_t>& seen = (GetCurrentThreadId() == bench.drawing_thread ? bench.drawing_cpus : bench.worker_cpus);
    seen.fetch_or(uint64_t{1} << GetCurrentProcessorNumber(), std::memory_order_relaxed);
    const size_t bytes = bench.parts.size() / 64;
    for (size_t place = bytes * piece / threads * 64; place < bytes * (piece + 1) / threads * 64; place += 64) {
      auto* word = reinterpret_cast<volatile uint32_t*>(bench.parts.data() + place);
      *word = *word;
    }
  };
  workers->Run(threads, touch, threads);
  if (!bench.other.empty()) {
    const std::function<void(uint32_t)> others = [&](uint32_t piece) {
      const size_t lines = bench.other.size() / 64;
      for (size_t line = lines * piece / threads; line < lines * (piece + 1) / threads; ++line) {
        auto* word = reinterpret_cast<volatile uint32_t*>(bench.other.data() + (line * 64));
        *word = *word + 1;
      }
    };
    workers->Run(threads, others, threads);
  }
  scene.tracker = {};
  Put(scene.tracker.data(), 0x0, 0xffffffffu);
  Put(scene.tracker.data(), 0x18, 0xffffffffu);
  const bool runs = arm == ARM_RUNS || arm == ARM_RUNS_SWEEP;
  state.live.store(runs);
  list_warm_prefetches = arm != ARM_TODAY_NO_SWEEP;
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
      if (arm == ARM_RUNS_SWEEP) {
        for (uint32_t index = first; index < last; ++index) {
          PrefetchLines(reinterpret_cast<uintptr_t>(bench.pointers[LIST_PADDING + index]), SOLDIER_INSTANCE_BYTES);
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
    reinterpret_cast<SoldierColourFn>(COLOUR)(scene.node.data(), scene.tracker.data(), part_list.data(), view, begin, end);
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
  WriteJump(0x311c230, reinterpret_cast<void*>(&EmptySubmit));
  auto* const loop_entry = reinterpret_cast<uint8_t*>(COLOUR);
  std::array<uint8_t, 5> game_entry = {};
  std::memcpy(game_entry.data(), loop_entry, game_entry.size());
  originals[LABEL_SOLDIER_COLOUR_LOOP] = loader->hook(COLOUR, game_entry.data(), static_cast<int>(game_entry.size()),
                                                      reinterpret_cast<void*>(&SoldierColourLoopEntry));
  std::array<uint8_t, 5> hooked_entry = {};
  std::memcpy(hooked_entry.data(), loop_entry, hooked_entry.size());
  if (!Copy() || originals[LABEL_SOLDIER_COLOUR_LOOP] == nullptr) return 1;
  SetChecks(0, 0, 2048);

  // The parts in memory as the soldiers added them: soldier after soldier, each with one part of every draw that has
  // still one for him; a draw's parts lie as far apart as his other parts are many.
  bench.parts.resize((size_t{bench.part_count} * BENCH_PART_STRIDE) + 64);
  bench.pointers.assign(size_t{bench.part_count} + (2 * LIST_PADDING), nullptr);
  bench.ring.resize(size_t{LARGEST_CHUNK} * BENCH_RECORD_BYTES);
  bench.ring_memory = bench.ring.data();
  std::vector<uint32_t> pages(bench.part_count);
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
      // Two draws in a row never share their page.
      pages[firsts[index] + soldier] = static_cast<uint32_t>(index % scene.pages.size());
      bench.pointers[LIST_PADDING + firsts[index] + soldier] = part;
    }
  }
  std::fill_n(bench.pointers.begin(), LIST_PADDING, bench.pointers[LIST_PADDING]);
  std::fill_n(bench.pointers.end() - LIST_PADDING, LIST_PADDING, bench.pointers[LIST_PADDING]);
  Put(part_list.data(), 0x4, bench.part_count);
  Put(part_list.data(), 0x8, bench.pointers.data() + LIST_PADDING);

  // The threads as the game's with the mod: the game has the CPUs with the largest level 3 cache (the player's CPU set
  // rule), then Keep Battle Core Free and Keep Render Core Free, both on by default, take a whole core each out of them
  // (battle_core.hpp PickCores and OnStepStart's two writes): the drawing thread alone on the render core, the workers on
  // the rest, the battle core empty. Measured on a 7950X3D: the game's loop takes 1.33 ms while the core's second CPU
  // sleeps and 1.95 ms as soon as anything is awake on it, a spinning worker of ours too.
  std::array<SYSTEM_CPU_SET_INFORMATION, battle_core::MAX_CPUS> cpu_sets = {};
  ULONG cpu_set_bytes = 0;
  std::vector<uint8_t> buffer(1 << 16);
  auto buffer_bytes = static_cast<DWORD>(buffer.size());
  if (GetSystemCpuSetInformation(cpu_sets.data(), sizeof(cpu_sets), &cpu_set_bytes, GetCurrentProcess(), 0) == FALSE
      || GetLogicalProcessorInformationEx(
             RelationCache, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data()), &buffer_bytes) == FALSE) {
    std::printf("FAIL: this machine's CPUs could not be read (error %lu)\n", GetLastError());
    return 1;
  }
  std::vector<battle_core::L3Cache> caches;
  for (size_t place = 0; place < buffer_bytes;) {
    const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + place);
    if (info->Cache.Level == 3) {
      caches.push_back({.logical_cpus = info->Cache.GroupMask.Mask, .bytes = info->Cache.CacheSize});
    }
    place += info->Size;
  }
  const battle_core::L3Cache largest = *std::ranges::max_element(caches, {}, &battle_core::L3Cache::bytes);
  const std::span machine = std::span(cpu_sets).first(cpu_set_bytes / sizeof(SYSTEM_CPU_SET_INFORMATION));
  std::vector<ULONG> allowed;
  for (const SYSTEM_CPU_SET_INFORMATION& entry : machine) {
    if (((largest.logical_cpus >> entry.CpuSet.LogicalProcessorIndex) & 1) != 0) {
      allowed.push_back(entry.CpuSet.Id);
    }
  }
  const battle_core::Picks picks = battle_core::PickCores(machine, allowed, caches, CORE_BATTLE | CORE_RENDER);
  if (picks.battle.state != CORE_ACTIVE || picks.render.state != CORE_ACTIVE
      || SetThreadSelectedCpuSets(GetCurrentThread(), picks.render.ids.data(), static_cast<ULONG>(picks.render.ids.size())) == FALSE
      || SetProcessDefaultCpuSets(GetCurrentProcess(), picks.keep.ids.data(), picks.keep.count) == FALSE) {
    std::printf("FAIL: the threads could not be placed as the game's (battle core %u, render core %u, error %lu)\n",
                picks.battle.state, picks.render.state, GetLastError());
    return 1;
  }
  const uint64_t render_core = (uint64_t{1} << picks.render.logical[0]) | (uint64_t{1} << picks.render.logical[1]);
  bench.drawing_thread = GetCurrentThreadId();
  // {the time the render core's two CPUs were in use, by anybody; the time that went by}, 100 ns.
  const auto query = reinterpret_cast<decltype(&NtQuerySystemInformation)>(
      GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
  const auto render_core_times = [&]() -> std::array<int64_t, 2> {
    std::array<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION, battle_core::MAX_CPUS> cpus = {};
    query(SystemProcessorPerformanceInformation, cpus.data(), sizeof(cpus), nullptr);
    std::array<int64_t, 2> times = {};
    for (const uint8_t cpu : picks.render.logical) {
      times[1] = cpus[cpu].KernelTime.QuadPart + cpus[cpu].UserTime.QuadPart;  // the kernel's holds the idle time
      times[0] += times[1] - cpus[cpu].IdleTime.QuadPart;
    }
    return times;
  };
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  const double tick_ms = 1000.0 / static_cast<double>(frequency.QuadPart);
  std::printf("  bench: %zu draws, %u parts, render core %#llx, level 3 cache %lu MB, %u starts of %u frames\n", draws.size(),
              bench.part_count, render_core, largest.bytes >> 20, starts, BENCH_FRAMES);
  for (const auto& [worst, colder, threads] : BENCH_BLOCKS) {
    for (uint32_t index = 0; index < bench.part_count; ++index) {
      // Every part a head: neighbours in the list never share their page.
      Put(const_cast<uint8_t*>(bench.pointers[LIST_PADDING + index]), 0x6c, worst ? index % 2 : pages[index]);
    }
    if (colder && bench.other.empty()) {
      auto* const combined = static_cast<uint8_t*>(
          VirtualAlloc(nullptr, bench.ring.size(), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | PAGE_WRITECOMBINE));
      if (combined == nullptr) {
        std::printf("FAIL: no write-combined memory (error %lu)\n", GetLastError());
        return 1;
      }
      bench.ring_memory = combined;
      bench.other.resize(COLDER_OTHER_MB << 20);
      SetReadsAhead(true, false);
      std::printf("  colder from here: %zu MB of other memory between, write-combined ring, prefetch at the loop's top\n",
                  COLDER_OTHER_MB);
    }
    const uint32_t frames = colder ? COLDER_FRAMES : BENCH_FRAMES;
    const uint32_t warm_up = colder ? COLDER_WARM_UP : BENCH_WARM_UP;
    std::array<std::vector<double>, ARM_COUNT> loops;
    std::array<std::vector<double>, ARM_COUNT> writes;
    std::array<std::vector<double>, ARM_COUNT> worker_sums;
    const uint64_t played_before = state.played;
    uint64_t drawing_cpus = 0;
    uint64_t worker_cpus = 0;
    double second_cpu_percent = 0;
    for (uint32_t start = 0; start < starts; ++start) {
      std::array<uint32_t, ARM_COUNT> order = {0, 1, 2, 3, 4};
      for (uint32_t place = ARM_COUNT - 1; place > 0; --place) {
        std::swap(order[place], order[random.Below(place + 1)]);
      }
      for (const uint32_t arm : order) {
        const bool hooked = arm == ARM_RUNS || arm == ARM_RUNS_SWEEP;
        std::memcpy(loop_entry, (hooked ? hooked_entry : game_entry).data(), game_entry.size());
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
        std::vector<double> loop;
        std::vector<double> write;
        std::vector<double> sum;
        const std::array<int64_t, 2> times_before = render_core_times();
        for (uint32_t frame = 0; frame < frames; ++frame) {
          const FrameTimes times = BenchFrame(workers, static_cast<Arm>(arm), threads, tick_ms);
          if (frame < warm_up) {
            bench.drawing_cpus.store(0);
            bench.worker_cpus.store(0);
            continue;
          }
          loop.push_back(times.loop);
          write.push_back(times.write);
          sum.push_back(times.workers);
        }
        const std::array<int64_t, 2> times_after = render_core_times();
        second_cpu_percent = std::max(second_cpu_percent, (100.0 * static_cast<double>(times_after[0] - times_before[0])
                                                           / static_cast<double>(times_after[1] - times_before[1]))
                                                              - 100.0);
        loops[arm].push_back(Median(loop));
        writes[arm].push_back(Median(write));
        worker_sums[arm].push_back(Median(sum));
        drawing_cpus |= bench.drawing_cpus.load();
        worker_cpus |= bench.worker_cpus.load();
      }
    }
    std::printf("  %s%s, %u threads (%llu chunks played)\n", (worst ? "every part a head" : "the traced list"),
                (colder ? ", colder" : ""), threads,
                state.played - played_before);
    std::printf("    arm                          main loop ms (min..max of the starts)  ns a part  write phase ms  threads ms\n");
    for (uint32_t arm = 0; arm < ARM_COUNT; ++arm) {
      const auto [low, high] = std::ranges::minmax(loops[arm]);
      const double loop = Median(loops[arm]);
      std::printf("    %-28s %6.3f (%.3f..%.3f)                  %6.2f     %6.3f          %6.3f\n", ARM_WORDS[arm], loop, low, high,
                  loop * 1e6 / bench.part_count, Median(writes[arm]), Median(worker_sums[arm]));
    }
    // CPU sets are a strong wish, no order: a run in which Windows moved a thread across says so and is none.
    std::printf("    placed: the drawing thread on %#llx, the workers on %#llx; its core's second CPU in use at most %.1f %% of a start\n",
                drawing_cpus, worker_cpus, second_cpu_percent);
    if ((drawing_cpus & ~render_core) != 0 || (worker_cpus & render_core) != 0) {
      std::printf("FAIL: the drawing thread's core was not its own\n");
      return 1;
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
  Expect(ROW_SOLDIER_RUNS == 25 && ROW_COUNT == 30 && std::wstring_view(ROW_INI_KEYS[ROW_SOLDIER_RUNS]) == L"SoldierRuns"
             && SITES[LABEL_SOLDIER_COLOUR_LOOP].address == COLOUR && SITES[LABEL_SOLDIER_DEPTH_LOOP].address == DEPTH
             && SOLDIER_RUNS_DEFAULT == 1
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
  // The block for the copies, as init takes it.
  constexpr size_t BLOCK_REQUEST = soldier_runs::COPY_BYTES + 63;
  const auto block = (reinterpret_cast<uintptr_t>(api.code_near_game(BLOCK_REQUEST)) + 63) & ~uintptr_t{63};
  state.code = reinterpret_cast<uint8_t*>(block);
  std::array<std::vector<uint8_t>, 2> loops;
  for (size_t loop = 0; loop < 2; ++loop) {
    const auto* code = reinterpret_cast<const uint8_t*>(LOOP_ADDRESSES[loop]);
    loops[loop].assign(code, code + LOOP_LENGTHS[loop]);
  }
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
  WriteJump(0x311c230, reinterpret_cast<void*>(&RecordSubmit));
  {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  }
  TestCopy(loops);
  ClearLines();
  TestReal(workers.get(), (argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 200000);
  TestLeave(workers.get());
  ClearLines();
  TestCheck(workers.get());
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
