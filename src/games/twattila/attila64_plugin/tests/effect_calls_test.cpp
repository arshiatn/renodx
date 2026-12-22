/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The effect update's two calls (effect_calls.hpp) and the type call's hook (hooks.hpp EffectTypeEntry) on the game's
// own code: its walk, its per-type update, its effect update, its piece of the parallel form, its particle maker and its
// add all run as mapped from its file. Made up are the effects (their emitters make a fixed number of particles, each
// a function of the emitter and its count of updates), the threads that take the pieces, the upload that reads the rows,
// and the loader's two guards, written from their documented behaviour: one lock around the game's add, and a shared or
// an exclusive one around each effect's update.
// - The add: many threads at once, with room for all, for some and for none: every row whole and once, each thread's in
//   its order, the count never past the room, nothing behind it. Two adds that are wrong have to be caught.
// - The type: which types go to all cores, by size and by each thing that has an effect update alone; a mode that
//   changes while a walk runs; a walk on another thread; the test key's second line.
// - The same particles: one effect after the other, all types on all cores with the loader's lock (the row as it was),
//   and by type with ours: the same rows and the same effects behind every walk, whatever the order.
// - The particles' random numbers (effect_random.hpp, whose own test is effect_random_test), where they need the walk: the
//   emitters that the game's own constructor makes behind one walk and behind the next start far apart.
// - The plugin DLL's own init and start on the mapped game, by variant; the random numbers there too: which word the game's
//   draw of three takes, on two threads.
// effect_calls_test.exe [<the game's Linux executable> [rounds | dll <the plugin DLL> <variant>]]; exit code = failures.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <random>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../effect_random.hpp"
#include "../hooks.hpp"
#include "../patcher.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;

constexpr uint32_t THREADS = 14;
constexpr uint32_t ROOM = 65536;      // the game's own
constexpr uint32_t ROWS_BEHIND = 64;  // checked for a write past the room
constexpr uint32_t OTHER_BITS = CORE_BATTLE | CORE_RENDER | CORE_STEP | CORE_SPLIT;
constexpr uint32_t AUTOMATIC_BITS = CORE_EFFECTS | CORE_EFFECTS_AUTO;
constexpr float WALK_TIME = 12.5f;

// The game's code that runs, and what the cases put in its way.
constexpr uintptr_t GAME_WALK = 0x32fbf60;
constexpr uintptr_t GAME_FORK = 0x3530fd0;
constexpr uintptr_t GAME_PIECE = 0x35314b0;
constexpr uintptr_t GAME_EFFECTS_ON = 0x52610e2;  // a bool the per-type update asks first
constexpr size_t TABLE_UPLOAD = 0x20;             // the pipeline's table: the walk's last call
constexpr size_t TABLE_ADD = 0x40;
constexpr size_t EMITTER_UPDATE = 0x20;  // an emitter's table
using MakerFn = void(ATTILA64_GAME_CALL*)(uint8_t* emitter, uintptr_t unused, const float* size, const float* position,
                                          const float* velocity, uint32_t frame, float life, float age) noexcept;
const auto make_particle = reinterpret_cast<MakerFn>(uintptr_t{0x349ab50});

using Row = std::array<uint32_t, effect_calls::ROW_BYTES / sizeof(uint32_t)>;

// The threads of the parallel form. They stand at one line before each job, so that they really run at once.
struct Team {
  std::vector<std::jthread> workers;
  std::atomic<uint32_t> round = 0;
  std::atomic<uint32_t> running = 0;
  std::atomic<uint32_t> not_at_line = 0;
  uint32_t threads = 0;
  const std::function<void(uint32_t)>* job = nullptr;  // null: the end

  void Take(uint32_t thread) {
    if (thread >= threads) return;
    not_at_line.fetch_sub(1);
    while (not_at_line.load() != 0) {
      SwitchToThread();
    }
    (*job)(thread);
  }
  void Start() {
    for (uint32_t thread = 1; thread < THREADS; ++thread) {
      workers.emplace_back([this, thread] {
        for (uint32_t seen = 0;; ++seen) {
          round.wait(seen);
          if (job == nullptr) return;
          Take(thread);
          if (running.fetch_sub(1) == 1) {
            running.notify_all();
          }
        }
      });
    }
  }
  void Run(uint32_t count, const std::function<void(uint32_t)>* next) {
    job = next;
    threads = count;
    not_at_line = count;
    running = THREADS - 1;
    round.fetch_add(1);
    round.notify_all();
    if (next == nullptr) return;
    Take(0);
    for (uint32_t left = running.load(); left != 0; left = running.load()) {
      running.wait(left);
    }
  }
};
Team team;
std::atomic<uint64_t> run_started = 0;  // GetTickCount64 at a case's start; 0: none runs

// The pipeline with its buffer for new particles, one for all cases.
struct Pipeline {
  std::array<uint8_t, 0x60> pipeline = {};
  std::array<uint8_t, 0x40> buffer = {};
  std::vector<Row> rows = std::vector<Row>(ROOM + ROWS_BEHIND);

  Pipeline() {
    At<uintptr_t>(pipeline.data(), 0) = effect_calls::PIPELINE_TABLE;
    At<uint8_t*>(pipeline.data(), effect_calls::PIPELINE_BUFFER) = buffer.data();
    At<Row*>(buffer.data(), effect_calls::BUFFER_ROWS) = rows.data();
    Empty(ROOM);
  }
  void Empty(uint32_t room) {
    At<uint32_t>(buffer.data(), effect_calls::BUFFER_SIZE) = room;
    Count() = 0;
    Row untouched = {};
    untouched.fill(0xffffffff);  // not a number
    std::ranges::fill(rows, untouched);
  }
  uint32_t& Count() { return At<uint32_t>(buffer.data(), effect_calls::BUFFER_COUNT); }
  [[nodiscard]] bool NothingBehind(uint32_t room) const {
    return std::ranges::all_of(std::span(rows).subspan(room, ROWS_BEHIND), [](const Row& row) {
      return std::ranges::all_of(row, [](uint32_t value) { return value == 0xffffffff; });
    });
  }
};
Pipeline pipeline;

// The loader's guard in front of the game's add: one lock of the whole process.
effect_calls::AddFn game_add = nullptr;  // the loader's way on to the game's 16 bytes
std::mutex add_lock;
bool add_lock_on = true;
std::atomic<uint64_t> game_adds = 0;
ATTILA64_GAME_CALL bool GuardedAdd(uint8_t* node, const uint8_t* particle) noexcept {
  game_adds.fetch_add(1, std::memory_order_relaxed);
  std::unique_lock lock(add_lock, std::defer_lock);
  if (add_lock_on) {
    lock.lock();
  }
  return game_add(node, particle);
}
// A wrong add: it counts first and asks for room after.
ATTILA64_GAME_CALL bool CountFirst(uint8_t* /*node*/, const uint8_t* particle) noexcept {
  const uint32_t place = std::atomic_ref(pipeline.Count()).fetch_add(1);
  if (place >= At<uint32_t>(pipeline.buffer.data(), effect_calls::BUFFER_SIZE)) return false;
  std::memcpy(&pipeline.rows[place], particle + effect_calls::PARTICLE_ROW, sizeof(Row));
  return true;
}

// The addresses our two near jumps go to, as the plugin's init writes them.
std::array<uintptr_t*, 2> jump_targets = {};
void PatchCall(const effect_calls::Call& call, uintptr_t function, uintptr_t** target) {
  auto* jump = static_cast<uint8_t*>(FakeCodeNearGame(effect_calls::JUMP_BLOCK_BYTES));
  std::ranges::copy(effect_calls::JUMP, jump);
  *target = reinterpret_cast<uintptr_t*>(jump + effect_calls::JUMP.size());
  std::memcpy(*target, &function, sizeof(function));
  At<int32_t>(reinterpret_cast<uint8_t*>(uintptr_t{call.site.address}), 0) =
      static_cast<int32_t>(reinterpret_cast<intptr_t>(jump) - intptr_t{call.site.address} - intptr_t{call.site.length});
}

// ---- The add.

float NumberOf(uint32_t number) { return static_cast<float>(number); }
// Particle `number` of emitter `id` by the game's maker: every number of its row but two tells which one it is.
void Make(uint8_t* emitter, uint32_t id, uint32_t number) {
  const float size = NumberOf(number % 1013);
  const std::array<float, 3> position = {NumberOf(id), NumberOf(number & 0xfff), NumberOf(number >> 12)};
  const std::array<float, 3> velocity = {NumberOf((id * 7) + (number & 0xfff)), NumberOf((number >> 12) + 3),
                                         NumberOf(number % 9973)};
  make_particle(emitter, 0, &size, position.data(), velocity.data(), 5, NumberOf(number % 777), 2.f);
}
[[nodiscard]] Row RowOf(uint32_t id, uint32_t number) {
  return std::bit_cast<Row>(std::array<float, 12>{
      NumberOf(id), NumberOf(number % 1013), 5.f, 0.f, NumberOf(id), NumberOf(number & 0xfff), NumberOf(number >> 12),
      NumberOf(number % 777), NumberOf((id * 7) + (number & 0xfff)), NumberOf((number >> 12) + 3), NumberOf(number % 9973), 2.f});
}

