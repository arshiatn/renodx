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
//   the ones not found are exactly the ones the plugin counted;
// - a movement is the last place minus this place, bit for bit, for each soldier drawn in the frame before, and "not
//   known" for each other one: 100 %;
// - every call reaches the game's functions with its arguments, and the hooks change no byte of the game's memory;
// - the key on the CPU is the key in the shader: 100 % of 100,000 rows, -0 and denormals among them (WARP, in software).
// Controls, each must fail: the index shifted by one; the part counted per add; a table read without its stamp.
// soldier_id_test.exe; exit code = failures. `-log` keeps the test arm's file (for the log's checker). `-bench` times the
// two hooks instead (a quiet PC; no gate).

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
#include <string>
#include <string_view>
#include <thread>
#include <vector>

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
constexpr uintptr_t ADD_PARAMS = 0xfeedface00000007;

// The game's objects as far as the hooks and the stand-ins read them.
struct Game {
  std::vector<uint8_t> display = std::vector<uint8_t>(0x500);
  std::vector<uint8_t> records = std::vector<uint8_t>(size_t{SOLDIERS} * soldier_id::RECORD_BYTES);
  std::vector<uint32_t> soldiers = std::vector<uint32_t>(SOLDIERS);  // a soldier's object: here its own number
  uint32_t time = 0;  // the battle's frame, for places and levels of detail

