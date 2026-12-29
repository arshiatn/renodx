/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <limits>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../twrome2/engine_tweaks.hpp"
#include "./attila64_plugin/plugin_block.h"
#include "./attila64_plugin/tweaks.h"
#include "./camera_cut.hpp"
#include "./object_motion.hpp"
#include "./rt_scene.hpp"
#include "./shadow_pass.hpp"

// The add-on's side of the 64-bit engine plugin (renodx_attila64.dll, a loader plugin on the 64-bit port that hooks the
// game's code): its block looked up, and the callbacks its hooks call, registered while a feature wants them. The
// protocol's rules are plugin_block.h's.
namespace twattila::attila64_plugin_link {

// What the lookup found, for the note rows. PENDING: not final yet; DETACHED: the add-on detached, no lookup until the
// next attach (neither has a note).
enum class Found : uint8_t {
  PENDING,
  DETACHED,
  NOT_INSTALLED,
  READY,
  OFF,            // turned off in ReShade.ini
  WRONG_GAME,     // another game build
  WRONG_LOADER,   // another loader version (a plugin it never started included)
  OTHER_VERSION,  // a block this add-on does not read
  PLUGINS_OFF,    // not loaded: ATTILA_NO_PLUGINS or ATTILA_PLAIN is set (the loader then loads no plugin)
  NOT_LOADED,     // in <exe dir>\plugins\ but not loaded (the loader's log says why)
};

// Keep Battle Core Free's, Keep Render Core Free's, Faster Battle Step's, Multithreaded Collisions' and Battle
// Hand-over's defaults: the plugin's initial core_wanted bits.
inline constexpr bool BATTLE_CORE_DEFAULT =
    (attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_BATTLE) != 0;
inline constexpr bool RENDER_CORE_DEFAULT =
    (attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_RENDER) != 0;
inline constexpr bool BATTLE_STEP_DEFAULT =
    (attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_STEP) != 0;
inline constexpr bool CONTACT_SPLIT_DEFAULT =
    (attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_SPLIT) != 0;
inline constexpr bool HAND_OVER_DEFAULT =
    (attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_HAND_OVER_POINT) != 0;
// src: p8.md 8.1 / 8.3: Battle Hand-over's row works and its status line shows only once its batch measured it
// (pkge_design.md Q2; true since the 12-14 batch, ATN 12-15); until then the row shows greyed out reading Off (ATN
// 12-09) and the add-on writes no CORE_HAND_OVER_POINT. Here, not in addon.cpp, because KNOWN_ROWS reads it too.
inline constexpr bool HAND_OVER_ROW_MEASURED = true;

// Who reads the soldiers' table and movements (plugin_block.h Callbacks::soldier_moves, its arguments): called on the
// game's drawing thread before a frame's first view of models; everything is valid during the call only. Set before
// ROW_SOLDIER_ID is wanted (Update) and kept; null: nobody.
using SoldierMovesReader = void (*)(uint32_t frame, const attila64_plugin::SoldierKeySlot* keys, uint32_t key_slots,
                                    const attila64_plugin::SoldierMove* moves, uint32_t count);
inline std::atomic<SoldierMovesReader> soldier_moves_reader = nullptr;

// The restart-only on / off rows whose [Attila64Plugin.Values] key the plugin reads at its init (MirrorSwitch).
enum class RestartSwitch : uint8_t {
  SPRITE_SHADOW_BUILD,
  PARALLEL_NODE_CLEARS,
  SOLDIER_PACK,
  PACK_DRAWN_ONLY,
  PICKING_LISTS,
  LIST_WARM,
  EARLY_SOLDIER_SORT,
  SOUND_GUARD,
  GAME_CODE_AVX2,
  SOLDIERS_AHEAD,
  PART_COPY,
  POSE_MULTIPLY,
  LOS_LANES,
  FATIGUE_MEMO,
  SOLDIER_POOL,
  SCENERY_POOL,
  VEGETATION_POOL,
  CONTACT_PREFETCH,
  CACHED_PARTICLE_COUNT,
  UNIT_COPY,
  FORMATION_SORT,
  STEP_PIECES_FIRST,
  GAME_CODE_AVX512,
  PERFFIX_BLOCKS,
  DETAIL_POOL,
  OBJECT_LIST_SORT,
  SQRT_IN_PLACE,
  HAS_ITEMS,
  FLAG_AHEAD,
  SOLDIER_RUNS,
  PARTICLE_ADD,
  EFFECT_TYPES,
  COUNT
};

namespace internal {

namespace plugin = twattila::attila64_plugin;

// Lookup, Update and Uninstall one at a time (init_device, the present and the detach may run on different threads).
// Never taken by a callback, so Unregister's wait may run under it.
static std::shared_mutex mutex;
// The lookup's result, stored once final (release, after `block` and shadow_pass's install): readers load it with
// acquire.
static std::atomic<Found> found = Found::PENDING;
// Found READY: the plugin is pinned and never unloads, so the block stays valid for the process.
static plugin::Block* block = nullptr;
// A test's RENODX_TW_PLUGIN_WANT=<row bits>, read at the READY lookup: wanted at every present as well (F7's
// registration case: its harness has no feature that wants a row); never a player's.
static uint32_t test_wanted = 0;
// Under the mutex: the rows wanted now, whether CALLBACKS is registered, and the module reference it holds.
static uint32_t wanted = 0;
static bool registered = false;
static bool lost = false;  // another add-on holds the callbacks: not tried again until the detach
static bool registered_logged = false;
static HMODULE module_reference = nullptr;
// Under the mutex: Keep Battle Core Free's and Keep Render Core Free's core_wanted bits as this add-on last wrote (or,
// for the render row's first present at its default, left) them (none yet: nullopt).
static std::optional<bool> battle_core_written;
static std::optional<bool> render_core_written;
// Under the mutex: Effects on All Cores' stop (0 Off, 1 Automatic, 2 On) as this add-on last wrote the two effect bits
// (none yet: nullopt).
static std::optional<uint32_t> effects_written;
// Under the mutex: Faster Battle Step's CORE_STEP bit as this add-on last wrote it (none yet: nullopt).
static std::optional<bool> battle_step_written;
// The same for Steady Shadow Maps (CORE_STEADY_SHADOWS): none until the first present that writes the row.
static std::optional<bool> steady_shadows_written;
// Under the mutex: Multithreaded Collisions' CORE_SPLIT bit as this add-on last wrote it (none yet: nullopt).
static std::optional<bool> contact_split_written;
// Under the mutex: Battle Hand-over's CORE_HAND_OVER_POINT bit as this add-on last wrote it (none yet: nullopt).
static std::optional<bool> hand_over_written;
// The loader's effect value (tweaks.h): the plugin checks its guards with it at the game's start (PK9 7.3). Its slot
// is looked up by name for the verdict only; no Tweak is bound to it, so the plugin's walk hook stays its one writer.
inline constexpr std::string_view EFFECTS_SLOT = "VFX_PARALLEL_UPDATER";
static_assert(std::ranges::any_of(plugin::TWEAKS, [](const plugin::TweakEntry& entry) {
  return entry.loader_writes && entry.name == EFFECTS_SLOT;
}), "tweaks.h lists the loader's effect value");
// The rows whose refusal raises the "could not turn on every engine option" note: all but the CPU row (refused, its rows
// hide and the plugin's log says why), the hand-over row while HAND_OVER_ROW_MEASURED is false (no line on the page
// then), the sound guard row (a fix, not an option: refused, the game's own sound code runs and the plugin's log
// says why; its stand-aside beside another guard is not a refusal) and the rows off by default (data, no player row:
// out without their key).
// deviation: from p8.md 8.3 (A8 removes the mask), because the hand-over row stayed greyed out until its batch: its
// mask goes with the flag.
inline constexpr uint32_t KNOWN_ROWS = static_cast<uint32_t>((uint64_t{1} << plugin::ROW_COUNT) - 1u) & ~plugin::RowBit(plugin::ROW_CPU_PLACEMENT) &
                                       ~(HAND_OVER_ROW_MEASURED ? 0u : plugin::RowBit(plugin::ROW_HAND_OVER)) &
                                       ~plugin::RowBit(plugin::ROW_SOUND_GUARD) & ~plugin::ROWS_OFF_BY_DEFAULT;

// plugin_block.h's ini names in ReShade's narrow form (the plugin reads them as UTF-16; they are ASCII).
template <size_t N>
constexpr std::array<char, N> Narrow(const wchar_t (&wide)[N]) {
  std::array<char, N> narrow = {};
  for (size_t index = 0; index < N; ++index) narrow[index] = static_cast<char>(wide[index]);
  return narrow;
}
inline constexpr auto VALUES_SECTION = Narrow(plugin::INI_VALUES_SECTION);
inline constexpr auto SOL_FRAME_CAP_KEY = Narrow(plugin::INI_SOL_FRAME_CAP);
inline constexpr auto SHADOW_MAP_SIZE_KEY = Narrow(plugin::INI_SHADOW_MAP_SIZE);
inline constexpr auto SHADOW_CASCADES_KEY = Narrow(plugin::INI_SHADOW_CASCADES);
inline constexpr auto STEADY_SHADOW_MAPS_KEY = Narrow(plugin::INI_STEADY_SHADOW_MAPS);
inline constexpr auto FASTER_GAME_CODE_KEY = Narrow(plugin::INI_FASTER_GAME_CODE);
inline constexpr auto ANIMATION_PAGES_KEY = Narrow(plugin::INI_ANIMATION_PAGES);
inline constexpr auto SPRITE_SHADOW_BUILD_KEY = Narrow(plugin::INI_SPRITE_SHADOW_BUILD);
inline constexpr auto PARALLEL_NODE_CLEARS_KEY = Narrow(plugin::INI_PARALLEL_NODE_CLEARS);
inline constexpr auto PACK_ROWS_KEY = Narrow(plugin::INI_PACK_ROWS);
inline constexpr auto PACK_DRAWN_ONLY_KEY = Narrow(plugin::INI_PACK_DRAWN_ONLY);
inline constexpr auto PICKING_LISTS_KEY = Narrow(plugin::INI_PICKING_LISTS);
inline constexpr auto LIST_WARM_KEY = Narrow(plugin::INI_LIST_WARM);
inline constexpr auto EARLY_SOLDIER_SORT_KEY = Narrow(plugin::INI_EARLY_SOLDIER_SORT);
inline constexpr auto SOUND_GUARD_KEY = Narrow(plugin::INI_SOUND_GUARD);
inline constexpr auto GAME_CODE_AVX2_KEY = Narrow(plugin::INI_GAME_CODE_AVX2);
inline constexpr auto SOLDIERS_AHEAD_KEY = Narrow(plugin::INI_SOLDIERS_AHEAD);
inline constexpr auto PART_COPY_KEY = Narrow(plugin::INI_PART_COPY);
inline constexpr auto POSE_MULTIPLY_KEY = Narrow(plugin::INI_POSE_MULTIPLY);
inline constexpr auto LOS_LANES_KEY = Narrow(plugin::INI_LOS_LANES);
inline constexpr auto FATIGUE_MEMO_KEY = Narrow(plugin::INI_FATIGUE_MEMO);
inline constexpr auto SOLDIER_POOL_KEY = Narrow(plugin::INI_SOLDIER_POOL);
inline constexpr auto SCENERY_POOL_KEY = Narrow(plugin::INI_SCENERY_POOL);
inline constexpr auto VEGETATION_POOL_KEY = Narrow(plugin::INI_VEGETATION_POOL);
inline constexpr auto CONTACT_PREFETCH_KEY = Narrow(plugin::INI_CONTACT_PREFETCH);
inline constexpr auto CACHED_PARTICLE_COUNT_KEY = Narrow(plugin::INI_CACHED_PARTICLE_COUNT);
inline constexpr auto UNIT_COPY_KEY = Narrow(plugin::INI_UNIT_COPY);
inline constexpr auto FORMATION_SORT_KEY = Narrow(plugin::INI_FORMATION_SORT);
inline constexpr auto STEP_PIECES_FIRST_KEY = Narrow(plugin::INI_STEP_PIECES_FIRST);
inline constexpr auto GAME_CODE_AVX512_KEY = Narrow(plugin::INI_GAME_CODE_AVX512);
inline constexpr auto PERFFIX_BLOCKS_KEY = Narrow(plugin::INI_PERFFIX_BLOCKS);
inline constexpr auto DETAIL_POOL_KEY = Narrow(plugin::INI_DETAIL_POOL);
inline constexpr auto OBJECT_LIST_SORT_KEY = Narrow(plugin::INI_OBJECT_LIST_SORT);
inline constexpr auto SQRT_IN_PLACE_KEY = Narrow(plugin::INI_SQRT_IN_PLACE);
inline constexpr auto SOLDIER_RUNS_KEY = Narrow(plugin::INI_SOLDIER_RUNS);
inline constexpr auto PARTICLE_ADD_KEY = Narrow(plugin::INI_PARTICLE_ADD);
inline constexpr auto EFFECT_TYPES_KEY = Narrow(plugin::INI_EFFECT_TYPE_LIMIT);
inline constexpr auto HAS_ITEMS_KEY = Narrow(plugin::INI_HAS_ITEMS);
inline constexpr auto FLAG_AHEAD_KEY = Narrow(plugin::INI_FLAG_AHEAD);

// A restart-only engine value a row writes, by its slot's index: the row's Tweak points `value` at `bits`, where
// engine_tweaks' Apply writes the slider's bits; the restart mirror copies them, clamped, into ReShade.ini.
struct RestartValue {
  uint32_t bits = 0;
  const plugin::TweakSlot* slot = nullptr;    // null: no row writes this slot
  const plugin::TweakEntry* entry = nullptr;  // its range (tweaks.h)
  bool ini_read = false;
  // The bits in ReShade.ini: as read at READY (absent: the game's default; text the plugin refuses: none), then as written.
  std::optional<uint32_t> mirrored;
};
// Under the mutex, filled by FindTweaks; kept across a detach (DetachAddon looks its Tweaks' cells up in it: IsRestartCell).
static std::vector<RestartValue> restart_values;
// FindTweaks has run (release: the Tweaks' values are final for readers that load it with acquire).
static std::atomic_bool tweaks_found = false;
static std::atomic_bool tweaks_refused = false;  // a value a row uses refused (another type, name or default)
static std::atomic_bool values_pending = false;
// Loader Frame Cap: the key as this start read it (the first READY present, before any write; the process's), the key
// as last read or written, and whether the row differs from this start's.
static std::optional<bool> sol_frame_cap_at_start;
static std::optional<int> sol_frame_cap_mirrored;
static std::atomic_bool sol_frame_cap_pending = false;
// Shadow Map Size the same way: this start's step (the key's; for Automatic the plugin's own answer, its notice; for a
// value the plugin refuses 0, the game's sizes), the key as last read or written, and whether the row differs from this
// start's. Beside it the key Automatic goes by (Steady Shadow Maps in use), as last read or written.
static std::optional<int> shadow_map_size_at_start;
static std::optional<int> shadow_map_size_mirrored;
static std::atomic_bool shadow_map_size_pending = false;
static bool steady_shadow_maps_read = false;
static std::optional<int> steady_shadow_maps_mirrored;
// Two Shadow Cascades Under Rays' key: as this start read it (as the plugin's GetPrivateProfileIntW reads it: exactly
// 1 writes), as last read or written (a plain decimal number; other text: none, so the mirror writes it again), and
// whether the next start's cascades differ from this one's.
static std::optional<bool> shadow_cascades_at_start;
static std::optional<int> shadow_cascades_mirrored;
static std::atomic_bool shadow_cascades_pending = false;
// Faster Game CPU Code the same way: the key as this start read it (as the plugin's GetPrivateProfileIntW reads it), the
// key read since the lookup, the key as last read (a plain decimal number; other text: none, so the row writes it again)
// or written, and whether the row differs from this start's.
static std::optional<bool> game_code_at_start;
static bool game_code_read = false;
static std::optional<int> game_code_mirrored;
static std::atomic_bool game_code_pending = false;
// The animation pages' count the same way: the key as this start read it (the plugin stores a count in its range,
// anything else is the game's own: 0), the key read since the lookup, the key as last read (a plain decimal number;
// other text: none, so the row writes it again) or written, and whether the row differs from this start's.
static std::optional<int> animation_pages_at_start;
static bool animation_pages_read = false;
static std::optional<int> animation_pages_mirrored;
static std::atomic_bool animation_pages_pending = false;
// A restart-only on / off row's key the same way, by RestartSwitch: the switch, its name, the plugin's row, and how
// the plugin's GetPrivateProfileIntW reading means on (no key: `absent`; exactly 1, or any number but 0).
struct SwitchKey {
  RestartSwitch restart_switch = RestartSwitch::COUNT;
  const char* name = nullptr;
  plugin::Row row = plugin::ROW_COUNT;
  int absent = 0;
  bool on_only_at_one = false;
};
// In RestartSwitch's order, each entry naming its switch: a missing or misplaced entry fails the build (below).
inline constexpr SwitchKey SWITCH_KEYS[] = {
    {.restart_switch = RestartSwitch::SPRITE_SHADOW_BUILD,
     .name = SPRITE_SHADOW_BUILD_KEY.data(), .row = plugin::ROW_SPRITE_SHADOWS, .absent = 0, .on_only_at_one = true},
    {.restart_switch = RestartSwitch::PARALLEL_NODE_CLEARS,
     .name = PARALLEL_NODE_CLEARS_KEY.data(), .row = plugin::ROW_NODE_CLEARS, .absent = plugin::PARALLEL_NODE_CLEARS_DEFAULT},
    // The soldier pack lives behind the bone flush row's hook. 2 is its check mode: on, for one start.
    {.restart_switch = RestartSwitch::SOLDIER_PACK,
     .name = PACK_ROWS_KEY.data(), .row = plugin::ROW_BONE_FLUSH, .absent = plugin::PACK_ROWS_DEFAULT},
    // Behind the same hook, with or without the soldier pack.
    {.restart_switch = RestartSwitch::PACK_DRAWN_ONLY,
     .name = PACK_DRAWN_ONLY_KEY.data(), .row = plugin::ROW_BONE_FLUSH, .absent = plugin::PACK_DRAWN_ONLY_DEFAULT},
    {.restart_switch = RestartSwitch::PICKING_LISTS,
     .name = PICKING_LISTS_KEY.data(), .row = plugin::ROW_BONE_FLUSH, .absent = plugin::PICKING_LISTS_DEFAULT},
    {.restart_switch = RestartSwitch::LIST_WARM,
     .name = LIST_WARM_KEY.data(), .row = plugin::ROW_LIST_WARM, .absent = plugin::LIST_WARM_DEFAULT},
    // The early soldier sort needs the node clears row in. 2 is its check mode: on, for one start.
    {.restart_switch = RestartSwitch::EARLY_SOLDIER_SORT,
     .name = EARLY_SOLDIER_SORT_KEY.data(), .row = plugin::ROW_NODE_CLEARS, .absent = plugin::EARLY_SOLDIER_SORT_DEFAULT},
    // The sound guard: no key is on, as the plugin reads it (lane P1's c8: 0 skips the relay, the row stays offered).
    {.restart_switch = RestartSwitch::SOUND_GUARD,
     .name = SOUND_GUARD_KEY.data(), .row = plugin::ROW_SOUND_GUARD, .absent = 1},
    // The game code row's own pieces: their keys are read only while that row is offered.
    {.restart_switch = RestartSwitch::GAME_CODE_AVX2,
     .name = GAME_CODE_AVX2_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::GAME_CODE_AVX2_DEFAULT},
    {.restart_switch = RestartSwitch::SOLDIERS_AHEAD,
     .name = SOLDIERS_AHEAD_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::SOLDIERS_AHEAD_DEFAULT},
    {.restart_switch = RestartSwitch::PART_COPY,
     .name = PART_COPY_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::PART_COPY_DEFAULT},
    {.restart_switch = RestartSwitch::POSE_MULTIPLY,
     .name = POSE_MULTIPLY_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::POSE_MULTIPLY_DEFAULT},
    {.restart_switch = RestartSwitch::LOS_LANES,
     .name = LOS_LANES_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::LOS_LANES_DEFAULT},
    {.restart_switch = RestartSwitch::FATIGUE_MEMO,
     .name = FATIGUE_MEMO_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::FATIGUE_MEMO_DEFAULT},
    {.restart_switch = RestartSwitch::SOLDIER_POOL,
     .name = SOLDIER_POOL_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::SOLDIER_POOL_DEFAULT},
    {.restart_switch = RestartSwitch::SCENERY_POOL,
     .name = SCENERY_POOL_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::SCENERY_POOL_DEFAULT},
    {.restart_switch = RestartSwitch::VEGETATION_POOL,
     .name = VEGETATION_POOL_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::VEGETATION_POOL_DEFAULT},
    // Collision Prefetch: read only while the contact split row is offered.
    {.restart_switch = RestartSwitch::CONTACT_PREFETCH,
     .name = CONTACT_PREFETCH_KEY.data(), .row = plugin::ROW_CONTACT_SPLIT, .absent = plugin::CONTACT_PREFETCH_DEFAULT},
    {.restart_switch = RestartSwitch::CACHED_PARTICLE_COUNT,
     .name = CACHED_PARTICLE_COUNT_KEY.data(),
     .row = plugin::ROW_PARTICLE_SUM,
     .absent = plugin::CACHED_PARTICLE_COUNT_DEFAULT},
    {.restart_switch = RestartSwitch::UNIT_COPY,
     .name = UNIT_COPY_KEY.data(), .row = plugin::ROW_UNIT_COPY, .absent = plugin::UNIT_COPY_DEFAULT},
    {.restart_switch = RestartSwitch::FORMATION_SORT,
     .name = FORMATION_SORT_KEY.data(),
     .row = plugin::ROW_FORMATION_SORT,
     .absent = plugin::FORMATION_SORT_DEFAULT},
    {.restart_switch = RestartSwitch::STEP_PIECES_FIRST,
     .name = STEP_PIECES_FIRST_KEY.data(),
     .row = plugin::ROW_STEP_PIECES_FIRST,
     .absent = plugin::STEP_PIECES_FIRST_DEFAULT},
    {.restart_switch = RestartSwitch::GAME_CODE_AVX512,
     .name = GAME_CODE_AVX512_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::GAME_CODE_AVX512_DEFAULT},
    {.restart_switch = RestartSwitch::PERFFIX_BLOCKS,
     .name = PERFFIX_BLOCKS_KEY.data(), .row = plugin::ROW_GAME_CODE, .absent = plugin::PERFFIX_BLOCKS_DEFAULT},
    {.restart_switch = RestartSwitch::DETAIL_POOL,
     .name = DETAIL_POOL_KEY.data(),
     .row = plugin::ROW_GAME_CODE,
     .absent = plugin::DETAIL_POOL_DEFAULT},
    {.restart_switch = RestartSwitch::OBJECT_LIST_SORT,
     .name = OBJECT_LIST_SORT_KEY.data(),
     .row = plugin::ROW_GAME_CODE,
     .absent = plugin::OBJECT_LIST_SORT_DEFAULT},
    {.restart_switch = RestartSwitch::SQRT_IN_PLACE,
     .name = SQRT_IN_PLACE_KEY.data(),
     .row = plugin::ROW_GAME_CODE,
     .absent = plugin::SQRT_IN_PLACE_DEFAULT},
    {.restart_switch = RestartSwitch::HAS_ITEMS,
     .name = HAS_ITEMS_KEY.data(),
     .row = plugin::ROW_GAME_CODE,
     .absent = plugin::HAS_ITEMS_DEFAULT},
    {.restart_switch = RestartSwitch::FLAG_AHEAD,
     .name = FLAG_AHEAD_KEY.data(),
     .row = plugin::ROW_GAME_CODE,
     .absent = plugin::FLAG_AHEAD_DEFAULT},
    {.restart_switch = RestartSwitch::SOLDIER_RUNS,
     .name = SOLDIER_RUNS_KEY.data(),
     .row = plugin::ROW_SOLDIER_RUNS,
     .absent = plugin::SOLDIER_RUNS_DEFAULT},
    {.restart_switch = RestartSwitch::PARTICLE_ADD,
     .name = PARTICLE_ADD_KEY.data(),
     .row = plugin::ROW_PARALLEL_EFFECTS,
     .absent = plugin::PARTICLE_ADD_DEFAULT},
    // 1 is the plugin's own number of effects, a larger one a test's: on, for one start.
    {.restart_switch = RestartSwitch::EFFECT_TYPES,
     .name = EFFECT_TYPES_KEY.data(),
     .row = plugin::ROW_PARALLEL_EFFECTS,
     .absent = plugin::EFFECT_TYPES_DEFAULT},
};
static_assert(std::size(SWITCH_KEYS) == static_cast<size_t>(RestartSwitch::COUNT) && [] {
  for (size_t index = 0; index < std::size(SWITCH_KEYS); ++index) {
    if (SWITCH_KEYS[index].restart_switch != static_cast<RestartSwitch>(index)) return false;
  }
  return true;
}(), "an entry for every RestartSwitch, in its order");
// By RestartSwitch: the key as this start read it, the key read since the lookup, the key as last read (a plain decimal
// number; other text: none, so the row writes it again) or written, and whether the row differs from this start's.
struct SwitchState {
  std::optional<bool> at_start;
  bool read = false;
  std::optional<int> mirrored;
  std::atomic_bool pending = false;
};
static SwitchState switch_states[static_cast<size_t>(RestartSwitch::COUNT)];
// Under the mutex: the plugin's notices bits already logged.
static uint32_t notices_logged = 0;
// Under the mutex: the engine lanes (bit 1 << shift) that read ENGINE_OTHER_MOD, logged once per add-on load (a detach
// keeps them).
static uint32_t other_mod_logged = 0;
// Written into each measured call's PassMeasure::reserved at pass_begin: a pass_end of another registration is ignored.
static std::atomic<uint32_t> epoch = 0;
// A callback caught an exception: logged once at the next present (the callbacks log only shadow_pass's learned-kind
// line).
static std::atomic_bool callback_failed = false;
static bool callback_failure_logged = false;
// UnitFlushRunsHere's reads from a draw callback (no mutex there): the rows registered now (`wanted` as Update stored
// it, 0 from Unregister on) and the thread of the last BeforePack since this registration (none before its first). Two
// atomics, not one state under a lock: each alone makes the answer false (nothing registered, or the pack on another
// thread) and no invariant spans both. Both stores of the mirror come before hooks_wanted's (Update's and
// Unregister's): a draw decided after the bone flush stops never waits for it.
static std::atomic<uint32_t> registered_rows = 0;
static std::atomic<std::thread::id> pack_thread;
static_assert(std::atomic<std::thread::id>::is_always_lock_free);
// Under the mutex: Batched Unit Capture's flush line as last logged (bit 0 offered, 1 registered, 2 on the draw thread;
// none yet: nullopt).
static std::optional<uint32_t> unit_flush_logged;

static void BeforePack() noexcept {
  pack_thread.store(std::this_thread::get_id(), std::memory_order_relaxed);
  try {
    // The soldiers drawn since the last pack: their motion's bones recorded and their batched corners made while the
    // pages still hold them (both return at once off the immediate context's thread or with nothing pending).
    object_motion::FlushUnitRecords();
    rt_scene::FlushUnitCaptures();
  } catch (...) {
    callback_failed.store(true, std::memory_order_relaxed);
  }
}

static plugin::PassAction PassBegin(uint32_t pass_kind, plugin::PassMeasure* measure) noexcept {
  try {
    if (!shadow_pass::Counting()) return plugin::PASS_DRAW;
    measure->reserved = epoch.load(std::memory_order_relaxed);
    return shadow_pass::PassBegin(pass_kind, measure);
  } catch (...) {
    callback_failed.store(true, std::memory_order_relaxed);
    return plugin::PASS_DRAW;
  }
}

static void PassEnd(uint32_t pass_kind, const plugin::PassMeasure& measure) noexcept {
  try {
    if (measure.reserved != epoch.load(std::memory_order_relaxed)) return;
    shadow_pass::PassEnd(pass_kind, measure);
  } catch (...) {
    callback_failed.store(true, std::memory_order_relaxed);
  }
}

// ROW_LIGHT_ID's rows (plugin_block.h), on the game's submitting threads. E-ID0 (d_r1942_1216 5.4) needs only the
// frame boundary: the newest submit frame, for the light records' log (rt_scene.hpp LightIdLog). K1's row keeping
// (5.3 R4 item 4) is not built here.
static void OnLightRow(const plugin::LightIdRow& row) noexcept {
  if (row.entry == plugin::LIGHT_ENTRY_FRAME) {
    rt_scene::NoteSubmitFrame(row.submit_frame);
  }
}

// ROW_SOLDIER_ID's table and movements, before the frame's first view of models.
static void OnSoldierMoves(uint32_t frame, const plugin::SoldierKeySlot* keys, uint32_t key_slots,
                           const plugin::SoldierMove* moves, uint32_t count) noexcept {
  const SoldierMovesReader reader = soldier_moves_reader.load(std::memory_order_acquire);
  if (reader == nullptr) return;
  try {
    reader(frame, keys, key_slots, moves, count);
  } catch (...) {
    callback_failed.store(true, std::memory_order_relaxed);
  }
}

// ROW_CAMERA_CUT's jumps, before the frame's draw calls. No lock, no log: NoteCamera (anti_aliasing.hpp) takes it.
static void OnCameraCut(const plugin::CameraCut& cut) noexcept {
  camera_cut::NoteEngineCut(cut.thread, {.serial = cut.serial, .place = cut.place, .target = cut.target});
}

// The ground's tiles, before the game draws them and (nullptr, 0) after: read by those draws, on this thread (rt_core.hpp CaptureGround).
static void OnGroundTiles(const plugin::GroundTile* tiles, uint32_t count) noexcept {
  ground_pieces::next_tiles = {tiles, count};
}

static constexpr plugin::Callbacks CALLBACKS = {.before_pack = &BeforePack,
                                                .pass_begin = &PassBegin,
                                                .pass_end = &PassEnd,
                                                .light_row = &OnLightRow,
                                                .soldier_moves = &OnSoldierMoves,
                                                .camera_cut = &OnCameraCut,
                                                .ground_tiles = &OnGroundTiles};

// Under the mutex. The hooks see no callback after this returns, unless the wait ran out (then this add-on stays
// loaded). Never from a callback, or under a lock a callback takes (object_motion's, rt_core's): the wait would count
// the caller.
inline void Unregister() {
  if (!registered) return;
  registered = false;
  wanted = 0;
  // Before the hooks stop: a batch decided from here on waits for no flush (Update's rows-0 branch and Uninstall end
  // here; a mirror kept would batch soldiers whose flush never comes, their shadows missing).
  registered_rows.store(0, std::memory_order_relaxed);
  block->hooks_wanted.store(0);
  // seq_cst store, then seq_cst loads (plugin_block.h): the first 0 ends the wait, a hook entering later loads nullptr.
  block->callbacks.store(nullptr);
  const ULONGLONG start = GetTickCount64();
  for (uint32_t spins = 0; block->calls_in_flight.load() != 0; ++spins) {
    if (GetTickCount64() - start >= 1000) {
      renodx::utils::log::w(
          "[Total War] 64-bit Attila: the engine plugin's hooks did not leave the add-on within 1 s: it stays loaded");
      return;
    }
    Sleep(spins < 64 ? 0 : 1);
  }
  // Drained: no BeforePack runs now, so the next registration answers false until its own first one.
  pack_thread.store(std::thread::id(), std::memory_order_relaxed);
  FreeLibrary(std::exchange(module_reference, nullptr));
}

// A whole-number key of [Attila64Plugin.Values], read for the restart mirrors: as the plugin read it at its init
// (plugin::ProfileInt on ReShade's trimmed value text; no key: `absent`), and as the mirror's value: a plain decimal
// number, else none (hand-edited text such as `0x1` or `+1`, or text that fills the buffer and may be cut, which the
// mirror writes back as the row's number).
struct ValuesKey {
  int plugin_read = 0;
  std::optional<int> mirrored;
};
inline ValuesKey ReadValuesKey(const char* key, int absent) {
  std::array<char, 16> text = {};
  size_t size = text.size();
  if (!reshade::get_config_value(nullptr, VALUES_SECTION.data(), key, text.data(), &size)) {
    return {.plugin_read = absent, .mirrored = absent};
  }
  const std::string_view value(text.data());
  int number = 0;
  const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
  // `size` counts the value's ending null: a text of text.size() - 1 characters or more leaves no room for it.
  const bool plain_decimal = (!value.empty() && size < text.size() - 1 && error == std::errc()
                              && end == value.data() + value.size());
  return {.plugin_read = plugin::ProfileInt(value, absent),
          .mirrored = (plain_decimal ? std::optional<int>(number) : std::nullopt)};
}

// Under the mutex: the plugin saw this start's route as not DX11 and wrote nothing restart-only (seen on an engine
// value with a key: RESTART_NOT_DX11; without such a key it is not seen).
inline bool StartNotDx11() {
  return tweaks_found.load(std::memory_order_relaxed)
         && std::ranges::any_of(restart_values, [](const RestartValue& restart) {
              return restart.slot != nullptr && restart.slot->restart_state == plugin::RESTART_NOT_DX11;
            });
}

}  // namespace internal

// The lookup's result (acquire: READY's block and shadow_pass's install are complete).
inline Found Result() {
  return internal::found.load(std::memory_order_acquire);
}

// With Result() READY: the rows the block offers (bit: attila64_plugin::Row), hooked at its init and not changed after
// (rows_changed may be set at the game's start, after the lookup: read each time).
inline uint32_t RowsOffered() {
  return internal::block->rows_applied & ~internal::block->rows_changed.load(std::memory_order_relaxed);
}

// With Result() READY: the block has v2's fields. A v1 block (an older plugin) offers its v1 rows only.
inline bool BlockV2() {
  return internal::block->version >= 2 && internal::block->bytes >= internal::plugin::BlockBytes(2);
}

// The plugin offers the bone flush before each pack (a v1 block too: BONE_FLUSH is its row 0). Batched Unit Capture's
// row shows with it (rt_scene Host::unit_flush_offered); the port's Update asks for the row while the batch is wanted,
// and Update keeps it only while offered. Not whether the flush is registered: that follows from the batch wanted.
inline bool UnitFlushOffered() {
  namespace plugin = internal::plugin;
  return Result() == Found::READY && (RowsOffered() & plugin::RowBit(plugin::ROW_BONE_FLUSH)) != 0;
}

// The bone flush runs before each pack on this thread: BONE_FLUSH registered now and the last BeforePack on this
// thread. Batched Unit Capture's batch decision on the draw thread (rt_scene Host::flushes_unit_captures on the port):
// batched draws wait for this flush, so before this registration's first BeforePack, or with the pack on another
// thread, nothing is batched. Lock-free (a draw callback).
inline bool UnitFlushRunsHere() {
  namespace plugin = internal::plugin;
  return (internal::registered_rows.load(std::memory_order_relaxed) & plugin::RowBit(plugin::ROW_BONE_FLUSH)) != 0
         && internal::pack_thread.load(std::memory_order_relaxed) == std::this_thread::get_id();
}

// With Result() READY and BlockV2(): the rows the plugin tried (bit: attila64_plugin::Row), final at its READY. Rows
// switched off in the ini are not tried.
inline uint32_t RowsTried() {
  return internal::block->rows_tried;
}

// With Result() READY: the battle part's core_status (attila64_plugin::CoreState and its fields); 0 for a v1 block (it
// has no such field) or a plugin that did not build the part.
inline uint64_t BattleCoreStatus() {
  return BlockV2() ? internal::block->core_status.load(std::memory_order_relaxed) : 0;
}

// With Result() READY: the render part's render_core_status (attila64_plugin::CoreState and its fields, its own error
// byte); 0 for a v1 block or a plugin that did not build the part.
inline uint32_t RenderCoreStatus() {
  return BlockV2() ? internal::block->render_core_status.load(std::memory_order_relaxed) : 0;
}

// With Result() READY and BlockV2(): the render part's core_wanted bit as the plugin reads it now (the row's, or the
// plugin's own RenderCore key while the row was not changed).
inline bool RenderCoreWanted() {
  return (internal::block->core_wanted.load(std::memory_order_relaxed) & internal::plugin::CORE_RENDER) != 0;
}

// With Result() READY: an engine row's lane of engine_status (attila64_plugin::EngineState) at `shift`
// (ENGINE_STEP_SHIFT, ENGINE_SPLIT_SHIFT, ENGINE_HAND_OVER_SHIFT), or the contact split's reason bits
// (ENGINE_SPLIT_WHY_SHIFT); 0 for a v1 block or a plugin that did not build the row (or names no reason).
inline uint32_t EngineLaneState(uint32_t shift) {
  if (!BlockV2()) return 0;
  return (internal::block->engine_status.load(std::memory_order_relaxed) >> shift) & internal::plugin::ENGINE_LANE_MASK;
}

// With Result() READY and BlockV2(): an engine option the plugin could not turn on: a known row tried but not offered
// (its site refused, or changed after it), or a value a row uses refused (known once FindTweaks has run). A value this
// game build lacks (ABSENT) hides its row without this.
inline bool OptionsRefused() {
  return (RowsTried() & internal::KNOWN_ROWS & ~RowsOffered()) != 0
         || internal::tweaks_refused.load(std::memory_order_relaxed);
}

// With Result() READY: the loader's effect slot checked OK at the game's start (its guards and flag read as expected),
// so the plugin's walk hook may act on Effects on All Cores' bits. False before the plugin's check (TWEAKS_READY,
// acquire: the slots are final), on a v1 block, or with Tweaks=0.
inline bool EffectsSlotOk() {
  namespace plugin = internal::plugin;
  if (!BlockV2() || internal::block->tweaks_status.load(std::memory_order_acquire) != plugin::TWEAKS_READY) return false;
  return std::ranges::any_of(std::span(internal::block->tweaks, internal::block->tweak_count),
                             [](const plugin::TweakSlot& slot) {
                               return slot.name != nullptr && slot.name == internal::EFFECTS_SLOT
                                      && slot.verdict == plugin::VERDICT_OK;
                             });
}

// FindTweaks has run since the lookup: the Tweaks' values are final (acquire).
inline bool TweaksFound() {
  return internal::tweaks_found.load(std::memory_order_acquire);
}

// The restart mirror's pending states, for the "Restart the game now" notes: a restart-only value the next start would
// read other than this start did, Loader Frame Cap's, Shadow Map Size's and Faster Game CPU Code's.
inline bool ValuesPending() {
  return internal::values_pending.load(std::memory_order_relaxed);
}
inline bool SolFrameCapPending() {
  return internal::sol_frame_cap_pending.load(std::memory_order_relaxed);
}
inline bool ShadowMapSizePending() {
  return internal::shadow_map_size_pending.load(std::memory_order_relaxed);
}
inline bool ShadowCascadesPending() {
  return internal::shadow_cascades_pending.load(std::memory_order_relaxed);
}
inline bool GameCodePending() {
  return internal::game_code_pending.load(std::memory_order_relaxed);
}
inline bool AnimationPagesPending() {
  return internal::animation_pages_pending.load(std::memory_order_relaxed);
}
inline bool SwitchPending(RestartSwitch restart_switch) {
  return internal::switch_states[static_cast<size_t>(restart_switch)].pending.load(std::memory_order_relaxed);
}

// At each init_device until READY, final at the first present (`last`): the loader loads its plugins before the game's
// code runs, before the game's device. READY installs shadow_pass before the result is published, so no present's
// Update runs before the install is complete.
inline void Lookup(bool last) {
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::PENDING) return;
  Found outcome = Found::NOT_INSTALLED;
  const char* outcome_text = "not installed";
  plugin::Block* found_block = nullptr;
  const HMODULE module = GetModuleHandleW(plugin::MODULE_NAME);
  if (module != nullptr) {
    const auto block_export = reinterpret_cast<plugin::BlockExportFn>(GetProcAddress(module, plugin::BLOCK_EXPORT));
    found_block = (block_export != nullptr ? block_export() : nullptr);
    outcome = Found::OTHER_VERSION;
    outcome_text = "of another version";
    if (found_block != nullptr && found_block->version >= plugin::OLDEST_VERSION
        && found_block->bytes >= plugin::BlockBytes(plugin::OLDEST_VERSION)) {
      switch (found_block->status.load(std::memory_order_acquire)) {
        case plugin::STATUS_READY:
          outcome = Found::READY;
          outcome_text = "ready";
          break;
        case plugin::STATUS_OFF:
          outcome = Found::OFF;
          outcome_text = "off (ReShade.ini)";
          break;
        case plugin::STATUS_WRONG_GAME:
          outcome = Found::WRONG_GAME;
          outcome_text = "off (another game build)";
          break;
        case plugin::STATUS_WRONG_LOADER:
          outcome = Found::WRONG_LOADER;
          outcome_text = "off (another loader version)";
          break;
        case plugin::STATUS_LOADING:
          // Still loading at the first present: a loader that loaded the plugin but never called its init.
          outcome = Found::WRONG_LOADER;
          outcome_text = "not started by the loader (another loader version)";
          break;
        default:
          break;
      }
    }
  }
  if (outcome != Found::READY && !last) return;
  if (module == nullptr) {
    // The loader loads no plugin while either variable is set, even to nothing (it tests getenv for non-null): the
    // size query is 0 only for a variable that is not there.
    std::array<wchar_t, MAX_PATH> exe_path = {};
    const DWORD exe_length = GetModuleFileNameW(nullptr, exe_path.data(), static_cast<DWORD>(exe_path.size()));
    std::error_code error;
    if (GetEnvironmentVariableW(L"ATTILA_NO_PLUGINS", nullptr, 0) != 0
        || GetEnvironmentVariableW(L"ATTILA_PLAIN", nullptr, 0) != 0) {
      outcome = Found::PLUGINS_OFF;
      outcome_text = "not loaded: plugins switched off (ATTILA_NO_PLUGINS / ATTILA_PLAIN)";
    } else if (exe_length != 0 && exe_length < exe_path.size()
               && std::filesystem::exists(
                   std::filesystem::path(exe_path.data()).parent_path() / L"plugins" / plugin::MODULE_NAME, error)) {
      outcome = Found::NOT_LOADED;
      outcome_text = "in plugins\\ but not loaded (attila64_log.txt says why)";
    }
  }
  uint32_t rows = 0;
  if (outcome == Found::READY) {
    internal::block = found_block;
    rows = RowsOffered();
    if (!BlockV2()) {
      outcome_text = "ready (block v1: an older plugin, its first rows only)";
    }
    std::array<char, 16> value = {};
    const DWORD length =
        GetEnvironmentVariableA("RENODX_TW_PLUGIN_WANT", value.data(), static_cast<DWORD>(value.size()));
    if (length != 0 && length < value.size()) {
      std::from_chars(value.data(), value.data() + length, internal::test_wanted);
    }
    shadow_pass::Install();
  }
  internal::found.store(outcome, std::memory_order_release);
  renodx::utils::log::i(
      std::format("[Total War] 64-bit Attila: engine plugin {}, rows offered {:#x}", outcome_text, rows));
  // Its own line: the start checks read the line above to its end.
  if (outcome == Found::READY && BlockV2()) {
    renodx::utils::log::i(
        std::format("[Total War] 64-bit Attila: engine plugin rows tried {:#x}", RowsTried()));
  }
  if (internal::test_wanted != 0) {
    renodx::utils::log::i(std::format(
        "[Total War] 64-bit Attila: rows {:#x} wanted from RENODX_TW_PLUGIN_WANT (tests only)", internal::test_wanted));
  }
}