// What every emitter's maker reads: a scale of 1, and a description without events and sounds.
struct Description {
  std::array<uint8_t, 0x440> description = {};
  std::array<uint8_t, 0x100> control = {};
  std::array<uint8_t, 0x100> instance = {};
  Description() {
    At<uint8_t*>(control.data(), effect_calls::CONTROL_DESCRIPTION) = description.data();
    At<float>(instance.data(), 0x44) = 1.f;
  }
};
Description plain_description;
constexpr size_t EMITTER_BYTES = 0x140;
// An emitter's own numbers of the cases, behind the game's.
constexpr size_t EMITTER_UPDATES = 0x130;
constexpr size_t EMITTER_LAST_UPDATE = 0x134;
void FillEmitter(uint8_t* emitter, uintptr_t table, uint32_t id, uint8_t* node, Description* description) {
  At<uintptr_t>(emitter, 0) = table;
  At<uint8_t*>(emitter, 0x10) = description->instance.data();
  At<uint8_t*>(emitter, effect_calls::EMITTER_CONTROL) = description->control.data();
  At<uint8_t*>(emitter, 0xe8) = node;
  At<uint32_t>(emitter, 0xf0) = id;
}

struct AddCase {
  uint32_t threads;
  uint32_t each;
  uint32_t room;
};
// One run of a case; empty when all is right, else the first thing that is not.
const char* RunAdds(const AddCase& add_case) {
  static std::array<std::array<uint8_t, EMITTER_BYTES>, THREADS> emitters = {};
  static std::array<uint8_t, 0x240> node = {};
  At<uint8_t*>(node.data(), effect_calls::NODE_PIPELINE) = pipeline.pipeline.data();
  for (uint32_t thread = 0; thread < THREADS; ++thread) {
    FillEmitter(emitters[thread].data(), effect_calls::PLAIN_EMITTER_TABLE, thread, node.data(), &plain_description);
  }
  pipeline.Empty(add_case.room);
  game_adds = 0;
  const std::function<void(uint32_t)> fill = [&](uint32_t thread) {
    for (uint32_t number = 0; number < add_case.each; ++number) {
      Make(emitters[thread].data(), thread, number);
    }
  };
  run_started = GetTickCount64();
  team.Run(add_case.threads, &fill);
  run_started = 0;
  const uint32_t rows = std::min(add_case.threads * add_case.each, add_case.room);
  if (pipeline.Count() != rows) return "the count is not what was asked for or the room";
  if (!pipeline.NothingBehind(add_case.room)) return "a row behind the room";
  std::array<uint32_t, THREADS> next = {};  // each thread's lowest number that may still come
  for (const Row& row : std::span(pipeline.rows).first(rows)) {
    const auto values = std::bit_cast<std::array<float, 12>>(row);
    // A row nobody wrote is not a number.
    if (!(values[0] >= 0.f && values[0] < NumberOf(add_case.threads))) return "a row nobody wrote";
    const auto thread = static_cast<uint32_t>(values[0]);
    const uint32_t number = static_cast<uint32_t>(values[5]) + (static_cast<uint32_t>(values[6]) << 12);
    if (row != RowOf(thread, number)) return "a row of two particles";
    if (number < next[thread]) return "a row twice, or a thread's rows out of order";
    // With room for all, none is left out.
    if (rows == add_case.threads * add_case.each && number != next[thread]) return "a row lost";
    next[thread] = number + 1;
  }
  return nullptr;
}

std::atomic<uint32_t> other_adds = 0;
ATTILA64_GAME_CALL bool OtherAdd(uint8_t* own, const uint8_t* /*particle*/) noexcept {
  other_adds.fetch_add((own == pipeline.pipeline.data()) ? 1 : 0);
  return true;
}

void TestAdds(uint32_t rounds) {
  constexpr std::array<AddCase, 13> CASES = {{{14, 2000, ROOM},
                                              {14, 4681, ROOM},
                                              {14, 4682, ROOM},
                                              {14, 20000, ROOM},
                                              {14, 300, 4200},
                                              {14, 300, 4199},
                                              {14, 300, 4201},
                                              {14, 500, 1},
                                              {14, 500, 0},
                                              {7, 9000, 16384},
                                              {2, 30000, ROOM},
                                              {1, 5000, ROOM},
                                              {1, 70000, ROOM}}};
  const auto expect_case = [](const AddCase& add_case, const char* wrong, const char* way) {
    if (wrong != nullptr) {
      std::printf("  %s, %u threads x %u, room %u: %s\n", way, add_case.threads, add_case.each, add_case.room, wrong);
    }
    Expect(wrong == nullptr, "add: every row whole and once, in the room");
  };
  for (const bool without_lock : {false, true}) {
    effect_calls::add_without_lock = without_lock;
    for (const AddCase& add_case : CASES) {
      for (uint32_t round = 0; round < (without_lock ? rounds : 2); ++round) {
        expect_case(add_case, RunAdds(add_case), (without_lock ? "ours" : "the game's under the loader's lock"));
        Expect(game_adds == (without_lock ? 0 : uint64_t{add_case.threads} * add_case.each),
               "add: ours for every particle, or the game's for every one with the key off");
      }
    }
  }
  // What it answers: the maker does not ask, the game's own add tells.
  std::array<uint8_t, effect_calls::PARTICLE_ROW + sizeof(Row)> particle = {};
  std::array<uint8_t, 0x240> node = {};
  At<uint8_t*>(node.data(), effect_calls::NODE_PIPELINE) = pipeline.pipeline.data();
  for (const bool without_lock : {false, true}) {
    effect_calls::add_without_lock = without_lock;
    pipeline.Empty(1);
    Expect(effect_calls::AddParticle(node.data(), particle.data()) && !effect_calls::AddParticle(node.data(), particle.data())
               && pipeline.Count() == 1 && pipeline.rows[0] == Row{} && pipeline.NothingBehind(1),
           "add: true with room, false without");
    pipeline.Empty(4);
    At<Row*>(pipeline.buffer.data(), effect_calls::BUFFER_ROWS) = nullptr;
    Expect(!effect_calls::AddParticle(node.data(), particle.data()) && pipeline.Count() == 1, "add: a buffer without memory");
    At<Row*>(pipeline.buffer.data(), effect_calls::BUFFER_ROWS) = pipeline.rows.data();
  }
  {
    // The next battle's pipeline has a buffer of its own: its particles go there, whatever came before.
    std::array<uint8_t, 0x40> next_buffer = {};
    std::array<Row, 2> next_rows = {};
    At<uint32_t>(next_buffer.data(), effect_calls::BUFFER_SIZE) = 2;
    At<Row*>(next_buffer.data(), effect_calls::BUFFER_ROWS) = next_rows.data();
    At<uint8_t*>(pipeline.pipeline.data(), effect_calls::PIPELINE_BUFFER) = next_buffer.data();
    pipeline.Empty(4);
    effect_calls::add_without_lock = true;
    Expect(effect_calls::AddParticle(node.data(), particle.data()) && pipeline.Count() == 0
               && At<uint32_t>(next_buffer.data(), effect_calls::BUFFER_COUNT) == 1,
           "add: each buffer its own particles");
    At<uint8_t*>(pipeline.pipeline.data(), effect_calls::PIPELINE_BUFFER) = pipeline.buffer.data();
  }
  // Another pipeline's add was not read: its table decides.
  std::array<uint8_t, TABLE_ADD + sizeof(void*)> other_table = {};
  At<effect_calls::AddFn>(other_table.data(), TABLE_ADD) = &OtherAdd;
  At<uint8_t*>(pipeline.pipeline.data(), 0) = other_table.data();
  RunAdds({14, 100, ROOM});
  At<uintptr_t>(pipeline.pipeline.data(), 0) = effect_calls::PIPELINE_TABLE;
  Expect(other_adds == 1400 && game_adds == 1400 && pipeline.Count() == 0, "add: another pipeline's goes the game's way");

  // The controls: the checks above see an add that counts past the room, and the game's own without a lock.
  *jump_targets[0] = reinterpret_cast<uintptr_t>(&CountFirst);
  Expect(RunAdds({14, 20000, ROOM}) != nullptr, "add: control, a count past the room is seen");
  *jump_targets[0] = reinterpret_cast<uintptr_t>(&effect_calls::AddParticle);
  effect_calls::add_without_lock = false;
  add_lock_on = false;
  bool seen = false;
  for (uint32_t round = 0; round < 200 && !seen; ++round) {
    seen = RunAdds({14, 4000, ROOM}) != nullptr;
  }
  add_lock_on = true;
  Expect(seen, "add: control, the game's own add without a lock loses rows");
}

