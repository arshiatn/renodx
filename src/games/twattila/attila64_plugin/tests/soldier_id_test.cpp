/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldier identity row without a game (soldier_id.hpp, d_motion.md 3.2): its two hooks and the hand-over in the
// view draw's hook as shipped, around a stand-in for the game's parallel loop: 10,000 soldiers on 16 threads, 600
// frames, each submit written as the game's is (the record's frame and place, then the adds of its instances).
//
// Bars, written before the first run (d_motion.md 8, T-ID and T-KEY):
// - every key found names its own soldier and its own part: 0 wrong; keys found >= 99.9 % of models and of sprites, and
//   the ones not found are exactly the ones the plugin counted; a soldier the game draws as models, or not at all, has
//   no sprite's key;
// - without the rigid parts' test arm every skinned instance and every sprite names the soldier and the part the scene
//   gave it, and no rigid part has a key of its own;
// - a movement is the place the stand-in drew in the frame before minus the place it draws now, bit for bit, for each
//   soldier drawn in both by the same object, and "not known" for each other one: 100 %, the game's forced pose among
//   them (the record written before the display's loop, after it, or both), a teleport and a recycled index;
// - the hand-over comes before the frame's first view of any kind is drawn; a submit behind it reads "not known";
// - every call reaches the game's functions with its arguments, and the hooks change no byte of the game's memory nor
//   a register of the rigid model add; its rigid parts are keyed like the skinned ones (a crew's two of one mesh are
//   parts 0 and 1), but for a class that changes the rows, a part outside a submit and the parts' group out;
// - the key on the CPU is the key in the shader: 100 % of 100,000 rows, -0 and denormals among them (on the graphics card).
// Controls, each must fail: the index shifted by one; the part counted per add; a table read without its stamp; the
// movement read from the game's record (the form before this round); a hand-over that waits for the main view.
// soldier_id_test.exe; exit code = failures. `-log` keeps the test arm's file (for the log's checker). `-bench` times the
// two hooks, the rigid part site's stub and a battle's mix of 47,000 soldiers instead (a quiet PC; no gate).

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../../../../../test/tw_device.hpp"
#include "../hooks.hpp"
#include "fake_loader.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace twattila::attila64_plugin::test {
namespace {

constexpr uint32_t SOLDIERS = 10000;
constexpr uint32_t THREADS = 16;
constexpr uint32_t FRAMES = 600;
constexpr float FRAME_SECONDS = 1.f / 30.f;

// What the two submits are handed beside the soldier: only passed on.
constexpr uintptr_t SUBMIT_HANDLE = 0x1234;
constexpr std::array<float, 3> SUBMIT_FIRST = {1.f, 2.f, 3.f};
constexpr std::array<float, 3> SUBMIT_SECOND = {4.f, 5.f, 6.f};
constexpr uintptr_t SUBMIT_FLAG = 0xdeadbeef00000001;  // the whole stack slot
const void* const ADD_PARAMS = reinterpret_cast<const void*>(0xfeedface00000007);
constexpr uintptr_t ADD_FLAG = 0xdeadbeef00000101;  // the whole stack slot

// The game's objects as far as the hooks and the stand-ins read them.
struct Game {
  std::vector<uint8_t> display = std::vector<uint8_t>(0x500);
  std::vector<uint8_t> records = std::vector<uint8_t>(size_t{SOLDIERS} * soldier_id::RECORD_BYTES);
  std::vector<uint32_t> soldiers = std::vector<uint32_t>(SOLDIERS);  // a soldier's object: here its own number
  uint32_t time = 0;  // the battle's frame, for places and levels of detail

