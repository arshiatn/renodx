/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>
#include <type_traits>
#include <utility>

#include "soldier_key.h"

// The block the 64-bit Attila plugin (renodx_attila64.dll, a loader plugin that hooks game code) shares with the
// Attila add-on in the same process: what the plugin applied, which hooks the add-on wants, and the add-on's callbacks.
// The add-on finds it with GetModuleHandleW(MODULE_NAME) + GetProcAddress(BLOCK_EXPORT). Append-only like dlaa_bridge.h:
// new fields at the end with VERSION + 1, never reordered or reused; Callbacks the same. The v1 plugin reads neither
// Callbacks::version nor bytes (one layout); a later plugin will call a member added after v1 only when the add-on's
// `bytes` covers it. Layout version 1 (the first 40 bytes) is frozen (2026-11-25), version 2 too (2026-11-27): later
// changes append Row values, core_wanted bits and the default constant only; a field that fits nowhere in v2 needs v3.
// The add-on reads a v2 field only when `version >= 2 && bytes >= BlockBytes(2)`. Version 3 (2026-12-17) appends
// Callbacks::light_row, version 4 (2026-12-20) Callbacks::soldier_moves, version 5 (2026-12-22) Callbacks::camera_cut;
// the block's own layout is v2's.
//
// The add-on's side of the callback protocol (the plugin's side is hooks.hpp's CallbackScope):
// - Register: take a load reference on the add-on's own module, compare_exchange `callbacks` nullptr -> its Callbacks
//   (a lost exchange: another add-on has it; release the reference), then set the `hooks_wanted` bits.
// - Unregister: clear the `hooks_wanted` bits, `callbacks.store(nullptr)` (seq_cst), then seq_cst loads of
//   `calls_in_flight` until it is 0. The first 0 ends the wait: a hook that enters later still counts, but it loads
//   nullptr and calls nothing. Both operations must be seq_cst: a release store may pass the following load (on x86 a
//   plain mov), and a hook could then load the old pointer after the wait. Bound the wait (1 s, Sleep(0) / Sleep(1));
//   drained -> release the module reference; not drained -> keep it for the process. At process-exit detach
//   (lpReserved != nullptr) skip the wait and keep the reference.
// - Never unregister from inside a callback, or while holding a lock a callback takes: the wait would count the caller
//   itself and end only at its bound, not drained.
// - Every Callbacks member is non-null: the plugin calls them without a check.
// - Callbacks run on the game's threads, possibly several at once, with the Windows calling convention; they may nest
//   (the pack hook can run inside a measured pass's original). None runs while a game original runs inside its call.
// - pass_end runs only when `callbacks` holds the same pointer as at its pass_begin. A re-registration at the same
//   address (the same static Callbacks) looks the same, so pass_begin writes the add-on's registration epoch into
//   PassMeasure::reserved and the add-on ignores a pass_end whose epoch is not the current one.
//
// The rows without callbacks (the scale rows, the value rows and CPU_PLACEMENT) ignore `hooks_wanted`: their hooks read
// `scales_active` and `scales`, or `core_wanted`. The add-on leaves the scales as they are at its detach, as the 32-bit
// add-on keeps its engine values (values switched back and forth in a running battle crashed Warhammer III). The scales
// and `scales_active` are separate atomics read without a lock, the stated exception to one lock per logical state: the
// hooks run per call on the game's threads and may not lock. Each scale is its own value and the mask is derived from
// them; a hook that reads a new mask with an old scale applies the old scale for that one call, as a 32-bit slider
// change does.
namespace twattila::attila64_plugin {

inline constexpr uint32_t VERSION = 6;
inline constexpr uint32_t OLDEST_VERSION = 1;  // the oldest block the add-on reads

inline constexpr wchar_t MODULE_NAME[] = L"renodx_attila64.dll";
inline constexpr char BLOCK_EXPORT[] = "renodx_attila64_block";

enum Status : uint32_t {
  STATUS_LOADING,
  STATUS_READY,
  STATUS_OFF,          // the [Attila64Plugin] Enabled=0 kill switch
  STATUS_WRONG_GAME,   // another game build
  STATUS_WRONG_LOADER  // loader interface, game range or the plugin's file name not as written for
};

// One per feature; bit (1 << row) in rows_applied, rows_refused, rows_changed, rows_tried and hooks_wanted. Append only.
// Reserved, no value yet: Exit Job Drain (parked).
enum Row : uint32_t {
  ROW_BONE_FLUSH,      // before the game packs its animation textures: the add-on flushes its unit records
  ROW_PASS_DRAW,       // each scene node's draw into a view: the add-on may skip the game's shadow-map work
  ROW_CPU_PLACEMENT,   // the battle step's task: Keep Battle Core Free, with Keep Render Core Free as its second part
  ROW_UNIT_LOD,        // the unit LOD distances: Unit Detail and the animation, variety and footstep rows (scales 0-16)
  ROW_MODEL_DETAIL,    // Model Detail Distance (scale 17)
  ROW_SHADOW_MAP,      // Shadow Map Size and Two Shadow Cascades Under Rays: code patches at init, restart-only
  ROW_GRASS,           // Grass Detail Distance and Grass Density (scales 19-21), the other callers' LODs (24)
  ROW_GRASS_CELLS,     // the grass cell radius (scales 19 and 20)
  ROW_CAMPAIGN_TREES,  // Campaign Tree Detail Distance (scale 18)
  ROW_SPRITES,         // Small Soldiers as Sprites, Sprite Size and Dead Unit Detail (scales 22 and 23)
  ROW_GAME_CODE,       // Faster Game CPU Code: hand-made stubs for game code (game_code.hpp), restart-only
  ROW_PARALLEL_EFFECTS,  // Effects on All Cores: the walk over a scene node's effect types (core_wanted CORE_EFFECTS)
  ROW_BATTLE_STEP,     // Faster Battle Step: the battle step's pair resolver (core_wanted CORE_STEP, engine_status)
  ROW_CONTACT_SPLIT,   // Multithreaded Collisions: the battle step's contact pass (core_wanted CORE_SPLIT, engine_status)
  // No sprites queued for the game's shadow map while the add-on's Shadows Only skips the units' casters (scale 16 at 0
  // with its bit; needs ROW_UNIT_LOD); with INI_SPRITE_SHADOW_BUILD none built for it either. Restart-only.
  ROW_SPRITE_SHADOWS,
  // Soldier Part Detail Distance (scale 25): the model LOD pick of the models a soldier or character is
  // made of (also campaign characters, ship damage variants, cinematics and front-end models). Two check sites.
  ROW_SOLDIER_PARTS,
  // Battle Hand-over (Experimental): the tick function's and the model update's entry hooks and the two points inside
  // the frame's draw (core_wanted CORE_HAND_OVER_POINT, and CORE_HAND_OVER_POINT_2 for the second; engine_status).
  // Install key HandOver (no key: as 1, the first point on; 0: the row out).
  ROW_HAND_OVER,
  // The big battle fix: how many pages the game's animation cache has, a value in the game's data stored at init
  // (INI_ANIMATION_PAGES). One data site, restart-only.
  ROW_ANIM_PAGES,
  // Parallel Node Clears: the per-mesh clears of a big scene-node list on the plugin's pool and the main thread
  // (hooks.hpp NodeClearsEntry). Restart-only; the same data as the game's loop.
  ROW_NODE_CLEARS,
  // List Warm: the soldier instances prefetched in the game's parallel write task, before the drawing thread's draw
  // loop reads them (hooks.hpp ListWarmEntry), but while Soldier Runs marks them there. Restart-only; changes no data.
  ROW_LIST_WARM,
  // The sound guard: the game's gain-ramp mix is skipped for a voice whose buffer is null (sound_guard.hpp). Five
  // patch sites, restart-only; the same output for every mix with buffers. With another guard's bytes in the game
  // code it stands beside, its sites are only checked and the row counts as in.
  ROW_SOUND_GUARD,
  // Cached Particle Count: the effects node's visible particle sum once per node and generation instead of once per
  // view (hooks.hpp ParticleSumEntry). Three entry hooks, restart-only; the game's own number either way.
  ROW_PARTICLE_SUM,
  // Unit Copy: the soldier and rigid write tasks' copies into the drawing ring done by the plugin (hooks.hpp
  // CopyRecords). Restart-only; the same bytes.
  ROW_UNIT_COPY,
  // Light identity (d_r1942_1216 5.3 R4 item 4, K1): entry hooks at the lighting node's frame clear and its three point
  // light submits; while wanted, each submit's row and each frame clear go to the add-on's light_row (hooks.hpp
  // LightPlainEntry). Data, no player row; its install key is off by default (ROWS_OFF_BY_DEFAULT).
  ROW_LIGHT_ID,
  // Soldier identity (d_motion.md 3.2): entry hooks at the submit of one soldier's drawing and at the add of a skinned
  // mesh's instance; while wanted, each frame's table from a skinned instance's world rows (or the place of a soldier
  // drawn as a card) to its soldier, and each soldier's movement since the frame before, go to the add-on's soldier_moves
  // (soldier_id.hpp).
  // Needs ROW_PASS_DRAW's site, whose hook hands them over. Its install key is off by default (ROWS_OFF_BY_DEFAULT).
  ROW_SOLDIER_ID,
  // Soldier Runs: the soldier parts that can start a new draw marked in the game's parallel write task, so that the
  // drawing thread's two loops walk those alone (soldier_runs.hpp). Two entry hooks, restart-only; the same draws.
  // Needs ROW_LIST_WARM's hook, which makes the marks.
  ROW_SOLDIER_RUNS,
  // Formation Sort: which man of a unit takes which place of its formation, the game's sort with the tries that its
  // squared distances already refuse left out (formation_sort.hpp). One entry hook, restart-only; the same pairs.
  ROW_FORMATION_SORT,
  // Step Pieces First: the battle step's last loop waits for its own pieces with them at the head of the game's task
  // queue, before the drawing's (step_pieces.hpp). One patch site, restart-only; the same battle results.
  ROW_STEP_PIECES_FIRST,
  // Camera cut: an entry hook at the update of the battle camera's change from one camera to another; while wanted, each
  // jump of an instant or a stopped change goes to the add-on's camera_cut, in the frame that draws it (hooks.hpp
  // CameraChangeEntry). Data, no player row; its install key is off by default (ROWS_OFF_BY_DEFAULT).
  ROW_CAMERA_CUT,
  // Steady Shadow Maps: the sun shadow maps' texels stay where they are in the world while the camera turns and moves
  // (steady_shadows.hpp; core_wanted CORE_STEADY_SHADOWS, live). Two entry hooks; without the bit the game's own maps. And
  // one patch site, in whatever the bit says: a point under the ground no longer ends a caster's shadow after 0.1 m.
  ROW_STEADY_SHADOWS,
  // Number 30's place, kept for the question whether the game's pause menu is open: no site in this build.
  ROW_MENU_OPEN,
  // Soldiers Out of View: a soldier (a horse, an elephant, a siege engine) just outside the main view is posed and
  // drawn all the same, for the rays (soldiers_out_of_view.hpp; SCALE_SOLDIER_REACH, live). One entry hook and one
  // point in the drawing (the game's fade near the camera); with the scale's bit clear the game's own answer and fade.
  // The mask's last bit: another row needs a second word.
  ROW_SOLDIERS_OUT_OF_VIEW,
  ROW_COUNT
};

constexpr uint32_t RowBit(Row row) { return 1u << row; }

enum PassAction : uint32_t { PASS_DRAW, PASS_SKIP, PASS_DRAW_MEASURED };

// The add-on's state for one measured call, kept on the plugin hook's stack between pass_begin and pass_end (zeroed
// before pass_begin). Fixed size forever: another layout means new callback members in a new Callbacks version.
struct PassMeasure {
  uint32_t sun_binds_before = 0;
  uint32_t other_binds_before = 0;
  uint32_t sun_at_start = 0;
  uint32_t reserved = 0;  // the add-on's registration epoch (see the protocol above)
};

// ROW_LIGHT_ID's entries: which of the lighting node's entries a row comes from. A submit row names the outermost entry
// of its call: the definition entry calls the animated one, which calls the plain one, the only writer of the node's
// lists (d_r1942_1216 5.3 R4 items 2 and 4).
enum LightEntry : uint32_t {
  LIGHT_ENTRY_FRAME,       // the node's frame clear, the frame boundary: no light
  LIGHT_ENTRY_PLAIN,       // a plain submit with no outer entry; tag 0
  LIGHT_ENTRY_ANIMATED,    // tag: the address of the animation's parameters (a node list's entry)
  LIGHT_ENTRY_DEFINITION,  // tag: the light definition's number
};
inline constexpr uint32_t LIGHT_ROW_PLACE_ON_STACK = 1u << 0;  // the place lies on the submitting thread's stack
inline constexpr uint32_t LIGHT_ROW_CALLER_IN_GAME = 1u << 1;  // caller_offset is an offset from the game's first byte
// The hook's stack pointer lies outside the thread's Windows stack, so LIGHT_ROW_PLACE_ON_STACK says nothing.
inline constexpr uint32_t LIGHT_ROW_STACK_UNKNOWN = 1u << 2;
// [OURS: two diagnostic columns for R4 item 6's drawn set against the submitted set, by the node's list a light goes
// to] The plain submit's falloff argument is not 0, and its shadow quality argument's low byte from this bit on.
inline constexpr uint32_t LIGHT_ROW_FALLOFF = 1u << 3;
inline constexpr uint32_t LIGHT_ROW_QUALITY_SHIFT = 8;
// One light submit as the plain submit's hook saw it, or one frame clear (LIGHT_ENTRY_FRAME: tag, place and reach 0).
// Fixed size forever: the plugin's E-ID0 log file holds these rows as they are.
struct LightIdRow {
  uint32_t entry = LIGHT_ENTRY_PLAIN;
  uint32_t submit_frame = 0;  // frame clears so far, this row's own for a frame row (the submit frame, 5.3 R4 item 4)
  uint64_t tag = 0;
  std::array<uint32_t, 3> place_bits = {};  // the place's floats as submitted
  uint32_t reach_bits = 0;                  // the reach as the plain submit got it
  uint64_t node = 0;                        // the lighting node's address
  // E-ID0's columns for K2's candidates (5.4): the place's address, and the outermost entry's return address as an
  // offset from the game's first byte (LIGHT_ROW_CALLER_IN_GAME), else as the address.
  uint64_t place_address = 0;
  uint64_t caller_offset = 0;
  uint32_t flags = 0;   // LIGHT_ROW_*
  uint32_t thread = 0;  // the submitting thread's id
};

// ROW_SOLDIER_ID: a soldier's place drawn in the frame before minus its place drawn in this one (metres, the game's
// world), so world rows moved by it stand where the soldier was. `known` 1: the soldier was drawn in the frame before
// too; 0: it was not, or its movement is not written yet, and `move` says nothing. An entry is this frame's only for an
// index some slot of the frame's table names.
struct SoldierMove {
  std::array<float, 3> move = {};
  float known = 0.f;
};
// The most soldier_moves hands over: slots of one table, and soldiers.
inline constexpr uint32_t SOLDIER_KEY_SLOTS_MAX = 1u << 19;
inline constexpr uint32_t SOLDIER_COUNT_MAX = 1u << 17;

// ROW_CAMERA_CUT: one jump of the battle's camera. `place` and `target` are where the view stands and looks after the
// update that jumped, for a log; the camera the frame draws with may already be the next one.
struct CameraCut {
  uint32_t serial = 0;  // the jumps so far, this one included
  std::array<float, 3> place = {};
  std::array<float, 3> target = {};
  uint32_t thread = 0;  // the thread the update ran on: the one that draws
};

// One tile of the ground, in the order of the instances the game draws next (ground_tiles.hpp).
struct GroundTile {
  float row[12];  // the instance's 48 bytes
  // The box of its mesh on the map, metres; without an end while the mesh has none.
  float low_x;
  float low_z;
  float high_x;
  float high_z;
  uint32_t index_count;  // of its mesh's draw
  uint32_t first_index;
  uint32_t tile;  // the game's number of the tile: its other meshes have it too, each in a draw of its own
};

// The add-on's, immutable while published. Called from the game's threads; none may throw.
struct Callbacks {
  uint32_t version = VERSION;  // VERSION the add-on was built with
  uint32_t bytes = sizeof(Callbacks);
  void (*before_pack)() noexcept = nullptr;
  PassAction (*pass_begin)(uint32_t pass_kind, PassMeasure* measure) noexcept = nullptr;
  void (*pass_end)(uint32_t pass_kind, const PassMeasure& measure) noexcept = nullptr;
  // v3. ROW_LIGHT_ID's rows, called only when `bytes` covers it.
  void (*light_row)(const LightIdRow& row) noexcept = nullptr;
  // v4. ROW_SOLDIER_ID's table and movements, called only when `bytes` covers it: once a frame that drew soldiers, on
  // the thread that draws, before the frame's first view of models (a shadow map's, or the main view's). `keys`
  // (soldier_key.h; `key_slots` is a power of two) and `moves` (by a soldier's index; `count` entries) are valid
  // during the call only. `frame` is the plugin's number of the frame, never 0: the look-up's (SoldierFind). Without a
  // call in a frame, the frame has no table: the one before must not be read for it.
  void (*soldier_moves)(uint32_t frame, const SoldierKeySlot* keys, uint32_t key_slots, const SoldierMove* moves,
                        uint32_t count) noexcept = nullptr;
  // v5. ROW_CAMERA_CUT's jumps, called only when `bytes` covers it: on the thread that draws, before the draw calls of
  // the frame that shows the jump.
  void (*camera_cut)(const CameraCut& cut) noexcept = nullptr;
  // v6. While SCALE_GROUND_TILES is not 0, called only when `bytes` covers it, on the thread that draws: the ground tiles
  // the game draws next, and (nullptr, 0) after those draws. Valid between the two.
  void (*ground_tiles)(const GroundTile* tiles, uint32_t count) noexcept = nullptr;
};

// core_wanted, per bit. The plugin tests each part's bit (`& CORE_BATTLE`, `& CORE_RENDER`) and ignores bits it does
// not know. The add-on changes only its rows' bits (`fetch_or` / `fetch_and`) and never stores the whole word, so a bit
// that no loaded row writes keeps the plugin's initial value. The initial value is CORE_WANTED_DEFAULT; the plugin's
// RenderCore key then sets or clears CORE_RENDER at init, its BattleStep key 1 sets CORE_STEP, its ContactSplit key 1
// CORE_SPLIT, its HandOver key 1 CORE_HAND_OVER_POINT and its HandOverPoints key 2 CORE_HAND_OVER_POINT_2.
inline constexpr uint32_t CORE_BATTLE = 1u << 0;  // Keep Battle Core Free
inline constexpr uint32_t CORE_RENDER = 1u << 1;  // Keep Render Core Free
inline constexpr uint32_t CORE_STEP = 1u << 2;    // Faster Battle Step
inline constexpr uint32_t CORE_SPLIT = 1u << 3;   // Multithreaded Collisions (the contact split row); on by default
// Off = neither bit, Automatic = both, On = CORE_EFFECTS alone. CORE_EFFECTS_AUTO without CORE_EFFECTS reads as Off:
// CORE_EFFECTS is the wanted bit, AUTO only qualifies it. Each change of stop is one fetch_or or fetch_and, so no
// reader sees a stop that was not chosen.
inline constexpr uint32_t CORE_EFFECTS = 1u << 4;       // Effects on All Cores
inline constexpr uint32_t CORE_EFFECTS_AUTO = 1u << 5;  // ... only in big battles (Automatic)
// The hand-over row's first point, live: its site's stub and the model update's hook read it at every call. On by
// default.
inline constexpr uint32_t CORE_HAND_OVER_POINT = 1u << 6;
// The hand-over row's second point (k = 3, P9), live: its site's stub reads it at every call. Off by default; it acts
// only with CORE_HAND_OVER_POINT (without that bit the model update's hook leaves every frame handed over).
inline constexpr uint32_t CORE_HAND_OVER_POINT_2 = 1u << 7;
// Steady Shadow Maps, live: its hooks read it at every map. Off by default (without the add-on the game's own maps); the
// add-on sets it while its row is on and the rays do not shadow the sun.
inline constexpr uint32_t CORE_STEADY_SHADOWS = 1u << 8;
// The parts on by default are a release step (this constant), not a layout change: the battle core, the render
// core (PK2P S-C, 11-28), the battle step, the contact split (ATN 12-06, after the batch's G-E1) and the hand-over
// row's first point (ATN 12-15, after the 12-14 batch).
inline constexpr uint32_t CORE_WANTED_DEFAULT =
    CORE_BATTLE | CORE_RENDER | CORE_STEP | CORE_SPLIT | CORE_HAND_OVER_POINT;

// One state list for both core status words; 0 = not built. The render part has its own state and error. A render
// failure or yield never ends the battle part. A shared (process-level) end or gate ends both, and the render word then
// holds CORE_WITH_BATTLE (so it never holds NO_SMT, FEW_CORES or UNSUPPORTED).
enum CoreState : uint8_t {
  CORE_WAITING = 1,  // no battle step yet
  CORE_ACTIVE,       // the core is kept free
  CORE_NO_SMT,       // not used: no core with two logical CPUs
  CORE_FEW_CORES,    // not used: too few cores
  CORE_UNSUPPORTED,  // not used: more than 64 CPUs, or processor groups
  CORE_YIELDED,      // stopped: another program changed the game's CPU sets
  CORE_FAILED,       // stopped: Windows refused (the error field)
  CORE_NO_CORE,      // the render part: no core fits beside the battle core
  CORE_OWN_RULE,     // the render part: its thread has a CPU rule of its own
  CORE_OFF_INI,      // the render part: RenderCore=0
  CORE_NO_THREAD,    // the render part: its thread was never found, or it ended
  CORE_NOT_RENDER,   // the render part: the game draws on another thread
  CORE_WITH_BATTLE,  // the render part: ended with the battle part (a shared end or gate)
  CORE_STATE_COUNT
};

// core_status (the battle part, 64 bits) and render_core_status (the render part, 32 bits) share bits 0-7 the
// CoreState, 8-15 logical CPU A and 16-23 logical CPU B (the core's two). core_status: 24-31 the cores the game keeps,
// 32-63 the Win32 error. render_core_status: 24-31 its own Win32 error, 0-254 as it is, RENDER_ERROR_LARGE for a larger
// one (attila64_log.txt has the full code).
inline constexpr uint32_t CORE_STATE_SHIFT = 0;
inline constexpr uint32_t CORE_LOGICAL_A_SHIFT = 8;
inline constexpr uint32_t CORE_LOGICAL_B_SHIFT = 16;
inline constexpr uint32_t CORE_ALLOWED_SHIFT = 24;
inline constexpr uint32_t CORE_ERROR_SHIFT = 32;
inline constexpr uint32_t RENDER_ERROR_SHIFT = 24;
inline constexpr uint32_t CORE_FIELD_MASK = 0xff;  // each 8-bit field of both words
inline constexpr uint64_t CORE_ERROR_MASK = 0xffffffff;
inline constexpr uint32_t RENDER_ERROR_LARGE = 0xff;

// engine_status: one 8-bit lane per engine row; 0 = not built (the add-on hides that row). The plugin changes only its
// own lane, with a compare-exchange loop (SetLane, never a store of the whole word), and only on a state change (no
// counters). Bits 24-31: the contact split's reasons (ENGINE_SPLIT_WHY_SHIFT), fetch_or, sticky. The add-on only reads
// it. All four bytes are taken: a fourth lane needs a new block field (appended).
inline constexpr uint32_t ENGINE_STEP_SHIFT = 0;   // the battle step row
inline constexpr uint32_t ENGINE_SPLIT_SHIFT = 8;  // the contact split row
// The hand-over row.
inline constexpr uint32_t ENGINE_HAND_OVER_SHIFT = 16;
// The contact split's partly reasons: one bit per EngineSplitWhy, set once with the reason's first log line and never
// cleared (sticky, as ENGINE_PARTLY); 0 (older plugins): none named. Its other reasons set no bit.
inline constexpr uint32_t ENGINE_SPLIT_WHY_SHIFT = 24;
enum EngineSplitWhy : uint8_t {
  ENGINE_WHY_SHIPS = 1u << 0,         // CONTACT_REASON_SHIPS
  ENGINE_WHY_THREADS = 1u << 1,       // CONTACT_REASON_THREADS, CONTACT_REASON_CORES
  ENGINE_WHY_LARGE_BATTLE = 1u << 2,  // CONTACT_REASON_POOL
};
inline constexpr size_t ENGINE_SPLIT_WHY_COUNT = 3;
static_assert(ENGINE_WHY_LARGE_BATTLE == 1u << (ENGINE_SPLIT_WHY_COUNT - 1), "ENGINE_SPLIT_WHY_COUNT: one per bit");
inline constexpr uint32_t ENGINE_LANE_MASK = 0xff;
enum EngineState : uint8_t {
  ENGINE_NOT_USED_YET = 1,
  ENGINE_ACTIVE,
  ENGINE_PARTLY,        // sticky: a call took the game's own path
  ENGINE_OFF,           // its core_wanted bit is clear
  ENGINE_OFF_INI,       // its install key is 0
  ENGINE_CODE_DIFFERS,  // a fingerprint or a site check failed, at init or at the game's start
  // Ours (ATN 11-27), appended: the row's code is the game's but for a spot another mod is known to change, and what
  // stands there now is neither the game's nor that mod's known bytes (an update of that mod).
  ENGINE_OTHER_MOD,
  // Ours (P8, pkge_design.md 8.3 R6): the hand-over row, while the battle is a multiplayer one: off there.
  ENGINE_MULTIPLAYER,
};

enum TweaksStatus : uint32_t {
  TWEAKS_NONE,     // no table in this build, or Tweaks=0
  TWEAKS_PENDING,  // checked at the game's start
  TWEAKS_READY,    // stored with release at the end of the game's start: the slots are final (acquire)
};
enum TweakType : uint8_t { TWEAK_BOOL, TWEAK_FLOAT, TWEAK_INT, TWEAK_UINT };
enum TweakVerdict : uint8_t { VERDICT_OK, VERDICT_ABSENT, VERDICT_WRONG_TYPE, VERDICT_WRONG_NAME, VERDICT_CHANGED };
enum RestartState : uint8_t { RESTART_NONE, RESTART_APPLIED, RESTART_OUT_OF_RANGE, RESTART_NOT_DX11 };

// One engine value as the plugin checked it.
struct TweakSlot {
  const char* name = nullptr;  // the game's tweak name
  // bool: the object + 0x62, the others: + 0x64; 0 when ABSENT, and for a value the loader writes (tweaks.h
  // loader_writes): that one is read by its verdict only.
  uint64_t value_address = 0;
  uint32_t default_bits = 0;   // what the check found
  uint32_t written_bits = 0;   // restart-only: the bits written at the game's start; else default_bits
  uint8_t type = TWEAK_BOOL;
  uint8_t verdict = VERDICT_ABSENT;
  uint8_t restart_only = 0;
  uint8_t restart_state = RESTART_NONE;
  uint32_t reserved = 0;
};

// notices: sticky fetch_or bits, no counters.
inline constexpr uint32_t NOTICE_REST_PACK = 1u << 0;         // a soldier pack did not fit the animation textures
inline constexpr uint32_t NOTICE_MODEL_TABLE_FULL = 1u << 1;  // models past the LOD table keep the game's distances
inline constexpr uint32_t NOTICE_STEADY_MAP_SIZE = 1u << 2;   // Shadow Map Size Automatic wrote 4096 at this start

// One live multiplier each; bit s of scales_active = scales[s] is not NEUTRAL_SCALES[s]. Slots 28-30 are reserved
// (neutral, bit clear): a later plugin reads a new scale without a v3, and an older add-on leaves it neutral. The
// hooks test a scale's bit, never its value against their own neutral table.
enum Scale : uint32_t {
  SCALE_UNIT_LOD = 0,       // 0-16: the unit LOD table's entries 0-16 (17, the cap, is kept)
  SCALE_MODEL_DETAIL = 17,  // the key x 1 / s^2
  SCALE_CAMPAIGN_TREES,     // an entry's distance^2 x s^2
  SCALE_GRASS_LOD,          // s^2
  SCALE_GRASS_RADIUS,
  SCALE_GRASS_DENSITY,
  SCALE_SPRITE_DISTANCE,  // metres per metre of soldier height; 0 = off
  SCALE_DEAD_UNITS,
  // s^2 for the grass draw's callers other than the grass cell loop (buildings, props, decals, campaign callers);
  // 0 = follows SCALE_GRASS_LOD (an older add-on keeps today's picture).
  SCALE_OBJECT_LOD = 24,
  // The key x 1 / s^2 for the model LOD picks of soldier and character parts (ROW_SOLDIER_PARTS); 0 = they follow
  // SCALE_MODEL_DETAIL (an older add-on keeps today's picture).
  SCALE_SOLDIER_PARTS = 25,
  // Metres around the main view in which soldiers count as in it (ROW_SOLDIERS_OUT_OF_VIEW); 0 = off.
  SCALE_SOLDIER_REACH = 26,
  // Not 0: the ground's tiles are handed over (Callbacks::ground_tiles); a step of its own, Block::ground_status.
  SCALE_GROUND_TILES = 27,
  // The LOD Caller Trace: not 0 for one frame = the grass draw counts its callers, one log line after it.
  SCALE_CALLER_TRACE = 31,
  SCALE_COUNT = 32
};
inline constexpr auto NEUTRAL_SCALES = [] {
  std::array<float, SCALE_COUNT> neutral = {};
  neutral.fill(1.0f);
  neutral[SCALE_SPRITE_DISTANCE] = 0.0f;
  neutral[SCALE_OBJECT_LOD] = 0.0f;
  neutral[SCALE_SOLDIER_PARTS] = 0.0f;
  neutral[SCALE_SOLDIER_REACH] = 0.0f;
  neutral[SCALE_GROUND_TILES] = 0.0f;
  neutral[SCALE_CALLER_TRACE] = 0.0f;
  return neutral;
}();
// The scales_active bits of each scale row: the add-on sets a row's bits only while the row is offered (a refused
// row's hook may stay in, main.cpp); its hooks test them.
inline constexpr uint32_t UNIT_LOD_SCALES = (1u << SCALE_MODEL_DETAIL) - (1u << SCALE_UNIT_LOD);  // bits 0-16
inline constexpr uint32_t GRASS_SCALES =
    (1u << SCALE_GRASS_LOD) | (1u << SCALE_GRASS_RADIUS) | (1u << SCALE_GRASS_DENSITY);
inline constexpr uint32_t SPRITE_SCALES = (1u << SCALE_SPRITE_DISTANCE) | (1u << SCALE_DEAD_UNITS);
inline constexpr std::array<std::pair<Row, uint32_t>, 7> ROW_SCALES = {{
    {ROW_UNIT_LOD, UNIT_LOD_SCALES},
    {ROW_MODEL_DETAIL, 1u << SCALE_MODEL_DETAIL},
    // Applied by the model detail row's hook; the plugin offers this row only with that one.
    {ROW_SOLDIER_PARTS, 1u << SCALE_SOLDIER_PARTS},
    // ROW_GRASS_CELLS reads 19 and 20 as well, but cuts only what ROW_GRASS's hooks reached: no bits of its own (a
    // refused grass row leaves its cell hook without work). The grass draw hook reads the other callers' LOD scale and
    // the LOD Caller Trace too.
    {ROW_GRASS, GRASS_SCALES | (1u << SCALE_OBJECT_LOD) | (1u << SCALE_CALLER_TRACE)},
    {ROW_CAMPAIGN_TREES, 1u << SCALE_CAMPAIGN_TREES},
    {ROW_SPRITES, SPRITE_SCALES},
    {ROW_SOLDIERS_OUT_OF_VIEW, 1u << SCALE_SOLDIER_REACH},
}};

// Block::ground_status.
enum GroundStatus : uint32_t {
  GROUND_NOT_THERE,
  GROUND_READY,    // both hooks are in and the game's start has checked its code
  GROUND_REFUSED,  // the game's code differs, or another program stands there
};

struct Block {
  uint32_t version = VERSION;
  uint32_t bytes = sizeof(Block);
  std::atomic<uint32_t> status = STATUS_LOADING;  // stored last at init (release): the other fields final once not LOADING
  uint32_t rows_applied = 0;
  uint32_t rows_refused = 0;
  std::atomic<uint32_t> rows_changed = 0;     // set at game start (after READY) when a site's bytes changed after us
  std::atomic<uint32_t> hooks_wanted = 0;     // the add-on's; each hook reads it relaxed before any callback work
  // Plugin hooks inside the guard: raised before `callbacks` is loaded, lowered after the last call into it.
  std::atomic<uint32_t> calls_in_flight = 0;
  std::atomic<const Callbacks*> callbacks = nullptr;  // the add-on's
  // v2.
  std::atomic<uint32_t> core_wanted = CORE_WANTED_DEFAULT;  // per bit (CORE_BATTLE above)
  // Final at READY: the rows with sites in this build, minus those whose install key (or its default) leaves them out.
  uint32_t rows_tried = 0;
  std::atomic<uint64_t> core_status = 0;  // the battle part (CoreState and its fields above)
  std::atomic<uint32_t> tweaks_status = TWEAKS_NONE;
  uint32_t tweak_count = 0;  // with `tweaks`: final once tweaks_status is TWEAKS_READY
  const TweakSlot* tweaks = nullptr;
  std::atomic<uint32_t> notices = 0;
  std::atomic<uint32_t> render_core_status = 0;  // the render part; 0 = not built (the add-on hides its row)
  std::atomic<uint32_t> scales_active = 0;       // the add-on's, relaxed, after the changed scales
  std::atomic<uint32_t> engine_status = 0;       // the engine rows' lanes (above)
  // The add-on's, relaxed, stored only on a change; the hooks read them relaxed. The plugin's init stores NEUTRAL_SCALES.
  std::array<std::atomic<float>, SCALE_COUNT> scales = {};
  // v6.
  std::atomic<uint32_t> ground_status = GROUND_NOT_THERE;
};

// The bytes a block of a given version has (an older plugin's ends earlier; v1's where core_wanted starts).
constexpr size_t BlockBytes(uint32_t version) {
  if (version >= 6) return sizeof(Block);
  if (version >= 2) return offsetof(Block, ground_status);
  return (version == 1) ? offsetof(Block, core_wanted) : 0;
}

using BlockExportFn = Block* (*)();

// [Attila64Plugin] in <exe dir>\ReShade.ini, read once at the plugin's init (diagnosis and kill switches, by hand; the
// add-on never writes this section).
inline constexpr wchar_t INI_SECTION[] = L"Attila64Plugin";
inline constexpr wchar_t INI_ENABLED[] = L"Enabled";
// Absent: the build's default; 0: off; 1: CORE_RENDER set at init (an A/B without the add-on).
inline constexpr wchar_t INI_RENDER_CORE[] = L"RenderCore";
// A test key, 1 or more: the count of usable cores the contact split's helper cap uses in place of the CPU's.
inline constexpr wchar_t INI_CONTACT_CORES[] = L"ContactCores";
// A test key: 0 takes the plugin's own blocks of code near the game from the loader's page, as before the plugin had a
// region of its own for them (main.cpp OwnCodeNearGame). Absent or 1: the plugin's region. Above 1: the region hands
// out only that many bytes.
inline constexpr wchar_t INI_OWN_NEAR_CODE_ARM[] = L"OwnNearCodeArm";
// A test key: 0 gives the game code row's SSE4.1 forms (the line-of-sight multiplies' kernels) no slot, as on a CPU
// without SSE4.1: their sites are checked only. STLF_SSE41_ARM_NO_CPU_BIT: the CPU's own answer reads as "no SSE4.1",
// so a CPU that has it goes the way of one that lacks it. Absent or any other value: the CPU decides.
inline constexpr wchar_t INI_STLF_SSE41_ARM[] = L"StlfSse41Arm";
inline constexpr int STLF_SSE41_ARM_NO_CPU_BIT = 2;
// A test key, 1..7: the PART_ bits of battle_step.hpp the contact split prefetches, of the build's PREFETCH_PARTS (the
// bench's pair for one part); no key, or ContactPrefetch 0, changes nothing; any other value is said and changes nothing.
inline constexpr wchar_t INI_CONTACT_PREFETCH_PARTS_ARM[] = L"ContactPrefetchPartsArm";
// A test key: 1 prints the hand-over row's 1000-tick line, and its trace lines while the row's switch is on (the
// bench's kinds, pkge_design.md 12.4); it changes nothing else.
inline constexpr wchar_t INI_HAND_OVER_MEASURE[] = L"HandOverMeasure";
// A test key: 2 sets CORE_HAND_OVER_POINT_2 at init with the row in (the bench's k = 3 kind, pkge_design.md 12.4); any
// other value changes nothing.
inline constexpr wchar_t INI_HAND_OVER_POINTS[] = L"HandOverPoints";
// A test key: 0 leaves the game code row's three store-forward pair rewrites (STLF_3004F8B, STLF_3020033, STLF_AC356A)
// checked only, their groups in (the bench's pair for them); any other value, or no key, writes them.
inline constexpr wchar_t INI_STLF_PAIR_ARM[] = L"StlfPairArm";
// A test key: 0 keeps the sprite rows' AVX-512 stub out with GameCodeAvx512 on (the next form down is placed: the
// bench's pair for that stub alone, on one DLL); any other value, or no key, changes nothing.
inline constexpr wchar_t INI_SPRITE_ROWS_AVX512_ARM[] = L"SpriteRowsAvx512Arm";
inline constexpr wchar_t INI_TWEAKS[] = L"Tweaks";  // check and publish the engine values at all
// Absent: no change (Off); 0 Off, 1 Automatic, 2 On: sets CORE_EFFECTS / CORE_EFFECTS_AUTO at init (an A/B without the
// add-on).
inline constexpr wchar_t INI_EFFECTS_MODE[] = L"EffectsMode";
// A test key: 1 counts the particles and times the walk of the parallel effects row, in every mode, one log line per
// node and 5 s (effect_times.hpp), only where the log says the row is offered; any other value, or no key, does nothing.
inline constexpr wchar_t INI_EFFECTS_TIMES[] = L"EffectsTimes";
// A test key: the particles of a node from which Automatic runs its update on all cores (hooks.hpp AUTO_ON), 256 to
// 1000000; off again below 80 % of it, never below 256. Any other value, or no key, keeps the build's number. It says
// nothing while Automatic decides per effect type (INI_EFFECT_TYPE_LIMIT).
inline constexpr wchar_t INI_EFFECTS_LIMIT[] = L"EffectsLimit";
inline constexpr int ENABLED_DEFAULT = 1;
inline constexpr int TWEAKS_DEFAULT = 1;
// Install the row's sites at all.
inline constexpr const wchar_t* ROW_INI_KEYS[ROW_COUNT] = {L"BoneFlush", L"PassDraw",   L"CpuPlacement", L"UnitLod",
                                                           L"ModelDetail", L"ShadowMap", L"Grass",       L"GrassCells",
                                                           L"CampaignTrees", L"Sprites",  L"GameCode",
                                                           L"ParallelEffects", L"BattleStep", L"ContactSplit",
                                                           L"SpriteShadows", L"SoldierParts", L"HandOver",
                                                           L"AnimPages", L"NodeClears", L"ListWarm",
                                                           L"SoundGuard", L"ParticleSum", L"UnitCopy",
                                                           L"LightId", L"SoldierId", L"SoldierRuns",
                                                           L"FormationSort", L"StepPiecesFirst", L"CameraCut",
                                                           L"SteadyShadows", L"MenuOpen", L"SoldiersOutOfView"};
inline constexpr int ROW_INSTALL_DEFAULT = 1;
// The rows whose install default is 0 (a refusal, REFUSAL_OFF, without their key). ROW_LIGHT_ID: the light identity is
// on by default only after E-ID0's ID-1 and ID-2 pass (d_r1942_1216 10.1), so a player's game keeps no hook of it
// until then [OURS: the hooks stay out, not only unwanted, until a run has shown them; reason: new hooks on the
// game's light submits, seen in no run yet (A5.12, A5.15)]. ROW_SOLDIER_ID the same, until a run's log has proven
// its facts (d_motion.md 8, T-ID). ROW_CAMERA_CUT the same, until a run has shown each jump of the game's camera
// changes on the very frame that jumps and none on its smooth ones (d_v16_eye_1220 9, C1b).
inline constexpr uint32_t ROWS_OFF_BY_DEFAULT =
    RowBit(ROW_LIGHT_ID) | RowBit(ROW_SOLDIER_ID) | RowBit(ROW_CAMERA_CUT);
// A test arm, in [Attila64Plugin] and never written by the add-on: exactly 1, with ROW_LIGHT_ID in, has the light
// identity's hooks keep every row they hand the add-on (each submit and each frame clear while the add-on wants the
// row: its E-ID0 window) and write them, when the add-on stops wanting the row, to LIGHT_ID_LOG_FILE_FORMAT's file
// beside the loader's exe (window n from 1, one file a window; the file's layout: LightLogHeader, then its rows).
inline constexpr wchar_t INI_LIGHT_ID_LOG[] = L"LightIdLog";
inline constexpr wchar_t LIGHT_ID_LOG_FILE_FORMAT[] = L"renodx_attila64_light_rows_%u.bin";
inline constexpr std::array<char, 4> LIGHT_LOG_MAGIC = {'R', 'L', 'I', 'R'};
inline constexpr uint32_t LIGHT_LOG_VERSION = 1;
struct LightLogHeader {
  std::array<char, 4> magic = LIGHT_LOG_MAGIC;
  uint32_t version = LIGHT_LOG_VERSION;
  uint32_t row_bytes = sizeof(LightIdRow);
  uint32_t window = 0;
  uint64_t rows = 0;     // rows in the file
  uint64_t dropped = 0;  // rows past the log's room, not in the file
  uint64_t game_lo = 0;  // the game's first byte (caller_offset's origin)
};
// The restart-only values the add-on writes and the plugin reads at init.
inline constexpr wchar_t INI_VALUES_SECTION[] = L"Attila64Plugin.Values";

// A whole-number key's text as the plugin's GetPrivateProfileIntW reads it, for the add-on's "this start" of a
// hand-edited key (tweaks_test pins it against Windows): no text is `absent`; else an optional + or -, a lowercase 0x,
// 0o or 0b picks the base, the digits up to the first other character count (none: 0), wrapped to 32 bits.
constexpr int ProfileInt(std::string_view text, int absent) {
  if (text.empty()) return absent;
  const bool negative = text.starts_with('-');
  if (negative || text.starts_with('+')) {
    text.remove_prefix(1);
  }
  uint32_t base = 10;
  if (text.starts_with("0x")) {
    base = 16;
  } else if (text.starts_with("0o")) {
    base = 8;
  } else if (text.starts_with("0b")) {
    base = 2;
  }
  if (base != 10) {
    text.remove_prefix(2);
  }
  uint32_t number = 0;
  for (const char letter : text) {
    uint32_t digit = base;
    if (letter >= '0' && letter <= '9') {
      digit = letter - '0';
    } else if (letter >= 'a' && letter <= 'f') {
      digit = letter - 'a' + 10;
    } else if (letter >= 'A' && letter <= 'F') {
      digit = letter - 'A' + 10;
    }
    if (digit >= base) break;
    number = (number * base) + digit;
  }
  return static_cast<int>(negative ? (0u - number) : number);
}
// The loader's frame cap for the next start, a whole number (ProfileInt): exactly 1 keeps it, anything else (0, absent)
// turns it off. The add-on writes 0 or 1. (An engine value's key is its tweak name, its text 8 hex digits.)
inline constexpr wchar_t INI_SOL_FRAME_CAP[] = L"SolFrameCap";
// Shadow Map Size for the next start, a whole number (ProfileInt): 1 makes the maps 4096 at every level, 2 makes them
// 8192, 3 keeps the game's sizes (2048, at Medium 1024), 0 (or absent) is Automatic: 4096 at a start whose sun shadows
// will be steady maps (their texels are bigger), else the game's. The add-on writes the row's number, 0 to 3. Written only
// on the DirectX 11 route.
inline constexpr wchar_t INI_SHADOW_MAP_SIZE[] = L"ShadowMapSize";
inline constexpr int SHADOW_MAP_SIZE_AUTOMATIC = 0;
inline constexpr int SHADOW_MAP_SIZE_STEPS = 2;  // the largest step
inline constexpr int SHADOW_MAP_SIZE_GAME = 3;
// What Automatic goes by, for the next start: whether the add-on's Steady Shadow Maps row is on and the rays do not
// shadow the sun (exactly 1). The add-on writes 0 or 1. Without the key the add-on has not run since it knows it, so its
// row stands at its default, on: then 1 while the add-on's file lies beside the exe and its own key says that the rays
// did not shadow the sun last. So the first start after an update or an install has the size already, and no second one
// is needed.
inline constexpr wchar_t INI_STEADY_SHADOW_MAPS[] = L"SteadyShadowMaps";
// A test arm, set by hand: exactly 1 gives the steady maps the game's own split widths instead of NVIDIA's.
inline constexpr wchar_t INI_STEADY_SHADOW_SPLITS[] = L"SteadyShadowSplits";
inline constexpr wchar_t ADDON_FILE[] = L"renodx-twattila.addon64";
inline constexpr wchar_t INI_ADDON_SECTION[] = L"Attila";
inline constexpr wchar_t INI_ADDON_RAYS_SHADOW_THE_SUN[] = L"RaysShadowTheSun";
// Faster Game CPU Code for the next start, a whole number (ProfileInt): 0 writes none of the game code row's stubs (the
// row is still checked, and in when its checks pass; text that is no number reads as 0), any other number, or no
// key, writes them. The add-on writes 0 or 1.
inline constexpr wchar_t INI_FASTER_GAME_CODE[] = L"FasterGameCpuCode";
inline constexpr int FASTER_GAME_CODE_DEFAULT = 1;
// AVX2 Game Code for the next start, a whole number (ProfileInt): 0 keeps every piece of ours that needs AVX2 out
// (the game's code, or our form without it, runs instead), any other number, or no key, uses them where the CPU and
// Windows have AVX2 (cpu_isa.hpp). Its readers: the sprite rows' stub (game_code.hpp; with 0 its SSE2 form is
// placed) and the line-of-sight lanes. The add-on writes 0 or 1 while the game code row is offered.
inline constexpr wchar_t INI_GAME_CODE_AVX2[] = L"GameCodeAvx2";
inline constexpr int GAME_CODE_AVX2_DEFAULT = 1;
// AVX-512 Game Code for the next start, a whole number (ProfileInt): 0 keeps every piece of ours that needs AVX-512
// out, any other number, or no key, uses them where the CPU and Windows have what the piece needs (cpu_isa.hpp). Its
// readers: the PerfFix blocks step's rounding form (AVX-512F) and the sprite rows' stub (game_code.hpp; AVX-512VL
// with AVX2: with 0 its AVX2 or SSE2 form is placed; it needs GameCodeAvx2 on as well). The add-on writes 0 or 1
// while the game code row is offered.
inline constexpr wchar_t INI_GAME_CODE_AVX512[] = L"GameCodeAvx512";
inline constexpr int GAME_CODE_AVX512_DEFAULT = 1;
// Faster Engine Fix Conversions for the next start, a whole number (ProfileInt): the PerfFix blocks step (main.cpp),
// a piece of its own behind the game code row. 0 leaves every float-to-integer block PerfFix 7.7.1 placed as it is;
// any other number, or no key, writes our rounding form (A1) over his rounding blocks the table pins, when the game
// code row is in, PerfFix 7.7.1 is loaded, Faster Game CPU Code is on, the CPU and Windows have AVX-512F and
// GameCodeAvx512 is not 0; his chop blocks (the table's K and K-S rows) stay his. The add-on writes 0 or 1 while the
// game code row is offered.
inline constexpr wchar_t INI_PERFFIX_BLOCKS[] = L"PerfFixBlocks";
inline constexpr int PERFFIX_BLOCKS_DEFAULT = 1;
// A test arm, in [Attila64Plugin] and never written by the add-on: exactly 1 has the PerfFix blocks step write one
// line per block of its table to PERFFIX_CENSUS_FILE beside the loader's exe (the block's bytes as the game's or
// not) and no block.
inline constexpr wchar_t INI_PERFFIX_CENSUS[] = L"PerfFixCensus";
inline constexpr wchar_t PERFFIX_CENSUS_FILE[] = L"renodx_attila64_perffix_census.tsv";
// Faster Square Roots for the next start, a whole number (ProfileInt): the game code row's last step, the game's calls
// of the C library's square root as sqrtss in place (game_code.hpp SQRT_CALL_BYTES). 0 leaves every site calling the
// loader's function (the sites are still counted; text that is no number reads as 0); any other number, or no key,
// writes them when the game code row is in and Faster Game CPU Code is on. The add-on writes 0 or 1 while the game
// code row is offered.
inline constexpr wchar_t INI_SQRT_IN_PLACE[] = L"SqrtInPlace";
inline constexpr int SQRT_IN_PLACE_DEFAULT = 1;
// Fewer Draw List Writes for the next start, a whole number (ProfileInt): the soldier draw lists' has-items stubs
// (game_code.hpp HAS_ITEMS_LABELS). 0 leaves the game's bytes at their four sites, checked, their groups in (text that
// is no number reads as 0); any other number, or no key, writes them when the game code row is in and Faster Game CPU
// Code is on. The add-on writes 0 or 1 while the game code row is offered.
inline constexpr wchar_t INI_HAS_ITEMS[] = L"HasItemsOnce";
inline constexpr int HAS_ITEMS_DEFAULT = 1;
// Faster Billboard Count for the next start, a whole number (ProfileInt), as HasItemsOnce: the billboard count's
// prefetch stub (game_code.hpp FLAG_AHEAD) at its one site.
inline constexpr wchar_t INI_FLAG_AHEAD[] = L"BillboardFlagAhead";
inline constexpr int FLAG_AHEAD_DEFAULT = 1;
// Load Soldiers Ahead for the next start, a whole number (ProfileInt): the soldier walk's prefetch stub (game_code.hpp
// SOLDIERS_AHEAD) at its one site. Any number but 0, or no key, writes it when the game code row is in and Faster Game
// CPU Code is on; 0 leaves the game's bytes, checked. On since it was measured in the game (12-24, R-1542).
inline constexpr wchar_t INI_SOLDIERS_AHEAD[] = L"SoldiersAhead";
inline constexpr int SOLDIERS_AHEAD_DEFAULT = 1;
// Faster Soldier Part Copy for the next start, as SoldiersAhead: the part copy's AVX stub (game_code.hpp PART_COPY_AVX)
// at its one site, only with AVX2 Game Code usable. On since the ride of 12-24 (R-1542).
inline constexpr wchar_t INI_PART_COPY[] = L"PartCopyWide";
inline constexpr int PART_COPY_DEFAULT = 1;
// Faster Line Of Sight for the next start, a whole number (ProfileInt): the line-of-sight lanes (los_lanes.hpp), a
// piece of its own behind the game code row. 0, or no key, leaves its site unwritten; any other number writes it
// when the game code row is in, Faster Game CPU Code is on and AVX2 Game Code is usable. Off until its timing bars
// have passed. The add-on writes 0 or 1 while the game code row is offered.
inline constexpr wchar_t INI_LOS_LANES[] = L"LineOfSightLanes";
inline constexpr int LOS_LANES_DEFAULT = 0;
// Soldier Pool for the next start, a whole number (ProfileInt): 0 writes no hook at the game's soldier pool (the game's
// own allocator runs; text that is no number reads as 0), any other number, or no key, writes it. Only with the game
// code row in and Faster Game CPU Code not 0 (with that key 0 the pool is off and says so in the log). The add-on
// writes 0 or 1 while the game code row is offered (a hand-written line is written back to the row's value).
inline constexpr wchar_t INI_SOLDIER_POOL[] = L"SoldierPool";
inline constexpr int SOLDIER_POOL_DEFAULT = 1;
// Scenery Pool for the next start, a whole number (ProfileInt): 0 writes no hook at the game's pool of rigid and decal
// draw items (the game's own allocator runs; text that is no number reads as 0), any other number, or no key, writes
// it. Only with the game code row in and Faster Game CPU Code not 0 (with that key 0 the pool is off and says so in
// the log). The add-on writes 0 or 1 while the game code row is offered (a hand-written line is written back to the
// row's value).
inline constexpr wchar_t INI_SCENERY_POOL[] = L"SceneryPool";
inline constexpr int SCENERY_POOL_DEFAULT = 1;
// Vegetation Pool for the next start, a whole number (ProfileInt): 0 writes no hook at the game's pool of tree and
// bush draw items (the game's own allocator runs; text that is no number reads as 0), any other number, or no key,
// writes it. Only with the game code row in and Faster Game CPU Code not 0 (with that key 0 the pool is off and says
// so in the log). The add-on writes 0 or 1 while the game code row is offered (a hand-written line is written back to
// the row's value).
inline constexpr wchar_t INI_VEGETATION_POOL[] = L"VegetationPool";
inline constexpr int VEGETATION_POOL_DEFAULT = 1;
// Detail Pool for the next start, a whole number (ProfileInt): 0 writes no hook at the game's two pools of ground
// dirt decal and billboard draw items (the game's own allocators run; text that is no number reads as 0), any other
// number, or no key, writes both. Only with the game code row in and Faster Game CPU Code not 0 (with that key 0 the
// pools are off and say so in the log). The add-on writes 0 or 1 while the game code row is offered (a hand-written
// line is written back to the row's value).
inline constexpr wchar_t INI_DETAIL_POOL[] = L"DetailPool";
inline constexpr int DETAIL_POOL_DEFAULT = 1;
// Faster Scenery List Sort for the next start, a whole number (ProfileInt): the game code row's list sort windows
// (list_sort.hpp). 0 leaves the game's own calls there (the windows are still checked; text that is no number reads
// as 0); any other number, or no key, writes each window whose group is in, with Faster Game CPU Code not 0. A window
// that holds another party's sort (PerfFix rewrites three) is left to it, whatever the key says. The add-on writes 0
// or 1 while the game code row is offered (a hand-written line is written back to the row's value).
inline constexpr wchar_t INI_OBJECT_LIST_SORT[] = L"ObjectListSort";
inline constexpr int OBJECT_LIST_SORT_DEFAULT = 1;
// A test arm, in [Attila64Plugin] and never written by the add-on: exactly 1, with ObjectListSort (not 0, or no key)
// and Faster Game CPU Code on, has each written list sort window leave its list to the sort that stood there and sort
// a copy with ours (list_sort.hpp CensusListEntry): the differences are counted per window, in one log line at the
// 10,000th and at the 100,000th list, and one frame's lists go to SORT_CENSUS_FILE beside the loader's exe. Not for a
// timed start.
inline constexpr wchar_t INI_SORT_CENSUS[] = L"SortCensus";
inline constexpr wchar_t SORT_CENSUS_FILE[] = L"renodx_attila64_sort_lists.bin";
// Two Shadow Cascades Under Rays for the next start, a whole number (ProfileInt): exactly 1 writes Medium's cascade
// numbers (2, 0) over High's and Max's, anything else (0, absent) keeps the game's. The add-on writes 0 or 1 (1 only
// with its row and the rays' shadows on). Written only on the DirectX 11 route.
inline constexpr wchar_t INI_SHADOW_CASCADES[] = L"ShadowCascades";
// The sprite shadows row's second site for the next start, a whole number (ProfileInt): exactly 1 writes the guard at
// the game's sprite builder too (no shadow-pass build while Shadows Only skips the casters), anything else (0, absent)
// leaves that site checked only.
inline constexpr wchar_t INI_SPRITE_SHADOW_BUILD[] = L"SpriteShadowBuild";
// The animation cache's page count for the next start, a whole number (ProfileInt): 0 (or absent) keeps the game's own
// count, ANIMATION_PAGES_MIN..ANIMATION_PAGES_MAX makes it that many pages (battle and campaign map alike), anything
// else is out of range and keeps the game's. The add-on writes 0, 16, 32 or 64. Written only on the DirectX 11 route.
inline constexpr wchar_t INI_ANIMATION_PAGES[] = L"AnimationPages";
inline constexpr int ANIMATION_PAGES_MIN = 11;  // one more than the game's largest own count
inline constexpr int ANIMATION_PAGES_MAX = 64;
// Fatigue Memo for the next start, a whole number (ProfileInt): the game's fatigue-effect lookups answered from a memo
// of the game's own answers (fatigue_memo.hpp), a piece of its own behind the game code row. 0 leaves its two hooks
// out; any other number, or no key, puts them in when the game code row is in and Faster Game CPU Code is on. On since
// its in-game bars passed (b11 FM1, T-FM2). The add-on writes 0 or 1 while the game code row is offered.
inline constexpr wchar_t INI_FATIGUE_MEMO[] = L"FatigueMemo";
inline constexpr int FATIGUE_MEMO_DEFAULT = 1;
// Parallel Node Clears for the next start, a whole number (ProfileInt): 0 keeps the node clears row's hook on the game's
// own clear (the row is still checked, and in when its checks pass), any other number, or no key, splits the big lists.
// The add-on writes 0 or 1.
inline constexpr wchar_t INI_PARALLEL_NODE_CLEARS[] = L"ParallelNodeClears";
inline constexpr int PARALLEL_NODE_CLEARS_DEFAULT = 1;
// Soldier Pack on Several Cores for the next start, a whole number (ProfileInt): 0 keeps the game's own loop behind the
// bone flush row's hook; 2 is the check mode (each call runs ours, then the game's own, and compares; a test's, never a
// player's); any other number, or no key, runs ours (pack_rows.hpp). On since the ride of 12-24 (R-1542). The add-on
// writes 0 or 1.
inline constexpr wchar_t INI_PACK_ROWS[] = L"PackRows";
inline constexpr int PACK_ROWS_DEFAULT = 1;
inline constexpr int PACK_ROWS_CHECK = 2;
// Pack Only Drawn Soldiers for the next start, a whole number (ProfileInt): 0 has the game pack every listed soldier part
// at a frame's first view; any other number, or no key, only the lists that are drawn (pack_window.hpp). The same picture.
// The add-on writes 0 or 1.
inline constexpr wchar_t INI_PACK_DRAWN_ONLY[] = L"PackDrawnOnly";
inline constexpr int PACK_DRAWN_ONLY_DEFAULT = 1;
// Skip Mouse Picking Lists for the next start, a whole number (ProfileInt): 0 leaves its hook out, so by chance the game
// lists every soldier once more for the mouse; any other number, or no key, keeps those lists empty (pack_window.hpp
// SceneViewsEntry). The same picture. The add-on writes 0 or 1.
inline constexpr wchar_t INI_PICKING_LISTS[] = L"PickingLists";
inline constexpr int PICKING_LISTS_DEFAULT = 1;
// Early Soldier Sort for the next start, a whole number (ProfileInt): 0 leaves its two hooks out, so the
// game starts the soldier lists' sort where it always did; 2 is the check mode (nothing starts early, the soldiers in
// the lists are counted at both places; a test's, never a player's); any other number, or no key, starts it before
// the scene's update (early_sort.hpp). On since the ride of 12-24 (R-1542). The add-on writes 0 or 1.
inline constexpr wchar_t INI_EARLY_SOLDIER_SORT[] = L"EarlySoldierSort";
inline constexpr int EARLY_SOLDIER_SORT_DEFAULT = 1;
inline constexpr int EARLY_SOLDIER_SORT_CHECK = 2;
// List Warm for the next start, a whole number (ProfileInt): 0 prefetches nothing in the list warm row's hook (the row
// is still checked, and in when its checks pass), any other number, or no key, prefetches while Soldier Runs is off (its
// marks load the same data). The add-on writes 0 or 1.
inline constexpr wchar_t INI_LIST_WARM[] = L"ListWarm";
inline constexpr int LIST_WARM_DEFAULT = 1;
// Soldier Runs for the next start, a whole number (ProfileInt): 0 leaves the soldier runs row's two hooks out, so the
// game's loops run as they are (the row is still checked, and in when its checks pass), any other number, or no key, uses
// the marks. The add-on writes 0 or 1.
inline constexpr wchar_t INI_SOLDIER_RUNS[] = L"SoldierRuns";
inline constexpr int SOLDIER_RUNS_DEFAULT = 1;
// A test key of [Attila64Plugin.Values], the ini alone (ProfileInt), read once at init and never written by the
// add-on: how many of the first chunks of soldier parts are checked against the game's own list (soldier_runs.hpp
// End). Without it the first soldier_runs::START_CHECKS big chunks of each start and as many small ones are, with 0 none.
// Rerun it over a whole battle (a number too big to reach) after every loader or PerfFix update: a wrong draw shows
// nowhere else.
inline constexpr wchar_t INI_SOLDIER_RUNS_CHECK[] = L"SoldierRunsCheck";
// Collision Prefetch for the next start, a whole number (ProfileInt): 0 prefetches nothing in the contact split row's
// tick (the split itself stays as its switch says), any other number, or no key, prefetches. The add-on writes 0 or 1.
inline constexpr wchar_t INI_CONTACT_PREFETCH[] = L"ContactPrefetch";
inline constexpr int CONTACT_PREFETCH_DEFAULT = 1;
inline constexpr wchar_t INI_SOUND_GUARD[] = L"SoundGuard";
// Cached Particle Count for the next start, a whole number (ProfileInt): 0 leaves the particle sum row's three hooks
// passing every call on (the row is still checked, and in when its checks pass); any other number, or no key, answers
// a view's second sum of one generation from the first (hooks.hpp ParticleSumEntry), and the first from a thread that has
// counted it ahead (particle_ahead.hpp). On since it was measured in the game (12-24, R-1542). The add-on writes 0 or 1.
inline constexpr wchar_t INI_CACHED_PARTICLE_COUNT[] = L"CachedParticleCount";
inline constexpr int CACHED_PARTICLE_COUNT_DEFAULT = 1;
// Effects on All Cores' two calls for the next start (effect_calls.hpp), whole numbers (ProfileInt), each 0 = the game's
// own call as without this build. The add: any other number, or no key, adds new particles without the loader's lock. The
// type: 1, or no key, lets Automatic decide per effect type, on all cores from EFFECT_TYPE_LIMIT_DEFAULT effects on; 2 to
// EFFECT_TYPE_LIMIT_MAX is another such number (a test: the add-on writes 0 or 1), any other counts as 1. With 0 the rule
// per node runs (hooks.hpp AUTO_ON). 128 is an estimate from what one hand-out costs the main thread, no number measured
// in the game.
inline constexpr wchar_t INI_PARTICLE_ADD[] = L"ParticleAddWithoutLock";
inline constexpr int PARTICLE_ADD_DEFAULT = 1;
inline constexpr wchar_t INI_EFFECT_TYPE_LIMIT[] = L"EffectKindLimit";
inline constexpr int EFFECT_TYPES_DEFAULT = 1;
inline constexpr int EFFECT_TYPE_LIMIT_DEFAULT = 128;
inline constexpr int EFFECT_TYPE_LIMIT_MAX = 1000000;
// Unit Copy for the next start, a whole number (ProfileInt): 0, or no key, keeps the game's own copies in the unit copy
// row's hooks (the row is still checked, and in when its checks pass), any other number copies in the plugin. Off
// until its in-game bar has passed. The add-on writes 0 or 1.
inline constexpr wchar_t INI_UNIT_COPY[] = L"UnitCopy";
inline constexpr int UNIT_COPY_DEFAULT = 0;
// Formation Sort for the next start, a whole number (ProfileInt): 0 keeps the game's own sort behind the formation sort
// row's hook (the row is still checked, and in when its checks pass); 2 is the check mode (each sort runs the game's on
// a copy too and compares; a test's, never a player's); any other number, or no key, runs ours. The add-on writes 0 or
// 1.
inline constexpr wchar_t INI_FORMATION_SORT[] = L"FormationSort";
inline constexpr int FORMATION_SORT_DEFAULT = 1;
inline constexpr int FORMATION_SORT_CHECK = 2;
// A test key of [Attila64Plugin.Values], the ini alone (ProfileInt), read once at init: how many of the first write
// tasks the unit copy checks against the game's own copy (hooks.hpp CheckedCopy), 0..UNIT_COPY_CHECK_MAX; 0, or no
// key, checks none.
inline constexpr wchar_t INI_UNIT_COPY_CHECK[] = L"UnitCopyCheck";
inline constexpr int UNIT_COPY_CHECK_MAX = 65536;
// Step Pieces First for the next start, a whole number (ProfileInt): 0 leaves the game's call as it is (the row is
// still checked, and in when its check passes), any other number, or no key, sends it to ours. On since it was measured
// in the game (12-24, R-1542). The add-on writes 0 or 1.
inline constexpr wchar_t INI_STEP_PIECES_FIRST[] = L"StepPiecesFirst";
inline constexpr int STEP_PIECES_FIRST_DEFAULT = 1;
// A test key of [Attila64Plugin], the ini alone (ProfileInt), read once at init: 1 reads the whole queue before and
// after each move of the step's pieces; one that does not hold gets a line, and every later call is the game's.
inline constexpr wchar_t INI_STEP_PIECES_CHECK[] = L"StepPiecesCheck";
// A test arm of [Attila64Plugin], the ini alone (ProfileInt), read once at init: 0 writes the atan2 sites that have an
// int tail (the form atan2_lrint, game_code.hpp) as plain atan2 sites and places the kernels without that form's two
// edits; any other number, or no key, uses the form. The same results either way; Faster Game CPU Code 0 turns it off
// with the rest of the row.
inline constexpr wchar_t INI_MATHS_LRINT_ARM[] = L"MathsLrintArm";
inline constexpr int MATHS_LRINT_ARM_DEFAULT = 1;
// Faster Soldier Bones of the game code row, a whole number: 0 leaves the game's own multiply of a soldier's bones by the
// bind pose (pose_multiply.hpp); any other number, or no key, uses ours when the game code row is in, Faster Game CPU
// Code is on and AVX2 Game Code is usable. The same results either way. Read once at init from [Attila64Plugin.Values]
// (the add-on's row) and from [Attila64Plugin] (the ini alone, for tests): 0 in either one is off.
inline constexpr wchar_t INI_POSE_MULTIPLY[] = L"PoseMultiply";
inline constexpr int POSE_MULTIPLY_DEFAULT = 1;

// A test arm, in [Attila64Plugin] and never written by the add-on: a number above 0, with ROW_SOLDIER_ID in, has the
// soldier identity's hooks work without the add-on too and keep a row for each submit and each hand-over of
// SOLDIER_LOG_FRAMES frames, from that frame of soldiers on (1: the first), or until the log is full; then they go to
// SOLDIER_ID_LOG_FILE beside the loader's exe, once a run (the file's layout: SoldierLogHeader, then its rows in the
// order they were taken). Not for a timed start.
inline constexpr wchar_t INI_SOLDIER_ID_LOG[] = L"SoldierIdLog";
inline constexpr wchar_t SOLDIER_ID_LOG_FILE[] = L"renodx_attila64_soldier_rows.bin";
// A test arm, in [Attila64Plugin] and never written by the add-on: exactly 1, with ROW_SOLDIER_ID in, has the rigid
// parts' two sites (weapons, shields, a crew's engine) written too, and their keys in the table. Without it they keep the
// game's bytes: nobody looks a rigid object up by its soldier, its last place is found by its place (motion_past.hlsli).
inline constexpr wchar_t INI_SOLDIER_ID_RIGID[] = L"SoldierIdRigid";
inline constexpr std::array<char, 4> SOLDIER_LOG_MAGIC = {'R', 'S', 'I', 'R'};
inline constexpr uint32_t SOLDIER_LOG_VERSION = 2;
inline constexpr uint32_t SOLDIER_LOG_FRAMES = 600;
inline constexpr uint32_t SOLDIER_LOG_HAND_OVER = 0xffffffff;
struct SoldierLogHeader {
  std::array<char, 4> magic = SOLDIER_LOG_MAGIC;
  uint32_t version = SOLDIER_LOG_VERSION;
  uint32_t row_bytes = 0;
  uint32_t first_frame = 0;  // the plugin's number of the first frame logged
  uint64_t rows = 0;
  uint64_t dropped = 0;  // rows past the log's room
};
// One submit as its hook saw it. A hand-over's row has SOLDIER_LOG_HAND_OVER for its index, and: display_frame, the
// game's counter as it stood then (0xffffffff: not readable); drawn_frame, the moves handed over; soldier, the address
// of the game's array of records; place_before, the keys counted, the keys without a slot and the slots; place_after,
// the view's kind, 0 and 1 when the frame went to the add-on's rule (0: the first after a gap, kept back).
struct SoldierLogRow {
  uint32_t frame = 0;          // the plugin's number of the frame
  uint32_t display_frame = 0;  // the game's own counter of the display's frames
  uint32_t index = 0;
  uint32_t drawn_frame = 0;  // the record's last drawn frame, before the call
  uint64_t soldier = 0;      // the address of the game's object for the soldier
  std::array<uint32_t, 3> place_before = {};  // the record's place, its floats' bits, before the call
  std::array<uint32_t, 3> place_after = {};   // and after it
  uint32_t thread = 0;  // the thread the row was taken on (a submit's: one of the game's loop over the soldiers)
  uint32_t reserved = 0;
};

static_assert(std::ranges::find(ROW_INI_KEYS, nullptr) == std::end(ROW_INI_KEYS), "an install key for every row");
static_assert(std::is_standard_layout_v<PassMeasure> && sizeof(PassMeasure) == 16);
static_assert(std::is_standard_layout_v<Callbacks> && std::is_standard_layout_v<Block>);
static_assert(std::is_standard_layout_v<TweakSlot>);
static_assert(std::atomic<uint32_t>::is_always_lock_free && std::atomic<const Callbacks*>::is_always_lock_free);
static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<float>::is_always_lock_free);
static_assert(sizeof(std::atomic<uint32_t>) == 4 && sizeof(std::atomic<uint64_t>) == 8 && sizeof(std::atomic<float>) == 4);
static_assert(offsetof(Block, version) == 0);
static_assert(offsetof(Block, bytes) == 4);
static_assert(offsetof(Block, status) == 8);
static_assert(offsetof(Block, rows_applied) == 12);
static_assert(offsetof(Block, rows_refused) == 16);
static_assert(offsetof(Block, rows_changed) == 20);
static_assert(offsetof(Block, hooks_wanted) == 24);
static_assert(offsetof(Block, calls_in_flight) == 28);
static_assert(offsetof(Block, callbacks) == 32);
static_assert(offsetof(Callbacks, version) == 0);
static_assert(offsetof(Callbacks, bytes) == 4);
// The block is shared only inside the 64-bit game; 32-bit builds include this header for PassMeasure / PassAction (v1 is
// 36 bytes there and the pointers shrink).
static_assert(sizeof(void*) != 8 || (BlockBytes(0) == 0 && BlockBytes(1) == 40 && BlockBytes(2) == 216 && BlockBytes(6) == 224),
              "v1: 40 bytes, v2: 216, v6: 224 in the 64-bit build");