// ---- The types.

// What has an effect update alone, each by itself; the last one by an emitter that is not the first.
enum AloneBy : uint8_t {
  ALONE_NOT,
  ALONE_FOLLOWED,
  ALONE_FOLLOWER,
  ALONE_EMITTER,
  ALONE_NO_CONTROL,
  ALONE_NO_DESCRIPTION,
  ALONE_EVENT,
  ALONE_FIRST_SOUND,
  ALONE_SECOND_SOUND,
  ALONE_SECOND_EMITTER,
  ALONE_COUNT,
};
struct TypeShape {
  uint32_t effects = 0;
  AloneBy alone = ALONE_NOT;
  // Of a type that is not alone: these of its effects are followed ones, [first, end).
  std::pair<uint32_t, uint32_t> followed = {0, 0};
  bool operator==(const TypeShape&) const = default;
};

constexpr size_t EFFECT_ALONE = 0x100;  // a bool of the cases: what the loader's guard would find
std::array<uintptr_t, 8> other_emitter_table = {};
std::vector<uint8_t*> forked;               // the types the game handed to its threads, in order
std::atomic<uint32_t> wrong_arguments = 0;  // updates of an effect with another time, wind or camera than the walk's
std::vector<Row> uploaded;                  // the last walk's new particles, as the upload found them
uint32_t uploads = 0;
uint32_t room = ROOM;
std::atomic<uint32_t>* wanted = nullptr;  // the plugin's core_wanted
uint32_t change_at_emitter = 0;           // this emitter's update stores `change_to` in it; 0: none
uint32_t change_to = 0;
const uint8_t* walking_node = nullptr;

struct Key {
  uint32_t length;
  const char* bytes;
};
constexpr Key EMPTY_KEY = {5, "empty"};
constexpr Key DELETED_KEY = {4, "dead"};
ATTILA64_GAME_CALL void CopyString(Key* to, const Key* from) noexcept { *to = *from; }
ATTILA64_GAME_CALL void Nothing() noexcept {}

// The emitters' update: a fixed number of particles for the emitter and its count of updates.
ATTILA64_GAME_CALL void UpdateEmitter(uint8_t* emitter, uint32_t /*kind*/, const uint8_t* wind, const uint8_t* camera,
                                      float time, float /*height*/) noexcept {
  if (time != WALK_TIME || wind != walking_node + 0xe0 || camera != walking_node + 0xf8) {
    wrong_arguments.fetch_add(1);
  }
  const uint32_t id = At<uint32_t>(emitter, 0xf0);
  uint32_t& updates = At<uint32_t>(emitter, EMITTER_UPDATES);
  if (id == change_at_emitter) {
    wanted->store(change_to);
  }
  auto* control = At<uint8_t*>(emitter, effect_calls::EMITTER_CONTROL);
  if (control != nullptr && At<const void*>(control, effect_calls::CONTROL_DESCRIPTION) != nullptr) {
    for (uint32_t particle = 0; particle < (((id * 2654435761u) ^ (updates * 40503u)) >> 13) % 5; ++particle) {
      Make(emitter, id, (updates * 8) + particle);
    }
  }
  ++updates;
  if (updates == At<uint32_t>(emitter, EMITTER_LAST_UPDATE)) {
    At<uint8_t>(emitter, 0x74) = 1;
  }
}
ATTILA64_GAME_CALL void Upload(uint8_t* own, const float* /*camera*/, const float* /*box*/) noexcept {
  ++uploads;
  uploaded.assign(pipeline.rows.begin(), pipeline.rows.begin() + std::min(pipeline.Count(), ROOM));
  Expect(own == pipeline.pipeline.data() && pipeline.Count() <= room && pipeline.NothingBehind(room), "walk: the rows stay in the room");
  pipeline.Empty(room);
}

// A piece of the parallel form: the effects [begin, end) of the walk's four values.
struct Piece {
  std::array<uint8_t, 0x30> unused = {};
  uint32_t begin = 0;
  uint32_t end = 0;
  uint64_t between = 0;
  void* const* walk = nullptr;
};
static_assert(offsetof(Piece, begin) == 0x30 && offsetof(Piece, walk) == 0x40);
using PieceFn = int(ATTILA64_GAME_CALL*)(Piece* piece) noexcept;
PieceFn game_piece = nullptr;  // the loader's way on to the game's
std::shared_mutex effect_gate;
// The loader's guard of a piece: an effect that touches more than itself holds the lock for its whole update.
ATTILA64_GAME_CALL int GuardedPiece(Piece* piece) noexcept {
  for (uint32_t index = piece->begin; index < piece->end; ++index) {
    auto* effect = At<uint8_t*>(At<uint8_t*>(static_cast<uint8_t*>(piece->walk[0]), 8), size_t{index} * 16);
    Piece one = {.begin = index, .end = index + 1, .walk = piece->walk};
    if (At<bool>(effect, EFFECT_ALONE)) {
      const std::unique_lock lock(effect_gate);
      game_piece(&one);
    } else {
      // As the loader's: held for the look at the effect, not for its update.
      { const std::shared_lock lock(effect_gate); }
      game_piece(&one);
    }
  }
  return 0;
}
// The game's fork and join: the calling thread takes pieces too.
struct Range {
  uint32_t begin;
  uint32_t end;
  uint64_t grain;
};
ATTILA64_GAME_CALL void Fork(void* /*threads*/, const Range* range, void* const* walk) noexcept {
  forked.push_back(static_cast<uint8_t*>(walk[0]) - (effect_calls::TYPE_EFFECTS - sizeof(void*)));
  std::atomic<uint32_t> next = range->begin;
  const std::function<void(uint32_t)> take = [&](uint32_t /*thread*/) {
    constexpr uint32_t GRAIN = 3;
    for (uint32_t begin = next.fetch_add(GRAIN); begin < range->end; begin = next.fetch_add(GRAIN)) {
      Piece piece = {.begin = begin, .end = std::min(begin + GRAIN, range->end), .walk = walk};
      reinterpret_cast<PieceFn>(GAME_PIECE)(&piece);
    }
  };
  team.Run(THREADS, &take);
}

// The scene's camera, as the walk asks for it.
struct Camera {
  void** own_table = table.data();  // first: what the game reads the table through
  std::array<void*, 32> table = {};
};
Camera camera;
ATTILA64_GAME_CALL void* CameraOf(void* /*scene*/) noexcept { return &camera; }
ATTILA64_GAME_CALL void CameraVector(float* out, void* /*own*/) noexcept { std::fill_n(out, 3, 1.f); }

struct World {
  std::vector<std::unique_ptr<uint8_t[]>> memory;
  std::vector<TypeShape> shapes;
  std::vector<uint8_t*> types;  // one per shape, in the order the walk visits them
  uint8_t* node = nullptr;

  uint8_t* Take(size_t bytes) { return memory.emplace_back(std::make_unique<uint8_t[]>(bytes)).get(); }

  World(std::span<const TypeShape> all, uint32_t seed) : shapes(all.begin(), all.end()) {
    std::mt19937 random(seed);
    node = Take(0x240);
    // Every third slot is one the walk passes over: never used, given up with a dead pointer, or without a type.
    const auto slot_count = static_cast<uint32_t>(((shapes.size() * 3) / 2) + 1);
    uint8_t* slots = Take(size_t{slot_count} * EFFECT_SLOT_BYTES);
    for (uint32_t slot = 0; slot < slot_count; ++slot) {
      uint8_t* at = slots + (size_t{slot} * EFFECT_SLOT_BYTES);
      const uint32_t kind = ((slot % 3 == 2) ? random() % 3 : 3);
      At<Key>(at, 0) = ((kind == 0) ? EMPTY_KEY : ((kind == 1) ? DELETED_KEY : Key{4, "fire"}));
      At<uintptr_t>(at, EFFECT_SLOT_VALUE) = ((kind < 2) ? 0xdead0000 : 0);
      if (kind == 3 && types.size() < shapes.size()) {
        types.push_back(AddType(static_cast<uint32_t>(types.size()), &random));
        At<uint8_t*>(at, EFFECT_SLOT_VALUE) = types.back();
      }
    }
    for (const size_t table : {EFFECT_TABLE_SLOTS, size_t{0x180}}) {  // the second one, of another kind, stays empty
      At<uint8_t*>(node, table) = slots;
      At<uint32_t>(node, table + 8) = ((table == EFFECT_TABLE_SLOTS) ? slot_count : 0);
      At<Key>(node, table + 0x10) = EMPTY_KEY;
      At<Key>(node, table + 0x20) = DELETED_KEY;
    }
    static std::array<void*, 16> scene_table = [] {
      std::array<void*, 16> table = {};
      table[0x58 / 8] = reinterpret_cast<void*>(&CameraOf);
      return table;
    }();
    static void* scene = scene_table.data();
    At<void*>(node, 0x50) = &scene;
    At<uint8_t*>(node, effect_calls::NODE_PIPELINE) = pipeline.pipeline.data();
  }

