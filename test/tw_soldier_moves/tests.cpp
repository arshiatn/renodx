// The soldier identity row through both sides at once: the engine plugin's own hooks (attila64_plugin/hooks.hpp) over
// stand-ins for the game's functions, the add-on's own registration and callback (attila64_plugin_link.hpp), and a test
// double for the reader the add-on sets (attila64_plugin_link::soldier_moves_reader).
// 1. The row wanted, no reader set: the frames are handed over, nothing is called, nothing fails.
// 2. A reader: one call a frame, before the frame's view draw reaches the game; each soldier drawn is found in the
//    table as itself, by its rows (drawn as a model, two of five) or by its place (drawn as a card, two of five) and by
//    the other one never; one of five, submitted but out of view, by neither; and each one's movement is the last place
//    minus this one, bit for bit.
//    CONTROL: the keys of the frame before are not found.
// 3. A reader that throws: the game's draw goes on, the failure is noted, the next frames arrive again.
// 4. The row no longer wanted: unregistered, no call; a reader still inside is waited for. Wanted again: the first
//    frame is kept back (its soldiers may have been drawn before the hooks worked), the next ones arrive.
// 5. An older plugin (its block without the row): the row is never wanted from it, the other rows are, and nothing in
//    the new callbacks is needed. (An older add-on with this plugin: soldier_id_test.cpp.)
#include <windows.h>
#include <array>
#include <atomic>
#include <bit>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <vector>
#include "src/games/twattila/attila64_plugin_link.hpp"
#include "src/games/twattila/attila64_plugin/hooks.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Soldier moves test";
// ReShade's log, as the add-on's side finds it.
extern "C" __declspec(dllexport) void ReShadeLogMessage(void* /*module*/, int /*level*/, const char* message) {
  std::printf("  log: %s\n", message);
}

namespace plugin = twattila::attila64_plugin;
namespace link = twattila::attila64_plugin_link;