static_assert(sizeof(void*) != 8
              || (offsetof(Block, core_wanted) == 40 && offsetof(Block, rows_tried) == 44
                  && offsetof(Block, core_status) == 48 && offsetof(Block, tweaks_status) == 56
                  && offsetof(Block, tweak_count) == 60 && offsetof(Block, tweaks) == 64 && offsetof(Block, notices) == 72
                  && offsetof(Block, render_core_status) == 76 && offsetof(Block, scales_active) == 80
                  && offsetof(Block, engine_status) == 84 && offsetof(Block, scales) == 88));
static_assert(sizeof(void*) != 8
              || (offsetof(TweakSlot, name) == 0 && offsetof(TweakSlot, value_address) == 8
                  && offsetof(TweakSlot, default_bits) == 16 && offsetof(TweakSlot, written_bits) == 20
                  && offsetof(TweakSlot, type) == 24 && offsetof(TweakSlot, verdict) == 25
                  && offsetof(TweakSlot, restart_only) == 26 && offsetof(TweakSlot, restart_state) == 27
                  && offsetof(TweakSlot, reserved) == 28 && sizeof(TweakSlot) == 32));
static_assert(sizeof(void*) != 8 || (offsetof(Callbacks, before_pack) == 8 && offsetof(Callbacks, pass_begin) == 16
                                     && offsetof(Callbacks, pass_end) == 24 && offsetof(Callbacks, light_row) == 32
                                     && offsetof(Callbacks, soldier_moves) == 40 && offsetof(Callbacks, camera_cut) == 48
                                     && offsetof(Callbacks, ground_tiles) == 56 && sizeof(Callbacks) == 64));