  uint8_t* AddType(uint32_t index, std::mt19937* random) {
    const TypeShape& shape = shapes[index];
    uint8_t* type = Take(0x40);
    uint8_t* list = Take(size_t{16} * std::max(1u, shape.effects));
    At<uint32_t>(type, EFFECT_TYPE_COUNT) = shape.effects;
    At<uint8_t*>(type, effect_calls::TYPE_EFFECTS) = list;
    // The description every effect of the type shares.
    auto* description = reinterpret_cast<Description*>(Take(sizeof(Description)));
    new (description) Description;
    if (shape.alone == ALONE_NO_DESCRIPTION) {
      At<void*>(description->control.data(), effect_calls::CONTROL_DESCRIPTION) = nullptr;
    }
    for (const auto& [alone, link] : std::array<std::pair<AloneBy, size_t>, 3>{
             {{ALONE_EVENT, 0x40c}, {ALONE_FIRST_SOUND, 0x380}, {ALONE_SECOND_SOUND, 0x398}}}) {
      At<uint32_t>(description->description.data(), link) = ((shape.alone == alone) ? 1 : 0);
    }
    uint8_t* settings = Take(0x80);
    At<uint8_t*>(settings, 0x10) = settings + 0x40;  // no wind, no drift
    for (uint32_t effect_index = 0; effect_index < shape.effects; ++effect_index) {
      uint8_t* effect = Take(0x110);
      At<uint8_t*>(list, size_t{16} * effect_index) = effect;
      At<uint8_t*>(effect, 0x60) = settings;
      At<uint8_t>(effect, 8) = 1;
      At<uint8_t>(effect, 0x89) = 1;  // it goes once every emitter of it is done
      const bool followed = (effect_index >= shape.followed.first && effect_index < shape.followed.second);
      At<bool>(effect, EFFECT_ALONE) = (shape.alone != ALONE_NOT || followed);
      if (followed) {
        At<uint8_t*>(effect, 0x10 + ((effect_index % 2) * 8)) = effect;
      }
      if (shape.alone == ALONE_FOLLOWED || shape.alone == ALONE_FOLLOWER) {
        At<uint8_t*>(effect, ((shape.alone == ALONE_FOLLOWED) ? 0x10 : 0x18)) = effect;
      }
      const uint32_t emitters = ((shape.alone == ALONE_SECOND_EMITTER) ? 2 : 1 + ((*random)() % 2));
      uint8_t* emitter_list = Take(size_t{8} * emitters);
      At<uint32_t>(effect, effect_calls::EFFECT_EMITTER_COUNT) = emitters;
      At<uint8_t*>(effect, effect_calls::EFFECT_EMITTERS) = emitter_list;
      for (uint32_t emitter_index = 0; emitter_index < emitters; ++emitter_index) {
        uint8_t* emitter = Take(EMITTER_BYTES);
        At<uint8_t*>(emitter_list, size_t{8} * emitter_index) = emitter;
        const bool other = (shape.alone == ALONE_EMITTER || (shape.alone == ALONE_SECOND_EMITTER && emitter_index == 1));
        // Below 2^24 / 7: every number of its rows is exact.
        FillEmitter(emitter, (other ? reinterpret_cast<uintptr_t>(other_emitter_table.data()) : effect_calls::PLAIN_EMITTER_TABLE),
                    ((index + 1) << 13) + (effect_index * 2) + emitter_index, node, description);
        At<uint32_t>(emitter, EMITTER_LAST_UPDATE) = 1 + ((*random)() % 12);
        if (shape.alone == ALONE_NO_CONTROL) {
          At<void*>(emitter, effect_calls::EMITTER_CONTROL) = nullptr;
        }
      }
    }
    return type;
  }

  // Everything a walk leaves behind: each type's effects in their order, each emitter's updates and the longest life the
  // maker saw.
  [[nodiscard]] std::vector<uint32_t> State() const {
    std::vector<uint32_t> state;
    for (uint8_t* type : types) {
      state.push_back(At<uint32_t>(type, EFFECT_TYPE_COUNT));
      for (uint32_t index = 0; index < At<uint32_t>(type, EFFECT_TYPE_COUNT); ++index) {
        auto* effect = At<uint8_t*>(At<uint8_t*>(type, effect_calls::TYPE_EFFECTS), size_t{16} * index);
        state.push_back(At<uint8_t>(effect, 0x8a));
        for (uint32_t emitter = 0; emitter < At<uint32_t>(effect, effect_calls::EFFECT_EMITTER_COUNT); ++emitter) {
          auto* own = At<uint8_t*>(At<uint8_t*>(effect, effect_calls::EFFECT_EMITTERS), size_t{8} * emitter);
          state.insert(state.end(), {At<uint32_t>(own, 0xf0), At<uint32_t>(own, EMITTER_UPDATES), At<uint32_t>(own, 0xf4)});
        }
      }
    }
    return state;
  }
};

void(ATTILA64_GAME_CALL* walk_entry)(uint8_t* node, float first_float, float second_float) = &EffectWalkEntry;
// One walk; false when the game's walk did not run once, or an effect got another walk's values.
bool Walk(const World& world) {
  forked.clear();
  uploads = 0;
  wrong_arguments = 0;
  walking_node = world.node;
  run_started = GetTickCount64();
  walk_entry(world.node, WALK_TIME, 0.25f);
  run_started = 0;
  return uploads == 1 && wrong_arguments == 0;
}

// ---- The random numbers.

uint32_t& GameWord() { return *reinterpret_cast<uint32_t*>(effect_random::GAME_WORD); }
// Where a new emitter's own numbers start, by the game's constructor (each kind of emitter has these lines in its own).
uint32_t NewEmitterStart() {
  alignas(16) std::array<uint8_t, 0x200> emitter = {};
  alignas(16) std::array<uint8_t, 0x80> controller = {};
  alignas(16) std::array<uint8_t, 0x20> group = {};
  At<void*>(controller.data(), 0x60) = group.data();
  reinterpret_cast<void(ATTILA64_GAME_CALL*)(uint8_t*, uint8_t*, void*) noexcept>(uintptr_t{0x3498810})(emitter.data(), controller.data(),
                                                                                                       nullptr);
  return At<uint32_t>(emitter.data(), 0xd8);
}
// Up to 300 new emitters behind each of many walks. `own`: each walk on blocks of its own; else one start after the other.
void TestEmitterStarts(bool own) {
  const World world({}, 3);
  std::mt19937 random(9);
  const uint32_t before = GameWord();
  std::vector<std::pair<uint32_t, uint32_t>> starts;  // the steps from `before`, the walk
  bool walked = true;
  for (uint32_t walk = 0; walk < 300; ++walk) {
    walked = walked && Walk(world);
    for (uint32_t emitters = ((walk % 3 == 0) ? 1 : random() % 300); emitters != 0; --emitters) {
      starts.emplace_back(effect_random::StepsBetween(before, NewEmitterStart()), walk);
    }
  }
  Expect(walked, "emitters: the walks run");
  if (own) {
    std::ranges::sort(starts);
    uint32_t nearest = starts.front().first - starts.back().first;  // all the way round
    for (size_t index = 1; index < starts.size(); ++index) {
      if (starts[index].second != starts[index - 1].second) {
        nearest = std::min(nearest, starts[index].first - starts[index - 1].first);
      }
    }
    std::printf("  %zu new emitters: two walks' start at least %u steps apart\n", starts.size(), nearest);
    Expect(nearest >= effect_random::BLOCK_NUMBERS + 1, "emitters: two with a walk between them start at least 4,097 steps apart");
  } else {
    bool in_a_row = true;
    for (size_t index = 0; index < starts.size(); ++index) {
      in_a_row = in_a_row && starts[index].first == index;
    }
    Expect(in_a_row, "emitters: with the numbers off no walk moves the game's word");
  }
}

