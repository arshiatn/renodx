/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "plugin_block.h"
#include "soldier_key.h"
#include "trampoline.hpp"

// ROW_SOLDIER_ID (d_motion.md 3.2): which soldier a drawn instance is, for the add-on's motion vectors. One game
// function submits one soldier's drawing (its sprite or its models); its one caller is the body of a parallel loop over
// the soldiers, on the game's worker threads. While it runs for a soldier, that thread's adds of instances are the
// soldier's, so hooks.hpp's hooks write: the key of each skinned instance's world rows -> the soldier, the key of its
// place -> the soldier where the game drew it as a card, and how far it moved since the frame before. The table of a
// finished frame goes to the add-on before the frame's first view of models is drawn (hooks.hpp HandOverSoldiers).
//
// The hooks run on many threads at once: no lock, no allocation, nothing that throws. Game memory is read only.
namespace twattila::attila64_plugin::soldier_id {

// The game's data the submit's hook reads (d_motion.md 7, F1-F4). The soldiers' display: its frame counter (0 in a new
// battle, raised at the end of each of its draws) and the address of its array of records, one for each soldier of the
// battle, allocated once and never moved. A record: the display's counter when the soldier was last posed, and the
// place it was posed at (3 floats). Two writers: the submit's own pose, before it can leave early, unless the soldier
// was posed in this frame already; and the game's forced pose (the followed soldier's camera, a siege engine's ropes and
// crew, a boarding's grapples), which writes both with the counter of the display's NEXT draw, before or after this one.
// So the record's last place is not the place last drawn: the plugin keeps that one itself (LastPlace).
inline constexpr size_t DISPLAY_FRAME = 0x78;
inline constexpr size_t DISPLAY_RECORDS = 0x448;
inline constexpr size_t RECORD_BYTES = 288;
inline constexpr size_t RECORD_DRAWN_FRAME = 0x8;
inline constexpr size_t RECORD_PLACE = 0xb0;
// The byte the submit itself asks, after its pose, whether to draw the soldier at all (bit 1) and whether as a card
// (bit 6): only with both does it add a card for the main views, and no model then.
inline constexpr size_t RECORD_FLAGS = 0x11c;
inline constexpr uint8_t RECORD_DRAWN_AS_CARD = 0x42;

// A table's slot as the hooks write it: soldier_key.h SoldierKeySlot's four words as two atomic pairs. `key` (the key
// and the frame's low 16 bits) is compared and swapped, so one thread owns the slot, then stores `value`.
struct KeySlot {
  std::atomic<uint64_t> key;
  std::atomic<uint64_t> value;  // `who`, the frame's whole number above it
};
static_assert(sizeof(KeySlot) == sizeof(SoldierKeySlot) && std::atomic<uint64_t>::is_always_lock_free
              && std::endian::native == std::endian::little && offsetof(SoldierKeySlot, key_high_frame) == 4
              && offsetof(KeySlot, value) == offsetof(SoldierKeySlot, who) && offsetof(SoldierKeySlot, frame) == 12);

// A frame's counts, on a cache line for each thread (two threads may share one: atomic adds) [OURS: not a shared
// counter, so the threads do not wait for one line].
struct alignas(64) Shard {
  std::atomic<uint32_t> keys = 0;     // different keys of one submit each, with or without a slot
  std::atomic<uint32_t> dropped = 0;  // keys and instances without a slot
  std::atomic<uint32_t> index_end = 0;
};
inline constexpr size_t SHARDS = 64;
struct Table {
  KeySlot* slots = nullptr;  // SOLDIER_KEY_SLOTS_MAX of them; the frame uses the first Frame::slots
  SoldierMove* moves = nullptr;  // SOLDIER_COUNT_MAX of them
  std::array<Shard, SHARDS> shards = {};
};
// Three in turn (d_motion.md 3.2): while the add-on reads one frame's, the next frame's submits write another.
inline constexpr size_t TABLES = 3;
inline constexpr size_t TABLE_BYTES =
    (size_t{SOLDIER_KEY_SLOTS_MAX} * sizeof(KeySlot)) + (size_t{SOLDIER_COUNT_MAX} * sizeof(SoldierMove));
// [OURS: the smallest table, 64 KiB, so that a few soldiers more than in the frame before still find a slot.]
inline constexpr uint32_t SLOTS_MIN = 1u << 12;

// Each index's place as the plugin last saw it drawn, after the game's submit: the transform last drawn, kept for each
// object, as RTXPT and Falcor keep the previous transform with each instance (RTXPT PathTracerSurfaceBridgeDonut.hlsli
// :303-304 `prevTransform`; Falcor Scene.slang:67 `prevWorldMatrices`). A movement is known only from this one, never
// from the game's record.
struct LastPlace {
  std::array<float, 3> place;
  uint32_t number;      // the plugin's number of the frame it was drawn in; 0: never
  const void* soldier;  // the game's object it was drawn for
};
inline constexpr size_t LAST_BYTES = size_t{SOLDIER_COUNT_MAX} * sizeof(LastPlace);
// What main.cpp commits for the row: the three tables, then the last places.
inline constexpr size_t MEMORY_BYTES = (TABLES * TABLE_BYTES) + LAST_BYTES;

// The frame the submits write now. Its number is the plugin's own [OURS: the design stamps the display's counter; that
// one starts at 0 again in every battle, so a slot of the battle before could match]. It goes up by one with each new
// counter value of a display and leaves out those whose low 16 bits are 0 (an empty slot's). All of it is one 64-bit
// word, changed by one compare and swap: the first submit of a frame changes it, the others follow.
struct Frame {
  uint32_t number = 0;  // 0: none yet
  uint32_t tag = 0;     // which display and which of its frames (DisplayTag)
  uint32_t slots = 0;   // of its table, a power of two
  // The frame does not follow the one before on its display (the row just came to work, a new battle, two displays in
  // turn): the hooks may have begun in the middle of it, and the frame before is not this one's last frame. It is not
  // handed over and knows no movement [OURS: the design does not name the case; a frame of step c instead of a guess].
  bool gap = false;
};
inline constexpr uint32_t TAG_BITS = 26;
inline constexpr uint32_t TAG_MASK = (1u << TAG_BITS) - 1u;
inline constexpr uint32_t GAP_SHIFT = 32 + TAG_BITS;
inline constexpr uint32_t SLOTS_SHIFT = GAP_SHIFT + 1;

constexpr uint64_t Pack(const Frame& frame) noexcept {
  return frame.number | (uint64_t{frame.tag} << 32) | (uint64_t{frame.gap ? 1u : 0u} << GAP_SHIFT)
         | (uint64_t{static_cast<uint32_t>(std::countr_zero(frame.slots))} << SLOTS_SHIFT);
}
constexpr Frame Unpack(uint64_t packed) noexcept {
  if (packed == 0) return {};
  return {.number = static_cast<uint32_t>(packed),
          .tag = static_cast<uint32_t>(packed >> 32) & TAG_MASK,
          .slots = 1u << static_cast<uint32_t>(packed >> SLOTS_SHIFT),
          .gap = ((packed >> GAP_SHIFT) & 1u) != 0};
}
static_assert(SLOTS_SHIFT + 5 <= 64 && std::bit_width(SOLDIER_KEY_SLOTS_MAX) <= 32, "the slots' log2 fits in 5 bits");
// Consecutive frames of one display have consecutive tags; another display's lie elsewhere.
inline uint32_t DisplayTag(const void* display, uint32_t display_frame) noexcept {
  return (display_frame + SoldierKeyMix(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(display) >> 4))) & TAG_MASK;
}
constexpr uint32_t NextNumber(uint32_t number) noexcept {
  ++number;
  return number + (((number & 0xffffu) == 0u) ? 1u : 0u);
}
// The next power of two above twice the keys of the frame before (d_motion.md 3.2): at most half full. Begin gives at
// least one key for each soldier submitted then: one out of view has no key, and a turn of the camera shows them all in
// one frame (SHaRC's capacity is fixed, with room for a fast camera: docs/Integration.md:26, :196).
constexpr uint32_t SlotsFor(uint32_t keys) noexcept {
  return std::clamp(std::bit_ceil((std::min(keys, SOLDIER_KEY_SLOTS_MAX) * 2u) + 1u), SLOTS_MIN, SOLDIER_KEY_SLOTS_MAX);
}