  Game() {
    const uint8_t* array = records.data();
    std::memcpy(display.data() + soldier_id::DISPLAY_RECORDS, &array, sizeof(array));
    for (uint32_t index = 0; index < SOLDIERS; ++index) {
      soldiers[index] = index;
      Construct(index);
    }
  }
  [[nodiscard]] uint8_t* Record(uint32_t index) {
    return records.data() + (size_t{index} * soldier_id::RECORD_BYTES);
  }
  // A record as the soldier's constructor leaves it: never drawn (0xffffffff), at place 0.
  void Construct(uint32_t index) {
    std::fill_n(Record(index), soldier_id::RECORD_BYTES, uint8_t{0});
    std::fill_n(Record(index) + soldier_id::RECORD_DRAWN_FRAME, 4, uint8_t{0xff});
  }
  // The game's forced pose: the record's counter (the one its next submit sees) and place, outside the submit.
  void ForcePose(uint32_t index, const std::array<float, 3>& place) {
    const uint32_t counter = Counter();
    std::memcpy(Record(index) + soldier_id::RECORD_DRAWN_FRAME, &counter, sizeof(counter));
    std::memcpy(Record(index) + soldier_id::RECORD_PLACE, place.data(), sizeof(place));
  }
  [[nodiscard]] uint32_t Counter() const {
    uint32_t counter = 0;
    std::memcpy(&counter, display.data() + soldier_id::DISPLAY_FRAME, sizeof(counter));
    return counter;
  }
  void SetCounter(uint32_t counter) {
    std::memcpy(display.data() + soldier_id::DISPLAY_FRAME, &counter, sizeof(counter));
  }
};
Game game;

uint32_t Mixed(uint32_t value) { return SoldierKeyMix((value * 0x9e3779b9u) + 0x7f4a7c15u); }

// A soldier's place at a time: a crowd 0.4 m apart, each on its own straight way at 0-12 m/s.
std::array<float, 3> PlaceOf(uint32_t soldier, uint32_t time) {
  const float speed = static_cast<float>(Mixed(soldier) % 121u) * 0.1f;
  const float heading = static_cast<float>(Mixed(soldier ^ 0x5a5au) % 6283u) * 0.001f;
  const float way = speed * FRAME_SECONDS * static_cast<float>(time);
  return {-320.f + (static_cast<float>(soldier % 100u) * 0.4f) + (std::cos(heading) * way),
          12.f + (static_cast<float>(soldier % 7u) * 0.05f),
          410.f + (static_cast<float>(soldier / 100u) * 0.4f) + (std::sin(heading) * way)};
}
// One soldier in 50 is out of view in a frame: no submit.
bool DrawnAt(uint32_t soldier, uint32_t time) { return Mixed((soldier * 4099u) + time) % 50u != 0; }
// Where the submit poses a soldier (a case may put another way in).
std::array<float, 3> (*pose)(uint32_t soldier, uint32_t time) = &PlaceOf;

// What the stand-in drew for a soldier, by its index: in its last frame and in the one before that (the test's truth).
struct Drawn {
  uint32_t time = 0xffffffff;
  std::array<float, 3> place = {};
  const void* object = nullptr;
};
struct History {
  Drawn now;
  Drawn before;
};
std::vector<History> history(SOLDIERS);
// CONTROL: the form before this round, as its End wrote: from the record's frame and place before and after the call,
// only when the record's frame was not the counter, known from the display's frame 2 on; three tables as the plugin's.
std::array<std::vector<SoldierMove>, soldier_id::TABLES> old_moves;

// One instance of a soldier: its mesh (an address is all the hook uses), its world rows and the part it must get.
struct Instance {
  const void* mesh = nullptr;
  std::array<float, 12> rows = {};
  uint32_t part = 0;
  uint64_t rigid_class = 0;  // the mesh class's add of a rigid part; 0: a skinned one
  bool keyed = true;
};
// A set of rigid parts more, each with the rows of a skinned mesh that comes after it: a weapon in front of each model,
// a harness in front of a chariot's second horse.
bool shared_rows = false;
// A class whose add keeps the rows, and one that rearranges them (not keyed).
constexpr uint64_t RIGID_KEEPS = RIGID_PART_ADDS[0];
constexpr uint64_t RIGID_REARRANGES = 0x3461510;
struct Instances {
  std::array<Instance, 16> list;
  uint32_t count = 0;
};
std::array<uint8_t, 64> meshes;  // their addresses
uint32_t out_of_view_from = SOLDIERS;  // this one and all behind it are submitted, and the game draws nothing of them

std::array<float, 12> RowsOf(const std::array<float, 3>& place, float turn, float ahead) {
  const float sine = std::sin(turn);
  const float cosine = std::cos(turn);
  return {cosine, 0.f, sine, place[0] + (sine * ahead), 0.f, 1.f, 0.f, place[1], -sine, 0.f, cosine, place[2] + (cosine * ahead)};
}

// What the game adds for a soldier drawn at a place and time: nothing but its sprite far away, one mesh or three of one
// model closer; a chariot (one soldier in 100) has two horses of one model (two meshes each, the first added twice, as
// for a second list), a car and two riders of one model.
Instances InstancesOf(uint32_t soldier, const std::array<float, 3>& place, uint32_t time) {
  Instances instances;
  if (soldier >= out_of_view_from) return instances;
  const float turn = static_cast<float>(Mixed(soldier) % 1000u) * 0.006f + static_cast<float>(time) * 0.002f;
  const auto add = [&instances](uint32_t mesh, const std::array<float, 12>& rows, uint32_t part) {
    instances.list[instances.count++] = {.mesh = &meshes[mesh], .rows = rows, .part = part};
  };
  const auto add_rigid = [&instances](uint32_t mesh, const std::array<float, 12>& rows, uint32_t part, uint64_t rigid_class) {
    instances.list[instances.count++] = {.mesh = &meshes[mesh], .rows = rows, .part = part, .rigid_class = rigid_class,
                                         .keyed = (rigid_class != RIGID_REARRANGES)};
  };
  const uint32_t detail = Mixed(soldier + (time / 40u * 10007u)) % 3u;
  if (soldier % 100u == 7u) {
    const std::array<float, 12> first_horse = RowsOf(place, turn, 2.f);
    std::array<float, 12> second_horse = RowsOf(place, turn, 2.1f);
    second_horse[3] += 0.8f;
    add(1, first_horse, 0);
    if (detail != 0) {
      add(1, first_horse, 0);
      add(2, first_horse, 0);
    }
    if (shared_rows) {
      add_rigid(43, second_horse, 0, RIGID_KEEPS);
    }
    add(1, second_horse, 1);
    if (detail != 0) {
      add(2, second_horse, 1);
    }
    add(3, RowsOf(place, turn, 0.f), 0);
    add(4, RowsOf(place, turn, 0.3f), 0);
    add(4, RowsOf(place, turn, -0.3f), 1);
    return instances;
  }
  if (detail == 0) return instances;
  if (shared_rows) {
    add_rigid(44, RowsOf(place, turn, 0.f), 0, RIGID_KEEPS);
  }
  const uint32_t model = 5u + (soldier % 5u * 3u);
  for (uint32_t mesh = 0; mesh < ((detail == 1) ? 3u : 1u); ++mesh) {
    add(model + mesh, RowsOf(place, turn, 0.f), 0);
  }
  // Rigid parts: a shield on one soldier in nine, a projected decal on one in 17 (not keyed), and on an engine's crew
  // man (one in 100) the engine's two wheels, one mesh.
  if (soldier % 9u == 4u) {
    add_rigid(40, RowsOf(place, turn, 0.2f), 0, RIGID_KEEPS);
  }
  if (soldier % 17u == 3u) {
    add_rigid(41, RowsOf(place, turn, 0.7f), 0, RIGID_REARRANGES);
  }
  if (soldier % 100u == 23u) {
    add_rigid(42, RowsOf(place, turn, 1.5f), 0, RIGID_PART_ADDS[5]);
    add_rigid(42, RowsOf(place, turn + 0.5f, 1.5f), 1, RIGID_PART_ADDS[5]);
  }
  return instances;
}

// The record's byte that says how the game draws a soldier, as its pose leaves it: with nothing but its sprite as a card,
// but one in 13 of those out of view (the card bit alone); every other as models.
uint8_t FlagsOf(uint32_t soldier, const Instances& instances) {
  if (soldier >= out_of_view_from) return 0;
  if (instances.count != 0) return 0x02;
  return ((soldier % 13u == 5u) ? uint8_t{0x40} : soldier_id::RECORD_DRAWN_AS_CARD);
}

// The stand-ins for the game's functions, called through the hooks' originals.
std::atomic<uint32_t> game_adds = 0;
std::atomic<uint32_t> game_submits = 0;
std::atomic<uint32_t> game_view_draws = 0;
std::atomic<bool> arguments_ok = true;
std::array<uint8_t, 8> handle_bytes;
std::array<uint8_t, 48> clip_bytes;
// Called inside a submit after its first instance, when set: for the nested submit's check (a submit inside it), and
// for the one behind its frame's hand-over (a read of the table).
void (*inside_submit)(uint32_t soldier) = nullptr;
void (*after_first_add)(uint32_t soldier) = nullptr;
// A stand-in of the rigid model add around its first site (WriteRigidSite), called at the end of each submit when set.
using RigidSiteFn = void(ATTILA64_GAME_CALL*)();
RigidSiteFn rigid_site = nullptr;

ATTILA64_GAME_CALL void GameAdd(const void* mesh, const void* handle, void* bones, void* bone_rows, const float* rows,
                                const void* clip, const void* params, uintptr_t flag) noexcept {
  game_adds.fetch_add(1, std::memory_order_relaxed);
  if (mesh == nullptr || handle != handle_bytes.data() || bones != handle_bytes.data() + 1
      || bone_rows != handle_bytes.data() + 2 || rows == nullptr || clip != clip_bytes.data() || params != ADD_PARAMS
      || flag != ADD_FLAG) {
    arguments_ok.store(false);
  }
}
// The hooks as the game reaches them, through pointers the compiler cannot see through.
volatile SkinnedAddFn add_hook = reinterpret_cast<SkinnedAddFn>(&SkinnedAddEntry);
volatile SoldierSubmitFn submit_hook = reinterpret_cast<SoldierSubmitFn>(&SoldierSubmitEntry);
volatile ViewDrawFn view_hook = reinterpret_cast<ViewDrawFn>(&ViewDrawEntry);
volatile trampoline::MidHandler rigid_hooks[2] = {&RigidPartHandler<LABEL_RIGID_PART_ADD_1>,
                                                  &RigidPartHandler<LABEL_RIGID_PART_ADD_2>};

// The rigid model add's frame as its two sites see it: the context the stub pushes under the game's rsp, and the rows
// at the game's rsp + RIGID_PART_ROWS.
struct RigidFrame {
  trampoline::MidContext context;
  std::array<uint8_t, trampoline::RED_ZONE + RIGID_PART_ROWS> between;
  std::array<float, 12> rows;
};
static_assert(offsetof(RigidFrame, rows) == sizeof(trampoline::MidContext) + trampoline::RED_ZONE + RIGID_PART_ROWS);
// A rigid part through one of the two sites' handlers, behind the stub's gate (no call without a submit open on the
// thread; the gate itself is checked through the stub below); false: the handler changed a byte of the frame.
bool AddRigid(const Instance& instance, uint32_t site) {
  if (soldier_id::OpenSubmit() == nullptr) return true;
  thread_local RigidFrame frame;
  frame = {};
  frame.context.rdi = reinterpret_cast<uintptr_t>(instance.mesh);
  frame.context.rax = instance.rigid_class;
  frame.context.rdx = 0x1111;  // the first site's rdx is not the rows yet
  frame.rows = instance.rows;
  const RigidFrame before = frame;
  rigid_hooks[site % 2u](&frame.context);
  return std::memcmp(&before, &frame, sizeof(frame)) == 0;
}

// The stand-in of the rigid model add around its first site: mov rax, <a keyed class's add>; the site's own bytes; ret.
// With `stub_at` (within a jump of `function`) the site is written as main.cpp writes it: a jump to its stub there
// (trampoline::BuildMidStub with `handler` and `gate`), int3 after it. With `takes_rows` it is a RigidRowsFn: its frame
// is as large as the sites', and the 12 floats behind its second argument (rsi) lie at its rsp + RIGID_PART_ROWS.
using RigidRowsFn = void(ATTILA64_GAME_CALL*)(const void* mesh, const float* rows);
RigidSiteFn WriteRigidSite(uint8_t* function, uint8_t* stub_at, trampoline::MidHandler handler,
                           const trampoline::MidGate& gate, bool takes_rows = false) {
  constexpr auto ENTER = std::to_array<uint8_t>({
      0x48, 0x81, 0xec, 0x88, 0x02, 0x00, 0x00,        // sub rsp, 0x288
      0x0f, 0x10, 0x06,                                // movups xmm0, [rsi]
      0x0f, 0x11, 0x84, 0x24, 0x50, 0x02, 0x00, 0x00,  // movups [rsp + 0x250], xmm0
      0x0f, 0x10, 0x46, 0x10,                          // movups xmm0, [rsi + 0x10]
      0x0f, 0x11, 0x84, 0x24, 0x60, 0x02, 0x00, 0x00,  // movups [rsp + 0x260], xmm0
      0x0f, 0x10, 0x46, 0x20,                          // movups xmm0, [rsi + 0x20]
      0x0f, 0x11, 0x84, 0x24, 0x70, 0x02, 0x00, 0x00,  // movups [rsp + 0x270], xmm0
  });
  constexpr auto LEAVE = std::to_array<uint8_t>({0x48, 0x81, 0xc4, 0x88, 0x02, 0x00, 0x00});  // add rsp, 0x288
  static_assert(RIGID_PART_ROWS == 0x250);
  const Site& site = SITES[LABEL_RIGID_PART_ADD_1];
  uint8_t* at = (takes_rows ? std::ranges::copy(ENTER, function).out : function);
  *at++ = 0x48;  // mov rax, imm64
  *at++ = 0xb8;
  std::memcpy(at, &RIGID_KEEPS, sizeof(RIGID_KEEPS));
  at += sizeof(RIGID_KEEPS);
  std::memcpy(at, site.window.data() + SITE_MARGIN, site.length);
  uint8_t* const after = (takes_rows ? std::ranges::copy(LEAVE, at + site.length).out : at + site.length);
  *after = 0xc3;  // ret
  if (stub_at != nullptr) {
    std::array<uint8_t, trampoline::MID_STUB_CAPACITY> stub = {};
    const size_t bytes =
        trampoline::BuildMidStub(reinterpret_cast<uintptr_t>(stub_at), reinterpret_cast<uintptr_t>(at),
                                 {site.window.data() + SITE_MARGIN, site.length}, handler, gate, &stub);
    std::memcpy(stub_at, stub.data(), bytes);
    FlushInstructionCache(GetCurrentProcess(), stub_at, bytes);
    const auto jump = static_cast<int32_t>(stub_at - (at + trampoline::JUMP_BYTES));
    at[0] = 0xe9;
    std::memcpy(at + 1, &jump, sizeof(jump));
    std::fill(at + trampoline::JUMP_BYTES, at + site.length, uint8_t{0xcc});
  }
  FlushInstructionCache(GetCurrentProcess(), function, static_cast<size_t>(after + 1 - function));
  return reinterpret_cast<RigidSiteFn>(function);
}
// A handler that counts its calls and the ones without a submit open on its thread.
std::atomic<uint32_t> gate_calls = 0;
std::atomic<uint32_t> gate_calls_outside = 0;
ATTILA64_GAME_CALL void CountingHandler(trampoline::MidContext* /*context*/) noexcept {
  gate_calls.fetch_add(1, std::memory_order_relaxed);
  gate_calls_outside.fetch_add(((soldier_id::OpenSubmit() == nullptr) ? 1u : 0u), std::memory_order_relaxed);
}

ATTILA64_GAME_CALL void GameSubmit(const uint8_t* display, const void* soldier, const uint8_t* record, uintptr_t handle,
                                   const float* first, const float* second, float third, float fourth,
                                   uintptr_t flag) noexcept {
  game_submits.fetch_add(1, std::memory_order_relaxed);
  const uint32_t index = *static_cast<const uint32_t*>(soldier);
  if (display != game.display.data() || record != game.Record(index) || handle != SUBMIT_HANDLE
      || first != SUBMIT_FIRST.data() || second != SUBMIT_SECOND.data() || third != 7.f || fourth != 8.f
      || flag != SUBMIT_FLAG) {
    arguments_ok.store(false);
  }
  const uint32_t counter = game.Counter();
  uint8_t* own_record = game.Record(index);
  uint32_t drawn_frame = 0;
  std::array<float, 3> place_before;
  std::memcpy(&drawn_frame, own_record + soldier_id::RECORD_DRAWN_FRAME, sizeof(drawn_frame));
  std::memcpy(place_before.data(), own_record + soldier_id::RECORD_PLACE, sizeof(place_before));
  // The game's own pose, unless the soldier was posed for this counter already (by a submit, or by the forced pose).
  if (drawn_frame != counter || inside_submit != nullptr) {
    const std::array<float, 3> place = pose(index, game.time);
    std::memcpy(own_record + soldier_id::RECORD_DRAWN_FRAME, &counter, sizeof(counter));
    std::memcpy(own_record + soldier_id::RECORD_PLACE, place.data(), sizeof(place));
  }
  std::array<float, 3> place;
  std::memcpy(place.data(), own_record + soldier_id::RECORD_PLACE, sizeof(place));
  if (History& drawn = history[index]; drawn.now.time != game.time) {
    drawn = {.now = {.time = game.time, .place = place, .object = soldier}, .before = drawn.now};
  }
  const Instances instances = InstancesOf(index, place, game.time);
  own_record[soldier_id::RECORD_FLAGS] = FlagsOf(index, instances);
  for (uint32_t added = 0; added < instances.count; ++added) {
    if (instances.list[added].rigid_class != 0) {
      if (!AddRigid(instances.list[added], added)) {
        arguments_ok.store(false);
      }
      continue;
    }
    add_hook(instances.list[added].mesh, handle_bytes.data(), handle_bytes.data() + 1, handle_bytes.data() + 2,
             instances.list[added].rows.data(), clip_bytes.data(), ADD_PARAMS, ADD_FLAG);
    if (added == 0 && inside_submit != nullptr) {
      inside_submit(index);
    }
    if (added == 0 && after_first_add != nullptr) {
      after_first_add(index);
    }
  }
  if (rigid_site != nullptr) {
    rigid_site();
  }
  if (const soldier_id::Submit* open = soldier_id::OpenSubmit(); open != nullptr && drawn_frame != counter) {
    old_moves[open->frame.number % soldier_id::TABLES][index] =
        ((counter > 1 && drawn_frame == counter - 1)
             ? SoldierMove{.move = {place_before[0] - place[0], place_before[1] - place[1], place_before[2] - place[2]},
                           .known = 1.f}
             : SoldierMove{});
  }
}

void Submit(uint32_t soldier, const void* object = nullptr) {
  submit_hook(game.display.data(), ((object != nullptr) ? object : &game.soldiers[soldier]), game.Record(soldier),
              SUBMIT_HANDLE, SUBMIT_FIRST.data(), SUBMIT_SECOND.data(), 7.f, 8.f, SUBMIT_FLAG);
}

ATTILA64_GAME_CALL void GameViewDraw(void* /*node*/, void* /*context*/, void* /*view*/) noexcept {
  game_view_draws.fetch_add(1, std::memory_order_relaxed);
}
// The kind of the view drawn now: 21 the main view, 0 a shadow map's.
uint32_t view_kind = 21;
ATTILA64_GAME_CALL uint32_t GameViewKind(void* /*view*/) noexcept { return view_kind; }
std::array<uint8_t, 0x40> scene_node;
std::array<const void*, VIEW_KIND_SLOT + 1> view_table;
const void* const* scene_view = view_table.data();
void DrawView() { view_hook(scene_node.data(), nullptr, &scene_view); }

// The game's parallel loop: the soldiers drawn at game.time in blocks, on THREADS threads, joined before it returns.
class ParallelLoop {
 public:
  ParallelLoop() {
    for (uint32_t thread = 0; thread < THREADS; ++thread) {
      threads_.emplace_back([this] {
        for (;;) {
          start_.arrive_and_wait();
          if (ending_) return;
          for (uint32_t first = next_.fetch_add(BLOCK); first < count_; first = next_.fetch_add(BLOCK)) {
            for (uint32_t soldier = first; soldier < std::min(first + BLOCK, count_); ++soldier) body_(soldier);
          }
          end_.arrive_and_wait();
        }
      });
    }
  }
  ~ParallelLoop() {
    ending_ = true;
    start_.arrive_and_wait();
    for (std::thread& thread : threads_) thread.join();
  }
  void Run(uint32_t count, void (*body)(uint32_t)) {
    count_ = count;
    body_ = body;
    next_.store(0);
    start_.arrive_and_wait();
    end_.arrive_and_wait();
  }