// Whether `next` holds the three numbers behind `first`'s.
bool Follows(const std::array<float, 3>& first, const std::array<float, 3>& next) {
  for (uint32_t low = 0; low < 65536; ++low) {
    uint32_t word = (static_cast<uint32_t>((first[0] * effect_random::NUMBER_RANGE) + 0.5f) << 16) | low;
    bool same = true;
    for (const float number : {first[1], first[2], next[0], next[1], next[2]}) {
      word = effect_random::StrideOf(1).From(word);
      same = same && static_cast<float>(word >> 16) / effect_random::NUMBER_RANGE == number;
    }
    if (same) return true;
  }
  return false;
}

// Whether most of eight effects, evenly over the type's list, are alone.
bool MostlyAlone(uint8_t* type) {
  const uint32_t effects = At<uint32_t>(type, EFFECT_TYPE_COUNT);
  const uint32_t asked = std::min(effects, 8u);
  uint32_t alone = 0;
  for (uint32_t number = 0; number < asked; ++number) {
    alone += (At<bool>(At<uint8_t*>(At<uint8_t*>(type, effect_calls::TYPE_EFFECTS), size_t{number * effects / asked} * 16), EFFECT_ALONE) ? 1 : 0);
  }
  return alone * 2 > asked;
}
// The types that go to all cores: `limit` 0 = all of them, as with the game's flag set.
std::vector<uint8_t*> ToAllCores(const World& world, uint32_t limit) {
  std::vector<uint8_t*> types;
  for (size_t index = 0; index < world.types.size(); ++index) {
    if (limit == 0 || (At<uint32_t>(world.types[index], EFFECT_TYPE_COUNT) >= limit && !MostlyAlone(world.types[index]))) {
      types.push_back(world.types[index]);
    }
  }
  return types;
}

uint8_t& Flag() { return *reinterpret_cast<uint8_t*>(EFFECT_FLAG); }
// A fresh start of the game with the hook in; `limit`: the key's.
void Start(uint32_t bits, uint32_t limit) {
  effect_walk = {.type_limit = limit};
  effect_walk_thread = 0;
  effect_thread_logged = false;
  effects_offered = true;
  wanted->store(OTHER_BITS | bits);
  room = ROOM;
  pipeline.Empty(room);
  Flag() = 0;
  log_lines.clear();
}

void TestChoice() {
  std::vector<TypeShape> shapes;
  for (const uint32_t effects : {0u, 1u, 2u, 127u, 128u, 129u, 400u}) {
    for (uint32_t alone = ALONE_NOT; alone < ALONE_COUNT; ++alone) {
      shapes.push_back({.effects = effects, .alone = static_cast<AloneBy>(alone)});
    }
  }
  std::ranges::shuffle(shapes, std::mt19937(7));
  Start(0, 0);
  Walk(World({}, 1));  // the walk hook's first call's line is out
  for (const uint32_t limit : {128u, 2u, 129u, 1000000u}) {
    const World world(shapes, 1);
    Start(AUTOMATIC_BITS, limit);
    const std::vector<uint8_t*> expected = ToAllCores(world, limit);
    Expect(Walk(world) && forked == expected, "types: each by its size and what most of its effects are, in the walk's order");
    Expect(Flag() == effect_walk.stored && Logged("parallel effects: first effect type on all cores (") == !expected.empty()
               && log_lines.size() == (expected.empty() ? 0 : 1),
           "types: the flag is the last store, one line");
    const std::vector<uint8_t*> later = ToAllCores(world, limit);  // the walk took effects that ended out
    Expect(Walk(world) && forked == later && log_lines.size() == (expected.empty() ? 0 : 1), "types: each walk decides again");
  }
  // Some effects of a type followed: one of them does not keep the others off the cores, more than half do. The first
  // walk's answers by hand.
  struct Mixed {
    uint32_t effects;
    std::pair<uint32_t, uint32_t> followed;
    bool on_all_cores;
  };
  constexpr std::array<Mixed, 14> MIXED = {{{400, {0, 1}, true}, {400, {399, 400}, true}, {400, {0, 200}, true}, {400, {200, 400}, true},
                                            {400, {0, 201}, false}, {400, {1, 400}, false}, {400, {0, 400}, false}, {128, {0, 64}, true},
                                            {128, {0, 65}, false}, {129, {0, 65}, false}, {1500, {0, 750}, true}, {1500, {0, 751}, false},
                                            {2, {0, 1}, true}, {2, {0, 2}, false}}};
  for (const Mixed& mixed : MIXED) {
    const World world(std::array<TypeShape, 1>{{{.effects = mixed.effects, .followed = mixed.followed}}}, 4);
    Start(AUTOMATIC_BITS, 2);
    Expect(Walk(world) && forked.empty() != mixed.on_all_cores, "types: what most effects are decides, not one of them");
  }
  // A node without a type.
  Start(AUTOMATIC_BITS, 128);
  Expect(Walk(World({}, 1)) && forked.empty() && Flag() == 0, "types: a node without a type");
  // Off and On are what they were; Automatic with the key 0 is the rule per node.
  for (const auto& [bits, limit] : std::array<std::pair<uint32_t, uint32_t>, 3>{{{0, 128}, {CORE_EFFECTS, 128}, {AUTOMATIC_BITS, 0}}}) {
    const World world(shapes, 1);
    Start(bits, limit);
    const std::vector<uint8_t*> expected = ((bits == CORE_EFFECTS) ? ToAllCores(world, 0) : std::vector<uint8_t*>{});
    Expect(Walk(world) && forked == expected && !effect_walk.by_type && !Logged("first effect type"),
           "types: Off, On and the rule per node do not ask a type");
  }
  Start(AUTOMATIC_BITS, 0);
  effect_walk.auto_on = 256;
  effect_walk.auto_off = 256;
  const World world(shapes, 1);
  const std::vector<uint8_t*> all = ToAllCores(world, 0);
  Expect(Walk(world) && forked == all, "types: the rule per node takes all or none");
}

// The player's switch in the middle of a walk: this walk ends as it began, the next one is the new mode's.
void TestModeChange() {
  constexpr std::array<TypeShape, 6> SHAPES = {
      {{.effects = 200}, {.effects = 40}, {.effects = 300}, {.effects = 150, .alone = ALONE_EVENT}, {.effects = 128}, {.effects = 1}}};
  constexpr std::array<uint32_t, 3> MODES = {0, AUTOMATIC_BITS, CORE_EFFECTS};
  const auto expected = [](const World& world, uint32_t bits) {
    return ((bits == 0) ? std::vector<uint8_t*>{} : ToAllCores(world, ((bits == CORE_EFFECTS) ? 0 : 128)));
  };
  for (const uint32_t from : MODES) {
    for (const uint32_t to : MODES) {
      for (uint32_t at_type = 0; at_type < SHAPES.size(); ++at_type) {
        const World world(SHAPES, 5);
        Start(from, 128);
        const std::vector<uint8_t*> first = expected(world, from);
        change_at_emitter = (at_type + 1) << 13;
        change_to = OTHER_BITS | to;
        const bool walked = Walk(world);
        change_at_emitter = 0;
        Expect(walked && wanted->load() == (OTHER_BITS | to) && forked == first, "change: the walk that runs ends as it began");
        const std::vector<uint8_t*> second = expected(world, to);
        Expect(Walk(world) && forked == second, "change: the next walk is the new mode's");
        if (to == 0) {
          Expect(Flag() == 0, "change: Off leaves the loader's value");
        }
      }
    }
  }
}

void TestOtherThread() {
  constexpr std::array<TypeShape, 3> SHAPES = {{{.effects = 200}, {.effects = 3}, {.effects = 500}}};
  for (const uint8_t flag : {uint8_t{0}, uint8_t{1}}) {
    const World world(SHAPES, 9);
    Start(AUTOMATIC_BITS, 128);
    Expect(Walk(world) && effect_walk.by_type, "other thread: the first walk's is the walks' thread");
    const uint8_t stored = effect_walk.stored;
    Flag() = flag;
    const std::vector<uint8_t*> expected = ((flag != 0) ? ToAllCores(world, 0) : std::vector<uint8_t*>{});
    bool walked = false;
    std::thread([&] { walked = Walk(world); }).join();
    Expect(walked && forked == expected && Flag() == flag && effect_walk.stored == stored,
           "other thread: a walk there is the game's alone, by the flag as it stands");
  }
}