// Every present with Result() READY (the loader's drawing thread): the rows whose hooks are wanted now (bit:
// attila64_plugin::Row), whether Keep Battle Core Free and Keep Render Core Free are on, Effects on All Cores' stop
// (0 Off, 1 Automatic, 2 On), whether Faster Battle Step is on, and whether Multithreaded Collisions and Battle
// Hand-over are on (nullopt: the row hidden or greyed out, the plugin's bit left alone; tw_unit_shadows' calls pass
// none: Off, the plugin's default and nullopt), and whether the sun shadow maps are steady ones now (Steady Shadow Maps on
// and the rays not shadowing the sun). The callbacks are registered while any row is wanted and offered.
inline void Update(uint32_t rows_wanted, bool battle_core, bool render_core, uint32_t effects_stop = 0,
                   bool battle_step = BATTLE_STEP_DEFAULT, std::optional<bool> contact_split = std::nullopt,
                   std::optional<bool> hand_over = std::nullopt, bool steady_shadows = false) {
  using internal::block;
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  // A present still running while the add-on detaches: Uninstall came first (DETACHED), nothing is registered again.
  if (internal::found.load(std::memory_order_relaxed) != Found::READY) return;
  // Only the row's own bit changes (the plugin's other parts keep theirs): at the first present after READY and after
  // every change of the row, a preset slot's load included. The plugin applies it at its next battle step or watchdog
  // tick.
  // The line is logged while the plugin offers the bit's row (`row`).
  const auto write_core_bit = [&](uint32_t bit, bool on, plugin::Row row, const char* name) {
    if (on) {
      block->core_wanted.fetch_or(bit, std::memory_order_relaxed);
    } else {
      block->core_wanted.fetch_and(~bit, std::memory_order_relaxed);
    }
    if ((RowsOffered() & plugin::RowBit(row)) != 0) {
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: {} {}", name, (on ? "on" : "off")));
    }
  };
  if (BlockV2() && internal::battle_core_written != battle_core) {
    write_core_bit(plugin::CORE_BATTLE, battle_core, plugin::ROW_CPU_PLACEMENT, "Keep Battle Core Free");
    internal::battle_core_written = battle_core;
  }
  // The render row's first present writes only a row off its default: at its default the bit stays the plugin's (its
  // own RenderCore=1 included) until the row changes. With RenderCore=0 (OFF_INI: off for the process) nothing is
  // written. A saved Off is off its default, so it clears the bit over the plugin's RenderCore=1.
  if (BlockV2() && internal::render_core_written != render_core) {
    const bool off_in_ini =
        ((RenderCoreStatus() >> plugin::CORE_STATE_SHIFT) & plugin::CORE_FIELD_MASK) == plugin::CORE_OFF_INI;
    if (!off_in_ini && (internal::render_core_written.has_value() || render_core != RENDER_CORE_DEFAULT)) {
      write_core_bit(plugin::CORE_RENDER, render_core, plugin::ROW_CPU_PLACEMENT, "Keep Render Core Free");
    }
    internal::render_core_written = render_core;
  }
  // Effects on All Cores: only bits 4-5 change, each stop change one fetch_and or fetch_or, so the walk hook never reads
  // a stop between the old and the new one (src: PK9 7.5's six transitions; the clear first for a pair the add-on never
  // writes, CORE_EFFECTS_AUTO alone, which reads as Off). From the first present on the add-on owns the bits, Off
  // included (7.5: the plugin's EffectsMode key holds only until then; it is the way in for an A/B without the add-on).
  if (const uint32_t stop = std::min(effects_stop, 2u); BlockV2() && internal::effects_written != stop) {
    // Per stop (plugin_block.h): Off neither bit, Automatic both, On CORE_EFFECTS alone.
    constexpr std::array<uint32_t, 3> STOP_BITS = {0u, plugin::CORE_EFFECTS | plugin::CORE_EFFECTS_AUTO,
                                                   plugin::CORE_EFFECTS};
    constexpr std::array<const char*, 3> STOP_NAMES = {"Off", "Automatic", "On"};
    const uint32_t target = STOP_BITS[stop];
    const uint32_t bits_now =
        block->core_wanted.load(std::memory_order_relaxed) & (plugin::CORE_EFFECTS | plugin::CORE_EFFECTS_AUTO);
    if ((bits_now & ~target) != 0) {
      block->core_wanted.fetch_and(~(bits_now & ~target), std::memory_order_relaxed);
    }
    if ((target & ~bits_now) != 0) {
      block->core_wanted.fetch_or(target & ~bits_now, std::memory_order_relaxed);
    }
    // While the hook can act on the bits: its row offered and the loader's slot OK.
    if ((RowsOffered() & plugin::RowBit(plugin::ROW_PARALLEL_EFFECTS)) != 0 && EffectsSlotOk()) {
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: Effects on All Cores {}", STOP_NAMES[stop]));
    }
    internal::effects_written = stop;
  }
  // Faster Battle Step: from the first present on the add-on owns CORE_STEP, Off included, as Effects on All Cores owns
  // its bits (src: PK9 7.5 via rp94_ MUST-1; ours for this bit, the PK8 design names no other rule: its BattleStep key
  // 1 is the way in for a start without the add-on, and 0 leaves the site out for the process, lane OFF_INI). The
  // plugin reads the bit at the hook's next call.
  if (BlockV2() && internal::battle_step_written != battle_step) {
    write_core_bit(plugin::CORE_STEP, battle_step, plugin::ROW_BATTLE_STEP, "Faster Battle Step");
    internal::battle_step_written = battle_step;
  }
  // Multithreaded Collisions: CORE_SPLIT is written only while the row shows (src: PK2P P1a via rp1a_ S1, a hidden row
  // writes no bit; deviation: from W-A3's form above, which writes its hidden default, because the batch's arms set
  // ContactSplit=1 / 0 in the plugin's ini with the add-on loaded, and a hidden Off would clear their bit). Then, as
  // PK8 Stage B 3.7 has it, fetch_or / fetch_and while the plugin offers ROW_CONTACT_SPLIT (a site left out or changed:
  // nothing to switch). The plugin reads the bit at the hook's next call.
  if (contact_split.has_value() && BlockV2() && (RowsOffered() & plugin::RowBit(plugin::ROW_CONTACT_SPLIT)) != 0
      && internal::contact_split_written != contact_split) {
    write_core_bit(plugin::CORE_SPLIT, *contact_split, plugin::ROW_CONTACT_SPLIT, "Multithreaded Collisions");
    internal::contact_split_written = contact_split;
  }
  // Battle Hand-over the same way (src: p8.md 8.3, Multithreaded Collisions' form). While HAND_OVER_ROW_MEASURED is
  // true, the add-on owns CORE_HAND_OVER_POINT from its first present (hand_over_written starts at nullopt, so that
  // present writes the row's value). Only the plugin's HandOver=0 keeps it from writing: the row is then not offered.
  // A bench Off arm must use HandOver=0; HandOver=1 or no key is overwritten by the row. The point's stub and the
  // model update's hook read the bit at their next call.
  if (hand_over.has_value() && BlockV2() && (RowsOffered() & plugin::RowBit(plugin::ROW_HAND_OVER)) != 0
      && internal::hand_over_written != hand_over) {
    write_core_bit(plugin::CORE_HAND_OVER_POINT, *hand_over, plugin::ROW_HAND_OVER, "Battle Hand-over");
    internal::hand_over_written = hand_over;
  }
  // Steady Shadow Maps: the add-on owns the bit while the plugin offers the row (a row that is out writes no bit, as
  // Battle Hand-over's); its hooks read it at every map.
  if (BlockV2() && (RowsOffered() & plugin::RowBit(plugin::ROW_STEADY_SHADOWS)) != 0
      && internal::steady_shadows_written != steady_shadows) {
    write_core_bit(plugin::CORE_STEADY_SHADOWS, steady_shadows, plugin::ROW_STEADY_SHADOWS, "Steady Shadow Maps");
    internal::steady_shadows_written = steady_shadows;
  }
  if (internal::callback_failed.load(std::memory_order_relaxed) && !internal::callback_failure_logged) {
    internal::callback_failure_logged = true;
    renodx::utils::log::e(
        "[Total War] 64-bit Attila: an engine plugin callback failed (its work skipped for that call)");
  }
  // Batched Unit Capture's flush as the presents so far left it (a registration below shows at the next present), once
  // per change: offered, registered, and UnitFlushRunsHere as the batch decision reads it (the port's present runs on
  // its draw thread).
  const bool flush_offered = UnitFlushOffered();
  const bool flush_registered = (internal::wanted & plugin::RowBit(plugin::ROW_BONE_FLUSH)) != 0;
  const bool flush_here = UnitFlushRunsHere();
  if (const uint32_t flush_state = (flush_offered ? 1u : 0u) | (flush_registered ? 2u : 0u) | (flush_here ? 4u : 0u);
      internal::unit_flush_logged != flush_state) {
    internal::unit_flush_logged = flush_state;
    renodx::utils::log::i(std::format(
        "[Total War] 64-bit Attila: unit flush offered {:d}, registered {:d}, on the draw thread {:d}", flush_offered,
        flush_registered, flush_here));
  }
  // The camera cut's row is wanted wherever the plugin offers it (its CameraCut key): its reader is always there.
  const uint32_t rows =
      (rows_wanted | internal::test_wanted | plugin::RowBit(plugin::ROW_CAMERA_CUT)) & RowsOffered();
  if (rows == internal::wanted) return;
  if (rows == 0) {
    internal::Unregister();
    return;
  }
  if (!internal::registered) {
    if (internal::lost) return;
    // The plugin may call in while the add-on is asked to unload: a load reference of its own until the drain.
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&internal::CALLBACKS),
                            &internal::module_reference)) {
      internal::lost = true;
      renodx::utils::log::e("[Total War] 64-bit Attila: no module reference for the engine plugin's callbacks (",
                            GetLastError(), ")");
      return;
    }
    // A new epoch for each registration, seeded from the clock: an add-on loaded again at the same address starts
    // elsewhere.
    const uint32_t last_epoch = internal::epoch.load(std::memory_order_relaxed);
    internal::epoch.store((last_epoch == 0 ? (GetTickCount() | 1u) : last_epoch + 1), std::memory_order_relaxed);
    const internal::plugin::Callbacks* expected = nullptr;
    if (!block->callbacks.compare_exchange_strong(expected, &internal::CALLBACKS)) {
      FreeLibrary(std::exchange(internal::module_reference, nullptr));
      internal::lost = true;
      renodx::utils::log::w(
          "[Total War] 64-bit Attila: another add-on holds the engine plugin's callbacks: left to it");
      return;
    }
    internal::registered = true;
    if (!std::exchange(internal::registered_logged, true)) {
      renodx::utils::log::i(
          std::format("[Total War] 64-bit Attila: engine plugin callbacks registered (rows wanted {:#x})", rows));
    }
  }
  internal::registered_rows.store(rows, std::memory_order_relaxed);
  block->hooks_wanted.store(rows);
  internal::wanted = rows;
}