 private:
  static constexpr uint32_t BLOCK = 32;
  std::barrier<> start_{THREADS + 1};
  std::barrier<> end_{THREADS + 1};
  std::atomic<uint32_t> next_ = 0;
  uint32_t count_ = 0;
  void (*body_)(uint32_t) = nullptr;
  bool ending_ = false;
  std::vector<std::thread> threads_;
};

void SubmitIfDrawn(uint32_t soldier) {
  if (DrawnAt(soldier, game.time)) {
    Submit(soldier);
  }
}
// The frame's views: two main ones, or with `shadow_first` in every third frame a shadow map's before the main one.
bool shadow_first = false;
uint32_t views_before = 0;     // drawn before this frame's views
uint32_t main_not_first = 0;   // frames whose first view is not the main one
void DrawViews() {
  views_before = game_view_draws.load();
  const bool shadow = shadow_first && game.time % 3u == 0;
  main_not_first += (shadow ? 1u : 0u);
  for (const uint32_t kind : {(shadow ? 0u : 21u), 21u}) {
    view_kind = kind;
    DrawView();
  }
  view_kind = 21;
}
// One frame as the game makes it: the loop, the counter raised at the end of the display's draw, then the views.
void RunFrame(ParallelLoop* loop, uint32_t soldiers = SOLDIERS) {
  loop->Run(soldiers, &SubmitIfDrawn);
  game.SetCounter(game.Counter() + 1);
  DrawViews();
  ++game.time;
}

// The forced poses' soldiers: one forced before the display's loop, one after it, one both; a teleport; a recycled index.
constexpr uint32_t FORCED_BEFORE = 9001;
constexpr uint32_t FORCED_AFTER = 9002;
constexpr uint32_t FORCED_BOTH = 9003;
constexpr uint32_t TELEPORT = 9004;
constexpr uint32_t RECYCLED = 9005;
uint32_t walk_start = 0;
// They walk 12 frames at 0.05 m a frame, stand 8 and walk back at 0.02 m; the teleport jumps 300 m in its 15th frame.
std::array<float, 3> Walk(uint32_t soldier, uint32_t time) {
  const float step = static_cast<float>(time - walk_start);
  const float way = (step < 12.f) ? 0.05f * step : ((step < 20.f) ? 0.6f : 0.6f - (0.02f * (step - 19.f)));
  return {100.f + (static_cast<float>(soldier - FORCED_BEFORE) * 2.f) + way
              + ((soldier == TELEPORT && step >= 15.f) ? 300.f : 0.f),
          12.f, 50.f};
}

SoldierKey KeyOfRows(const std::array<float, 12>& rows) {
  std::array<uint32_t, 12> words = std::bit_cast<std::array<uint32_t, 12>>(rows);
  for (uint32_t& word : words) word = SoldierKeyWord(word);
  return SoldierKeyOf(words.data());
}
SoldierKey KeyOfSprite(const std::array<float, 3>& place) {
  std::array<uint32_t, 12> words = {SoldierKeyWord(std::bit_cast<uint32_t>(place[0])),
                                    SoldierKeyWord(std::bit_cast<uint32_t>(place[2])), SOLDIER_SPRITE_WORD};
  return SoldierKeyOf(words.data());
}
// CONTROL: the look-up without the stamp: any slot of the key's probes that holds its 48 bits.
bool FoundWithoutStamp(const SoldierKeySlot* keys, uint32_t key_slots, SoldierKey key) {
  uint32_t place = key.low;
  for (uint32_t probe = 0; probe < SOLDIER_KEY_PROBES; ++probe) {
    place = (place + probe) & (key_slots - 1u);
    if (keys[place].key_low == key.low && (keys[place].key_high_frame & 0xffffu) == key.high) return true;
  }
  return false;
}

// The test double for the add-on: each hand-over checked against what the stand-in drew.
struct Seen {
  uint64_t calls = 0;
  uint64_t models = 0, models_found = 0;    // instances' keys
  uint64_t sprites = 0, sprites_found = 0;
  uint64_t wrong = 0;                       // another soldier or another part
  uint64_t moves = 0, moves_wrong = 0;
  uint64_t known = 0;
  uint64_t old_form_wrong = 0;  // CONTROL: the movement read from the record
  uint64_t rigid = 0, rigid_found = 0, crew_second = 0;  // rigid parts keyed, found right, a crew's second ones found
  uint64_t unkeyed_found = 0;   // parts of a class that changes the rows, found
  uint64_t no_sprite = 0, no_sprite_found = 0;  // soldiers drawn as models or out of view; their sprite's place found
  uint64_t late_calls = 0;      // hand-overs behind a view's draw of their frame
  uint64_t shadow_calls = 0;    // hand-overs in a shadow map's view
  uint64_t shifted_right = 0;   // CONTROL: names the next soldier
  uint64_t per_add_wrong = 0;   // CONTROL: the part counted per add is another
  uint64_t old_keys = 0, old_found = 0, old_found_without_stamp = 0;
  uint32_t last_frame = 0;
  uint32_t zero_stamps = 0;  // frames whose low 16 bits are 0
  bool numbers_rise = true;
  bool shape_ok = true;
  uint32_t last_missing = 0;  // different keys of the last frame that were not found
};
Seen seen;
uint32_t soldiers_checked = SOLDIERS;
bool known_expected = true;  // false: a frame after the plugin's numbers were moved by hand, where nothing is known

void OnSoldierMoves(uint32_t frame, const SoldierKeySlot* keys, uint32_t key_slots, const SoldierMove* moves,
                    uint32_t count) noexcept {
  ++seen.calls;
  seen.numbers_rise = seen.numbers_rise && frame > seen.last_frame;
  seen.last_frame = frame;
  seen.zero_stamps += (((frame & 0xffffu) == 0u) ? 1u : 0u);
  seen.shape_ok = seen.shape_ok && std::has_single_bit(key_slots) && key_slots <= SOLDIER_KEY_SLOTS_MAX
                  && count <= SOLDIER_COUNT_MAX;
  const uint32_t time = game.time;  // raised behind the views
  seen.late_calls += ((game_view_draws.load() != views_before) ? 1u : 0u);
  seen.shadow_calls += ((view_kind == 0) ? 1u : 0u);
  seen.last_missing = 0;
  for (uint32_t soldier = 0; soldier < soldiers_checked; ++soldier) {
    const History& drawn = history[soldier];
    if (drawn.now.time != time) continue;
    seen.shape_ok = seen.shape_ok && soldier < count;
    const std::array<float, 3>& place = drawn.now.place;
    const Instances instances = InstancesOf(soldier, place, time);
    for (uint32_t added = 0; added < instances.count; ++added) {
      const Instance& instance = instances.list[added];
      const uint32_t who = SoldierFind(keys, key_slots, frame, KeyOfRows(instance.rows));
      if (!instance.keyed) {
        seen.unkeyed_found += ((who != 0) ? 1u : 0u);
        continue;
      }
      ++seen.models;
      seen.rigid += ((instance.rigid_class != 0) ? 1u : 0u);
      seen.rigid_found +=
          ((instance.rigid_class != 0 && who == ((soldier + 1u) | (instance.part << SOLDIER_INDEX_BITS))) ? 1u : 0u);
      seen.crew_second += ((instance.rigid_class != 0 && instance.part == 1u && who != 0) ? 1u : 0u);
      const bool first_of_rows = std::ranges::none_of(instances.list.begin(), instances.list.begin() + added,
                                                      [&](const Instance& other) { return other.rows == instance.rows; });
      if (who == 0) {
        seen.last_missing += (first_of_rows ? 1u : 0u);
        continue;
      }
      ++seen.models_found;
      const uint32_t expected = (soldier + 1u) | (instance.part << SOLDIER_INDEX_BITS);
      seen.wrong += ((who != expected) ? 1u : 0u);
      seen.shifted_right += ((who == expected + 1u) ? 1u : 0u);
      const auto per_add = std::ranges::count_if(instances.list.begin(), instances.list.begin() + added,
                                                 [&](const Instance& other) { return other.mesh == instance.mesh; });
      seen.per_add_wrong +=
          ((first_of_rows && static_cast<uint32_t>(per_add) != (who >> SOLDIER_INDEX_BITS)) ? 1u : 0u);
    }
    const uint32_t sprite = SoldierFind(keys, key_slots, frame, KeyOfSprite(place));
    if (FlagsOf(soldier, instances) == soldier_id::RECORD_DRAWN_AS_CARD) {
      ++seen.sprites;
      seen.sprites_found += ((sprite != 0) ? 1u : 0u);
      seen.last_missing += ((sprite == 0) ? 1u : 0u);
      seen.wrong += ((sprite != 0 && sprite != soldier + 1u) ? 1u : 0u);
    } else {
      ++seen.no_sprite;
      seen.no_sprite_found += ((sprite != 0) ? 1u : 0u);
    }

    // "Not known" says nothing of `move`.
    SoldierMove expected;
    if (known_expected && drawn.before.time == time - 1 && drawn.before.object == drawn.now.object) {
      const std::array<float, 3>& last = drawn.before.place;
      expected = {.move = {last[0] - place[0], last[1] - place[1], last[2] - place[2]}, .known = 1.f};
      ++seen.known;
    }
    const auto right = [&expected](const SoldierMove& move) {
      return (expected.known == 0.f) ? move.known == 0.f : std::memcmp(&expected, &move, sizeof(expected)) == 0;
    };
    ++seen.moves;
    seen.moves_wrong += (right(moves[soldier]) ? 0u : 1u);
    seen.old_form_wrong += (right(old_moves[frame % soldier_id::TABLES][soldier]) ? 0u : 1u);

    // CONTROL: the places of three frames ago of the soldiers that were cards then, whose slots this table held.
    if (time < 3 || !known_expected || !DrawnAt(soldier, time - 3)) continue;
    const std::array<float, 3> old_place = PlaceOf(soldier, time - 3);
    if (old_place != place
        && FlagsOf(soldier, InstancesOf(soldier, old_place, time - 3)) == soldier_id::RECORD_DRAWN_AS_CARD) {
      const SoldierKey old_key = KeyOfSprite(old_place);
      ++seen.old_keys;
      seen.old_found += ((SoldierFind(keys, key_slots, frame, old_key) != 0) ? 1u : 0u);
      seen.old_found_without_stamp += (FoundWithoutStamp(keys, key_slots, old_key) ? 1u : 0u);
    }
  }
}
constexpr Callbacks CALLBACKS_V4 = {.soldier_moves = &OnSoldierMoves};

void PrintSeen(const char* name) {
  std::printf("  %s: %llu hand-overs; models %llu of %llu found, sprites %llu of %llu, %llu wrong; moves %llu (%llu known), "
              "%llu wrong (control: from the record %llu wrong)\n",
              name, seen.calls, seen.models_found, seen.models, seen.sprites_found, seen.sprites, seen.wrong, seen.moves,
              seen.known, seen.moves_wrong, seen.old_form_wrong);
}
// The bars of a run.
bool BarsHold() {
  return seen.calls != 0 && seen.wrong == 0 && seen.moves != 0 && seen.moves_wrong == 0 && seen.unkeyed_found == 0
         && seen.no_sprite_found == 0 && seen.shape_ok
         && seen.numbers_rise && seen.zero_stamps == 0 && seen.late_calls == 0
         && seen.models_found * 1000 >= seen.models * 999 && seen.sprites_found * 1000 >= seen.sprites * 999;
}

// Every byte of the game's memory the hooks see.
std::vector<uint8_t> GameMemory() {
  std::vector<uint8_t> bytes = game.display;
  bytes.insert(bytes.end(), game.records.begin(), game.records.end());
  return bytes;
}

// T-KEY: soldier_key.h compiled as a shader, on the graphics card: the keys of 100,000 rows and the look-up in a table of `who`s.
void RunShaderChecks() {
  constexpr uint32_t ROWS = 100000;
  const std::filesystem::path header = std::filesystem::path(__FILE__).parent_path().parent_path() / "soldier_key.h";
  std::ifstream stream(header, std::ios::binary);
  const std::string shader = std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>()) + R"(
StructuredBuffer<float4> rows : register(t0);
StructuredBuffer<SoldierKeySlot> keys : register(t1);
RWStructuredBuffer<uint4> results : register(u0);
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= ROWS) return;
  uint words[12];
  for (uint row = 0; row < 3; ++row) {
    const uint4 bits = asuint(rows[id.x * 3 + row]);
    words[row * 4] = SoldierKeyWord(bits.x);
    words[row * 4 + 1] = SoldierKeyWord(bits.y);
    words[row * 4 + 2] = SoldierKeyWord(bits.z);
    words[row * 4 + 3] = SoldierKeyWord(bits.w);
  }
  const SoldierKey key = SoldierKeyOf(words);
  results[id.x] = uint4(key.low, key.high, SoldierFind(keys, KEY_SLOTS, FRAME, key), SoldierFind(keys, KEY_SLOTS, FRAME + 3, key));
}
)";
  using Microsoft::WRL::ComPtr;
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const std::array<D3D_SHADER_MACRO, 4> macros = {
      {{"ROWS", "100000"}, {"KEY_SLOTS", "262144"}, {"FRAME", "70001"}, {nullptr, nullptr}}};
  const HRESULT compiled = D3DCompile(shader.data(), shader.size(), "soldier_key", macros.data(), nullptr, "main",
                                      "cs_5_0", D3DCOMPILE_WARNINGS_ARE_ERRORS, 0, &code, &errors);
  if (errors != nullptr) {
    std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  }
  Expect(stream.good() || stream.eof(), "soldier_key.h is read beside the test's source");
  Expect(SUCCEEDED(compiled), "soldier_key.h compiles as a shader without a warning");
  // The vertex shaders that will use it are 4.0 and 5.0.
  for (const char* target : {"vs_4_0", "vs_4_1", "vs_5_0"}) {
    const std::string vertex_shader = shader.substr(0, shader.find("StructuredBuffer<float4> rows")) + R"(
StructuredBuffer<SoldierKeySlot> keys : register(t1);
float4 main(float4 x : X, float4 y : Y, float4 z : Z) : SV_Position {
  uint words[12] = {SoldierKeyWord(asuint(x.x)), SoldierKeyWord(asuint(x.y)), SoldierKeyWord(asuint(x.z)), SoldierKeyWord(asuint(x.w)),
                    SoldierKeyWord(asuint(y.x)), SoldierKeyWord(asuint(y.y)), SoldierKeyWord(asuint(y.z)), SoldierKeyWord(asuint(y.w)),
                    SoldierKeyWord(asuint(z.x)), SoldierKeyWord(asuint(z.y)), SoldierKeyWord(asuint(z.z)), SoldierKeyWord(asuint(z.w))};
  return float(SoldierFind(keys, KEY_SLOTS, FRAME, SoldierKeyOf(words)));
}
)";
    ComPtr<ID3DBlob> vertex_code;
    ComPtr<ID3DBlob> vertex_errors;
    const HRESULT result = D3DCompile(vertex_shader.data(), vertex_shader.size(), "soldier_key_vs", macros.data(), nullptr,
                                      "main", target, 0, 0, &vertex_code, &vertex_errors);
    std::printf("  soldier_key.h in a %s: %s%s\n", target, (SUCCEEDED(result) ? "compiles" : "does not compile: "),
                ((FAILED(result) && vertex_errors != nullptr) ? static_cast<const char*>(vertex_errors->GetBufferPointer()) : ""));
    Expect(SUCCEEDED(result), "soldier_key.h compiles in the vertex shaders' targets");
  }
  if (FAILED(compiled)) return;

  std::mt19937 random(20261220);
  std::vector<std::array<float, 12>> rows(ROWS);
  for (std::array<float, 12>& row : rows) {
    for (float& value : row) {
      const uint32_t kind = random() % 20u;
      const uint32_t bits = random();
      switch (kind) {
        case 0:  value = -0.f; break;
        case 1:  value = std::bit_cast<float>(bits & 0x807fffffu); break;  // a denormal of either sign
        case 2:  value = 0.f; break;
        case 3:  value = std::bit_cast<float>((bits & 0x807fffffu) | 0x00800000u); break;  // the smallest normal ones
        default: value = (static_cast<float>(bits) / 4294967296.f - 0.5f) * 2000.f; break;
      }
    }
  }
  // The odd rows in the table as of three frames before, then the even ones of frame 70001, to which the old slots are
  // empty ones.
  constexpr uint32_t KEY_SLOTS = 262144;
  constexpr uint32_t FRAME = 70001;
  std::vector<soldier_id::KeySlot> slots(KEY_SLOTS);
  soldier_id::Table table = {.slots = slots.data()};
  uint32_t kept = 0;
  for (const uint32_t odd : {1u, 0u}) {
    for (uint32_t row = odd; row < ROWS; row += 2) {
      kept += (soldier_id::Insert(&table, {.number = FRAME - (odd * 3u), .tag = 0, .slots = KEY_SLOTS},
                                  KeyOfRows(rows[row]), row + 1u)
                   ? 1u
                   : 0u);
    }
  }
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11ComputeShader> compute_shader;
  const bool made = SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                                &device, nullptr, &context))
                    && SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                                             &compute_shader));
  Expect(made, "the graphics card's device and the key shader");
  if (!made) return;
  const auto structured = [&](const void* data, uint32_t stride, uint32_t count, uint32_t bind, D3D11_USAGE usage,
                              uint32_t access) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = stride * count, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = access,
                                    .MiscFlags = ((bind != 0) ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0u),
                                    .StructureByteStride = stride};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, ((data != nullptr) ? &initial : nullptr), &buffer);
    return buffer;
  };
  const ComPtr<ID3D11Buffer> row_buffer =
      structured(rows.data(), 16, ROWS * 3, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0);
  const ComPtr<ID3D11Buffer> key_buffer =
      structured(slots.data(), 16, KEY_SLOTS, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0);
  const ComPtr<ID3D11Buffer> result_buffer =
      structured(nullptr, 16, ROWS, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0);
  const ComPtr<ID3D11Buffer> staging = structured(nullptr, 16, ROWS, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  ComPtr<ID3D11UnorderedAccessView> result_view;
  device->CreateShaderResourceView(row_buffer.Get(), nullptr, &views[0]);
  device->CreateShaderResourceView(key_buffer.Get(), nullptr, &views[1]);
  device->CreateUnorderedAccessView(result_buffer.Get(), nullptr, &result_view);
  const std::array<ID3D11ShaderResourceView*, 2> bound = {views[0].Get(), views[1].Get()};
  context->CSSetShader(compute_shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 2, bound.data());
  context->CSSetUnorderedAccessViews(0, 1, result_view.GetAddressOf(), nullptr);
  context->Dispatch((ROWS + 63) / 64, 1, 1);
  context->CopyResource(staging.Get(), result_buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    Expect(false, "the key shader's results are read back");
    return;
  }
  const auto* results = static_cast<const std::array<uint32_t, 4>*>(mapped.pData);
  uint32_t keys_equal = 0;
  uint32_t finds_equal = 0;
  uint32_t found = 0;
  uint32_t without_canonical_step = 0;
  const auto* shared = reinterpret_cast<const SoldierKeySlot*>(slots.data());
  for (uint32_t row = 0; row < ROWS; ++row) {
    const SoldierKey key = KeyOfRows(rows[row]);
    keys_equal += ((results[row][0] == key.low && results[row][1] == key.high) ? 1u : 0u);
    const uint32_t who = SoldierFind(shared, KEY_SLOTS, FRAME, key);
    finds_equal += ((results[row][2] == who && results[row][3] == SoldierFind(shared, KEY_SLOTS, FRAME + 3, key)
                     && who == ((row % 2u == 0) ? row + 1u : 0u))
                        ? 1u
                        : 0u);
    found += ((who != 0) ? 1u : 0u);
    std::array<uint32_t, 12> raw = std::bit_cast<std::array<uint32_t, 12>>(rows[row]);
    const SoldierKey raw_key = SoldierKeyOf(raw.data());
    without_canonical_step += ((raw_key.low != key.low || raw_key.high != key.high) ? 1u : 0u);
  }
  context->Unmap(staging.Get(), 0);
  std::printf("  shader: %u of %u keys equal the CPU's, %u look-ups, %u found of %u in the frame's table; without the -0 "
              "and denormal step %u keys are others\n",
              keys_equal, ROWS, finds_equal, found, ROWS / 2, without_canonical_step);
  Expect(keys_equal == ROWS, "T-KEY: the shader's key is the CPU's for every row");
  Expect(kept == ROWS && finds_equal == ROWS,
         "T-KEY: the shader finds every key of the frame's table, and none of a frame three before or behind it");
  Expect(without_canonical_step > ROWS / 4, "T-KEY control: without the -0 and denormal step the keys differ");
}