// `tables` and `last` are final at init (main.cpp, with the row in; UseMemory): without them the hooks only pass their
// calls on. `submit_slot` is final at init before any of the row's hooks is written (main.cpp).
struct State {
  std::atomic<uint64_t> frame = 0;  // Pack(Frame)
  std::atomic<uint32_t> handed = 0;  // the number of the last frame taken for the hand-over
  std::atomic<const uint8_t*> display = nullptr;  // the frame's, for the log
  std::array<Table, TABLES> tables = {};
  LastPlace* last = nullptr;  // SOLDIER_COUNT_MAX of them
  // The TLS slot of the submit open on a thread (OpenSubmit), below TLS_MINIMUM_AVAILABLE.
  uint32_t submit_slot = TLS_OUT_OF_INDEXES;
  // The rigid parts' two sites are in (main.cpp; the test arm INI_SOLDIER_ID_RIGID alone): a refused one leaves its stub
  // in, and its handler then does nothing.
  bool rigid_parts = false;
};
static State state;

// The tables and the last places in `memory` (MEMORY_BYTES, zeroed), in main.cpp's layout.
inline void UseMemory(uint8_t* memory) noexcept {
  for (Table& table : state.tables) {
    table.slots = reinterpret_cast<KeySlot*>(memory);
    table.moves = reinterpret_cast<SoldierMove*>(memory + (size_t{SOLDIER_KEY_SLOTS_MAX} * sizeof(KeySlot)));
    memory += TABLE_BYTES;
  }
  state.last = reinterpret_cast<LastPlace*>(memory);
}