// Every present with Result() READY until it returns true (the loader's drawing thread, before the values' Update):
// each Tweak of `options` gets the value the plugin checked, matched by name (whichever side is newer). Live: the game's
// own value; restart-only: an add-on cell holding the game's default (the restart mirror's). Another verdict, another
// type than the add-on writes, a range this add-on does not know, or a name the plugin does not list: no value, and then
// none for its whole option (its row hides). False while the plugin's check is pending; true without values on a v1 block or with Tweaks=0.
inline bool FindTweaks(std::span<tw::engine_tweaks::Option* const> options) {
  using internal::block;
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::READY) return false;
  const uint32_t status = (BlockV2() ? block->tweaks_status.load(std::memory_order_acquire) : plugin::TWEAKS_NONE);
  if (status == plugin::TWEAKS_PENDING) return false;
  const std::span<const plugin::TweakSlot> slots(block->tweaks, (status == plugin::TWEAKS_READY ? block->tweak_count : 0u));
  internal::restart_values.assign(slots.size(), {});
  std::string refused;
  for (tw::engine_tweaks::Option* option : options) {
    for (tw::engine_tweaks::Tweak& tweak : option->tweaks) {
      tweak.value = nullptr;
      const auto slot = std::ranges::find_if(slots, [&tweak](const plugin::TweakSlot& candidate) {
        return candidate.name != nullptr && tweak.name == candidate.name;
      });
      if (slot == slots.end() || slot->verdict == plugin::VERDICT_ABSENT) continue;
      // engine_tweaks writes a flag's byte, an int32 or a float.
      bool same_type = (slot->type == plugin::TWEAK_FLOAT);
      if (tweak.flag) {
        same_type = (slot->type == plugin::TWEAK_BOOL);
      } else if (tweak.integer) {
        same_type = (slot->type == plugin::TWEAK_INT || slot->type == plugin::TWEAK_UINT);
      }
      auto entry = plugin::TWEAKS.end();
      if (slot->restart_only != 0) {
        entry = std::ranges::find_if(plugin::TWEAKS, [&tweak](const plugin::TweakEntry& known) {
          return known.restart_only && tweak.name == known.name;
        });
      }
      // A restart-only value also needs this add-on's range for it, of the slot's type (the mirror clamps by it).
      if (slot->verdict != plugin::VERDICT_OK || !same_type
          || (slot->restart_only != 0 && (entry == plugin::TWEAKS.end() || entry->type != slot->type))) {
        refused += std::format("{}{}", (refused.empty() ? "" : ", "), tweak.name);
        continue;
      }
      if (slot->restart_only == 0) {
        tweak.value = reinterpret_cast<void*>(static_cast<uintptr_t>(slot->value_address));
        continue;
      }
      internal::RestartValue& restart = internal::restart_values[static_cast<size_t>(slot - slots.begin())];
      restart = {.bits = slot->default_bits, .slot = &*slot, .entry = &*entry};
      tweak.value = &restart.bits;
    }
    // An option missing a value gets none (its row hides): nothing applied part-way while the player cannot see it. Its
    // restart cells go too, so the mirror neither writes their default over a saved key nor raises a note for them.
    if (std::ranges::any_of(option->tweaks, [](const tw::engine_tweaks::Tweak& tweak) { return tweak.value == nullptr; })) {
      for (tw::engine_tweaks::Tweak& tweak : option->tweaks) {
        const auto cell = std::ranges::find(internal::restart_values, tweak.value,
                                            [](internal::RestartValue& restart) -> void* { return &restart.bits; });
        if (cell != internal::restart_values.end()) {
          *cell = {};
        }
        tweak.value = nullptr;
      }
    }
  }
  internal::tweaks_refused.store(!refused.empty(), std::memory_order_relaxed);
  internal::tweaks_found.store(true, std::memory_order_release);
  // The log's side of the "could not turn on every engine option" note.
  if (BlockV2() && OptionsRefused()) {
    renodx::utils::log::w(std::format("[Total War] 64-bit Attila: engine options not turned on: rows {:#x}{}{}",
                                      RowsTried() & internal::KNOWN_ROWS & ~RowsOffered(),
                                      (refused.empty() ? "" : ", values "), refused));
  }
  return true;
}