// The hooks' cost: the stand-ins empty, `adds` instances a submit; ns a submit with the hooks less the same calls made
// straight. Every thread its own soldiers.
void RunBench() {
  static constexpr uint32_t SUBMITS = 10000;
  static uint32_t bench_adds = 0;
  static bool hooked = false;
  static bool rows_each_add = false;  // an arm's instances: one model's rows for all, or new rows for each
  static std::array<std::array<float, 12>, 256> bench_rows;
  std::mt19937 random(1);
  for (auto& rows : bench_rows) {
    for (float& value : rows) value = static_cast<float>(random()) * 1e-6f;
  }
  // Every arm but the mix below counts a card's key for every soldier, so that two arms differ by their adds alone.
  for (uint32_t soldier = 0; soldier < SOLDIERS; ++soldier) {
    game.Record(soldier)[soldier_id::RECORD_FLAGS] = soldier_id::RECORD_DRAWN_AS_CARD;
  }
  // The game's add as an empty stand-in: no shared counter, whose cache line the threads would pass round and charge
  // to the hooks (review m6b MUST-2).
  const auto empty_add = [](const void* mesh, const void* handle, void* bones, void* bone_rows, const float* rows,
                            const void* clip, const void* params, uintptr_t flag) ATTILA64_GAME_CALL noexcept {
    if (mesh == nullptr || handle != handle_bytes.data() || bones != handle_bytes.data() + 1
        || bone_rows != handle_bytes.data() + 2 || rows == nullptr || clip != clip_bytes.data() || params != ADD_PARAMS
        || flag != ADD_FLAG) {
      arguments_ok.store(false);
    }
  };
  static const auto add = static_cast<SkinnedAddFn>(empty_add);
  originals[LABEL_SKINNED_ADD_ENTRY] = reinterpret_cast<void*>(add);
  const auto empty_submit = [](const uint8_t* display, const void* soldier, const uint8_t* record, uintptr_t, const float*,
                               const float*, float, float, uintptr_t) ATTILA64_GAME_CALL noexcept {
    const uint32_t index = *static_cast<const uint32_t*>(soldier);
    std::memcpy(const_cast<uint8_t*>(record) + soldier_id::RECORD_DRAWN_FRAME, display + soldier_id::DISPLAY_FRAME, 4);
    std::array<float, 12> rows = bench_rows[index % bench_rows.size()];
    rows[3] = static_cast<float>(index);
    const SkinnedAddFn called = (hooked ? reinterpret_cast<SkinnedAddFn>(&SkinnedAddEntry) : add);
    for (uint32_t added = 0; added < bench_adds; ++added) {
      if (rows_each_add) {
        rows[7] = static_cast<float>(added);
      }
      called(&meshes[added % meshes.size()], handle_bytes.data(), handle_bytes.data() + 1, handle_bytes.data() + 2,
             rows.data(), clip_bytes.data(), ADD_PARAMS, ADD_FLAG);
    }
  };
  const auto submit = static_cast<SoldierSubmitFn>(empty_submit);
  originals[LABEL_SOLDIER_SUBMIT_ENTRY] = reinterpret_cast<void*>(submit);
  static SoldierSubmitFn bench_submit = nullptr;
  ParallelLoop loop;
  constexpr std::array<uint32_t, 4> ADDS = {0, 4, 8, 12};
  std::array<std::array<double, ADDS.size()>, 2> ns_a_submit = {};  // by arm (one model's rows, new rows) and adds
  for (const bool each_add : {false, true}) {
    rows_each_add = each_add;
    for (size_t step = 0; step < ADDS.size(); ++step) {
      bench_adds = ADDS[step];
      std::array<double, 2> best = {1e30, 1e30};
      for (uint32_t round = 0; round < 400; ++round) {
        for (const bool with_hooks : {false, true}) {
          hooked = with_hooks;
          bench_submit = (with_hooks ? submit_hook : submit);
          const auto start = std::chrono::steady_clock::now();
          loop.Run(SUBMITS, [](uint32_t soldier) {
            bench_submit(game.display.data(), &game.soldiers[soldier], game.Record(soldier), SUBMIT_HANDLE,
                         SUBMIT_FIRST.data(), SUBMIT_SECOND.data(), 7.f, 8.f, SUBMIT_FLAG);
          });
          const double time =
              std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
          best[with_hooks ? 1 : 0] = std::min(best[with_hooks ? 1 : 0], time);
          game.SetCounter(game.Counter() + 1);
        }
      }
      ns_a_submit[each_add ? 1 : 0][step] = (best[1] - best[0]) * 1000. * THREADS / SUBMITS;
      std::printf("bench: %u submits of %u instances (%s) on %u threads: %.1f us without the hooks, %.1f us with them: "
                  "%.1f us a frame, %.0f ns a submit on its thread\n",
                  SUBMITS, ADDS[step], (each_add ? "new rows each" : "one model's rows"), THREADS, best[0], best[1],
                  best[1] - best[0], ns_a_submit[each_add ? 1 : 0][step]);
    }
  }

  // The rigid part site, one thread: the stand-in without the stub; through the stub as main.cpp writes it with no
  // submit open on the thread (every rigid part of the scene but a soldier's), and inside one (each call hashes the
  // part's rows and finds the slot its first call took); control: the gate on the row's bit (the form before the gate
  // per thread), open for every thread while the row is wanted, with a handler that returns at once, as that form's
  // did outside a submit.
  auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
  const auto time_calls = [](RigidSiteFn function, soldier_id::Submit* inside) {
    constexpr uint32_t CALLS = 2'000'000;
    double best = 1e30;
    for (uint32_t round = 0; round < 7; ++round) {
      const auto start = std::chrono::steady_clock::now();
      for (uint32_t call = 0; call < CALLS; ++call) {
        if (inside != nullptr) {
          inside->row_set_count = 0;
        }
        function();
      }
      const double total = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
      best = std::min(best, total / CALLS);
    }
    return best;
  };
  const RigidSiteFn plain = WriteRigidSite(code, nullptr, nullptr, {});
  const RigidSiteFn patched = WriteRigidSite(code + 0x100, code + 0x1000, &RigidPartHandler<LABEL_RIGID_PART_ADD_1>,
                                             MID_SITE_GATES[LABEL_RIGID_PART_ADD_1]);
  const RigidSiteFn word_gate = WriteRigidSite(
      code + 0x200, code + 0x2000,
      static_cast<trampoline::MidHandler>([](trampoline::MidContext* /*context*/) ATTILA64_GAME_CALL noexcept {}),
      {.word = &block.hooks_wanted, .mask = RowBit(ROW_SOLDIER_ID)});
  const double base = time_calls(plain, nullptr);
  const double closed = time_calls(patched, nullptr);
  const double word_open = time_calls(word_gate, nullptr);
  game.SetCounter(game.Counter() + 1);
  soldier_id::Submit soldier_submit;
  soldier_id::Begin(game.display.data(), &game.soldiers[1], game.Record(1), &soldier_submit);
  TlsSetValue(soldier_id::state.submit_slot, &soldier_submit);
  const double inside_base = time_calls(plain, &soldier_submit);
  const double inside = time_calls(patched, &soldier_submit);
  TlsSetValue(soldier_id::state.submit_slot, nullptr);
  std::printf("bench: rigid part site, one thread: %.1f ns a call without the stub; with it, no submit open on the "
              "thread +%.1f ns, inside a submit (the rows' hash and a found slot) +%.1f ns; control, the gate on the "
              "row's bit while the row is wanted +%.1f ns\n",
              base, closed - base, inside - inside_base, word_open - base);

  // An estimate a drawn soldier from the arms above, by the stand-in battle's mix (InstancesOf at this time): the
  // submit; each skinned add with the rows of the instance before it, or with new rows (an insert); each keyed rigid
  // part (the stub's slow path, then an add of new rows); each other rigid part (the slow path alone). A rigid part
  // outside a submit adds its closed gate to the thread, not to a soldier. The game's counts: T-ID (step_H_tid.md 5).
  const double new_add = (ns_a_submit[1].back() - ns_a_submit[1].front()) / ADDS.back();
  const double same_add = (ns_a_submit[0].back() - ns_a_submit[0].front() - new_add) / (ADDS.back() - 1);
  const double slow_path = word_open - base;
  double same_rows = 0.;
  double new_rows = 0.;
  double rigid_keyed = 0.;
  double rigid_other = 0.;
  uint32_t drawn = 0;
  for (uint32_t soldier = 0; soldier < SOLDIERS; ++soldier) {
    if (!DrawnAt(soldier, game.time)) continue;
    ++drawn;
    const Instances instances = InstancesOf(soldier, PlaceOf(soldier, game.time), game.time);
    for (uint32_t added = 0; added < instances.count; ++added) {
      const Instance& instance = instances.list[added];
      if (instance.rigid_class != 0 && instance.keyed) {
        rigid_keyed += 1.;
      } else if (instance.rigid_class != 0) {
        rigid_other += 1.;
      } else if (added != 0 && instances.list[added - 1].rows == instance.rows) {
        same_rows += 1.;
      } else {
        new_rows += 1.;
      }
    }
  }
  same_rows /= drawn;
  new_rows /= drawn;
  rigid_keyed /= drawn;
  rigid_other /= drawn;
  const double soldier_ns = ((ns_a_submit[0].front() + ns_a_submit[1].front()) / 2.) + (same_rows * same_add)
                            + (new_rows * new_add) + (rigid_keyed * (slow_path + new_add)) + (rigid_other * slow_path);
  std::printf("bench: a drawn soldier, the stand-in's mix (%.2f adds of the rows before, %.2f of new rows, %.2f keyed "
              "rigid parts, %.2f other rigid parts; %.1f ns an add of the rows before, %.1f of new rows, %.1f the "
              "stub's slow path): about %.0f ns on its thread; 10,000 soldiers %.2f ms of thread time a frame, %.3f ms "
              "on %u threads\n",
              same_rows, new_rows, rigid_keyed, rigid_other, same_add, new_add, slow_path, soldier_ns,
              soldier_ns * 10000. * 1e-6, soldier_ns * 10000. * 1e-6 / THREADS, THREADS);

  // A battle's mix: 47,000 soldiers on their own records, one in five drawn as a card, the others with three skinned
  // adds (assumed; a measured battle has about 3.7) of one model's rows and `parts` rigid parts through the rigid model add's stand-in, with the model's rows or
  // with rows of their own. The same calls four ways, forth and back (A B C D D C B A) in each round: without the hooks;
  // the row as it was (the parts' stub in, a card's key for every soldier); the parts' sites the game's; that, and a
  // card's key for the cards alone, as it ships. Each run is two frames, the second one timed: a frame's table has its
  // size from the keys of the frame before, which must be the same form's. A form's time in a round is the mean of its two
  // runs less the mean of the round's two runs without the hooks. No bar.
  static constexpr uint32_t MIX_SOLDIERS = 47000;
  enum MixForm : uint8_t { MIX_NO_HOOKS, MIX_BEFORE, MIX_PARTS_OFF, MIX_SHIPPED, MIX_FORMS };
  static MixForm form = MIX_NO_HOOKS;
  static uint32_t parts = 0;
  static bool parts_own_rows = false;
  static std::vector<uint8_t> records(size_t{MIX_SOLDIERS} * soldier_id::RECORD_BYTES);
  static std::vector<uint8_t> display(0x500);
  static std::vector<uint32_t> objects(MIX_SOLDIERS);
  static const auto plain_part = reinterpret_cast<RigidRowsFn>(WriteRigidSite(code + 0x300, nullptr, nullptr, {}, true));
  static const auto stub_part = reinterpret_cast<RigidRowsFn>(
      WriteRigidSite(code + 0x400, code + 0x3000, &RigidPartHandler<LABEL_RIGID_PART_ADD_1>,
                     MID_SITE_GATES[LABEL_RIGID_PART_ADD_1], true));
  const uint8_t* const record_array = records.data();
  std::memcpy(display.data() + soldier_id::DISPLAY_RECORDS, &record_array, sizeof(record_array));
  for (uint32_t soldier = 0; soldier < MIX_SOLDIERS; ++soldier) {
    objects[soldier] = soldier;
    std::fill_n(records.data() + (size_t{soldier} * soldier_id::RECORD_BYTES) + soldier_id::RECORD_DRAWN_FRAME, 4,
                uint8_t{0xff});
  }
  const auto mix_submit = [](const uint8_t* unit_display, const void* soldier, const uint8_t* record, uintptr_t,
                             const float*, const float*, float, float, uintptr_t) ATTILA64_GAME_CALL noexcept {
    const uint32_t index = *static_cast<const uint32_t*>(soldier);
    uint8_t* const own_record = records.data() + (record - records.data());
    uint32_t counter = 0;
    std::memcpy(&counter, unit_display + soldier_id::DISPLAY_FRAME, sizeof(counter));
    const std::array<float, 3> place = {static_cast<float>(index % 217u) + (static_cast<float>(counter % 4096u) * 0.01f),
                                        12.f, static_cast<float>(index / 217u)};
    const bool card = index % 5u == 0;
    std::memcpy(own_record + soldier_id::RECORD_DRAWN_FRAME, &counter, sizeof(counter));
    std::memcpy(own_record + soldier_id::RECORD_PLACE, place.data(), sizeof(place));
    own_record[soldier_id::RECORD_FLAGS] =
        ((card || form == MIX_BEFORE || form == MIX_PARTS_OFF) ? soldier_id::RECORD_DRAWN_AS_CARD : uint8_t{0x02});
    if (card) return;
    std::array<float, 12> rows = bench_rows[index % bench_rows.size()];
    rows[3] = place[0];
    rows[11] = place[2];
    const SkinnedAddFn called = ((form == MIX_NO_HOOKS) ? add : reinterpret_cast<SkinnedAddFn>(&SkinnedAddEntry));
    for (uint32_t added = 0; added < 3; ++added) {
      called(&meshes[added], handle_bytes.data(), handle_bytes.data() + 1, handle_bytes.data() + 2, rows.data(),
             clip_bytes.data(), ADD_PARAMS, ADD_FLAG);
    }
    const RigidRowsFn part_add = ((form == MIX_BEFORE) ? stub_part : plain_part);
    for (uint32_t part = 0; part < parts; ++part) {
      if (parts_own_rows) {
        rows[7] = static_cast<float>(part);
      }
      part_add(&meshes[3 + part], rows.data());
    }
  };
  static const auto mix_called = static_cast<SoldierSubmitFn>(mix_submit);
  originals[LABEL_SOLDIER_SUBMIT_ENTRY] = reinterpret_cast<void*>(mix_called);
  uint32_t mix_counter = 0;
  for (const auto& [part_count, own_rows] : {std::pair(0u, false), std::pair(2u, false), std::pair(2u, true),
                                             std::pair(6u, false), std::pair(6u, true)}) {
    parts = part_count;
    parts_own_rows = own_rows;
    constexpr uint32_t ROUNDS = 60;
    std::array<std::vector<double>, MIX_FORMS> times;  // a round's mean of two, in microseconds
    std::array<soldier_id::Totals, MIX_FORMS> totals;
    for (uint32_t round = 0; round < ROUNDS; ++round) {
      std::array<double, MIX_FORMS> sums = {};
      for (uint32_t run = 0; run < 2u * MIX_FORMS; ++run) {
        form = static_cast<MixForm>((run < MIX_FORMS) ? run : (2u * MIX_FORMS) - 1u - run);
        soldier_id::state.rigid_parts = form == MIX_BEFORE;
        bench_submit = ((form == MIX_NO_HOOKS) ? mix_called : submit_hook);
        for (const bool timed : {false, true}) {
          const auto start = std::chrono::steady_clock::now();
          loop.Run(MIX_SOLDIERS, [](uint32_t soldier) {
            bench_submit(display.data(), &objects[soldier],
                         records.data() + (size_t{soldier} * soldier_id::RECORD_BYTES), SUBMIT_HANDLE,
                         SUBMIT_FIRST.data(), SUBMIT_SECOND.data(), 7.f, 8.f, SUBMIT_FLAG);
          });
          const double time =
              std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
          sums[form] += (timed ? time / 2. : 0.);
          ++mix_counter;
          std::memcpy(display.data() + soldier_id::DISPLAY_FRAME, &mix_counter, sizeof(mix_counter));
        }
        if (form != MIX_NO_HOOKS) {
          totals[form] = soldier_id::TotalsOf(
              soldier_id::state.tables[soldier_id::Unpack(soldier_id::state.frame.load()).number % soldier_id::TABLES]);
        }
      }
      for (size_t index = 0; index < MIX_FORMS; ++index) {
        times[index].push_back(sums[index] - ((index != MIX_NO_HOOKS) ? sums[MIX_NO_HOOKS] : 0.));
      }
    }
    for (size_t index = 0; index < MIX_FORMS; ++index) {
      constexpr std::array<const char*, MIX_FORMS> NAMES = {"without the hooks", "as it was", "the parts' sites off",
                                                            "as it ships"};
      std::ranges::sort(times[index]);
      constexpr double NS_A_SOLDIER = 1000. * THREADS / MIX_SOLDIERS;
      std::printf("bench mix: %u rigid parts (%s), %s: %.0f ns a soldier on its thread (middle half %.0f to %.0f), %.2f ms "
                  "of thread time a frame; %u keys, %u without a slot\n",
                  parts, (own_rows ? "own rows" : "the model's rows"), NAMES[index],
                  times[index][ROUNDS / 2] * NS_A_SOLDIER, times[index][ROUNDS / 4] * NS_A_SOLDIER,
                  times[index][ROUNDS * 3 / 4] * NS_A_SOLDIER, times[index][ROUNDS / 2] * THREADS * 1e-3,
                  totals[index].keys, totals[index].dropped);
    }
  }
  Expect(arguments_ok.load(), "bench: every argument passed on");
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  originals[LABEL_SOLDIER_SUBMIT_ENTRY] = reinterpret_cast<void*>(&GameSubmit);
  originals[LABEL_SKINNED_ADD_ENTRY] = reinterpret_cast<void*>(&GameAdd);
  originals[LABEL_VIEW_DRAW_ENTRY] = reinterpret_cast<void*>(&GameViewDraw);
  view_table[VIEW_KIND_SLOT] = reinterpret_cast<const void*>(&GameViewKind);
  for (std::vector<SoldierMove>& moves : old_moves) moves.resize(SOLDIERS);
  const bool keep_log = (argc > 1 && std::wstring_view(argv[1]) == L"-log");
  // The row's TLS slot, taken as main.cpp takes it before the row's hooks are written.
  soldier_id::state.submit_slot = TlsAlloc();
  Expect(soldier_id::state.submit_slot < TLS_MINIMUM_AVAILABLE, "the row's TLS slot is one of the TEB's own");

  // The hash against its reference (MurmurHash3_x86_128 written from its source in another language, checked there with
  // the published verification value 0xB3ECE62A), and the constants both sides share.
  {
    constexpr std::array<float, 12> ROWS = {0.8f, 0.f, 0.6f, 123.5f, 0.f, 1.f, 0.f, 41.25f, -0.6f, 0.f, 0.8f, -987.f};
    const SoldierKey row_key = KeyOfRows(ROWS);
    constexpr SoldierKey COUNT_KEY = [] {
      std::array<uint32_t, 12> words = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
      return SoldierKeyOf(words.data());
    }();
    Expect(row_key.low == 0x31639d25 && row_key.high == 0x14f4 && COUNT_KEY.low == 0x8bda2c69 && COUNT_KEY.high == 0x9692,
           "key: MurmurHash3_x86_128's first 48 bits");
    Expect(SoldierKeyWord(0x80000000) == 0 && SoldierKeyWord(0x807fffff) == 0 && SoldierKeyWord(1) == 0
               && SoldierKeyWord(0x80800000) == 0x80800000 && SoldierKeyWord(SOLDIER_SPRITE_WORD) == SOLDIER_SPRITE_WORD,
           "key: -0 and denormals read +0, nothing else changes");
    static_assert(soldier_id::SlotsFor(0) == soldier_id::SLOTS_MIN && soldier_id::SlotsFor(2047) == 4096
                  && soldier_id::SlotsFor(2048) == 8192 && soldier_id::SlotsFor(30000) == 65536
                  && soldier_id::SlotsFor(0xffffffff) == SOLDIER_KEY_SLOTS_MAX);
    static_assert(soldier_id::NextNumber(0) == 1 && soldier_id::NextNumber(0xfffe) == 0xffff
                  && soldier_id::NextNumber(0xffff) == 0x10001 && soldier_id::NextNumber(0xffffffff) == 1);
    static_assert(soldier_id::Unpack(soldier_id::Pack({.number = 0xfffffffe, .tag = soldier_id::TAG_MASK, .slots = 1u << 19})).slots
                      == 1u << 19
                  && soldier_id::Unpack(soldier_id::Pack({.number = 7, .tag = soldier_id::TAG_MASK, .slots = 4096})).tag
                         == soldier_id::TAG_MASK
                  && soldier_id::Unpack(soldier_id::Pack({.number = 7, .tag = 1, .slots = 1u << 19, .gap = true})).gap
                  && soldier_id::Unpack(soldier_id::Pack({.number = 7, .tag = 1, .slots = 1u << 19, .gap = true})).slots
                         == 1u << 19
                  && !soldier_id::Unpack(soldier_id::Pack({.number = 7, .tag = soldier_id::TAG_MASK, .slots = 1u << 19})).gap);
    Expect(ROW_SOLDIER_ID == 24 && ROW_COUNT == 32 && std::wstring_view(ROW_INI_KEYS[ROW_SOLDIER_ID]) == L"SoldierId"
               && (ROWS_OFF_BY_DEFAULT & RowBit(ROW_SOLDIER_ID)) != 0 && SITES[LABEL_SOLDIER_SUBMIT_ENTRY].address == 0xa56ad0
               && SITES[LABEL_SKINNED_ADD_ENTRY].address == 0x34185f0
               && SITES[LABEL_SKINNED_ADD_ENTRY].group == LABEL_SOLDIER_SUBMIT_ENTRY
               && SITES[LABEL_RIGID_PART_ADD_1].address == 0x33f3445 && SITES[LABEL_RIGID_PART_ADD_2].address == 0x33f3bc2
               && SITES[LABEL_RIGID_PART_ADD_1].kind == SITE_MID && SITES[LABEL_RIGID_PART_ADD_2].kind == SITE_MID
               && SITES[LABEL_RIGID_PART_ADD_1].group == LABEL_RIGID_PART_ADD_1
               && SITES[LABEL_RIGID_PART_ADD_2].group == LABEL_RIGID_PART_ADD_1
               && MID_SITE_GATES[LABEL_RIGID_PART_ADD_1].thread_slot == &soldier_id::state.submit_slot
               && MID_SITE_GATES[LABEL_RIGID_PART_ADD_2].thread_slot == &soldier_id::state.submit_slot,
           "the row, its key, off by default, its two sites in one group, its two rigid part sites in another, gated by "
           "the thread's open submit");
  }
  const bool bench = (argc > 1 && std::wstring_view(argv[1]) == L"-bench");
  if (!bench) {
    RunShaderChecks();
  }

  // The row out (no tables), then in but wanted by nobody: each call passed on as it came, no table touched.
  game.SetCounter(5);
  Submit(7);
  DrawView();
  // The plugin's memory, as main.cpp commits it.
  soldier_id::UseMemory(static_cast<uint8_t*>(
      VirtualAlloc(nullptr, soldier_id::MEMORY_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)));
  soldier_id::state.rigid_parts = true;
  Submit(107);
  DrawView();
  Expect(arguments_ok.load() && game_submits.load() == 2 && game_adds.load() != 0 && game_view_draws.load() == 2
             && soldier_id::state.frame.load() == 0 && soldier_id::OpenSubmit() == nullptr
             && soldier_id::state.tables[1].slots[0].key.load() == 0,
         "the row out, or not wanted: each call passed on with its arguments, nothing written");

  if (bench) {
    block.hooks_wanted.store(RowBit(ROW_SOLDIER_ID));
    RunBench();
    return failures;
  }

  // The hooks change no byte of the game's memory: a frame with them leaves what a frame without them leaves.
  ParallelLoop loop;
  const auto fresh_battle = [] {
    for (uint32_t index = 0; index < SOLDIERS; ++index) game.Construct(index);
    game.SetCounter(0);
    game.time = 0;
    history.assign(SOLDIERS, {});
    seen = {};
  };
  fresh_battle();
  RunFrame(&loop);
  RunFrame(&loop);
  const std::vector<uint8_t> memory_without = GameMemory();
  block.callbacks.store(&CALLBACKS_V4);
  block.hooks_wanted.store(RowBit(ROW_SOLDIER_ID));
  fresh_battle();
  RunFrame(&loop);
  const uint64_t first_frame_calls = seen.calls;
  RunFrame(&loop);
  Expect(GameMemory() == memory_without && arguments_ok.load(),
         "the hooks change no byte of the display or its records, and pass every argument on");
  PrintSeen("a battle's first two frames");
  Expect(first_frame_calls == 0 && seen.calls == 1 && seen.wrong == 0 && seen.known * 10 > seen.moves * 9
             && seen.moves_wrong == 0 && seen.old_form_wrong >= seen.known,
         "a battle's first frame is kept back; in its second each soldier drawn in the first has its movement (the "
         "records start as the game's constructor leaves them); control: the form from the record knows none of them");

  // T-ID's part without a game: 600 frames, with a shadow map's view first in every third.
  seen = {.last_frame = seen.last_frame};
  shadow_first = true;
  main_not_first = 0;
  soldier_id::Totals totals;
  uint64_t dropped = 0;
  uint64_t missing = 0;
  uint32_t most_slots = 0;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    RunFrame(&loop);
    const soldier_id::Frame last = soldier_id::Unpack(soldier_id::state.frame.load());
    totals = soldier_id::TotalsOf(soldier_id::state.tables[last.number % soldier_id::TABLES]);
    dropped += totals.dropped;
    missing += seen.last_missing;
    most_slots = std::max(most_slots, last.slots);
  }
  shadow_first = false;
  PrintSeen("600 frames");
  std::printf("  %u keys in the last frame, %u slots; %llu keys without a slot in 600 frames, %llu not found\n", totals.keys,
              most_slots, dropped, missing);
  Expect(seen.calls == FRAMES && BarsHold(),
         "600 frames of 10,000 soldiers on 16 threads: every key found is its own soldier's and part's, every movement "
         "the last place minus this one, at least 99.9 % of the keys found");
  Expect(dropped == missing, "the keys not found are the ones counted");
  std::printf("  sprites: %llu of %llu soldiers drawn as models or out of view have a sprite's key\n", seen.no_sprite_found,
              seen.no_sprite);
  Expect(seen.sprites > 1000000 && seen.no_sprite > 1000000 && seen.no_sprite_found == 0,
         "a sprite's key for each soldier drawn as a card and for no other");
  std::printf("  rigid parts: %llu of %llu found as their soldier's part, %llu crews' second parts; %llu of a class that "
              "changes the rows found\n",
              seen.rigid_found, seen.rigid, seen.crew_second, seen.unkeyed_found);
  Expect(seen.rigid > 100000 && seen.rigid_found == seen.rigid && seen.crew_second > 1000 && seen.unkeyed_found == 0,
         "rigid parts through both sites: each its soldier's, a crew's second part of one mesh part 1; a class that "
         "changes the rows gets no key");
  std::printf("  views: %llu hand-overs in a shadow map's view of %u frames that drew one first, %llu behind a view's "
              "draw; control: waiting for the main view comes behind a view's draw in %u frames\n",
              seen.shadow_calls, main_not_first, seen.late_calls, main_not_first);
  Expect(main_not_first >= FRAMES / 4 && seen.shadow_calls == main_not_first && seen.late_calls == 0,
         "a frame whose first view is a shadow map's: the hand-over comes before that view's draw; control: waiting for "
         "the main view would come behind it");
  Expect(arguments_ok.load(), "every argument passed on");
  const uint64_t found = seen.models_found;
  std::printf("  controls: the index shifted by one %llu of %llu right; the part per add wrong %llu times; keys of three "
              "frames before found %llu of %llu, without the stamp %llu\n",
              seen.shifted_right, found, seen.per_add_wrong, seen.old_found, seen.old_keys, seen.old_found_without_stamp);
  Expect(seen.shifted_right * 1000 < found, "control: the index shifted by one fails");
  Expect(seen.per_add_wrong > FRAMES, "control: the part counted per add fails");
  Expect(seen.old_found == 0 && seen.old_found_without_stamp * 10 > seen.old_keys,
         "a key of a frame before is never found; control: without the stamp it is");

  // The number's low 16 bits come round: 65535, then 65537 (0 is an empty slot's). And a slot exactly 65,536 frames old.
  {
    const uint32_t tag = soldier_id::DisplayTag(game.display.data(), game.Counter() - 1);
    const soldier_id::Frame last = {.number = 65531, .tag = tag, .slots = 65536};
    soldier_id::state.frame.store(soldier_id::Pack(last));
    soldier_id::state.handed.store(last.number);
    seen = {.last_frame = last.number};
    // Its first frame knows nobody's last frame: the plugin's numbers were moved by hand.
    for (uint32_t frame = 0; frame < 9; ++frame) {
      known_expected = (frame != 0);
      RunFrame(&loop);
    }
    PrintSeen("over the stamp's wrap");
    Expect(seen.calls == 9 && BarsHold() && seen.last_frame == 65541, "the stamp's wrap: 9 frames over it as any other");
    std::vector<soldier_id::KeySlot> slots(soldier_id::SLOTS_MIN);
    soldier_id::Table table = {.slots = slots.data()};
    const SoldierKey key = {.low = 0x12345678, .high = 0x9abc};
    const soldier_id::Frame old_frame = {.number = 1000, .tag = 0, .slots = soldier_id::SLOTS_MIN};
    const soldier_id::Frame new_frame = {.number = 1000 + 65536, .tag = 0, .slots = soldier_id::SLOTS_MIN};
    const bool kept = soldier_id::Insert(&table, old_frame, key, 77);
    const auto* keys = reinterpret_cast<const SoldierKeySlot*>(slots.data());
    Expect(kept && SoldierFind(keys, soldier_id::SLOTS_MIN, old_frame.number, key) == 77
               && SoldierFind(keys, soldier_id::SLOTS_MIN, new_frame.number, key) == 0,
           "a slot of 65,536 frames before has the same stamp and is not found");
  }

  // The first insert of a key wins, on one thread and on 16 at once.
  {
    static std::vector<soldier_id::KeySlot> slots(soldier_id::SLOTS_MIN);
    static soldier_id::Table table = {.slots = slots.data()};
    static constexpr soldier_id::Frame FRAME = {.number = 3, .tag = 0, .slots = soldier_id::SLOTS_MIN};
    const auto* keys = reinterpret_cast<const SoldierKeySlot*>(slots.data());
    const SoldierKey key = KeyOfSprite({1.f, 2.f, 3.f});
    const bool both = soldier_id::Insert(&table, FRAME, key, 5) && soldier_id::Insert(&table, FRAME, key, 9);
    Expect(both && SoldierFind(keys, FRAME.slots, FRAME.number, key) == 5, "the first insert of a key wins");
    loop.Run(16000, [](uint32_t insert) {
      soldier_id::Insert(&table, FRAME, KeyOfSprite({static_cast<float>(insert % 1000u), 0.f, 9.f}), insert + 1u);
    });
    uint32_t right = 0;
    uint32_t slots_taken = 0;
    for (uint32_t row = 0; row < 1000; ++row) {
      const uint32_t who = SoldierFind(keys, FRAME.slots, FRAME.number, KeyOfSprite({static_cast<float>(row), 0.f, 9.f}));
      right += ((who != 0 && (who - 1u) % 1000u == row) ? 1u : 0u);
    }
    for (const soldier_id::KeySlot& slot : slots) slots_taken += ((slot.key.load() != 0) ? 1u : 0u);
    Expect(right == 1000 && slots_taken == 1001, "16 threads insert each of 1,000 keys 16 times: one slot a key");
  }

  // A full table: what fits is found, the rest is counted and not found; no search goes on past 16 probes.
  {
    std::vector<soldier_id::KeySlot> slots(soldier_id::SLOTS_MIN);
    soldier_id::Table table = {.slots = slots.data()};
    constexpr soldier_id::Frame FRAME = {.number = 3, .tag = 0, .slots = soldier_id::SLOTS_MIN};
    const auto* keys = reinterpret_cast<const SoldierKeySlot*>(slots.data());
    uint32_t inserted = 0;
    bool same = true;
    for (uint32_t row = 0; row < 10000; ++row) {
      const SoldierKey key = KeyOfSprite({static_cast<float>(row), 0.f, 9.f});
      const bool kept = soldier_id::Insert(&table, FRAME, key, row + 1u);
      inserted += (kept ? 1u : 0u);
      same = same && SoldierFind(keys, FRAME.slots, FRAME.number, key) == (kept ? row + 1u : 0u);
    }
    std::printf("  a full table: %u of 10,000 keys in %u slots\n", inserted, FRAME.slots);
    Expect(same && inserted > FRAME.slots * 9u / 10u && inserted <= FRAME.slots,
           "a full table: a key with a slot is found, one without is not");
  }
  // The same through the hooks: a frame of 100 soldiers, then all of them: the frame after it has room again.
  seen = {.last_frame = seen.last_frame};
  soldiers_checked = 100;
  for (uint32_t frame = 0; frame < 3; ++frame) RunFrame(&loop, 100);
  soldiers_checked = SOLDIERS;
  // Soldiers drawn again after three frames: their movement is not known. The true count of known ones: the first 100
  // drawn in this frame and the one before.
  const uint64_t moves_wrong_before = seen.moves_wrong;
  const uint64_t known_before = seen.known;
  uint64_t burst_known_true = 0;
  for (uint32_t soldier = 0; soldier < 100; ++soldier) {
    burst_known_true += ((DrawnAt(soldier, game.time) && DrawnAt(soldier, game.time - 1)) ? 1u : 0u);
  }
  RunFrame(&loop);
  const soldier_id::Frame burst = soldier_id::Unpack(soldier_id::state.frame.load());
  const uint32_t burst_dropped = soldier_id::TotalsOf(soldier_id::state.tables[burst.number % soldier_id::TABLES]).dropped;
  const uint32_t burst_missing = seen.last_missing;
  const uint64_t burst_moves_wrong = seen.moves_wrong - moves_wrong_before;
  const uint64_t burst_known = seen.known - known_before;
  RunFrame(&loop);
  std::printf("  from 100 soldiers to 10,000: %u keys without a slot in the first frame (%u not found), %u in the next; "
              "%llu movements known (true count %llu), %llu wrong\n",
              burst_dropped, burst_missing, seen.last_missing, burst_known, burst_known_true, burst_moves_wrong);
  Expect(burst.slots == soldier_id::SLOTS_MIN && burst_dropped != 0 && burst_dropped == burst_missing && seen.wrong == 0
             && burst_moves_wrong == 0 && burst_known == burst_known_true && seen.last_missing <= 20,
         "a sudden crowd: the keys without a slot are counted and not found, none is wrong, every movement right, the "
         "next frame has room");
  // All of them submitted, but only some in view, then all in view in one frame (a turn of the camera): the table has room.
  for (const uint32_t in_view : {100u, 2000u}) {
    out_of_view_from = in_view;
    for (uint32_t frame = 0; frame < 3; ++frame) RunFrame(&loop);
    out_of_view_from = SOLDIERS;
    RunFrame(&loop);
    const soldier_id::Frame turn = soldier_id::Unpack(soldier_id::state.frame.load());
    const uint32_t turn_dropped =
        soldier_id::TotalsOf(soldier_id::state.tables[turn.number % soldier_id::TABLES]).dropped;
    std::printf("  %u soldiers in view, then 10,000: %u slots, %u keys without one (%u not found)\n", in_view, turn.slots,
                turn_dropped, seen.last_missing);
    Expect(turn.slots >= 2u * SOLDIERS && turn_dropped == 0 && seen.last_missing == 0 && seen.wrong == 0,
           "a turn of the camera: no key is lost when the soldiers submitted out of view come into view");
  }

  // A soldier submitted twice in a frame keeps its movement; a submit inside a submit leaves the outer soldier current.
  {
    const uint32_t chariot = 107;
    const uint32_t other = 108;
    game.SetCounter(game.Counter() + 1);  // a gap: the next frame is kept back
    ++game.time;
    const auto single_frame = [&](auto&& submits) {
      submits();
      game.SetCounter(game.Counter() + 1);
      block.callbacks.store(nullptr);
      DrawView();
      block.callbacks.store(&CALLBACKS_V4);
      ++game.time;
    };
    single_frame([&] { Submit(chariot); });
    single_frame([&] {
      Submit(chariot);
      Submit(chariot);
    });
    const soldier_id::Frame last = soldier_id::Unpack(soldier_id::state.frame.load());
    const SoldierMove twice = soldier_id::state.tables[last.number % soldier_id::TABLES].moves[chariot];
    const std::array<float, 3> from = history[chariot].before.place;
    const std::array<float, 3> to = history[chariot].now.place;
    Expect(twice.known == 1.f && twice.move[0] == from[0] - to[0] && twice.move[2] == from[2] - to[2] && twice.move[0] != 0.f,
           "a soldier submitted twice in a frame keeps the first submit's movement");
    single_frame([&] {
      static uint32_t nested = other;
      inside_submit = [](uint32_t soldier) {
        if (soldier == nested) return;
        Submit(nested);
      };
      Submit(chariot);
      inside_submit = nullptr;
    });
    const soldier_id::Frame nested_frame = soldier_id::Unpack(soldier_id::state.frame.load());
    const auto* keys = reinterpret_cast<const SoldierKeySlot*>(
        soldier_id::state.tables[nested_frame.number % soldier_id::TABLES].slots);
    bool right = soldier_id::OpenSubmit() == nullptr;
    for (const uint32_t soldier : {chariot, other}) {
      const Instances instances = InstancesOf(soldier, history[soldier].now.place, game.time - 1);
      for (uint32_t added = 0; added < instances.count; ++added) {
        if (!instances.list[added].keyed) continue;
        right = right
                && SoldierFind(keys, nested_frame.slots, nested_frame.number, KeyOfRows(instances.list[added].rows))
                       == ((soldier + 1u) | (instances.list[added].part << SOLDIER_INDEX_BITS));
      }
    }
    Expect(right, "a submit inside a submit: each instance is its own soldier's, the outer one's later adds too");
  }

  // The game's forced pose, the record's second writer (the followed soldier's camera, a siege engine's ropes and crew,
  // a boarding's grapples): the counter its next submit sees and the place, written before the display's loop, after it,
  // or both, from the soldiers' 8th frame on. The submit then leaves the record as it is and draws the soldier there.
  // Beside them a teleport (a true movement) and a recycled index (another object at a record made anew).
  {
    static uint32_t recycled_object = RECYCLED;
    walk_start = game.time;
    pose = [](uint32_t soldier, uint32_t time) {
      return ((soldier >= FORCED_BEFORE && soldier <= RECYCLED) ? Walk(soldier, time) : PlaceOf(soldier, time));
    };
    seen = {.last_frame = seen.last_frame};
    SoldierMove teleport_move;
    SoldierMove recycled_first;
    SoldierMove recycled_next;
    for (uint32_t step = 0; step < 30; ++step) {
      const uint32_t time = game.time;
      if (step >= 8) {
        game.ForcePose(FORCED_BEFORE, Walk(FORCED_BEFORE, time));
        game.ForcePose(FORCED_BOTH, Walk(FORCED_BOTH, time));
      }
      if (step == 20) {
        game.Construct(RECYCLED);
      }
      for (uint32_t soldier = FORCED_BEFORE; soldier <= RECYCLED; ++soldier) {
        Submit(soldier, ((soldier == RECYCLED && step >= 20) ? &recycled_object : nullptr));
      }
      game.SetCounter(game.Counter() + 1);
      if (step >= 7) {
        game.ForcePose(FORCED_AFTER, Walk(FORCED_AFTER, time));
        std::array<float, 3> place = Walk(FORCED_BOTH, time);
        place[2] += 0.5f;
        game.ForcePose(FORCED_BOTH, place);
      }
      DrawViews();
      const soldier_id::Frame frame = soldier_id::Unpack(soldier_id::state.frame.load());
      const SoldierMove* moves = soldier_id::state.tables[frame.number % soldier_id::TABLES].moves;
      teleport_move = ((step == 15) ? moves[TELEPORT] : teleport_move);
      recycled_first = ((step == 20) ? moves[RECYCLED] : recycled_first);
      recycled_next = ((step == 21) ? moves[RECYCLED] : recycled_next);
      ++game.time;
    }
    pose = &PlaceOf;
    PrintSeen("forced poses, a teleport, a recycled index");
    std::printf("  the teleport's movement %.3f (known %.0f); the recycled index known %.0f, then %.0f\n",
                teleport_move.move[0], teleport_move.known, recycled_first.known, recycled_next.known);
    Expect(seen.calls == 30 && BarsHold() && seen.moves == 150 && seen.known == 144,
           "forced poses before the loop, after it and both, as the soldier walks, stands and walks back: every movement "
           "the place drawn before minus the place drawn now");
    Expect(teleport_move.known == 1.f && teleport_move.move[0] == Walk(TELEPORT, walk_start + 14)[0] - Walk(TELEPORT, walk_start + 15)[0]
               && teleport_move.move[0] == -300.f && recycled_first.known == 0.f && recycled_next.known == 1.f,
           "a teleport is its true movement; a recycled index is not known in its object's first frame, known after");
    Expect(seen.old_form_wrong >= 20, "control: the movement read from the record is wrong for the forced poses");
  }

  // A submit behind its frame's hand-over: its keys go into the table already handed over, and while it runs its entry
  // reads "not known" (it held a movement of three frames before); the frame after knows its movement.
  {
    for (uint32_t frame = 0; frame < 4; ++frame) RunFrame(&loop);
    static uint32_t late = 0;
    for (late = 0; late < SOLDIERS; ++late) {
      bool every = InstancesOf(late, PlaceOf(late, game.time), game.time).count != 0;
      for (uint32_t back = 0; back <= 4; ++back) every = every && DrawnAt(late, game.time - back);
      if (every) break;
    }
    seen = {.last_frame = seen.last_frame};
    loop.Run(SOLDIERS, [](uint32_t soldier) {
      if (soldier != late) {
        SubmitIfDrawn(soldier);
      }
    });
    DrawViews();
    const soldier_id::Frame frame = soldier_id::Unpack(soldier_id::state.frame.load());
    const SoldierMove stale = soldier_id::state.tables[frame.number % soldier_id::TABLES].moves[late];
    static uint32_t who_inside = 0;
    static float known_inside = -1.f;
    after_first_add = [](uint32_t soldier) {
      const soldier_id::Submit& submit = *soldier_id::OpenSubmit();
      who_inside = SoldierFind(reinterpret_cast<const SoldierKeySlot*>(submit.table->slots), submit.frame.slots,
                               submit.frame.number,
                               KeyOfRows(InstancesOf(soldier, history[soldier].now.place, game.time).list[0].rows));
      known_inside = submit.table->moves[soldier].known;
    };
    Submit(late);
    after_first_add = nullptr;
    const uint64_t calls_in_frame = seen.calls;
    game.SetCounter(game.Counter() + 1);
    ++game.time;
    RunFrame(&loop);
    PrintSeen("a submit behind its frame's hand-over, and the frame after");
    Expect(late < SOLDIERS && stale.known == 1.f && who_inside == late + 1u && known_inside == 0.f && calls_in_frame == 1
               && seen.calls == 2 && BarsHold() && history[late].before.time == game.time - 2,
           "a submit behind its frame's hand-over: its key in, its entry not known while it runs (control: three frames "
           "old and known before), its movement right in the frame after");
  }

  // The rigid part sites' gate per thread, through the stub as main.cpp writes it: a frame on 16 threads calls the site
  // once inside each soldier's submit and once outside it. Control: the gate on the row's bit (the form before it).
  {
    auto* code =
        static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    std::array<uint32_t, 2> inside_calls = {};
    std::array<uint32_t, 2> outside_calls = {};
    std::array<uint32_t, 2> submits = {};
    for (const bool per_thread : {true, false}) {
      const trampoline::MidGate word_gate = {.word = &block.hooks_wanted, .mask = RowBit(ROW_SOLDIER_ID)};
      rigid_site = WriteRigidSite(code, code + 0x1000, &CountingHandler,
                                  (per_thread ? MID_SITE_GATES[LABEL_RIGID_PART_ADD_1] : word_gate));
      gate_calls = 0;
      gate_calls_outside = 0;
      const uint32_t submits_before = game_submits.load();
      loop.Run(SOLDIERS, [](uint32_t soldier) {
        SubmitIfDrawn(soldier);
        rigid_site();
      });
      game.SetCounter(game.Counter() + 1);
      DrawViews();
      ++game.time;
      submits[per_thread ? 0 : 1] = game_submits.load() - submits_before;
      outside_calls[per_thread ? 0 : 1] = gate_calls_outside.load();
      inside_calls[per_thread ? 0 : 1] = gate_calls.load() - gate_calls_outside.load();
    }
    rigid_site = nullptr;
    std::printf("  rigid part sites' gate: %u calls inside %u submits, %u of %u outside; control (the row's bit): %u "
                "outside\n",
                inside_calls[0], submits[0], outside_calls[0], SOLDIERS, outside_calls[1]);
    Expect(submits[0] > SOLDIERS * 9u / 10u && inside_calls[0] == submits[0] && outside_calls[0] == 0
               && inside_calls[1] == submits[1] && outside_calls[1] == SOLDIERS,
           "the rigid part sites' gate opens on a thread inside a soldier's submit only; control: the gate on the "
           "row's bit opens for every rigid part");
  }

  // A rigid part in a submit with the parts' group out: no key, the skinned parts keep theirs.
  {
    // A soldier with a shield and a model at this time.
    uint32_t shield = 4;
    while (std::ranges::none_of(InstancesOf(shield, PlaceOf(shield, game.time), game.time).list,
                                [](const Instance& instance) { return instance.rigid_class == RIGID_KEEPS; })) {
      shield += 9;
    }
    soldier_id::state.rigid_parts = false;
    Submit(shield);
    soldier_id::state.rigid_parts = true;
    const soldier_id::Frame frame = soldier_id::Unpack(soldier_id::state.frame.load());
    const soldier_id::Table& table = soldier_id::state.tables[frame.number % soldier_id::TABLES];
    const auto* keys = reinterpret_cast<const SoldierKeySlot*>(table.slots);
    const Instances instances = InstancesOf(shield, history[shield].now.place, game.time);
    uint32_t skinned_found = 0;
    uint32_t rigid_found = 0;
    for (uint32_t added = 0; added < instances.count; ++added) {
      const uint32_t who = SoldierFind(keys, frame.slots, frame.number, KeyOfRows(instances.list[added].rows));
      ((instances.list[added].rigid_class != 0) ? rigid_found : skinned_found) += ((who != 0) ? 1u : 0u);
    }
    game.SetCounter(game.Counter() + 1);
    ++game.time;
    std::printf("  rigid parts: with their group out %u rigid of the shield's found, %u skinned\n", rigid_found,
                skinned_found);
    Expect(rigid_found == 0 && skinned_found != 0 && arguments_ok.load(),
           "with the parts' group out only the skinned parts are keyed; the handler writes no register");
  }

  // The rigid parts' test arm on and off over the same frame, with rigid parts that share a later skinned mesh's rows:
  // the first insert of a key names it, so a harness names the second horse's rows as its own part 0 and the horse is
  // then found as part 0. Without the arm each skinned instance and each card names the scene's soldier and part.
  {
    struct Names {
      std::vector<uint32_t> skinned, sprites;  // in the scene's order
      uint32_t skinned_wrong = 0;    // found, another soldier or part than the scene's
      uint32_t horses_wrong = 0;     // of these a chariot's second horse, found as its part 0
      uint32_t sprites_wrong = 0;
      uint32_t missing = 0;          // skinned instances and cards not found
      uint32_t rigid_own_found = 0;  // rigid parts whose rows no skinned mesh has
      uint32_t dropped = 0;
    };
    std::array<Names, 2> arms;
    shared_rows = true;
    block.callbacks.store(nullptr);
    RunFrame(&loop);
    const uint32_t time = game.time;
    for (const bool rigid_parts : {false, true}) {
      soldier_id::state.rigid_parts = rigid_parts;
      game.time = time;
      loop.Run(SOLDIERS, &SubmitIfDrawn);
      game.SetCounter(game.Counter() + 1);
      Names& names = arms[rigid_parts ? 1 : 0];
      const soldier_id::Frame frame = soldier_id::Unpack(soldier_id::state.frame.load());
      const soldier_id::Table& table = soldier_id::state.tables[frame.number % soldier_id::TABLES];
      const auto* keys = reinterpret_cast<const SoldierKeySlot*>(table.slots);
      names.dropped = soldier_id::TotalsOf(table).dropped;
      for (uint32_t soldier = 0; soldier < SOLDIERS; ++soldier) {
        if (!DrawnAt(soldier, time)) continue;
        const std::array<float, 3>& place = history[soldier].now.place;
        const Instances instances = InstancesOf(soldier, place, time);
        for (uint32_t added = 0; added < instances.count; ++added) {
          const Instance& instance = instances.list[added];
          const uint32_t who = SoldierFind(keys, frame.slots, frame.number, KeyOfRows(instance.rows));
          if (instance.rigid_class != 0) {
            const bool own = std::ranges::none_of(instances.list.begin(), instances.list.begin() + instances.count,
                                                  [&](const Instance& other) {
                                                    return other.rigid_class == 0 && other.rows == instance.rows;
                                                  });
            names.rigid_own_found += ((own && who != 0) ? 1u : 0u);
            continue;
          }
          names.skinned.push_back(who);
          names.missing += ((who == 0) ? 1u : 0u);
          if (who == 0 || who == ((soldier + 1u) | (instance.part << SOLDIER_INDEX_BITS))) continue;
          ++names.skinned_wrong;
          names.horses_wrong += ((instance.part == 1u && who == soldier + 1u) ? 1u : 0u);
        }
        if (FlagsOf(soldier, instances) != soldier_id::RECORD_DRAWN_AS_CARD) continue;
        const uint32_t sprite = SoldierFind(keys, frame.slots, frame.number, KeyOfSprite(place));
        names.sprites.push_back(sprite);
        names.missing += ((sprite == 0) ? 1u : 0u);
        names.sprites_wrong += ((sprite != 0 && sprite != soldier + 1u) ? 1u : 0u);
      }
    }
    ++game.time;
    shared_rows = false;
    soldier_id::state.rigid_parts = true;
    block.callbacks.store(&CALLBACKS_V4);
    const auto& [without, with] = arms;
    uint32_t differ = 0;
    for (size_t index = 0; index < without.skinned.size(); ++index) {
      differ += ((without.skinned[index] != with.skinned[index]) ? 1u : 0u);
    }
    std::printf("  rigid parts' arm off and on: %zu skinned instances and %zu cards; %u and %u of another part than the "
                "scene's (%u and %u a chariot's second horse), %u instances differ; %u and %u not found (%u and %u "
                "counted); %u and %u rigid parts of their own rows found\n",
                without.skinned.size(), without.sprites.size(), without.skinned_wrong, with.skinned_wrong,
                without.horses_wrong, with.horses_wrong, differ, without.missing, with.missing, without.dropped,
                with.dropped, without.rigid_own_found, with.rigid_own_found);
    Expect(without.skinned.size() > SOLDIERS / 2u && without.sprites.size() > SOLDIERS / 5u && without.skinned_wrong == 0
               && without.sprites_wrong == 0 && without.missing == 0 && without.dropped == 0
               && without.rigid_own_found == 0,
           "without the rigid parts' arm each skinned instance and each card names the scene's soldier and part, and no "
           "rigid part has a key");
    Expect(with.sprites == without.sprites && with.missing == 0 && with.rigid_own_found > SOLDIERS / 100u
               && with.horses_wrong > SOLDIERS / 200u && with.skinned_wrong == with.horses_wrong
               && differ == with.horses_wrong,
           "with the arm the same, but for a chariot's second horse whose harness named its rows first: found as part 0");
  }

  // A record that is no entry of the display's array, and one past the most soldiers: passed on, no identity.
  {
    const uint64_t frame_before = soldier_id::state.frame.load();
    soldier_id::Submit submit;
    const uint8_t* records = game.records.data();
    Expect(!soldier_id::Begin(game.display.data(), nullptr, records + 8, &submit)
               && !soldier_id::Begin(game.display.data(), nullptr, records - soldier_id::RECORD_BYTES, &submit)
               && !soldier_id::Begin(game.display.data(), nullptr,
                                     records + (size_t{SOLDIER_COUNT_MAX} * soldier_id::RECORD_BYTES), &submit)
               && soldier_id::state.frame.load() == frame_before,
           "a record outside the display's array gives no identity and begins no frame");
    // A soldier of more instances than fit: the first 64 rows of a mesh keep theirs, the others are counted.
    game.SetCounter(game.Counter() + 1);
    const bool begun = soldier_id::Begin(game.display.data(), nullptr, game.Record(3), &submit);
    for (uint32_t instance = 0; instance < 70; ++instance) {
      const std::array<float, 12> rows = {static_cast<float>(instance), 1.f};
      soldier_id::AddInstance(&submit, &meshes[0], rows.data());
    }
    const auto* keys = reinterpret_cast<const SoldierKeySlot*>(submit.table->slots);
    const auto who_of = [&](float instance) {
      return SoldierFind(keys, submit.frame.slots, submit.frame.number, KeyOfRows({instance, 1.f}));
    };
    Expect(begun && submit.row_set_count == 64 && submit.dropped == 6 && who_of(63.f) == (4u | (63u << SOLDIER_INDEX_BITS))
               && who_of(64.f) == 0,
           "a soldier of 70 instances of one mesh: 64 parts, 6 counted");
    // The compare with the last add's rows: rows that differ from them in one of the 12 floats alone are other rows, equal
    // ones keep the key, and what an earlier submit left there counts for nothing.
    game.SetCounter(game.Counter() + 1);
    const bool begun_again = soldier_id::Begin(game.display.data(), nullptr, game.Record(3), &submit);
    keys = reinterpret_cast<const SoldierKeySlot*>(submit.table->slots);
    const std::array<float, 12> base = {1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f, 10.f, 11.f, 12.f};
    submit.last_rows = std::bit_cast<std::array<uint32_t, 12>>(base);
    submit.last_key = {};
    soldier_id::AddInstance(&submit, &meshes[0], base.data());
    uint32_t rows_right =
        ((SoldierFind(keys, submit.frame.slots, submit.frame.number, KeyOfRows(base)) == 4u) ? 1u : 0u);
    for (uint32_t value = 0; value < base.size(); ++value) {
      std::array<float, 12> rows = base;
      rows[value] += 0.5f;
      soldier_id::AddInstance(&submit, &meshes[0], rows.data());
      soldier_id::AddInstance(&submit, &meshes[0], base.data());
      rows_right += ((SoldierFind(keys, submit.frame.slots, submit.frame.number, KeyOfRows(rows))
                      == (4u | ((value + 1u) << SOLDIER_INDEX_BITS)))
                         ? 1u
                         : 0u);
    }
    soldier_id::AddInstance(&submit, &meshes[1], base.data());
    Expect(begun_again && rows_right == 13 && submit.keys == 13 && submit.row_set_count == 14 && submit.dropped == 0,
           "the last add's rows: one other float of the 12 makes other rows, equal rows keep the key");
  }

  // The block's versions: an add-on built before soldier_moves (versions 1-3's Callbacks) is never called; the row not
  // wanted: no call either; two displays in turn: no call.
  {
    seen = {.last_frame = seen.last_frame};
    Callbacks old_callbacks = {.version = 3, .soldier_moves = &OnSoldierMoves};
    for (const size_t old_bytes : {offsetof(Callbacks, light_row), offsetof(Callbacks, soldier_moves)}) {
      old_callbacks.bytes = static_cast<uint32_t>(old_bytes);
      block.callbacks.store(&old_callbacks);
      for (uint32_t frame = 0; frame < 3; ++frame) RunFrame(&loop);
    }
    block.callbacks.store(&CALLBACKS_V4);
    Expect(seen.calls == 0, "an older add-on's Callbacks: soldier_moves never called");
    block.hooks_wanted.store(0);
    for (uint32_t frame = 0; frame < 3; ++frame) RunFrame(&loop);
    Expect(seen.calls == 0, "the row not wanted: no call");
    block.hooks_wanted.store(RowBit(ROW_SOLDIER_ID));
    RunFrame(&loop);
    const uint64_t first = seen.calls;
    RunFrame(&loop);
    Expect(first == 0 && seen.calls == 1 && BarsHold(), "wanted again: the first frame is kept back, the next is whole");
    const uint8_t* display = game.display.data();
    std::vector<uint8_t> second_display = game.display;
    for (uint32_t frame = 0; frame < 4; ++frame) {
      soldier_id::Submit submit;
      const uint8_t* drawn = ((frame % 2u == 0) ? second_display.data() : display);
      if (soldier_id::Begin(drawn, nullptr, game.Record(0), &submit)) {
        soldier_id::End(&submit);
      }
      DrawView();
    }
    Expect(seen.calls == 1, "two displays in turn: no frame follows the one before, none is handed over");
  }

  // The test arm: 600 frames of 1,000 soldiers from its first frame on, without an add-on; one file, in order.
  {
    block.callbacks.store(nullptr);
    block.hooks_wanted.store(0);
    std::array<wchar_t, soldier_id::LOG_PATH_CAPACITY> folder = {};
    GetCurrentDirectoryW(static_cast<DWORD>(folder.size()), folder.data());
    const std::wstring path = std::wstring(folder.data()) + L"\\" + SOLDIER_ID_LOG_FILE;
    DeleteFileW(path.c_str());
    std::ranges::copy(path, soldier_id::log.path.begin());
    soldier_id::log.rows = static_cast<SoldierLogRow*>(VirtualAlloc(
        nullptr, soldier_id::LOG_ROWS * sizeof(SoldierLogRow), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    soldier_id::log.first_frame = soldier_id::Unpack(soldier_id::state.frame.load()).number + 3;
    uint64_t submits = 0;
    uint32_t frames = 0;
    game.SetCounter(game.Counter() + 1);  // the case above already began a frame at this counter
    while (!soldier_id::log.closed.load() && frames < SOLDIER_LOG_FRAMES + 10) {
      const uint32_t before = game_submits.load();
      RunFrame(&loop, 1000);
      submits += ((frames >= 2) ? game_submits.load() - before : 0u);
      ++frames;
    }
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    SoldierLogHeader header = {};
    std::memcpy(&header, bytes.data(), std::min(bytes.size(), sizeof(header)));
    std::vector<SoldierLogRow> rows((bytes.size() >= sizeof(header)) ? (bytes.size() - sizeof(header)) / sizeof(SoldierLogRow) : 0);
    if (!rows.empty()) {
      std::memcpy(rows.data(), bytes.data() + sizeof(header), rows.size() * sizeof(SoldierLogRow));
    }
    uint32_t hand_overs = 0;
    uint32_t right = 0;
    bool in_order = true;
    std::set<uint32_t> submit_threads;
    for (const SoldierLogRow& row : rows) {
      in_order = in_order && row.frame == header.first_frame + hand_overs;
      if (row.index == SOLDIER_LOG_HAND_OVER) {
        ++hand_overs;
        right += ((row.place_after[0] == 21 && row.place_after[1] == 0 && row.place_after[2] == 1
                   && row.thread == GetCurrentThreadId() && row.reserved == 0
                   && row.soldier == reinterpret_cast<uintptr_t>(game.records.data()))
                      ? 1u
                      : 0u);
      } else {
        submit_threads.insert(row.thread);
        right += ((row.index < 1000 && row.soldier == reinterpret_cast<uintptr_t>(&game.soldiers[row.index])
                   && row.reserved == 0)
                      ? 1u
                      : 0u);
      }
    }
    std::printf("  test arm: %llu rows of %u frames in the file (%llu submits on %zu threads, %u frames run, %u rows "
                "right, in order %d)\n",
                static_cast<uint64_t>(rows.size()), hand_overs, submits, submit_threads.size(), frames, right,
                (in_order ? 1 : 0));
    Expect(header.magic == SOLDIER_LOG_MAGIC && header.version == SOLDIER_LOG_VERSION
               && header.row_bytes == sizeof(SoldierLogRow) && header.rows == rows.size() && header.dropped == 0
               && header.first_frame == soldier_id::log.first_frame && frames == SOLDIER_LOG_FRAMES + 2
               && hand_overs == SOLDIER_LOG_FRAMES && rows.size() == submits + hand_overs && right == rows.size() && in_order
               && Logged("renodx_attila64: soldier id: frames "),
           "test arm: the file holds each submit and each hand-over of 600 frames, each hand-over behind its frame's submits");
    // The submits' threads are the loop's, never the thread that draws the views (the checker divides by their count).
    Expect(submit_threads.size() > 1 && submit_threads.size() <= THREADS
               && !submit_threads.contains(GetCurrentThreadId()) && !submit_threads.contains(0u),
           "test arm: each submit's row names its thread, one of the loop's");
    if (!keep_log) {
      DeleteFileW(path.c_str());
    }
    const uint64_t state_before = soldier_id::state.frame.load();
    RunFrame(&loop, 1000);
    Expect(soldier_id::state.frame.load() == state_before, "test arm: after its file the hooks pass every call on again");
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