// The row's test arm (plugin_block.h INI_SOLDIER_ID_LOG). `rows`, `first_frame` and `path` are final at init (rows
// null: the arm is off). A hook takes a place between raising and lowering `appenders`; the hand-over that ends the log
// raises `closed`, waits until `appenders` reads 0 and writes the file (seq_cst on both sides, as CallbackScope's).
// [OURS: the arm works without the add-on, so T-ID needs only the plugin.]
inline constexpr size_t LOG_ROWS = size_t{1} << 23;  // 470 MB, touched only as rows come: 600 frames of 13,980 soldiers
inline constexpr size_t LOG_PATH_CAPACITY = 1024;
struct Log {
  SoldierLogRow* rows = nullptr;
  uint32_t first_frame = 0;
  std::array<wchar_t, LOG_PATH_CAPACITY> path = {};
  std::atomic<uint64_t> taken = 0;
  std::atomic<uint32_t> appenders = 0;
  std::atomic<bool> closed = false;
};
static Log log;

inline void LogRow(const SoldierLogRow& row) noexcept {
  if (log.rows == nullptr || row.frame < log.first_frame) return;
  log.appenders.fetch_add(1);
  if (!log.closed.load()) {
    if (const uint64_t place = log.taken.fetch_add(1, std::memory_order_relaxed); place < LOG_ROWS) {
      log.rows[place] = row;
    }
  }
  log.appenders.fetch_sub(1);
}

struct Totals {
  uint32_t keys = 0;
  uint32_t dropped = 0;
  uint32_t index_end = 0;
};
inline Totals TotalsOf(const Table& table) noexcept {
  Totals totals;
  for (const Shard& shard : table.shards) {
    totals.keys += shard.keys.load(std::memory_order_relaxed);
    totals.dropped += shard.dropped.load(std::memory_order_relaxed);
    totals.index_end = std::max(totals.index_end, shard.index_end.load(std::memory_order_relaxed));
  }
  return totals;
}

// `key` -> `who` in the frame's table. The first insert of a key wins: one already there is left. False: the key has no
// slot within SOLDIER_KEY_PROBES, so the shader would not find it either.
inline bool Insert(Table* table, const Frame& frame, SoldierKey key, uint32_t who) noexcept {
  const uint64_t taken = key.low | (uint64_t{SoldierKeyHighFrame(key, frame.number)} << 32);
  uint32_t place = key.low;
  for (uint32_t probe = 0; probe < SOLDIER_KEY_PROBES; ++probe) {
    place = (place + probe) & (frame.slots - 1u);
    KeySlot& slot = table->slots[place];
    uint64_t found = slot.key.load(std::memory_order_relaxed);
    // Another frame's slot is an empty one.
    while ((found >> 48) != (frame.number & 0xffffu)) {
      if (slot.key.compare_exchange_weak(found, taken, std::memory_order_relaxed)) {
        slot.value.store(who | (uint64_t{frame.number} << 32), std::memory_order_release);
        return true;
      }
    }
    if (found == taken) return true;
  }
  return false;
}