// Whether a Tweak's value is one of FindTweaks' cells (a restart-only value's, in this image's memory), not the game's own.
inline bool IsRestartCell(const void* value) {
  const std::unique_lock lock(internal::mutex);
  return std::ranges::any_of(internal::restart_values, [value](const internal::RestartValue& restart) { return value == &restart.bits; });
}

// Every present with Result() READY on a v2 block, after the values' Update (the loader's drawing thread): the next
// start's restart-only values, Loader Frame Cap (`sol_frame_cap`), Shadow Map Size (`shadow_map_size`, with what its
// Automatic goes by, `steady_shadows`: Steady Shadow Maps on and the rays not shadowing the sun) and Faster Game
// CPU Code (`faster_game_code`; these two while their row is offered: a hidden row's saved key stays) into ReShade.ini
// [Attila64Plugin.Values], which the plugin reads at its init. A value is clamped to its slider's range first
// (tweaks.h's, as the plugin checks: a hand-edited ReShade.ini may hold any slider value). Each key is read once, then
// written only when it differs, with one log line per write (ReShade saves the file about 1 s later, at a present).
// Pending: a value whose next start differs from this start's
// (the bits it applied, else the default; a key it refused or did not apply: always), and each of the three rows against
// the key this start read.
inline void MirrorRestartValues(bool sol_frame_cap, int shadow_map_size, bool steady_shadows, bool faster_game_code) {
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::READY || !BlockV2()) return;
  bool pending = false;
  // The cells of this READY's find only: Uninstall keeps the last ones (the add-on's detach still looks its Tweaks' cells
  // up in them after it: IsRestartCell), so before the next find they are not walked.
  const bool values_found = internal::tweaks_found.load(std::memory_order_relaxed);
  for (internal::RestartValue& restart : internal::restart_values) {
    if (!values_found || restart.slot == nullptr) continue;
    const uint32_t low = restart.entry->low_bits;
    const uint32_t high = restart.entry->high_bits;
    uint32_t bits = restart.bits;
    switch (restart.entry->type) {
      case plugin::TWEAK_FLOAT:
        // A NaN to the low end.
        if (!(std::bit_cast<float>(bits) >= std::bit_cast<float>(low))) {
          bits = low;
        } else if (std::bit_cast<float>(bits) > std::bit_cast<float>(high)) {
          bits = high;
        }
        break;
      case plugin::TWEAK_INT:
        bits = static_cast<uint32_t>(
            std::clamp(static_cast<int32_t>(bits), static_cast<int32_t>(low), static_cast<int32_t>(high)));
        break;
      default:
        bits = std::clamp(bits, low, high);
        break;
    }
    if (!std::exchange(restart.ini_read, true)) {
      restart.mirrored = restart.slot->default_bits;
      std::array<char, 16> text = {};
      size_t size = text.size();
      if (reshade::get_config_value(nullptr, internal::VALUES_SECTION.data(), restart.slot->name, text.data(), &size)) {
        // The plugin reads exactly 8 hex digits.
        uint32_t parsed = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + 8, parsed, 16);
        const bool eight_hex_digits = (size == 9 && error == std::errc() && end == text.data() + 8);
        restart.mirrored = (eight_hex_digits ? std::optional<uint32_t>(parsed) : std::nullopt);
      }
    }
    const uint32_t this_start =
        (restart.slot->restart_state == plugin::RESTART_APPLIED ? restart.slot->written_bits : restart.slot->default_bits);
    if (restart.mirrored != bits) {
      reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), restart.slot->name,
                                std::format("{:08x}", bits).c_str());
      restart.mirrored = bits;
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                        restart.slot->name, bits, this_start));
    }
    pending = pending || bits != this_start || restart.slot->restart_state == plugin::RESTART_OUT_OF_RANGE
              || restart.slot->restart_state == plugin::RESTART_NOT_DX11;
  }
  internal::values_pending.store(pending, std::memory_order_relaxed);
  if (!internal::sol_frame_cap_mirrored.has_value()) {
    // Absent: off, as the plugin reads it.
    const internal::ValuesKey key = internal::ReadValuesKey(internal::SOL_FRAME_CAP_KEY.data(), 0);
    internal::sol_frame_cap_mirrored = key.mirrored;
    if (!internal::sol_frame_cap_at_start.has_value()) {
      internal::sol_frame_cap_at_start = (key.plugin_read == 1);
    }
  }
  const bool cap_at_start = *internal::sol_frame_cap_at_start;
  if (const int key = (sol_frame_cap ? 1 : 0); internal::sol_frame_cap_mirrored != key) {
    reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), internal::SOL_FRAME_CAP_KEY.data(), key);
    internal::sol_frame_cap_mirrored = key;
    renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                      internal::SOL_FRAME_CAP_KEY.data(), key, (cap_at_start ? 1 : 0)));
  }
  internal::sol_frame_cap_pending.store(sol_frame_cap != cap_at_start, std::memory_order_relaxed);
  bool shadow_pending = false;
  if ((RowsOffered() & plugin::RowBit(plugin::ROW_SHADOW_MAP)) != 0) {
    if (!internal::shadow_map_size_mirrored.has_value()) {
      const internal::ValuesKey key =
          internal::ReadValuesKey(internal::SHADOW_MAP_SIZE_KEY.data(), plugin::SHADOW_MAP_SIZE_AUTOMATIC);
      internal::shadow_map_size_mirrored = key.mirrored;
      if (!internal::shadow_map_size_at_start.has_value()) {
        if (key.plugin_read == plugin::SHADOW_MAP_SIZE_AUTOMATIC) {
          internal::shadow_map_size_at_start =
              (((internal::block->notices.load(std::memory_order_relaxed) & plugin::NOTICE_STEADY_MAP_SIZE) != 0) ? 1 : 0);
        } else {
          internal::shadow_map_size_at_start =
              ((key.plugin_read > 0 && key.plugin_read <= plugin::SHADOW_MAP_SIZE_STEPS) ? key.plugin_read : 0);
        }
      }
    }
    if (!std::exchange(internal::steady_shadow_maps_read, true)) {
      // No plain number, so the first present writes the key also where it is absent (the plugin's first-start rule ends).
      internal::steady_shadow_maps_mirrored = internal::ReadValuesKey(internal::STEADY_SHADOW_MAPS_KEY.data(), -1).mirrored;
    }
    const bool steady = steady_shadows && (RowsOffered() & plugin::RowBit(plugin::ROW_STEADY_SHADOWS)) != 0;
    if (const int key = (steady ? 1 : 0); internal::steady_shadow_maps_mirrored != key) {
      reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), internal::STEADY_SHADOW_MAPS_KEY.data(), key);
      internal::steady_shadow_maps_mirrored = key;
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start",
                                        internal::STEADY_SHADOW_MAPS_KEY.data(), key));
    }
    // This start's sizes: the key's, unless the plugin wrote nothing off DX11.
    const int size_at_start = (internal::StartNotDx11() ? 0 : *internal::shadow_map_size_at_start);
    const int size = std::clamp(shadow_map_size, plugin::SHADOW_MAP_SIZE_AUTOMATIC, plugin::SHADOW_MAP_SIZE_GAME);
    if (internal::shadow_map_size_mirrored != size) {
      reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), internal::SHADOW_MAP_SIZE_KEY.data(), size);
      internal::shadow_map_size_mirrored = size;
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                        internal::SHADOW_MAP_SIZE_KEY.data(), size, size_at_start));
    }
    // Automatic asks for a restart only for a bigger map: one that this start made too big loses nothing.
    if (size == plugin::SHADOW_MAP_SIZE_AUTOMATIC) {
      shadow_pending = steady && size_at_start == 0 && !internal::StartNotDx11();
    } else {
      shadow_pending = (((size == plugin::SHADOW_MAP_SIZE_GAME) ? 0 : size) != size_at_start);
    }
  }
  internal::shadow_map_size_pending.store(shadow_pending, std::memory_order_relaxed);
  bool code_pending = false;
  if ((RowsOffered() & plugin::RowBit(plugin::ROW_GAME_CODE)) != 0) {
    if (!std::exchange(internal::game_code_read, true)) {
      const internal::ValuesKey key =
          internal::ReadValuesKey(internal::FASTER_GAME_CODE_KEY.data(), plugin::FASTER_GAME_CODE_DEFAULT);
      internal::game_code_mirrored = key.mirrored;
      if (!internal::game_code_at_start.has_value()) {
        internal::game_code_at_start = (key.plugin_read != 0);
      }
    }
    const bool code_at_start = *internal::game_code_at_start;
    if (const int key = (faster_game_code ? 1 : 0); internal::game_code_mirrored != key) {
      reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), internal::FASTER_GAME_CODE_KEY.data(), key);
      internal::game_code_mirrored = key;
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                        internal::FASTER_GAME_CODE_KEY.data(), key, (code_at_start ? 1 : 0)));
    }
    code_pending = (faster_game_code != code_at_start);
  }
  internal::game_code_pending.store(code_pending, std::memory_order_relaxed);
}