// The test key's numbers and its second line, on all three modes.
void TestTimes() {
  constexpr std::array<TypeShape, 6> SHAPES = {
      {{.effects = 200}, {.effects = 1}, {.effects = 40}, {.effects = 150, .alone = ALONE_FIRST_SOUND}, {}, {.effects = 128}}};
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  struct Case {
    const char* mode;
    uint32_t bits;
    uint32_t limit;
    uint32_t types;  // on all cores, and their effects
    uint32_t effects;
  };
  for (const auto& [mode, bits, limit, types, effects] :
       std::array<Case, 4>{{{"Off", 0, 128, 0, 0}, {"Automatic", AUTOMATIC_BITS, 128, 2, 328}, {"Automatic", AUTOMATIC_BITS, 0, 0, 0}, {"On", CORE_EFFECTS, 128, 5, 519}}}) {
    const World world(SHAPES, 3);
    Start(bits, limit);
    effect_times::state = {.on = true};
    const effect_times::NodeTimes& times = effect_times::state.nodes[0];
    Expect(Walk(world) && times.walks == 1 && times.types.on_all_cores == types && times.types.on_all_cores_effects == effects
               && times.types.new_particles == uploaded.size() && times.types.new_particles_highest == uploaded.size()
               && times.types.room == ROOM && times.timed[1] == ((types != 0) ? 1 : 0) && times.timed[0] == ((types != 0) ? 0 : 1),
           "times: a walk's types, particles and side");
    const World same(SHAPES, 3);
    effect_times::state.nodes[0].node = same.node;
    effect_times::state.nodes[0].line_start -= effect_times::LINE_SECONDS * frequency.QuadPart;
    const auto particles = static_cast<uint32_t>(uploaded.size());
    std::array<char, 400> line = {};
    std::snprintf(line.data(), line.size(),
                  " s, a walk: 4.0 types with 2 or more effects, 3.0 with 128 or more, 150 effects in types that update one at a "
                  "time; %u.0 types on all cores with %u effects; new particles %u, highest %u, room 65536",
                  types, effects, particles, particles);
    // The span's length in between: 5 s and what this PC took for the two walks.
    Expect(Walk(same) && log_lines.back().starts_with(std::string("renodx_attila64: effects types: ") + mode + ", node 0, 5.")
               && log_lines.back().ends_with(line.data()),
           "times: the types' line");
  }
  effect_times::state = {};
}

// ---- The same particles.

struct Way {
  const char* name;
  uint32_t bits;
  uint32_t limit;
  bool without_lock;
};
constexpr std::array<Way, 6> WAYS = {{{"one effect after the other", 0, 128, false},
                                      {"On, the loader's lock (as it was)", CORE_EFFECTS, 128, false},
                                      {"On, our add", CORE_EFFECTS, 128, true},
                                      {"by type, the loader's lock", AUTOMATIC_BITS, 128, false},
                                      {"by type, our add", AUTOMATIC_BITS, 128, true},
                                      {"by type from 2, our add", AUTOMATIC_BITS, 2, true}}};
struct Frames {
  std::vector<std::vector<Row>> rows;
  std::vector<std::vector<uint32_t>> states;
};
constexpr uint32_t FRAMES = 6;
// `frames` walks of a fresh world, the rows in an order that does not depend on the threads.
Frames RunFrames(std::span<const TypeShape> shapes, uint32_t seed) {
  const World world(shapes, seed);
  Frames frames;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    Expect(Walk(world), "same: the walk runs once");
    std::ranges::sort(uploaded);
    frames.rows.push_back(uploaded);
    frames.states.push_back(world.State());
  }
  return frames;
}
std::vector<TypeShape> RandomShapes(std::mt19937* random) {
  constexpr std::array<uint32_t, 12> SIZES = {0, 1, 2, 3, 20, 60, 127, 128, 129, 200, 500, 1500};
  std::vector<TypeShape> shapes(4 + ((*random)() % 24));
  uint32_t effects = 0;
  for (TypeShape& shape : shapes) {
    shape.effects = SIZES[(*random)() % SIZES.size()];
    shape.alone = (((*random)() % 4 == 0) ? static_cast<AloneBy>((*random)() % ALONE_COUNT) : ALONE_NOT);
    if (shape.alone == ALONE_NOT && (*random)() % 3 == 0) {
      shape.followed = {(*random)() % 1500, (*random)() % 1500};
    }
    if ((effects += shape.effects) > 8000) {
      shape.effects = 5;  // at most 4 particles an emitter, 2 emitters an effect: below the room
    }
  }
  return shapes;
}
void TestSameParticles(uint32_t rounds) {
  std::mt19937 random(1222);
  uint64_t rows = 0;
  for (uint32_t round = 0; round < rounds; ++round) {
    const std::vector<TypeShape> shapes = RandomShapes(&random);
    Frames one_thread;
    for (const Way& way : WAYS) {
      Start(way.bits, way.limit);
      effect_calls::add_without_lock = way.without_lock;
      game_adds = 0;
      Frames frames = RunFrames(shapes, round);
      if (&way == &WAYS.front()) {
        for (const std::vector<Row>& frame : frames.rows) {
          rows += frame.size();
          Expect(frame.size() < ROOM && std::ranges::adjacent_find(frame) == frame.end(), "same: every particle has a row of its own");
        }
        one_thread = std::move(frames);
        continue;
      }
      const bool same = frames.rows == one_thread.rows && frames.states == one_thread.states;
      if (!same) {
        std::printf("  round %u: %s\n", round, way.name);
      }
      Expect(same, "same: the same rows and the same effects after every walk");
      Expect((game_adds == 0) == way.without_lock || one_thread.rows == std::vector<std::vector<Row>>(FRAMES),
             "same: every add went one way");
    }
    // With room for some only, whichever come first are in, on every way: the room full, each row one of the frame's,
    // none twice, and the effects as before.
    if (one_thread.rows[0].size() < 2) continue;
    for (const Way& way : WAYS) {
      Start(way.bits, way.limit);
      effect_calls::add_without_lock = way.without_lock;
      room = static_cast<uint32_t>(one_thread.rows[0].size() / 2);
      pipeline.Empty(room);
      const World world(shapes, round);
      Expect(Walk(world), "same: the walk runs once");
      std::ranges::sort(uploaded);
      Expect(uploaded.size() == room && std::ranges::adjacent_find(uploaded) == uploaded.end()
                 && std::ranges::includes(one_thread.rows[0], uploaded) && world.State() == one_thread.states[0],
             "same: with half the room, the room full of the frame's rows");
    }
  }
  std::printf("  same particles: %u rounds of %zu ways and %u walks, %llu rows a way\n", rounds, WAYS.size(), FRAMES, rows);
}

// ---- The code and the sites.

void TestCode(const LoaderApi& api) {
  for (const auto& [call, function] : std::array<std::pair<const effect_calls::Call*, uintptr_t>, 2>{
           {{&effect_calls::ADD_CALL, effect_calls::GAME_ADD}, {&effect_calls::TYPE_CALL, effect_calls::GAME_TYPE_UPDATE}}}) {
    auto* site = reinterpret_cast<uint8_t*>(uintptr_t{call->site.address});
    Expect(CheckSite(call->site, FOREIGN).refusal == REFUSAL_NONE && site[-1] == 0xe8
               && call->site.address + call->site.length + intptr_t{At<int32_t>(site, 0)} == static_cast<intptr_t>(function),
           "code: the site is the rel32 of the game's call");
    Expect(battle_step::CheckCodeRanges(call->ranges, call->words, call->code_line, api), "code: the game's file passes");
    for (const battle_step::CodeRange& range : call->ranges) {
      Expect(range.address + range.length <= call->site.address || range.address >= call->site.address + call->site.length,
             "code: a range leaves the site out");
      for (const uint32_t offset : {0u, range.length / 2, range.length - 1}) {
        auto* byte = reinterpret_cast<uint8_t*>(uintptr_t{range.address} + offset);
        *byte ^= 1;
        Expect(!battle_step::CheckCodeRanges(call->ranges, call->words, call->code_line, api), "code: a changed byte is seen");
        *byte ^= 1;
      }
    }
    for (const battle_step::TableWord& word : call->words) {
      auto* byte = reinterpret_cast<uint8_t*>(uintptr_t{word.address});
      *byte ^= 1;
      Expect(!battle_step::CheckCodeRanges(call->ranges, call->words, call->code_line, api), "code: a changed table word is seen");
      *byte ^= 1;
    }
  }
}