// One soldier's submit, on the stack of its hook. `row_sets`: the different world rows added so far for each mesh; a
// soldier of more instances than fit keeps the first ones' identity, the others are counted [OURS: 64, more than the
// census' most parts of one soldier (a chariot's 12); a fixed array, since the hooks may not allocate].
inline constexpr size_t ROW_SETS_MAX = 64;
struct RowSet {
  const void* mesh;
  SoldierKey key;
};
struct Submit {
  Frame frame;
  Table* table;
  const uint8_t* record;
  const void* soldier;
  uint32_t display_frame;
  uint32_t drawn_frame;  // the record's, before the call (for the log)
  uint32_t index;
  uint32_t keys;
  uint32_t dropped;
  uint32_t row_set_count;
  std::array<float, 3> place;                 // the record's, before the call (for the log)
  std::array<uint32_t, 12> last_rows;         // the last add's rows as they came, and their key (row_set_count != 0)
  SoldierKey last_key;
  std::array<RowSet, ROW_SETS_MAX> row_sets;  // the first row_set_count; the rest is never set
};
// The submit open on this thread (SoldierSubmitEntry sets it with TlsSetValue around the game's call). It lies in one
// of the TEB's own TLS slots, which the rigid part stubs' gate reads in one instruction (hooks.hpp MID_SITE_GATES); the
// hooks read it at the gate's own address too, since TlsGetValue would write the game thread's last error. (clang-cl
// has no __writegsqword, so the writes stay TlsSetValue's.)
inline Submit* OpenSubmit() noexcept {
  return reinterpret_cast<Submit*>(__readgsqword(trampoline::ThreadSlotPlace(state.submit_slot)));
}

// Reads what the game's submit is about to overwrite, and finds the frame of a submit of `display` at its counter's
// value: the one being written, or the next, begun here. False: the record is no entry of the display's array, or lies
// past SOLDIER_COUNT_MAX; the soldier then has no identity.
inline bool Begin(const uint8_t* display, const void* soldier, const uint8_t* record, Submit* submit) noexcept {
  uintptr_t records = 0;
  std::memcpy(&records, display + DISPLAY_RECORDS, sizeof(records));
  const uintptr_t offset = reinterpret_cast<uintptr_t>(record) - records;
  if (records == 0 || offset % RECORD_BYTES != 0 || offset / RECORD_BYTES >= SOLDIER_COUNT_MAX) return false;
  submit->index = static_cast<uint32_t>(offset / RECORD_BYTES);
  submit->record = record;
  submit->soldier = soldier;
  submit->keys = 0;
  submit->dropped = 0;
  submit->row_set_count = 0;
  std::memcpy(&submit->display_frame, display + DISPLAY_FRAME, sizeof(submit->display_frame));
  std::memcpy(&submit->drawn_frame, record + RECORD_DRAWN_FRAME, sizeof(submit->drawn_frame));
  std::memcpy(submit->place.data(), record + RECORD_PLACE, sizeof(submit->place));
  const uint32_t tag = DisplayTag(display, submit->display_frame);
  uint64_t packed = state.frame.load(std::memory_order_acquire);
  for (Frame now = Unpack(packed);; now = Unpack(packed)) {
    if (now.number != 0 && now.tag == tag) {
      submit->frame = now;
      break;
    }
    const Totals before = TotalsOf(state.tables[now.number % TABLES]);
    const Frame next = {.number = NextNumber(now.number),
                        .tag = tag,
                        .slots = SlotsFor(std::max(before.keys, before.index_end)),
                        .gap = now.number == 0 || tag != ((now.tag + 1u) & TAG_MASK)};
    if (!state.frame.compare_exchange_weak(packed, Pack(next), std::memory_order_acq_rel, std::memory_order_acquire)) {
      continue;
    }
    state.display.store(display, std::memory_order_relaxed);
    // The counts of the frame after this one: its table was last written two frames ago and read before this one began.
    for (Shard& shard : state.tables[NextNumber(next.number) % TABLES].shards) {
      shard.keys.store(0, std::memory_order_relaxed);
      shard.dropped.store(0, std::memory_order_relaxed);
      shard.index_end.store(0, std::memory_order_relaxed);
    }
    submit->frame = next;
    break;
  }
  submit->table = &state.tables[submit->frame.number % TABLES];
  // The soldier's first submit of the frame: its entry of this table is two frames old, and the instances' keys go in
  // before End writes the movement. A reader in between (a submit behind its frame's hand-over) finds it not known. A
  // read that overlaps End's write of the 16 bytes may pair the old `move` with the new `known` 1: the reader's copy
  // takes them in its own order. Only a submit behind its frame's hand-over can meet the read; T-ID's FRAME bar counts
  // such submits.
  if (state.last[submit->index].number != submit->frame.number) {
    std::atomic_ref<float>(submit->table->moves[submit->index].known).store(0.f, std::memory_order_relaxed);
  }
  return true;
}