// Every present with Result() READY on a v2 block, beside MirrorRestartValues: Two Shadow Cascades Under Rays for the
// next start into ReShade.ini [Attila64Plugin.Values] ShadowCascades, which the plugin reads at its init. 1 only while
// the plugin offers the shadow map row and `two_cascades` (the row on and the rays' shadows on) holds; 0 at once when
// that ends, so a start without the rays' shadows gets the game's cascades back. Read once (as Faster Game CPU Code's
// key above: text that is no plain decimal number stays unmirrored and is written back as 0 / 1), then written only
// when it differs, with one log line per write (its "this start" is 0 when the plugin wrote nothing off DX11).
// ours: 0 also while the plugin does not offer the row (ShadowMapSize leaves its key alone then), because the key
// depends on the rays, not only on the row: a stale 1 would give the next start that offers the row 2 cascades
// without them.
inline void MirrorShadowCascades(bool two_cascades) {
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::READY || !BlockV2()) return;
  if (!internal::shadow_cascades_mirrored.has_value()) {
    const internal::ValuesKey key = internal::ReadValuesKey(internal::SHADOW_CASCADES_KEY.data(), 0);
    internal::shadow_cascades_mirrored = key.mirrored;
    if (!internal::shadow_cascades_at_start.has_value()) {
      internal::shadow_cascades_at_start = (key.plugin_read == 1);
    }
  }
  const bool offered = (RowsOffered() & plugin::RowBit(plugin::ROW_SHADOW_MAP)) != 0;
  const int key = ((two_cascades && offered) ? 1 : 0);
  const int key_at_start = ((*internal::shadow_cascades_at_start && !internal::StartNotDx11()) ? 1 : 0);
  if (internal::shadow_cascades_mirrored != key) {
    reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), internal::SHADOW_CASCADES_KEY.data(), key);
    internal::shadow_cascades_mirrored = key;
    renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                      internal::SHADOW_CASCADES_KEY.data(), key, key_at_start));
  }
  internal::shadow_cascades_pending.store(offered && key != key_at_start, std::memory_order_relaxed);
}