// The built DLL on the mapped game, one start of the game per run of this exe. What each variant does:
struct Variant {
  std::wstring_view name;
  int add_key = -1;  // -1: no key
  int limit_key = -1;
  int times_key = 0;
  int numbers_key = -1;
  bool row_off = false;
  uint32_t flip_before_init = 0;  // a byte of the game that is not the game's any more
  uint32_t flip_before_start = 0;
  bool add_in = true;  // after init our jump is in the call
  bool type_in = true;
  bool numbers_in = true;                      // with the add in: all five sites of the random numbers
  bool add_on = true;                          // after the start
  bool numbers_on = true;                      // with the add on: each thread its own
  uint32_t limit = EFFECT_TYPE_LIMIT_DEFAULT;  // 0: the rule per node
  std::string_view line;                       // a line of its own
};
constexpr uint32_t ADD_SITE = effect_calls::ADD_CALL.site.address;
constexpr uint32_t TYPE_SITE = effect_calls::TYPE_CALL.site.address;
constexpr std::array<Variant, 32> VARIANTS = {{
    {.name = L"on"},
    {.name = L"keys-on", .add_key = 1, .limit_key = 128},
    {.name = L"keys-0", .add_key = 0, .limit_key = 0, .add_in = false, .type_in = false, .add_on = false, .limit = 0, .line = "effect calls: effect type: off (EffectKindLimit 0)"},
    {.name = L"add-0", .add_key = 0, .add_in = false, .add_on = false, .line = "effect calls: particle add: off (ParticleAddWithoutLock 0)"},
    {.name = L"limit-0", .limit_key = 0, .type_in = false, .limit = 0, .line = "effect calls: effect type: off (EffectKindLimit 0)"},
    {.name = L"limit-0-times", .limit_key = 0, .times_key = 1, .limit = 0, .line = "effect calls: effect type: site 0x32fc34b: applied, jump "},
    {.name = L"limit-2", .limit_key = 2, .limit = 2, .line = "effect calls: effect type: on (all cores from 2 effects)"},
    {.name = L"limit-most", .limit_key = 1000000, .limit = 1000000, .line = "effect type: on (all cores from 1000000 effects)"},
    {.name = L"limit-1", .limit_key = 1, .line = "effect calls: effect type: on (all cores from 128 effects)"},
    {.name = L"limit-past", .limit_key = 1000001, .line = "EffectKindLimit=1000001 is not 0 to 1000000 (128 is used)"},
    {.name = L"limit-minus", .limit_key = -5, .line = "EffectKindLimit=-5 is not 0 to 1000000 (128 is used)"},
    {.name = L"add-minus", .add_key = -5},
    {.name = L"row-off", .row_off = true, .add_in = false, .type_in = false, .add_on = false, .limit = 0},
    {.name = L"add-foreign", .flip_before_init = ADD_SITE + 1, .add_in = false, .add_on = false, .line = "effect calls: particle add: not used ("},
    {.name = L"add-window", .flip_before_init = ADD_SITE - 12, .add_in = false, .add_on = false, .line = "effect calls: particle add: not used ("},
    {.name = L"add-code", .flip_before_init = 0x34e1e45, .add_in = false, .add_on = false, .line = "effect calls: particle add: game code differs (0x34e1e40+0x4a)"},
    {.name = L"add-reader", .flip_before_init = 0x34e1870, .add_in = false, .add_on = false, .line = "effect calls: particle add: game code differs (0x34e1866+0x18)"},
    {.name = L"add-word", .flip_before_init = 0x3c64230, .add_in = false, .add_on = false, .line = "effect calls: particle add: game code differs (0x3c64230+0x8)"},
    {.name = L"type-foreign", .flip_before_init = TYPE_SITE + 1, .type_in = false, .limit = 0, .line = "effect calls: effect type: not used ("},
    {.name = L"type-code", .flip_before_init = 0x34ad1f0, .type_in = false, .limit = 0, .line = "effect calls: effect type: game code differs (0x34ad1e5+0x208)"},
    {.name = L"add-late", .flip_before_start = ADD_SITE - 0x50, .add_on = false, .line = "effect calls: particle add: game code differs (0x349ab50+0x10b)"},
    {.name = L"type-late", .flip_before_start = 0x34b34b0, .limit = 0, .line = "effect calls: effect type: game code differs (0x34b34ad+0xf8)"},
    {.name = L"sites-late", .add_on = false, .limit = 0, .line = "effect calls: particle add: off (site changed after we patched it)"},
    {.name = L"numbers-0", .numbers_key = 0, .numbers_in = false, .line = "effect calls: particle numbers: off (ParticleNumbers 0)"},
    {.name = L"numbers-minus", .numbers_key = -5},
    {.name = L"numbers-foreign", .flip_before_init = 0x349b9c9, .numbers_in = false, .line = "effect calls: particle numbers: not used ("},
    {.name = L"numbers-code", .flip_before_init = 0x349b8a0, .numbers_in = false, .line = "effect calls: particle numbers: game code differs (0x349b890+0x84)"},
    {.name = L"numbers-late", .flip_before_start = 0x32fe740, .numbers_on = false, .line = "effect calls: particle numbers: game code differs (0x32fe735+0x62)"},
    {.name = L"numbers-site-late", .flip_before_start = 0x349bae2, .numbers_on = false, .line = "effect calls: particle numbers: off (site changed after we patched it)"},
    {.name = L"numbers-late-last", .flip_before_start = 0x349baea, .numbers_on = false, .line = "effect calls: particle numbers: game code differs (0x349bae6+0xc)"},
    {.name = L"numbers-site-late-first", .flip_before_start = 0x32fe731, .numbers_on = false, .line = "effect calls: particle numbers: off (site changed after we patched it)"},
    {.name = L"numbers-walk-late", .flip_before_start = GAME_WALK + 1, .numbers_on = false, .line = "effect calls: particle numbers: off (site changed after we patched it)"},
}};