static_assert(std::is_standard_layout_v<GroundTile> && sizeof(GroundTile) == 76);
static_assert(std::is_standard_layout_v<CameraCut> && offsetof(CameraCut, place) == 4 && offsetof(CameraCut, target) == 16
              && offsetof(CameraCut, thread) == 28 && sizeof(CameraCut) == 32);
static_assert(std::is_standard_layout_v<LightIdRow> && std::is_standard_layout_v<LightLogHeader>);
static_assert(offsetof(LightIdRow, entry) == 0 && offsetof(LightIdRow, submit_frame) == 4 && offsetof(LightIdRow, tag) == 8
              && offsetof(LightIdRow, place_bits) == 16 && offsetof(LightIdRow, reach_bits) == 28
              && offsetof(LightIdRow, node) == 32 && offsetof(LightIdRow, place_address) == 40
              && offsetof(LightIdRow, caller_offset) == 48 && offsetof(LightIdRow, flags) == 56
              && offsetof(LightIdRow, thread) == 60 && sizeof(LightIdRow) == 64);
static_assert(offsetof(LightLogHeader, window) == 12 && offsetof(LightLogHeader, rows) == 16
              && offsetof(LightLogHeader, dropped) == 24 && offsetof(LightLogHeader, game_lo) == 32
              && sizeof(LightLogHeader) == 40);
static_assert(std::is_standard_layout_v<SoldierMove> && sizeof(SoldierMove) == 16 && offsetof(SoldierMove, known) == 12);
static_assert(std::is_standard_layout_v<SoldierLogRow> && std::is_standard_layout_v<SoldierLogHeader>);
static_assert(offsetof(SoldierLogHeader, first_frame) == 12 && offsetof(SoldierLogHeader, rows) == 16
              && offsetof(SoldierLogHeader, dropped) == 24 && sizeof(SoldierLogHeader) == 32);
static_assert(offsetof(SoldierLogRow, display_frame) == 4 && offsetof(SoldierLogRow, index) == 8
              && offsetof(SoldierLogRow, drawn_frame) == 12 && offsetof(SoldierLogRow, soldier) == 16
              && offsetof(SoldierLogRow, place_before) == 24 && offsetof(SoldierLogRow, place_after) == 36
              && offsetof(SoldierLogRow, thread) == 48 && sizeof(SoldierLogRow) == 56);
static_assert(SOLDIER_COUNT_MAX < (1u << SOLDIER_INDEX_BITS), "a soldier's index + 1 fits into a slot's `who`");

}  // namespace twattila::attila64_plugin