// Every present with Result() READY on a v2 block, beside MirrorRestartValues: the animation cache's page count for
// the next start (`pages`: 0 = the game's own count) into ReShade.ini [Attila64Plugin.Values] AnimationPages, which the
// plugin reads at its init. Only while the plugin offers the row (a row that is not offered leaves its key alone, as
// Shadow Map Size's). Read once (as Faster Game CPU Code's key: text that is no plain decimal number stays unmirrored
// and is written back as the row's count), then written only when it differs, with one log line per write. Pending:
// the row's count against this start's (the key as the plugin read it when in its range, else 0; 0 when the plugin
// wrote nothing off DX11).
inline void MirrorAnimationPages(int pages) {
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::READY || !BlockV2()) return;
  bool pending = false;
  if ((RowsOffered() & plugin::RowBit(plugin::ROW_ANIM_PAGES)) != 0) {
    if (!std::exchange(internal::animation_pages_read, true)) {
      const internal::ValuesKey key = internal::ReadValuesKey(internal::ANIMATION_PAGES_KEY.data(), 0);
      internal::animation_pages_mirrored = key.mirrored;
      if (!internal::animation_pages_at_start.has_value()) {
        internal::animation_pages_at_start =
            ((key.plugin_read >= plugin::ANIMATION_PAGES_MIN && key.plugin_read <= plugin::ANIMATION_PAGES_MAX)
                 ? key.plugin_read
                 : 0);
      }
    }
    const int pages_at_start = (internal::StartNotDx11() ? 0 : *internal::animation_pages_at_start);
    if (internal::animation_pages_mirrored != pages) {
      reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), internal::ANIMATION_PAGES_KEY.data(), pages);
      internal::animation_pages_mirrored = pages;
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                        internal::ANIMATION_PAGES_KEY.data(), pages, pages_at_start));
    }
    pending = (pages != pages_at_start);
  }
  internal::animation_pages_pending.store(pending, std::memory_order_relaxed);
}