int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view name) {
  const auto found = std::ranges::find(VARIANTS, name, &Variant::name);
  if (found == VARIANTS.end()) {
    std::printf("FAIL: no such variant\n");
    return 1;
  }
  const Variant& variant = *found;
  const auto flip = [](uint32_t address) {
    if (address != 0) {
      *reinterpret_cast<uint8_t*>(uintptr_t{address}) ^= 1;
    }
  };
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  const std::wstring ini = std::wstring(exe.data()).substr(0, std::wstring_view(exe.data()).rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini.c_str());
  const auto key = [&](const wchar_t* section, const wchar_t* key_name, int value) {
    if (value != -1) {
      WritePrivateProfileStringW(section, key_name, std::to_wstring(value).c_str(), ini.c_str());
    }
  };
  key(INI_VALUES_SECTION, INI_PARTICLE_ADD, variant.add_key);
  key(INI_VALUES_SECTION, INI_EFFECT_TYPE_LIMIT, variant.limit_key);
  key(INI_SECTION, INI_EFFECTS_TIMES, ((variant.times_key == 0) ? -1 : variant.times_key));
  key(INI_SECTION, INI_PARTICLE_NUMBERS, variant.numbers_key);
  key(INI_SECTION, L"ParallelEffects", (variant.row_off ? 0 : -1));
  const auto game_call = [](const effect_calls::Call& call) {
    return std::memcmp(reinterpret_cast<const void*>(uintptr_t{call.site.address}), call.site.window.data() + SITE_MARGIN, call.site.length)
           == 0;
  };
  // The numbers' five sites hold what the game's file has there, all or none; and the game's draw of three on its word.
  const auto numbers_game = [] {
    return std::ranges::count_if(effect_random::PATCHES, [](const effect_random::Patch& patch) {
      return std::memcmp(reinterpret_cast<const void*>(uintptr_t{patch.site.address}), patch.site.window.data() + SITE_MARGIN,
                         patch.site.length)
             == 0;
    });
  };
  const auto draw_three = [] {
    std::array<float, 3> numbers = {-1.f, -1.f, -1.f};
    reinterpret_cast<float*(ATTILA64_GAME_CALL*)(float*) noexcept>(uintptr_t{0x32fe730})(numbers.data());
    return numbers;
  };
  const auto draws_on_game_word = [&] {
    GameWord() = effect_random::GAME_START;
    const std::array<float, 3> numbers = draw_three();
    const uint32_t steps = effect_random::StepsBetween(effect_random::GAME_START, GameWord());
    Expect(std::ranges::all_of(numbers, [](float number) { return number >= 0.f && number <= 1.f; }) && (steps == 0 || steps == 3),
           "DLL: a draw of three numbers from 0 to 1");
    return steps == 3;
  };
  WriteTweakObjects();
  flip(variant.flip_before_init);
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  const int status = plugin.init(&api);
  flip(variant.flip_before_init);
  DeleteFileW(ini.c_str());
  wanted = &plugin.block->core_wanted;
  Expect(status == 0 && ((plugin.block->rows_applied & RowBit(ROW_PARALLEL_EFFECTS)) == 0) == variant.row_off, "DLL: init, the row");
  Expect(game_call(effect_calls::ADD_CALL) != variant.add_in && game_call(effect_calls::TYPE_CALL) != variant.type_in,
         "DLL: our jump is in each call that takes it");
  Expect(Logged("effect calls: particle add: site 0x349ac5c: applied, jump ") == variant.add_in
             && Logged("effect calls: effect type: site 0x32fc34b: applied, jump ") == variant.type_in
             && Logged("effect calls") != variant.row_off && !Logged("particle add: on") && !Logged("effect type: on"),
         "DLL: init's lines");

  const bool numbers_in = variant.add_in && variant.numbers_in;
  const bool numbers_on = numbers_in && variant.add_on && variant.numbers_on;
  Expect(numbers_game() == (numbers_in ? 0 : static_cast<ptrdiff_t>(effect_random::PATCHES.size()))
             && Logged("effect calls: particle numbers: 5 sites applied") == numbers_in
             && Logged("particle numbers") == variant.add_in,
         "DLL: the numbers' five sites are ours, or all the game's");
  Expect(draws_on_game_word(), "DLL: before the game's start the draws are on the game's word");

  // Before the game's start both pass everything on.
  std::mt19937 random(12);
  std::vector<TypeShape> shapes = RandomShapes(&random);
  shapes.push_back({.effects = 700});
  shapes.push_back({.effects = 300, .alone = ALONE_SECOND_SOUND});
  walk_entry = reinterpret_cast<EffectWalkFn>(GAME_WALK);
  wanted->store(OTHER_BITS | AUTOMATIC_BITS);
  Flag() = 0;
  game_adds = 0;
  const Frames before = RunFrames(shapes, 77);
  uint64_t rows = 0;
  for (const std::vector<Row>& frame : before.rows) {
    rows += frame.size();
  }
  Expect(forked.empty() && game_adds == rows && rows != 0, "DLL: before the game's start each call is the game's");

  flip(variant.flip_before_start);
  if (variant.name == L"sites-late") {
    // Somebody else's call in both places: here the game's own again.
    for (const effect_calls::Call* call : {&effect_calls::ADD_CALL, &effect_calls::TYPE_CALL}) {
      std::memcpy(reinterpret_cast<void*>(uintptr_t{call->site.address}), call->site.window.data() + SITE_MARGIN, call->site.length);
    }
  }
  std::vector<std::string> start_lines;
  for (uint32_t start = 0; start < 2; ++start) {
    plugin.game_started(&api);
    if (start == 0) {
      flip(variant.flip_before_start);
      start_lines = log_lines;
    }
    Expect(LoggedCount("effect calls: particle add: on (no lock)") == (variant.add_on ? 1u : 0u)
               && LoggedCount("effect calls: effect type: on (all cores from ") == ((variant.limit != 0) ? 1u : 0u),
           "DLL: the start's lines, once however often the game says it has started");
  }
  Expect(variant.line.empty() || Logged(std::string(variant.line).c_str()), "DLL: the variant's line");
  Expect(LoggedCount("effect calls: particle numbers: on (each thread its own)") == (numbers_on ? 1u : 0u)
             && draws_on_game_word() != numbers_on,
         "DLL: from the start each thread draws on its own word");
  // Another thread draws between two draws of this one.
  const std::array<float, 3> first = draw_three();
  std::array<float, 3> other = {};
  std::jthread([&] { other = draw_three(); }).join();
  const std::array<float, 3> second = draw_three();
  Expect(Follows(first, second) == numbers_on && Follows(first, other) != numbers_on,
         "DLL: two threads' draws are two rows of numbers, or one on the game's word");
  TestEmitterStarts(numbers_on);

  // Automatic, Off and On on the shipped hooks, against the walks before the start.
  for (const uint32_t bits : {AUTOMATIC_BITS, 0u, CORE_EFFECTS}) {
    wanted->store(OTHER_BITS | bits);
    game_adds = 0;
    const Frames after = RunFrames(shapes, 77);
    Expect(after.rows == before.rows && after.states == before.states, "DLL: the same particles and the same effects");
    Expect(game_adds == (variant.add_on ? 0 : rows), "DLL: every add goes one way");
    const World world(shapes, 77);
    const bool all = bits == CORE_EFFECTS && !variant.row_off;
    const bool none = bits == 0 || variant.row_off || (bits == AUTOMATIC_BITS && variant.limit == 0);
    const std::vector<uint8_t*> expected = (none ? std::vector<uint8_t*>{} : ToAllCores(world, (all ? 0 : variant.limit)));
    Expect(Walk(world) && forked == expected, "DLL: the types on all cores");
  }
  // The DLL stays, whoever lets go of it: our jumps go into it.
  HMODULE dll = GetModuleHandleW(L"renodx_attila64.dll");
  for (int turn = 0; turn < 4; ++turn) {
    FreeLibrary(dll);
  }
  wanted->store(OTHER_BITS | AUTOMATIC_BITS);
  Expect(dll != nullptr && GetModuleHandleW(L"renodx_attila64.dll") == dll && Walk(World(shapes, 77)), "DLL: it cannot be unloaded");
  for (const std::string& line : log_lines) {
    if (line.find("effect") != std::string::npos) std::printf("  %s\n", line.c_str());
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
  if (argc < 2) {
    std::printf("SKIPPED: effect_calls_test needs the game's Linux executable\n");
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
  // A hang of a run is a failure.
  std::thread([] {
    for (;;) {
      Sleep(500);
      const uint64_t started = run_started.load();
      if (started == 0 || GetTickCount64() - started <= 120000) continue;
      std::printf("FAIL: a run did not end in 120 s\n");
      ExitProcess(124);
    }
  }).detach();

  const bool with_dll = argc > 4 && std::wstring_view(argv[2]) == L"dll";
  if (!with_dll) {
    TestCode(api);
  }
  // What the walk and the update call on their way.
  WriteJump(0x512fb0, reinterpret_cast<void*>(&CopyString));
  for (const uintptr_t skipped : {uintptr_t{0x512d00}, uintptr_t{0x32fca40}, uintptr_t{0x302b930}, uintptr_t{0x3061e60}}) {
    WriteJump(skipped, reinterpret_cast<void*>(&Nothing));
  }
  WriteJump(GAME_FORK, reinterpret_cast<void*>(&Fork));
  At<bool>(reinterpret_cast<uint8_t*>(GAME_EFFECTS_ON), 0) = true;
  At<void*>(reinterpret_cast<uint8_t*>(effect_calls::PIPELINE_TABLE), TABLE_UPLOAD) = reinterpret_cast<void*>(&Upload);
  At<void*>(reinterpret_cast<uint8_t*>(effect_calls::PLAIN_EMITTER_TABLE), EMITTER_UPDATE) = reinterpret_cast<void*>(&UpdateEmitter);
  other_emitter_table[EMITTER_UPDATE / 8] = reinterpret_cast<uintptr_t>(&UpdateEmitter);
  camera.table[0x80 / 8] = reinterpret_cast<void*>(&CameraVector);
  camera.table[0xd0 / 8] = reinterpret_cast<void*>(&CameraVector);
  // The loader's guards; the three of its pools are only there (no effect of the cases uses those).
  for (const uintptr_t entry : EFFECT_GUARD_ENTRIES) {
    const auto* code = reinterpret_cast<const uint8_t*>(entry);
    if (entry == effect_calls::GAME_ADD) {
      game_add = reinterpret_cast<effect_calls::AddFn>(FakeHook(entry, code, 7, reinterpret_cast<void*>(&GuardedAdd)));
    } else if (entry == GAME_PIECE) {
      game_piece = reinterpret_cast<PieceFn>(FakeHook(entry, code, 5, reinterpret_cast<void*>(&GuardedPiece)));
    } else {
      FakeHook(entry, code, 5, reinterpret_cast<void*>(&Nothing));
    }
  }
  Expect(game_add != nullptr && game_piece != nullptr, "the loader's guards are in");
  if (failures != 0) return failures;
  team.Start();

  if (with_dll) {
    TestDll(api, argv[3], argv[4]);
  } else {
    PatchCall(effect_calls::ADD_CALL, reinterpret_cast<uintptr_t>(&effect_calls::AddParticle), &jump_targets[0]);
    PatchCall(effect_calls::TYPE_CALL, reinterpret_cast<uintptr_t>(&EffectTypeEntry), &jump_targets[1]);
    originals[LABEL_EFFECT_WALK_ENTRY] = reinterpret_cast<void*>(GAME_WALK);
    wanted = &block.core_wanted;
    const uint32_t rounds = ((argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 60);
    TestAdds(rounds);
    effect_calls::add_without_lock = true;
    TestChoice();
    TestModeChange();
    TestOtherThread();
    TestEmitterStarts(false);
    effect_random::own_numbers = true;
    TestEmitterStarts(true);
    effect_random::own_numbers = false;
    TestTimes();
    TestSameParticles(rounds);
    std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  }
  team.Run(0, nullptr);
  return failures;
}