  Game() {
    const uint8_t* array = records.data();
    std::memcpy(display.data() + soldier_id::DISPLAY_RECORDS, &array, sizeof(array));
    for (uint32_t index = 0; index < SOLDIERS; ++index) soldiers[index] = index;
  }
  [[nodiscard]] uint8_t* Record(uint32_t index) {
    return records.data() + (size_t{index} * soldier_id::RECORD_BYTES);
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

// One instance of a soldier: its mesh (an address is all the hook uses), its world rows and the part it must get.
struct Instance {
  const void* mesh = nullptr;
  std::array<float, 12> rows = {};
  uint32_t part = 0;
};
struct Instances {
  std::array<Instance, 16> list;
  uint32_t count = 0;
};
std::array<uint8_t, 64> meshes;  // their addresses

std::array<float, 12> RowsOf(const std::array<float, 3>& place, float turn, float ahead) {
  const float sine = std::sin(turn);
  const float cosine = std::cos(turn);
  return {cosine, 0.f, sine, place[0] + (sine * ahead), 0.f, 1.f, 0.f, place[1], -sine, 0.f, cosine, place[2] + (cosine * ahead)};
}

// What the game adds for a soldier at a time: nothing but its sprite far away, one mesh or three of one model closer; a
// chariot (one soldier in 100) has two horses of one model (two meshes each, the first added twice, as for a second
// list), a car and two riders of one model.
Instances InstancesOf(uint32_t soldier, uint32_t time) {
  Instances instances;
  const std::array<float, 3> place = PlaceOf(soldier, time);
  const float turn = static_cast<float>(Mixed(soldier) % 1000u) * 0.006f + static_cast<float>(time) * 0.002f;
  const auto add = [&instances](uint32_t mesh, const std::array<float, 12>& rows, uint32_t part) {
    instances.list[instances.count++] = {.mesh = &meshes[mesh], .rows = rows, .part = part};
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
    add(1, second_horse, 1);
    if (detail != 0) add(2, second_horse, 1);
    add(3, RowsOf(place, turn, 0.f), 0);
    add(4, RowsOf(place, turn, 0.3f), 0);
    add(4, RowsOf(place, turn, -0.3f), 1);
    return instances;
  }
  if (detail == 0) return instances;
  const uint32_t model = 5u + (soldier % 5u * 3u);
  for (uint32_t mesh = 0; mesh < ((detail == 1) ? 3u : 1u); ++mesh) {
    add(model + mesh, RowsOf(place, turn, 0.f), 0);
  }
  return instances;
}

// The stand-ins for the game's functions, called through the hooks' originals.
std::atomic<uint32_t> game_adds = 0;
std::atomic<uint32_t> game_submits = 0;
std::atomic<uint32_t> game_view_draws = 0;
std::atomic<bool> arguments_ok = true;
std::array<uint8_t, 8> handle_bytes;
std::array<uint8_t, 48> clip_bytes;
// Called inside a submit after its first instance, when set: for the nested submit's check.
void (*inside_submit)(uint32_t soldier) = nullptr;

ATTILA64_GAME_CALL void GameAdd(const void* mesh, const void* handle, void* bones, void* bone_rows, const float* rows,
                                const void* clip, uintptr_t params) noexcept {
  game_adds.fetch_add(1, std::memory_order_relaxed);
  if (mesh == nullptr || handle != handle_bytes.data() || bones != handle_bytes.data() + 1
      || bone_rows != handle_bytes.data() + 2 || rows == nullptr || clip != clip_bytes.data() || params != ADD_PARAMS) {
    arguments_ok.store(false);
  }
}
// The hooks as the game reaches them, through pointers the compiler cannot see through.
volatile SkinnedAddFn add_hook = reinterpret_cast<SkinnedAddFn>(&SkinnedAddEntry);
volatile SoldierSubmitFn submit_hook = reinterpret_cast<SoldierSubmitFn>(&SoldierSubmitEntry);
volatile ViewDrawFn view_hook = reinterpret_cast<ViewDrawFn>(&ViewDrawEntry);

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
  std::memcpy(&drawn_frame, own_record + soldier_id::RECORD_DRAWN_FRAME, sizeof(drawn_frame));
  if (drawn_frame != counter || inside_submit != nullptr) {
    const std::array<float, 3> place = PlaceOf(index, game.time);
    std::memcpy(own_record + soldier_id::RECORD_DRAWN_FRAME, &counter, sizeof(counter));
    std::memcpy(own_record + soldier_id::RECORD_PLACE, place.data(), sizeof(place));
  }
  const Instances instances = InstancesOf(index, game.time);
  for (uint32_t added = 0; added < instances.count; ++added) {
    add_hook(instances.list[added].mesh, handle_bytes.data(), handle_bytes.data() + 1, handle_bytes.data() + 2,
             instances.list[added].rows.data(), clip_bytes.data(), ADD_PARAMS);
    if (added == 0 && inside_submit != nullptr) inside_submit(index);
  }
}

void Submit(uint32_t soldier) {
  submit_hook(game.display.data(), &game.soldiers[soldier], game.Record(soldier), SUBMIT_HANDLE, SUBMIT_FIRST.data(),
              SUBMIT_SECOND.data(), 7.f, 8.f, SUBMIT_FLAG);
}

ATTILA64_GAME_CALL void GameViewDraw(void* /*node*/, void* /*context*/, void* /*view*/) noexcept {
  game_view_draws.fetch_add(1, std::memory_order_relaxed);
}
ATTILA64_GAME_CALL uint32_t GameViewKind(void* /*view*/) noexcept { return 21; }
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
  if (DrawnAt(soldier, game.time)) Submit(soldier);
}
// One frame as the game makes it: the loop, the counter raised at the end of the display's draw, then the views.
void RunFrame(ParallelLoop* loop, uint32_t soldiers = SOLDIERS) {
  loop->Run(soldiers, &SubmitIfDrawn);
  game.SetCounter(game.Counter() + 1);
  DrawView();
  DrawView();
  ++game.time;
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
bool known_expected = true;  // false: the battle's first frames, where nothing may be known

void OnSoldierMoves(uint32_t frame, const SoldierKeySlot* keys, uint32_t key_slots, const SoldierMove* moves,
                    uint32_t count) noexcept {
  ++seen.calls;
  seen.numbers_rise = seen.numbers_rise && frame > seen.last_frame;
  seen.last_frame = frame;
  seen.zero_stamps += (((frame & 0xffffu) == 0u) ? 1u : 0u);
  seen.shape_ok = seen.shape_ok && std::has_single_bit(key_slots) && key_slots <= SOLDIER_KEY_SLOTS_MAX
                  && count <= SOLDIER_COUNT_MAX;
  const uint32_t time = game.time;  // raised behind the views
  seen.last_missing = 0;
  for (uint32_t soldier = 0; soldier < soldiers_checked; ++soldier) {
    if (!DrawnAt(soldier, time)) continue;
    seen.shape_ok = seen.shape_ok && soldier < count;
    const std::array<float, 3> place = PlaceOf(soldier, time);
    const Instances instances = InstancesOf(soldier, time);
    for (uint32_t added = 0; added < instances.count; ++added) {
      const Instance& instance = instances.list[added];
      const uint32_t who = SoldierFind(keys, key_slots, frame, KeyOfRows(instance.rows));
      ++seen.models;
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
    ++seen.sprites;
    seen.sprites_found += ((sprite != 0) ? 1u : 0u);
    seen.last_missing += ((sprite == 0) ? 1u : 0u);
    seen.wrong += ((sprite != 0 && sprite != soldier + 1u) ? 1u : 0u);

    const bool drawn_before = known_expected && time > 0 && DrawnAt(soldier, time - 1);
    SoldierMove expected;
    if (drawn_before) {
      const std::array<float, 3> last = PlaceOf(soldier, time - 1);
      expected = {.move = {last[0] - place[0], last[1] - place[1], last[2] - place[2]}, .known = 1.f};
      ++seen.known;
    }
    ++seen.moves;
    seen.moves_wrong += ((std::memcmp(&expected, &moves[soldier], sizeof(expected)) != 0) ? 1u : 0u);

    // CONTROL: the places of three frames ago, whose slots this table held.
    if (time >= 3 && known_expected && DrawnAt(soldier, time - 3) && PlaceOf(soldier, time - 3) != place) {
      const SoldierKey old_key = KeyOfSprite(PlaceOf(soldier, time - 3));
      ++seen.old_keys;
      seen.old_found += ((SoldierFind(keys, key_slots, frame, old_key) != 0) ? 1u : 0u);
      seen.old_found_without_stamp += (FoundWithoutStamp(keys, key_slots, old_key) ? 1u : 0u);
    }
  }
}
constexpr Callbacks CALLBACKS_V4 = {.soldier_moves = &OnSoldierMoves};

void PrintSeen(const char* name) {
  std::printf("  %s: %llu hand-overs; models %llu of %llu found, sprites %llu of %llu, %llu wrong; moves %llu (%llu known), "
              "%llu wrong\n",
              name, seen.calls, seen.models_found, seen.models, seen.sprites_found, seen.sprites, seen.wrong, seen.moves,
              seen.known, seen.moves_wrong);
}
// The bars of a run.
bool BarsHold() {
  return seen.calls != 0 && seen.wrong == 0 && seen.moves != 0 && seen.moves_wrong == 0 && seen.shape_ok
         && seen.numbers_rise && seen.zero_stamps == 0 && seen.models_found * 1000 >= seen.models * 999
         && seen.sprites_found * 1000 >= seen.sprites * 999;
}

// The plugin's table memory, as main.cpp commits it.
void CommitTables() {
  auto* memory = static_cast<uint8_t*>(
      VirtualAlloc(nullptr, soldier_id::TABLES * soldier_id::TABLE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  for (soldier_id::Table& table : soldier_id::state.tables) {
    table.slots = reinterpret_cast<soldier_id::KeySlot*>(memory);
    table.moves = reinterpret_cast<SoldierMove*>(memory + (size_t{SOLDIER_KEY_SLOTS_MAX} * sizeof(soldier_id::KeySlot)));
    memory += soldier_id::TABLE_BYTES;
  }
}
// Every byte of the game's memory the hooks see.
std::vector<uint8_t> GameMemory() {
  std::vector<uint8_t> bytes = game.display;
  bytes.insert(bytes.end(), game.records.begin(), game.records.end());
  return bytes;
}

// T-KEY: soldier_key.h compiled as a shader, on WARP: the keys of 100,000 rows and the look-up in a table of `who`s.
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
  if (errors != nullptr) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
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
  const bool made = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                                &device, nullptr, &context))
                    && SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                                             &compute_shader));
  Expect(made, "a WARP device and the key shader");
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
  static std::array<std::array<float, 12>, 256> bench_rows;
  std::mt19937 random(1);
  for (auto& rows : bench_rows) {
    for (float& value : rows) value = static_cast<float>(random()) * 1e-6f;
  }
  const auto empty_submit = [](const uint8_t* display, const void* soldier, const uint8_t* record, uintptr_t, const float*,
                               const float*, float, float, uintptr_t) ATTILA64_GAME_CALL noexcept {
    const uint32_t index = *static_cast<const uint32_t*>(soldier);
    std::memcpy(const_cast<uint8_t*>(record) + soldier_id::RECORD_DRAWN_FRAME, display + soldier_id::DISPLAY_FRAME, 4);
    std::array<float, 12> rows = bench_rows[index % bench_rows.size()];
    rows[3] = static_cast<float>(index);
    const SkinnedAddFn add = (hooked ? reinterpret_cast<SkinnedAddFn>(&SkinnedAddEntry) : &GameAdd);
    for (uint32_t added = 0; added < bench_adds; ++added) {
      add(&meshes[added % meshes.size()], handle_bytes.data(), handle_bytes.data() + 1, handle_bytes.data() + 2, rows.data(),
          clip_bytes.data(), ADD_PARAMS);
    }
  };
  const auto submit = static_cast<SoldierSubmitFn>(empty_submit);
  originals[LABEL_SOLDIER_SUBMIT_ENTRY] = reinterpret_cast<void*>(submit);
  static SoldierSubmitFn bench_submit = nullptr;
  ParallelLoop loop;
  for (const uint32_t adds : {0u, 4u, 8u, 12u}) {
    bench_adds = adds;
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
        const double time = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        best[with_hooks ? 1 : 0] = std::min(best[with_hooks ? 1 : 0], time);
        game.SetCounter(game.Counter() + 1);
      }
    }
    std::printf("bench: %u submits of %u instances on %u threads: %.1f us without the hooks, %.1f us with them: %.1f us a "
                "frame, %.0f ns a submit on its thread\n",
                SUBMITS, adds, THREADS, best[0], best[1], best[1] - best[0],
                (best[1] - best[0]) * 1000. * THREADS / SUBMITS);
  }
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
  const bool keep_log = (argc > 1 && std::wstring_view(argv[1]) == L"-log");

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
                         == soldier_id::TAG_MASK);
    Expect(ROW_SOLDIER_ID == 24 && ROW_COUNT == 25 && std::wstring_view(ROW_INI_KEYS[ROW_SOLDIER_ID]) == L"SoldierId"
               && (ROWS_OFF_BY_DEFAULT & RowBit(ROW_SOLDIER_ID)) != 0 && SITES[LABEL_SOLDIER_SUBMIT_ENTRY].address == 0xa56ad0
               && SITES[LABEL_SKINNED_ADD_ENTRY].address == 0x34185f0
               && SITES[LABEL_SKINNED_ADD_ENTRY].group == LABEL_SOLDIER_SUBMIT_ENTRY,
           "the row, its key, off by default, and its two sites in one group");
  }
  RunShaderChecks();

  // The row out (no tables), then in but wanted by nobody: each call passed on as it came, no table touched.
  game.SetCounter(5);
  Submit(7);
  DrawView();
  CommitTables();
  Submit(107);
  DrawView();
  Expect(arguments_ok.load() && game_submits.load() == 2 && game_adds.load() != 0 && game_view_draws.load() == 2
             && soldier_id::state.frame.load() == 0 && soldier_id::open_submit == nullptr
             && soldier_id::state.tables[1].slots[0].key.load() == 0,
         "the row out, or not wanted: each call passed on with its arguments, nothing written");

  if (argc > 1 && std::wstring_view(argv[1]) == L"-bench") {
    block.hooks_wanted.store(RowBit(ROW_SOLDIER_ID));
    RunBench();
    return failures;
  }

  // The hooks change no byte of the game's memory: a frame with them leaves what a frame without them leaves.
  ParallelLoop loop;
  const auto fresh_battle = [] {
    std::ranges::fill(game.records, uint8_t{0});
    game.SetCounter(0);
    game.time = 0;
    seen = {};
  };
  fresh_battle();
  RunFrame(&loop);
  RunFrame(&loop);
  const std::vector<uint8_t> memory_without = GameMemory();
  block.callbacks.store(&CALLBACKS_V4);
  block.hooks_wanted.store(RowBit(ROW_SOLDIER_ID));
  fresh_battle();
  known_expected = false;
  RunFrame(&loop);
  const uint64_t first_frame_calls = seen.calls;
  RunFrame(&loop);
  Expect(GameMemory() == memory_without && arguments_ok.load(),
         "the hooks change no byte of the display or its records, and pass every argument on");
  PrintSeen("a battle's first two frames");
  Expect(first_frame_calls == 0 && seen.calls == 1 && seen.wrong == 0 && seen.moves != 0 && seen.moves_wrong == 0,
         "a battle's first frame is kept back; in its second no movement is known (a record not drawn yet reads as drawn "
         "in frame 0)");

  // T-ID's part without a game: 600 frames.
  known_expected = true;
  seen = {.last_frame = seen.last_frame};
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
  PrintSeen("600 frames");
  std::printf("  %u keys in the last frame, %u slots; %llu keys without a slot in 600 frames, %llu not found\n", totals.keys,
              most_slots, dropped, missing);
  Expect(seen.calls == FRAMES && BarsHold(),
         "600 frames of 10,000 soldiers on 16 threads: every key found is its own soldier's and part's, every movement "
         "the last place minus this one, at least 99.9 % of the keys found");
  Expect(dropped == missing, "the keys not found are the ones counted");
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
    for (uint32_t frame = 0; frame < 9; ++frame) RunFrame(&loop);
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
  // Soldiers drawn again after three frames: their movement is not known; the bars' count is for drawn neighbours.
  known_expected = false;
  const uint64_t moves_wrong_before = seen.moves_wrong;
  RunFrame(&loop);
  const soldier_id::Frame burst = soldier_id::Unpack(soldier_id::state.frame.load());
  const uint32_t burst_dropped = soldier_id::TotalsOf(soldier_id::state.tables[burst.number % soldier_id::TABLES]).dropped;
  const uint32_t burst_missing = seen.last_missing;
  const uint64_t burst_moves_wrong = seen.moves_wrong - moves_wrong_before;
  known_expected = true;
  RunFrame(&loop);
  std::printf("  from 100 soldiers to 10,000: %u keys without a slot in the first frame (%u not found), %u in the next\n",
              burst_dropped, burst_missing, seen.last_missing);
  Expect(burst.slots == soldier_id::SLOTS_MIN && burst_dropped != 0 && burst_dropped == burst_missing && seen.wrong == 0
             && burst_moves_wrong <= 100 && seen.last_missing <= 20,
         "a sudden crowd: the keys without a slot are counted and not found, none is wrong, the next frame has room");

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
    const std::array<float, 3> from = PlaceOf(chariot, game.time - 2);
    const std::array<float, 3> to = PlaceOf(chariot, game.time - 1);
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
    bool right = soldier_id::open_submit == nullptr;
    for (const uint32_t soldier : {chariot, other}) {
      const Instances instances = InstancesOf(soldier, game.time - 1);
      for (uint32_t added = 0; added < instances.count; ++added) {
        right = right
                && SoldierFind(keys, nested_frame.slots, nested_frame.number, KeyOfRows(instances.list[added].rows))
                       == ((soldier + 1u) | (instances.list[added].part << SOLDIER_INDEX_BITS));
      }
    }
    Expect(right, "a submit inside a submit: each instance is its own soldier's, the outer one's later adds too");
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
      if (soldier_id::Begin(drawn, nullptr, game.Record(0), &submit)) soldier_id::End(&submit);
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
    if (!rows.empty()) std::memcpy(rows.data(), bytes.data() + sizeof(header), rows.size() * sizeof(SoldierLogRow));
    uint32_t hand_overs = 0;
    uint32_t right = 0;
    bool in_order = true;
    for (const SoldierLogRow& row : rows) {
      in_order = in_order && row.frame == header.first_frame + hand_overs;
      if (row.index == SOLDIER_LOG_HAND_OVER) {
        ++hand_overs;
        right += ((row.place_after[0] == 21 && row.place_after[1] == GetCurrentThreadId() && row.place_after[2] == 1
                   && row.soldier == reinterpret_cast<uintptr_t>(game.records.data()))
                      ? 1u
                      : 0u);
      } else {
        right += ((row.index < 1000 && row.soldier == reinterpret_cast<uintptr_t>(&game.soldiers[row.index])) ? 1u : 0u);
      }
    }
    std::printf("  test arm: %llu rows of %u frames in the file (%llu submits, %u frames run, %u rows right, in order %d)\n",
                static_cast<uint64_t>(rows.size()), hand_overs, submits, frames, right, (in_order ? 1 : 0));
    Expect(header.magic == SOLDIER_LOG_MAGIC && header.version == SOLDIER_LOG_VERSION
               && header.row_bytes == sizeof(SoldierLogRow) && header.rows == rows.size() && header.dropped == 0
               && header.first_frame == soldier_id::log.first_frame && frames == SOLDIER_LOG_FRAMES + 2
               && hand_overs == SOLDIER_LOG_FRAMES && rows.size() == submits + hand_overs && right == rows.size() && in_order
               && Logged("renodx_attila64: soldier id: frames "),
           "test arm: the file holds each submit and each hand-over of 600 frames, each hand-over behind its frame's submits");
    if (!keep_log) DeleteFileW(path.c_str());
    const uint64_t state_before = soldier_id::state.frame.load();
    RunFrame(&loop, 1000);
    Expect(soldier_id::state.frame.load() == state_before, "test arm: after its file the hooks pass every call on again");
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