// Every present with Result() READY on a v2 block, beside MirrorRestartValues: a restart-only on / off row (Skip Sprite
// Shadow Builds, Parallel Node Clears, Soldier Pack on Several Cores, Pack Only Drawn Soldiers, Skip Mouse Picking Lists,
// List Warm, Soldier Runs, Sound Guard, Collision
// Prefetch, Faster New Particles, Effects by Kind, Cached Particle Count, Faster Unit Data Copy, and the game code row's AVX2 Game Code, Faster Line Of Sight, AVX-512 Game Code, Faster Engine Fix
// Conversions, Faster Fatigue Lookups, Faster Soldier Pool, Faster Scenery Pool, Faster Vegetation Pool, Faster
// Detail Pool, Faster Scenery List Sort, Faster Square Roots, Fewer Draw List Writes and Faster Billboard Count) for the
// next start into its ReShade.ini [Attila64Plugin.Values] key, which the plugin reads at its init. Only while the plugin
// offers the row (a row that is not offered leaves its key alone, as Faster Game CPU Code's). Read once (text that is no
// plain decimal number stays unmirrored and is written back as 0 / 1), then written only when it differs, with one log
// line per write. Pending: the row against the key this start read. The plugin reads these keys on every route, so no
// DX11 exception.
inline void MirrorSwitch(RestartSwitch restart_switch, bool on) {
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::READY || !BlockV2()) return;
  const internal::SwitchKey& entry = internal::SWITCH_KEYS[static_cast<size_t>(restart_switch)];
  internal::SwitchState& state = internal::switch_states[static_cast<size_t>(restart_switch)];
  bool pending = false;
  if ((RowsOffered() & plugin::RowBit(entry.row)) != 0) {
    if (!std::exchange(state.read, true)) {
      const internal::ValuesKey key = internal::ReadValuesKey(entry.name, entry.absent);
      state.mirrored = key.mirrored;
      if (!state.at_start.has_value()) {
        state.at_start = (entry.on_only_at_one ? (key.plugin_read == 1) : (key.plugin_read != 0));
      }
    }
    const bool on_at_start = *state.at_start;
    if (const int key = (on ? 1 : 0); state.mirrored != key) {
      reshade::set_config_value(nullptr, internal::VALUES_SECTION.data(), entry.name, key);
      state.mirrored = key;
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine value {}: {:#x} at the next start (this start: {:#x})",
                                        entry.name, key, (on_at_start ? 1 : 0)));
    }
    pending = (on != on_at_start);
  }
  state.pending.store(pending, std::memory_order_relaxed);
}