// An instance of `mesh` with these 12 world row floats is added in `submit`. The game adds each of a model's meshes
// with the model's rows, so the part is how many other rows this soldier already added for this mesh: a chariot's
// second horse is part 1, the second mesh of its first horse part 0. Rows equal bit for bit to the last add's keep its
// key [OURS: the hash is most of an add's cost, and a model's meshes come one after another with its rows; measured on
// 16 threads, one model of 12 meshes: 486-529 -> 300-327 ns a submit (review m6b's bench of this change)].
inline void AddInstance(Submit* submit, const void* mesh, const float* rows) noexcept {
  bool rows_known = submit->row_set_count != 0;
  if (rows_known) {
    // In line, a bit for each equal byte: the compiler makes a call of memcmp of the arrays' own compare, for each add.
    const auto* now = reinterpret_cast<const __m128i*>(rows);
    const auto* last = reinterpret_cast<const __m128i*>(submit->last_rows.data());
    const __m128i first = _mm_cmpeq_epi8(_mm_loadu_si128(now), _mm_loadu_si128(last));
    const __m128i second = _mm_cmpeq_epi8(_mm_loadu_si128(now + 1), _mm_loadu_si128(last + 1));
    const __m128i third = _mm_cmpeq_epi8(_mm_loadu_si128(now + 2), _mm_loadu_si128(last + 2));
    rows_known = _mm_movemask_epi8(_mm_and_si128(_mm_and_si128(first, second), third)) == 0xffff;
  }
  if (!rows_known) {
    std::memcpy(submit->last_rows.data(), rows, sizeof(submit->last_rows));
    std::array<uint32_t, 12> words = submit->last_rows;
    for (uint32_t& word : words) {
      word = SoldierKeyWord(word);
    }
    submit->last_key = SoldierKeyOf(words.data());
  }
  const SoldierKey key = submit->last_key;
  uint32_t part = 0;
  bool inserted = false;
  for (uint32_t index = 0; index < submit->row_set_count; ++index) {
    const RowSet& added = submit->row_sets[index];
    const bool same_rows = (added.key.low == key.low && added.key.high == key.high);
    inserted = inserted || same_rows;
    if (added.mesh != mesh) continue;
    if (same_rows) return;
    ++part;
  }
  if (submit->row_set_count == submit->row_sets.size()) {
    ++submit->dropped;
    return;
  }
  submit->row_sets[submit->row_set_count++] = {.mesh = mesh, .key = key};
  if (inserted) return;
  ++submit->keys;
  if (!Insert(submit->table, submit->frame, key, (submit->index + 1u) | (part << SOLDIER_INDEX_BITS))) {
    ++submit->dropped;
  }
}

// After the game's submit: the soldier's movement, its sprite's key where it was drawn as one, and the counts.
inline void End(Submit* submit) noexcept {
  // The place the game drew this soldier at: the record's after the call, whoever posed it.
  std::array<float, 3> place;
  std::memcpy(place.data(), submit->record + RECORD_PLACE, sizeof(place));
  // The first submit of the soldier in this frame writes its movement and its last place; a second one leaves both.
  // Known: drawn in the frame before this one, for the same object [OURS: an index whose object changed is another
  // soldier], and this frame follows that one.
  LastPlace& last = state.last[submit->index];
  if (last.number != submit->frame.number) {
    if (!submit->frame.gap && last.number != 0 && NextNumber(last.number) == submit->frame.number
        && last.soldier == submit->soldier) {
      SoldierMove& move = submit->table->moves[submit->index];
      move.move = {last.place[0] - place[0], last.place[1] - place[1], last.place[2] - place[2]};
      std::atomic_ref<float>(move.known).store(1.f, std::memory_order_release);
    }
    last = {.place = place, .number = submit->frame.number, .soldier = submit->soldier};
  }
  // The card's key has one reader, the cards' own draw (motion_draw_imposter.hlsli): a soldier drawn as models, or not
  // drawn at all, needs none.
  uint8_t flags = 0;
  std::memcpy(&flags, submit->record + RECORD_FLAGS, sizeof(flags));
  if ((flags & RECORD_DRAWN_AS_CARD) == RECORD_DRAWN_AS_CARD) {
    std::array<uint32_t, 12> words = {};
    words[0] = SoldierKeyWord(std::bit_cast<uint32_t>(place[0]));
    words[1] = SoldierKeyWord(std::bit_cast<uint32_t>(place[2]));
    words[2] = SOLDIER_SPRITE_WORD;
    ++submit->keys;
    if (!Insert(submit->table, submit->frame, SoldierKeyOf(words.data()), submit->index + 1u)) {
      ++submit->dropped;
    }
  }
  Shard& shard = submit->table->shards[(GetCurrentThreadId() / 4u) % SHARDS];  // thread numbers are multiples of 4
  shard.keys.fetch_add(submit->keys, std::memory_order_relaxed);
  if (submit->dropped != 0) {
    shard.dropped.fetch_add(submit->dropped, std::memory_order_relaxed);
  }
  for (uint32_t index_end = shard.index_end.load(std::memory_order_relaxed);
       index_end <= submit->index
       && !shard.index_end.compare_exchange_weak(index_end, submit->index + 1u, std::memory_order_relaxed);) {
  }
  if (log.rows == nullptr) return;
  LogRow({.frame = submit->frame.number,
          .display_frame = submit->display_frame,
          .index = submit->index,
          .drawn_frame = submit->drawn_frame,
          .soldier = reinterpret_cast<uintptr_t>(submit->soldier),
          .place_before = std::bit_cast<std::array<uint32_t, 3>>(submit->place),
          .place_after = std::bit_cast<std::array<uint32_t, 3>>(place),
          .thread = GetCurrentThreadId()});
}