namespace {

int failures = 0;
int checks = 0;
#define CHECK(condition)                                           \
  do {                                                             \
    ++checks;                                                      \
    if (!(condition)) {                                            \
      ++failures;                                                  \
      std::printf("FAILED line %d: %s\n", __LINE__, #condition);   \
    }                                                              \
  } while (false)

// The loader's log, as the plugin's side finds it.
void LoaderLog(const char* format, ...) noexcept {
  va_list arguments;
  va_start(arguments, format);
  std::printf("  loader log: ");
  std::vprintf(format, arguments);
  std::printf("\n");
  va_end(arguments);
}

constexpr uint32_t SOLDIERS = 500;
std::vector<uint8_t> display(0x500);
std::vector<uint8_t> records(size_t{SOLDIERS} * plugin::soldier_id::RECORD_BYTES);
std::array<uint32_t, SOLDIERS> soldiers;
uint8_t mesh = 0;
uint32_t draw_time = 0;

std::array<float, 3> PlaceOf(uint32_t soldier, uint32_t at) {
  return {static_cast<float>(soldier) * 0.7f + static_cast<float>(at) * 0.031f, 3.f,
          -90.f + static_cast<float>(at * (soldier % 5u)) * 0.017f};
}
std::array<float, 12> RowsOf(uint32_t soldier, uint32_t at) {
  const std::array<float, 3> place = PlaceOf(soldier, at);
  return {1.f, 0.f, 0.f, place[0], 0.f, 1.f, 0.f, place[1], 0.f, 0.f, 1.f, place[2]};
}

ATTILA64_GAME_CALL void GameAdd(const void* /*mesh*/, const void* /*handle*/, void* /*bones*/, void* /*bone_rows*/,
                                const float* /*rows*/, const void* /*clip*/, const void* /*params*/,
                                uintptr_t /*flag*/) noexcept {}
// Through pointers the compiler cannot see through, as the game reaches them.
volatile plugin::SkinnedAddFn add_hook = reinterpret_cast<plugin::SkinnedAddFn>(&plugin::SkinnedAddEntry);
volatile plugin::SoldierSubmitFn submit_hook = reinterpret_cast<plugin::SoldierSubmitFn>(&plugin::SoldierSubmitEntry);
volatile plugin::ViewDrawFn view_hook = reinterpret_cast<plugin::ViewDrawFn>(&plugin::ViewDrawEntry);

// Which soldiers the game draws as a card, which as a model; the others are out of view.
bool IsCard(uint32_t soldier) { return soldier % 5u < 2u; }
bool IsModel(uint32_t soldier) { return soldier % 5u >= 3u; }

ATTILA64_GAME_CALL void GameSubmit(const uint8_t* unit_display, const void* soldier, const uint8_t* record,
                                   uintptr_t /*handle*/, const float* /*first*/, const float* /*second*/,
                                   float /*third*/, float /*fourth*/, uintptr_t /*flag*/) noexcept {
  const uint32_t index = *static_cast<const uint32_t*>(soldier);
  uint8_t* own = records.data() + (record - records.data());
  const std::array<float, 3> place = PlaceOf(index, draw_time);
  std::memcpy(own + plugin::soldier_id::RECORD_DRAWN_FRAME, unit_display + plugin::soldier_id::DISPLAY_FRAME, 4);
  std::memcpy(own + plugin::soldier_id::RECORD_PLACE, place.data(), sizeof(place));
  own[plugin::soldier_id::RECORD_FLAGS] =
      (IsCard(index) ? plugin::soldier_id::RECORD_DRAWN_AS_CARD : (IsModel(index) ? uint8_t{0x02} : uint8_t{0}));
  if (!IsModel(index)) return;
  const std::array<float, 12> rows = RowsOf(index, draw_time);
  add_hook(&mesh, nullptr, nullptr, nullptr, rows.data(), nullptr, nullptr, 0);
}

uint32_t game_draws = 0;
ATTILA64_GAME_CALL void GameViewDraw(void* /*node*/, void* /*context*/, void* /*view*/) noexcept { ++game_draws; }
ATTILA64_GAME_CALL uint32_t GameViewKind(void* /*view*/) noexcept { return 21; }
std::array<uint8_t, 0x40> scene_node;
std::array<const void*, plugin::VIEW_KIND_SLOT + 1> view_table;
const void* const* scene_view = view_table.data();

void GameFrame() {
  for (uint32_t soldier = 0; soldier < SOLDIERS; ++soldier) {
    submit_hook(display.data(), &soldiers[soldier],
                records.data() + (size_t{soldier} * plugin::soldier_id::RECORD_BYTES), 0, nullptr, nullptr, 0.f, 0.f, 0);
  }
  uint32_t counter = 0;
  std::memcpy(&counter, display.data() + plugin::soldier_id::DISPLAY_FRAME, 4);
  ++counter;
  std::memcpy(display.data() + plugin::soldier_id::DISPLAY_FRAME, &counter, 4);
  view_hook(scene_node.data(), nullptr, &scene_view);
  view_hook(scene_node.data(), nullptr, &scene_view);
  ++draw_time;
}

struct {
  uint32_t calls = 0;
  uint32_t found = 0;
  uint32_t wrong = 0;
  uint32_t old_found = 0;  // CONTROL
  uint32_t draws_before = 0;  // the game's view draws when the call came
  uint32_t frame = 0;
} seen;

// As the motion pass reads the table (soldier_key.h).
uint32_t Find(const plugin::SoldierKeySlot* keys, uint32_t key_slots, uint32_t frame, std::array<uint32_t, 12> words) {
  for (uint32_t& word : words) word = plugin::SoldierKeyWord(word);
  return plugin::SoldierFind(keys, key_slots, frame, plugin::SoldierKeyOf(words.data()));
}
std::array<uint32_t, 12> SpriteWords(const std::array<float, 3>& place) {
  return {std::bit_cast<uint32_t>(place[0]), std::bit_cast<uint32_t>(place[2]), plugin::SOLDIER_SPRITE_WORD};
}

void Reader(uint32_t frame, const plugin::SoldierKeySlot* keys, uint32_t key_slots, const plugin::SoldierMove* moves,
            uint32_t count) {
  ++seen.calls;
  seen.wrong += ((frame > seen.frame && count == SOLDIERS) ? 0u : 1u);
  seen.frame = frame;
  seen.draws_before = game_draws;
  for (uint32_t soldier = 0; soldier < SOLDIERS; ++soldier) {
    const std::array<float, 3> now = PlaceOf(soldier, draw_time);
    const std::array<float, 3> before = PlaceOf(soldier, draw_time - 1u);
    const uint32_t by_rows =
        Find(keys, key_slots, frame, std::bit_cast<std::array<uint32_t, 12>>(RowsOf(soldier, draw_time)));
    const uint32_t by_sprite = Find(keys, key_slots, frame, SpriteWords(now));
    seen.found += (by_rows != 0 ? 1u : 0u) + (by_sprite != 0 ? 1u : 0u);
    seen.wrong += (by_rows == (IsModel(soldier) ? soldier + 1u : 0u) ? 0u : 1u)
                  + (by_sprite == (IsCard(soldier) ? soldier + 1u : 0u) ? 0u : 1u);
    const std::array<float, 3> move = {before[0] - now[0], before[1] - now[1], before[2] - now[2]};
    seen.wrong += ((moves[soldier].known == 1.f && std::memcmp(moves[soldier].move.data(), move.data(), sizeof(move)) == 0)
                       ? 0u
                       : 1u);
    seen.old_found += (Find(keys, key_slots, frame,
                            (IsCard(soldier) ? SpriteWords(before)
                                             : std::bit_cast<std::array<uint32_t, 12>>(RowsOf(soldier, draw_time - 1u))))
                               != 0
                           ? 1u
                           : 0u);
  }
}
void ThrowingReader(uint32_t /*frame*/, const plugin::SoldierKeySlot* /*keys*/, uint32_t /*key_slots*/,
                    const plugin::SoldierMove* /*moves*/, uint32_t /*count*/) {
  ++seen.calls;
  throw std::runtime_error("test");
}
std::atomic<bool> inside = false;
std::atomic<bool> left = false;
void SlowReader(uint32_t /*frame*/, const plugin::SoldierKeySlot* /*keys*/, uint32_t /*key_slots*/,
                const plugin::SoldierMove* /*moves*/, uint32_t /*count*/) {
  inside.store(true);
  Sleep(50);
  left.store(true);
}

void Want(uint32_t rows) { link::Update(rows, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT); }

}  // namespace

int main() {
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  plugin::LoaderApi loader_api = {};
  loader_api.log = &LoaderLog;
  plugin::loader = &loader_api;
  // The records as the soldiers' constructor leaves them: never drawn (0xffffffff), at place 0.
  for (uint32_t soldier = 0; soldier < SOLDIERS; ++soldier) {
    soldiers[soldier] = soldier;
    std::memset(records.data() + (size_t{soldier} * plugin::soldier_id::RECORD_BYTES)
                    + plugin::soldier_id::RECORD_DRAWN_FRAME,
                0xff, 4);
  }
  const uint8_t* record_array = records.data();
  std::memcpy(display.data() + plugin::soldier_id::DISPLAY_RECORDS, &record_array, sizeof(record_array));
  plugin::originals[plugin::LABEL_SOLDIER_SUBMIT_ENTRY] = reinterpret_cast<void*>(&GameSubmit);
  plugin::originals[plugin::LABEL_SKINNED_ADD_ENTRY] = reinterpret_cast<void*>(&GameAdd);
  plugin::originals[plugin::LABEL_VIEW_DRAW_ENTRY] = reinterpret_cast<void*>(&GameViewDraw);
  view_table[plugin::VIEW_KIND_SLOT] = reinterpret_cast<const void*>(&GameViewKind);
  // The row's memory and TLS slot, as the plugin's init takes them before its hooks are written.
  plugin::soldier_id::UseMemory(static_cast<uint8_t*>(
      VirtualAlloc(nullptr, plugin::soldier_id::MEMORY_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)));
  plugin::soldier_id::state.submit_slot = TlsAlloc();
  CHECK(plugin::soldier_id::state.submit_slot < TLS_MINIMUM_AVAILABLE);
  constexpr uint32_t SOLDIER_ROW = plugin::RowBit(plugin::ROW_SOLDIER_ID);
  constexpr uint32_t PASS_ROW = plugin::RowBit(plugin::ROW_PASS_DRAW);

  // 5 first: a version 3 plugin's block, its rows without this one.
  {
    plugin::Block old_block;
    old_block.version = 3;
    old_block.bytes = static_cast<uint32_t>(plugin::BlockBytes(3));
    old_block.rows_applied = PASS_ROW;
    old_block.status.store(plugin::STATUS_READY);
    link::internal::block = &old_block;
    link::internal::found.store(link::Found::READY);
    Want(SOLDIER_ROW);
    CHECK(old_block.hooks_wanted.load() == 0 && old_block.callbacks.load() == nullptr);
    Want(SOLDIER_ROW | PASS_ROW);
    CHECK(old_block.hooks_wanted.load() == PASS_ROW && old_block.callbacks.load() == &link::internal::CALLBACKS);
    CHECK(!link::OptionsRefused());
    Want(0);
    CHECK(old_block.hooks_wanted.load() == 0 && old_block.callbacks.load() == nullptr);
  }

  // The row's bit is off by default: a plugin of this version without it (no SoldierId=1) is no refusal either.
  plugin::block.rows_tried = PASS_ROW;
  plugin::block.rows_applied = PASS_ROW;
  link::internal::block = &plugin::block;
  CHECK(!link::OptionsRefused());
  Want(SOLDIER_ROW);
  CHECK(plugin::block.hooks_wanted.load() == 0 && plugin::block.callbacks.load() == nullptr);
  plugin::block.rows_tried = PASS_ROW | SOLDIER_ROW;
  plugin::block.rows_applied = PASS_ROW | SOLDIER_ROW;

  // 1.
  Want(SOLDIER_ROW);
  CHECK(plugin::block.hooks_wanted.load() == SOLDIER_ROW && plugin::block.callbacks.load() == &link::internal::CALLBACKS);
  for (uint32_t frame = 0; frame < 4; ++frame) GameFrame();
  CHECK(seen.calls == 0 && game_draws == 8 && !link::internal::callback_failed.load());
  CHECK(plugin::soldier_id::state.handed.load() == 4);

  // 2.
  link::soldier_moves_reader.store(&Reader);
  bool before_the_draw = true;
  for (uint32_t frame = 0; frame < 50; ++frame) {
    const uint32_t draws = game_draws;
    GameFrame();
    before_the_draw = before_the_draw && seen.draws_before == draws;
  }
  CHECK(seen.calls == 50 && seen.frame == 54 && before_the_draw);
  CHECK(seen.found == 50 * (SOLDIERS / 5 * 4) && seen.wrong == 0);
  CHECK(seen.old_found == 0);
  std::printf("2 the reader: %u calls for 50 frames, %u keys found of %u, %u wrong; CONTROL: %u keys of the frame before\n",
              seen.calls, seen.found, 50 * (SOLDIERS / 5 * 4), seen.wrong, seen.old_found);

  // 3.
  link::soldier_moves_reader.store(&ThrowingReader);
  const uint32_t draws_before_throw = game_draws;
  GameFrame();
  CHECK(seen.calls == 51 && game_draws == draws_before_throw + 2 && link::internal::callback_failed.load());
  CHECK(plugin::block.calls_in_flight.load() == 0);
  link::internal::callback_failed.store(false);
  link::soldier_moves_reader.store(&Reader);
  GameFrame();
  CHECK(seen.calls == 52 && seen.wrong == 0 && !link::internal::callback_failed.load());

  // 4.
  Want(0);
  CHECK(plugin::block.hooks_wanted.load() == 0 && plugin::block.callbacks.load() == nullptr);
  GameFrame();
  GameFrame();
  CHECK(seen.calls == 52);
  Want(SOLDIER_ROW);
  GameFrame();
  CHECK(seen.calls == 52);
  GameFrame();
  GameFrame();
  CHECK(seen.calls == 54 && seen.wrong == 0);
  link::soldier_moves_reader.store(&SlowReader);
  std::thread drawing([] { GameFrame(); });
  while (!inside.load()) Sleep(0);
  Want(0);
  CHECK(left.load() && plugin::block.callbacks.load() == nullptr && plugin::block.calls_in_flight.load() == 0);
  drawing.join();

  std::printf("soldier moves through the plugin and the add-on: %d checks, %d failures\n", checks, failures);
  return failures;
}