// Every present with Result() READY on a v2 block (the loader's drawing thread): the scale rows' multipliers for the
// plugin's hooks (attila64_plugin::Scale), the changed ones stored, then scales_active: a scale's bit while it is not
// neutral and its row is offered (a clear bit: the hook leaves the game's call as it is). One log line when the bits
// change, one when the plugin raises a new notice (sticky bits), and one per add-on load for each engine lane
// that reads ENGINE_OTHER_MOD. The scales stay at the add-on's detach.
inline void PublishScales(const std::array<float, internal::plugin::SCALE_COUNT>& scales) {
  using internal::block;
  namespace plugin = internal::plugin;
  const std::unique_lock lock(internal::mutex);
  if (internal::found.load(std::memory_order_relaxed) != Found::READY || !BlockV2()) return;
  uint32_t rows_scales = 0;
  for (const auto& [row, bits] : plugin::ROW_SCALES) {
    if ((RowsOffered() & plugin::RowBit(row)) != 0) {
      rows_scales |= bits;
    }
  }
  // No row of its own (Block::ground_status, from version 6 on).
  if (block->version >= 6 && block->ground_status.load(std::memory_order_acquire) == plugin::GROUND_READY) {
    rows_scales |= 1u << plugin::SCALE_GROUND_TILES;
  }
  uint32_t active = 0;
  for (uint32_t index = 0; index < plugin::SCALE_COUNT; ++index) {
    // Small Soldiers as Sprites: a distance scale that is not finite and above 0 cannot move a soldier (the plugin's
    // handler and the 32-bit hook act only above 0; +inf keeps the game's distance), so it is sent as its neutral 0
    // with its bit clear: no handler call per soldier.
    const bool sprite_off = (index == plugin::SCALE_SPRITE_DISTANCE
                             && !(scales[index] > 0.f && scales[index] <= std::numeric_limits<float>::max()));
    const float scale = (sprite_off ? 0.f : scales[index]);
    if (block->scales[index].load(std::memory_order_relaxed) != scale) {
      block->scales[index].store(scale, std::memory_order_relaxed);
    }
    // Exact: the sliders' defaults give the neutral bits (1x, 1 / 1^2); a NaN counts as active.
    if (scale != plugin::NEUTRAL_SCALES[index]) {
      active |= 1u << index;
    }
  }
  active &= rows_scales;
  if (const uint32_t before = block->scales_active.load(std::memory_order_relaxed); before != active) {
    block->scales_active.store(active, std::memory_order_relaxed);
    // The soldiers' reach comes and goes with the ray scene's room in a battle: no line for it alone.
    if (((before ^ active) & ~(1u << plugin::SCALE_SOLDIER_REACH)) != 0) {
      renodx::utils::log::i(std::format("[Total War] 64-bit Attila: engine scales active {:#x}", active));
    }
  }
  if (const uint32_t notices = block->notices.load(std::memory_order_relaxed);
      (notices & ~internal::notices_logged) != 0) {
    internal::notices_logged = notices;
    renodx::utils::log::i(std::format(
        "[Total War] 64-bit Attila: engine plugin notices {:#x} (soldiers did not fit the animation textures: {}, model table full: {}), Automatic shadow map 4096: {}", notices,
        ((notices & plugin::NOTICE_REST_PACK) != 0 ? "yes" : "no"),
        ((notices & plugin::NOTICE_MODEL_TABLE_FULL) != 0 ? "yes" : "no"),
        ((notices & plugin::NOTICE_STEADY_MAP_SIZE) != 0 ? "yes" : "no")));
  }
  // A lane carries no address: the loader's log has the changed places.
  for (const auto& [shift, line] : {
           std::pair{plugin::ENGINE_STEP_SHIFT,
                     "[Total War] 64-bit Attila: Faster Battle Step cannot run: another mod changed the game code it "
                     "needs (an Engine Performance Fix update?); attila64_log.txt in the game folder says where."},
           std::pair{plugin::ENGINE_SPLIT_SHIFT,
                     "[Total War] 64-bit Attila: Multithreaded Collisions cannot run: another mod changed the game "
                     "code it needs (an Engine Performance Fix update?); attila64_log.txt in the game folder says "
                     "where."},
       }) {
    if ((internal::other_mod_logged & (1u << shift)) == 0 && EngineLaneState(shift) == plugin::ENGINE_OTHER_MOD) {
      internal::other_mod_logged |= 1u << shift;
      renodx::utils::log::i(line);
    }
  }
}

// Addon attach: the lookup runs again (an add-on kept loaded across a detach).
inline void Install() {
  const std::unique_lock lock(internal::mutex);
  internal::found.store(Found::PENDING, std::memory_order_relaxed);
}

// Addon detach (ReShade's unload at the last device's release, threads alive; our DllMain does not detach at process
// exit). Waits for a present inside Update; a present after it finds DETACHED: no lookup, nothing registered.
inline void Uninstall() {
  const std::unique_lock lock(internal::mutex);
  internal::Unregister();
  // Soldiers Out of View and the ground's tiles end with the rays; the other scales stay (PublishScales).
  if (internal::found.load(std::memory_order_relaxed) == Found::READY && BlockV2()) {
    internal::block->scales_active.fetch_and(~((1u << internal::plugin::SCALE_SOLDIER_REACH) | (1u << internal::plugin::SCALE_GROUND_TILES)),
                                             std::memory_order_relaxed);
  }
  // The block stays: the plugin is pinned, and a reader that saw READY (a row's visibility, a note) may still read it.
  internal::found.store(Found::DETACHED, std::memory_order_relaxed);
  internal::test_wanted = 0;
  internal::lost = false;
  internal::registered_logged = false;
  internal::battle_core_written.reset();
  internal::render_core_written.reset();
  internal::effects_written.reset();
  internal::battle_step_written.reset();
  internal::steady_shadows_written.reset();
  internal::contact_split_written.reset();
  internal::hand_over_written.reset();
  internal::callback_failed = false;
  internal::callback_failure_logged = false;
  internal::unit_flush_logged.reset();
  // The next READY finds the values again (a kept image's Tweaks too) and reads the keys again; this start's frame cap,
  // shadow map, game code, animation pages and on / off switch keys stay.
  internal::tweaks_found = false;
  internal::tweaks_refused = false;
  internal::values_pending = false;
  internal::sol_frame_cap_mirrored.reset();
  internal::sol_frame_cap_pending = false;
  internal::shadow_map_size_mirrored.reset();
  internal::steady_shadow_maps_read = false;
  internal::shadow_map_size_pending = false;
  internal::shadow_cascades_mirrored.reset();
  internal::shadow_cascades_pending = false;
  internal::game_code_read = false;
  internal::game_code_mirrored.reset();
  internal::game_code_pending = false;
  internal::animation_pages_read = false;
  internal::animation_pages_mirrored.reset();
  internal::animation_pages_pending = false;
  for (internal::SwitchState& state : internal::switch_states) {
    state.read = false;
    state.mirrored.reset();
    state.pending = false;
  }
  internal::notices_logged = 0;
}

}  // namespace twattila::attila64_plugin_link