// T-ID's log (d_motion.md 8): the row of a hand-over; with the log's last frame (or its last row) the file, on this
// thread (a test arm's one stall), and one line.
inline void LogHandOver(const Frame& frame, const Totals& totals, uint32_t view_kind,
                        void (*write)(const char*, ...) noexcept) noexcept {
  if (log.closed.load(std::memory_order_relaxed) || frame.number < log.first_frame) return;
  // Through the system, not a plain read: the battle may have ended, and its display with it.
  const uint8_t* display = state.display.load(std::memory_order_relaxed);
  uint32_t display_frame = 0xffffffff;
  uint64_t records = 0;
  ReadProcessMemory(GetCurrentProcess(), display + DISPLAY_FRAME, &display_frame, sizeof(display_frame), nullptr);
  ReadProcessMemory(GetCurrentProcess(), display + DISPLAY_RECORDS, &records, sizeof(records), nullptr);
  LogRow({.frame = frame.number,
          .display_frame = display_frame,
          .index = SOLDIER_LOG_HAND_OVER,
          .drawn_frame = totals.index_end,
          .soldier = records,
          .place_before = {totals.keys, totals.dropped, frame.slots},
          .place_after = {view_kind, 0, (frame.gap ? 0u : 1u)},
          .thread = GetCurrentThreadId()});
  if (frame.number - log.first_frame + 1u < SOLDIER_LOG_FRAMES
      && log.taken.load(std::memory_order_relaxed) < LOG_ROWS) {
    return;
  }
  if (log.closed.exchange(true)) return;
  // Bounded as the add-on's unregister is (1 s): a hook holds `appenders` up for one copy of a row.
  for (const ULONGLONG start = GetTickCount64(); log.appenders.load() != 0 && GetTickCount64() - start < 1000;) {
    Sleep(0);
  }
  const uint64_t taken = log.taken.load(std::memory_order_relaxed);
  const uint64_t kept = std::min<uint64_t>(taken, LOG_ROWS);
  const SoldierLogHeader header = {
      .row_bytes = sizeof(SoldierLogRow), .first_frame = log.first_frame, .rows = kept, .dropped = taken - kept};
  const HANDLE file =
      CreateFileW(log.path.data(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  DWORD header_written = 0;
  DWORD rows_written = 0;
  const bool written = file != INVALID_HANDLE_VALUE
                       && WriteFile(file, &header, sizeof(header), &header_written, nullptr) != FALSE
                       && WriteFile(file, log.rows, static_cast<DWORD>(kept * sizeof(SoldierLogRow)), &rows_written, nullptr)
                              != FALSE
                       && header_written == sizeof(header) && rows_written == kept * sizeof(SoldierLogRow);
  if (file != INVALID_HANDLE_VALUE) {
    CloseHandle(file);
  }
  write("renodx_attila64: soldier id: frames %u to %u, %llu rows (%llu past the log's room) %s %ls", log.first_frame,
        frame.number, kept, taken - kept, (written ? "written to" : "NOT written to"), log.path.data());
}
static_assert(LOG_ROWS * sizeof(SoldierLogRow) <= MAXDWORD, "the log's rows go to the file in one write");

}  // namespace twattila::attila64_plugin::soldier_id
