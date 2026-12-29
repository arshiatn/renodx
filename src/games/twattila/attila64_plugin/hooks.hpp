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
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <type_traits>
#include <utility>

#include "../prefetch.hpp"
#include "battle_core.hpp"
#include "battle_step.hpp"
#include "early_sort.hpp"
#include "effect_calls.hpp"
#include "effect_times.hpp"
#include "formation_sort.hpp"
#include "game_code.hpp"
#include "ground_tiles.hpp"
#include "hand_over.hpp"
#include "loader_api.h"
#include "model_lods.hpp"
#include "node_clears.hpp"
#include "pack_rows.hpp"
#include "pack_window.hpp"
#include "particle_ahead.hpp"
#include "plugin_block.h"
#include "sites.h"
#include "soldier_id.hpp"
#include "soldier_pool.hpp"
#include "soldier_runs.hpp"
#include "soldiers_out_of_view.hpp"
#include "steady_shadows.hpp"
#include "trampoline.hpp"
#include "wait_count.hpp"

// The plugin's hooks on game code: the shared block, the callback guard and the hook bodies. The game calls them with
// its own (Linux) calling convention; they call the add-on's callbacks and the plugin's own code with the Windows one.
// The unit test runs this file as shipped.
namespace twattila::attila64_plugin {

static Block block;
// What to call for each site's original function (the loader's trampoline), by SiteLabel. Set at init right after the
// loader's hook made the site live: safe because no game code runs before the plugins' inits have returned.
static std::array<void*, LABEL_COUNT> originals = {};
// For the first-call lines; the loader's interface stays valid for the process.
static const LoaderApi* loader = nullptr;
// The sprite shadows row's switch: one byte with a cache line to itself (the type's size is the line's, so the linker
// can put nothing beside it). The row's guards (game_code.hpp SHADOW_GUARDS) read it on the game's threads at every
// call, through its address in their code; no plugin data that is written shares their line.
struct alignas(64) ShadowSwitch {
  uint8_t casters_skipped = 0;
};
static ShadowSwitch shadow_switch;
// That byte once the row's guards are in (set at init); nullptr = the row is out. UnitLodEntry stores the byte only
// through this pointer: while the row is out the byte stays 0, so a guard that a refused put-back left in its site
// passes every call on.
static uint8_t* shadow_guard_switch = nullptr;
// The maths kernels' one-shot bytes (game_code.hpp MathsLatches), written by the kernels on the game's threads through
// their address in the kernels' code, and what TickEntry has logged of them (the game's main thread only).
static game_code::MathsLatches maths_latches;
struct MathsLogged {
  std::array<uint8_t, FORM_COUNT> used = {};
  bool fp_state = false;
};
static MathsLogged maths_logged;
// The sound guard's first-skip byte (sound_guard.hpp): its relay stores 1 here, as a plain byte through this address
// in its code, on the game's sound thread; TickEntry reports it once (the game's main thread only).
static std::atomic<uint8_t> sound_first_skip = 0;
static_assert(sizeof(sound_first_skip) == sizeof(uint8_t));
static bool sound_skip_logged = false;
static std::array<std::atomic_bool, LABEL_COUNT> first_call_logged = {};
// The plugin's code near the game in front of the game code row's stubs as init left it (game_code.hpp
// LEAD_GAP_BYTES): set by main.cpp, `bytes` 0 = nothing to compare; the hash is never logged.
struct NearCodeWatch {
  const uint8_t* start = nullptr;
  size_t bytes = 0;
  uint64_t hash = 0;
  std::atomic_bool compared = false;
};
static NearCodeWatch near_code_watch;

// The game functions' prototypes, typed noexcept: a C++ exception in game code is unwound by the game's own unwinder,
// which cannot pass a frame of ours. The step, model LOD, grass, campaign tree, tick and list warm hooks leave no
// frame of ours while their originals run (a tail call); the pack hook does once the game's code is checked (the upload
// runs under it and under pack_rows.hpp Run; gate 3416d50), the pass hook on measured calls only, the step hook only
// while the hand-over row measures (the HandOverMeasure test key), and the model update hook only while the hand-over
// row's switch is on, and no frame above any of them catches (the generator's catch gate on each site; the model
// update's: gate ce75f0); the unit LOD hook does while a scale of its own is active, and nothing its original calls
// throws (read from the game's code: one direct call and two virtual ones, each with one possible target); the sprite
// site's handler calls no game code. The hand-over points' handlers call game code under their mid-function stubs (the
// unit, hand_over.hpp OnPoint); both sites are in the function 0x574b30, and no frame above it or above the frame
// handler catches (gates 574b30 and 570680). The node clear's handler calls game code from its transcription, and no
// frame above its site catches (gate 33f6f10). The soldier pool's entry (soldier_pool.hpp PoolEntry, a site and step of
// its own) passes on by a tail call; its kernel calls the game's thread index virtual and, when it takes blocks, the
// game's heap under a frame of ours, and no frame above its site catches (gate 353dd70: the entry and its one caller,
// the soldier add function 0x34185f0). The scenery pool's entry (rigid_pool.hpp RigidPoolEntry) the same, on the same
// kernel (block_pool.hpp): gate 33937a0, the entry and its callers, the ten add functions of the rigid and the decal
// list. The vegetation pool's entry (vegetation_pool.hpp VegetationEntry) the same: gate 3542c30, the entry and its
// callers, the grass add function and the two vegetation add functions. The detail pools' two entries
// (detail_pool.hpp DecalDirtPoolEntry, BillboardPoolEntry) the same: gates 3547020 and 3541130, each entry and its
// callers, the two decal-dirt add functions and the billboard add function. So the hook bodies need no landing
// pads, and every function they call is noexcept. The list warm and rigid write hooks call no game code before their
// tail call but on the test key UnitCopyCheck's first tasks, where the game's execute runs under their frame and calls
// only its memcpy import (read: 0x354ca10 and 0x354cfe0 call nothing else; gate 354cfe0); their copy and prefetch are
// inline code of ours (movups, prefetcht0) and, for a record size the game's types do not have, the C library's
// memcpy. The particle sum row's update hook leaves no frame either; its pass hook keeps one around the game's pass while
// a count is out on its thread (gate 3108cd0), its sum hook around the game's sum on a miss and on a checked hit, and no
// frame above either site catches (gate 32fba50). The light identity row's frame
// clear and plain submit hooks leave no frame; its animated and definition submit hooks keep one around the game's
// call while the add-on wants the row, and no frame above any of the four sites catches (gates 3321940, 3321ac0,
// 3320190 and 3321de0). The soldier identity row's submit hook keeps a frame around the game's submit while the row
// works, and no frame above its site or above its one caller, the parallel loop's body, catches (gates a56ad0 and
// a5a9b0); its instance hook leaves none (gate 34185f0). The effect walk hook leaves none but with the test key
// EffectsTimes, whose clock stands around the game's walk (gate 32fbf60); the type call inside that walk the same, and
// the particle add (effect_calls.hpp) calls no game code but by a tail call. The soldier runs row's two loop hooks keep
// one around their copy of the game's loop while the row plays a chunk, and no frame above either site catches (gates
// 354ba30 and 354b670).
// The early soldier sort's two entries (early_sort.hpp SceneUpdateEntry, NodeFreeEntry; sites and a step of their own)
// pass on by a tail call; before it they call the game's task start and task wait under a frame of ours, and no frame
// above either site catches (gates 30b5e20 and 33f9840).
// The formation sort's hook keeps one around the game's position and bearing functions, and in its check mode around the
// game's sort; none of them throws, and no frame above its site catches (gate 7453c0).
// The camera cut row's hook keeps one around the game's update while the add-on wants the row, and no frame above its
// site catches (gate b6c190).
// The steady shadow maps' two hooks keep one around the game's own functions, and no frame above either site catches
// (gates 30e5130 and 30e65e0).
// The ground's two draw functions keep one around the game's draws while the add-on wants the tiles, and no frame above
// either site catches (gates 32eae60 and 32e79d0).
using PackFn = pack_rows::PackFn;
using ViewDrawFn = void(ATTILA64_GAME_CALL*)(void* node, void* context, void* view) noexcept;
using ViewKindFn = uint32_t(ATTILA64_GAME_CALL*)(void* view) noexcept;
// A game task's execute: the task in, a task out (null).
using TaskExecuteFn = void*(ATTILA64_GAME_CALL*)(void* task) noexcept;
// The unit LOD table is returned through `distances` (18 floats, also the return value). The four settings are whole
// registers here so that each reaches the game as it came (it reads 32 and 8 bits of them).
using UnitLodFn = float*(ATTILA64_GAME_CALL*)(float* distances, void* display, uintptr_t quality, uintptr_t second,
                                              uintptr_t third, uintptr_t fourth) noexcept;
using ModelLodFn = void*(ATTILA64_GAME_CALL*)(void* entry, void* next_lod, float distance_squared) noexcept;
using GrassUpdateFn = void(ATTILA64_GAME_CALL*)(uint8_t* scrub) noexcept;
// `flag` is a whole register so that it reaches the game as it came.
using GrassDrawFn = void(ATTILA64_GAME_CALL*)(const uint8_t* node, const uint32_t* model, const float* transform,
                                              void* clip, const uint8_t* params, uintptr_t flag) noexcept;
// The cell's clip state: 48 bytes the game passes by value, on the stack.
struct CellClip {
  std::array<uint64_t, 6> state;
};
using GrassCellFn = void(ATTILA64_GAME_CALL*)(const uint8_t* scrub, const uint8_t* cell, const float* camera,
                                              CellClip clip,
                                              float radius_squared, uintptr_t flag) noexcept;
using CampaignTreeFn = void*(ATTILA64_GAME_CALL*)(const uint8_t* node, const uint32_t* model, void* position,
                                                  uintptr_t fourth, uintptr_t fifth, uintptr_t sixth, float first_float,
                                                  float second_float) noexcept;
using EffectWalkFn = void(ATTILA64_GAME_CALL*)(uint8_t* node, float first_float, float second_float) noexcept;
// The walk's update of one effect type: the type, then the time, the wind and the camera it hands to every effect.
using EffectTypeFn = void(ATTILA64_GAME_CALL*)(uint8_t* type, void* time, void* wind, void* camera) noexcept;
// The game's compare of two counted strings (lengths, then bytes): it only reads, and the order does not matter.
// The view pass (the render's context, viewport and cube face; `face` a whole register so that it reaches the game as it
// came), an effects node's update and its visible particle sum.
using ViewPassFn = void(ATTILA64_GAME_CALL*)(void* render, void* context, const void* viewport, uintptr_t face) noexcept;
using NodeUpdateFn = void(ATTILA64_GAME_CALL*)(uint8_t* node, float step) noexcept;
using ParticleSumFn = uint32_t(ATTILA64_GAME_CALL*)(const uint8_t* node) noexcept;
// The lighting node's frame clear and its three point light submits (d_r1942_1216 5.3 R4 item 2). The plain submit
// takes the place, the colour, the reach, the shadow quality, the falloff and a flag; the animated one the animation's
// parameters, the place and three floats; the one by definition the definition's number, the place and two floats.
// Every whole-number argument is a whole register so that it reaches the game as it came; the results are a register
// passed back as the game left it.
using LightFrameFn = void(ATTILA64_GAME_CALL*)(uint8_t* node) noexcept;
using LightPlainFn = uintptr_t(ATTILA64_GAME_CALL*)(uint8_t* node, const float* place, const float* colour, float reach,
                                                    uintptr_t quality, uintptr_t falloff, uintptr_t flag) noexcept;
using LightAnimatedFn = uintptr_t(ATTILA64_GAME_CALL*)(uint8_t* node, const void* params, const float* place,
                                                       float first, float second, float third, uintptr_t flag) noexcept;
using LightDefinitionFn = uintptr_t(ATTILA64_GAME_CALL*)(uint8_t* node, uintptr_t definition, const float* place,
                                                         float first, float second, uintptr_t flag) noexcept;
// The soldier submit: the display, the soldier, its record, then what is only passed on (the last on the stack).
using SoldierSubmitFn = void(ATTILA64_GAME_CALL*)(const uint8_t* display, const void* soldier, const uint8_t* record,
                                                  uintptr_t handle, const float* first, const float* second, float third,
                                                  float fourth, uintptr_t flag) noexcept;
// The add of a skinned mesh's instance: `rows` are its 12 world row floats; the rest is only passed on. Its last two
// arguments are on the stack: the params' pointer, and a flag the game's function does not read (kept whole all the same).
using SkinnedAddFn = void(ATTILA64_GAME_CALL*)(const void* mesh, const void* handle, void* bones, void* bone_rows,
                                               const float* rows, const void* clip, const void* params,
                                               uintptr_t flag) noexcept;
// The two loops over a chunk of soldier parts, colour and depth: the scene node, its tracker, the part list, the view
// (colour alone) and the range. And the submit function they and others draw through: `start` is the ring offset it
// raises by what it drew.
using SoldierColourFn = void(ATTILA64_GAME_CALL*)(void* node, void* tracker, void* list, void* view, uint32_t begin,
                                                  uint32_t end) noexcept;
using SoldierDepthFn = void(ATTILA64_GAME_CALL*)(void* node, void* tracker, void* list, uint32_t begin,
                                                 uint32_t end) noexcept;
using MeshSubmitFn = void(ATTILA64_GAME_CALL*)(void* mesh, void* context, void* view, void* technique, uint8_t* dirty,
                                               uint32_t count, void* buffer, uint32_t* start, uint32_t flags,
                                               void* state, uint32_t skip_draw) noexcept;
// The tick function returns the tick's result, a dword.
using TickFn = uint32_t(ATTILA64_GAME_CALL*)(uint8_t* battle, void* tick_record) noexcept;
using ModelUpdateFn = hand_over::ModelUpdateFn;

// The soldier instances' write task (the game's parallel copy of each instance's draw data into the ring buffer, run on
// the task threads and the drawing thread right before the drawing thread's draw loop over the same range). Its
// execute reads the range from the task, then the body, the body's instance list and the list's item array.
inline constexpr size_t TASK_RANGE_FIRST = 0x30;  // uint32_t (0x354ca1a)
inline constexpr size_t TASK_RANGE_END = 0x34;    // uint32_t (0x354ca1e, 0x354ca5a)
inline constexpr size_t TASK_BODY = 0x40;         // (0x354ca24)
inline constexpr size_t BODY_LIST = 0x8;          // (0x354ca33)
inline constexpr size_t LIST_ITEMS = 0x8;         // the instance pointers (0x354ca39)
inline constexpr size_t SOLDIER_INSTANCE_BYTES = 0x108;  // the task copies its bytes 0x88..0xff
// The write tasks' target (body +0x0 in both tasks): the record size and the mapped memory of its ring writer. Record
// i goes to memory + (i - first ring index) x size, the product in 32 bits as the game's imul. The rigid instances'
// write task (0x354cfe0) has the same range and body offsets; its records are a pointer array of the target, and its
// first ring index is 0.
inline constexpr size_t BODY_TARGET = 0x0;             // (0x354ca30, 0x354cff7)
inline constexpr size_t BODY_FIRST_RING_INDEX = 0x10;  // uint32_t, the soldier task only (0x354ca49)
inline constexpr size_t TARGET_RECORD_BYTES = 0x74;    // uint32_t (0x354ca44, 0x354d009, 0x354d044)
inline constexpr size_t TARGET_RING_MEMORY = 0x78;     // (0x354ca4f, 0x354d005, 0x354d040)
inline constexpr size_t TARGET_RIGID_RECORDS = 0xd0;   // the rigid task's record pointers (0x354cffa, 0x354d035)
inline constexpr size_t SOLDIER_RECORD_OFFSET = 0x88;  // the record inside a soldier instance (0x354ca28)
// [OURS: the look-ahead of Ainsworth and Jones, "Software Prefetching for Indirect Memory Accesses", CGO 2017; the
// count is the lab cell's pick.]
inline constexpr uint32_t PREFETCH_RECORDS_AHEAD = 8;
// The record sizes of the game's soldier and rigid types (read from the game's ELF): CopyRecords has an inline copy
// for each, and the check line names the ones it saw in this order.
inline constexpr std::array<uint32_t, 7> UNIT_RECORD_SIZES = {120, 112, 108, 64, 56, 28, 16};
// The game code the unit copy stands in for, as FNV-1a (64 bits) of its bytes in memory: each write task's execute
// after the bytes its hook replaces up to its ret, the three copy calls included (another party's call there fails
// the check, and the game's code runs as it is).
inline constexpr std::array<battle_step::CodeRange, 2> UNIT_COPY_CODE_RANGES = {{
    {.address = 0x354ca10 + battle_step::HOOK_BYTES, .length = 0x58, .hash = 0x925b917fc496c93c},
    {.address = 0x354cfe0 + battle_step::HOOK_BYTES, .length = 0x83, .hash = 0x2e8709e1da4e710b},
}};
static_assert(SITES[LABEL_LIST_WARM_ENTRY].address == 0x354ca10 && SITES[LABEL_RIGID_WRITE_ENTRY].address == 0x354cfe0
              && SITES[LABEL_LIST_WARM_ENTRY].length == battle_step::HOOK_BYTES
              && SITES[LABEL_RIGID_WRITE_ENTRY].length == battle_step::HOOK_BYTES);
// The test key UnitCopyCheck reads a task's ring bytes back only up to this many (the ring may be uncached memory,
// slow to read); a bigger task runs the game's execute unchecked.
inline constexpr size_t UNIT_COPY_CHECK_TASK_BYTES = size_t{1} << 20;

inline constexpr size_t NODE_ENABLED_OFFSET = 0x28;             // a byte; the game returns at once when it is 0
using pack_window::VIEW_KIND_SLOT;
// Where the game's pack returns to from its second call per pass, which runs only with items left over after the
// frame's first pack (a big battle's rest, or what lies outside its window: pack_window.hpp).
inline constexpr uintptr_t REST_PACK_RETURN = pack_window::VIEW_PACK_RETURN;
static_assert(SCALE_UNIT_LOD == 0, "the unit LOD scales start at bit 0 and at the table's entry 0");
// The unit LOD table's entry 16 and its scale: the units' shadow distance, which the add-on scales to 0 while its
// Shadows Only skips their casters.
inline constexpr uint32_t UNIT_SHADOW_DISTANCE = 16;
static_assert(UNIT_SHADOW_DISTANCE < SCALE_MODEL_DETAIL, "the units' shadow distance is one of the unit LOD scales");

// The scrub: the scene node that draws a battle's grass and plants. Each frame it takes the cells of its quadtree
// within `radius` metres of the camera; a cell's records (18 bytes each: a position, a slot of the scrub's models, a
// random byte) within that radius go to the model node's draw, each with a bias (its random byte / 255 x `bias`,
// squared, added to its distance squared) that thins the grass out with distance. The draw takes the first enabled LOD
// of the model whose distance squared is above that key; a record past every enabled LOD draws nothing.
inline constexpr size_t SCRUB_RADIUS = 0xd0;      // an int, metres
inline constexpr size_t SCRUB_BIAS = 0xd4;        // a float
inline constexpr size_t SCRUB_NODE = 0xe8;        // the model node its records are drawn through
inline constexpr size_t SCRUB_SLOT_COUNT = 0xf4;  // a uint32_t
inline constexpr size_t SCRUB_SLOTS = 0xf8;       // per slot the model's index in the node, a uint32_t
inline constexpr uint32_t MAX_SCRUB_SLOTS = 256;  // a record's slot is a byte
inline constexpr size_t CELL_RECORD_COUNT = 0x24;
inline constexpr size_t CELL_RECORDS = 0x28;
inline constexpr size_t RECORD_BYTES = 18;
inline constexpr size_t RECORD_SLOT = 0x10;
// The model node: its scene, and a signed square the draw adds to every key.
inline constexpr size_t NODE_SCENE = 0x50;
inline constexpr size_t NODE_LOD_OFFSET = 0xe98;
inline constexpr size_t TRANSFORM_POSITION_X = 0xc;  // y and z 0x10 and 0x20 after it (a 4 x 3 matrix)
inline constexpr size_t PARAMS_BIAS = 0x18;
// The draw's camera: the scene's camera getter (a virtual) returns the camera inside the scene, and that camera's
// position getter (a virtual) copies three floats of it. The no-LOD return below reads them itself, and only while both
// functions hold exactly this code (read every frame) and the scene's and the camera's tables point at them.
inline constexpr size_t SCENE_CAMERA_SLOT = 0x58 / sizeof(void*);
inline constexpr size_t CAMERA_POSITION_SLOT = 0x80 / sizeof(void*);
inline constexpr size_t SCENE_CAMERA = 0x80;
inline constexpr size_t CAMERA_POSITION = 0x10;
inline constexpr uintptr_t GET_SCENE_CAMERA = 0x30b97b0;
inline constexpr uintptr_t GET_CAMERA_POSITION = 0x74ff50;
// sub rdi, -0x80; mov rax, rdi; ret
inline constexpr std::array<uint8_t, 8> GET_SCENE_CAMERA_CODE = {0x48, 0x83, 0xef, 0x80, 0x48, 0x89, 0xf8, 0xc3};
// The camera's +0x10, +0x14 and +0x18 through xmm0 to [rdi], [rdi + 4] and [rdi + 8]; mov rax, rdi; ret
inline constexpr std::array<uint8_t, 33> GET_CAMERA_POSITION_CODE = {
    0xf3, 0x0f, 0x10, 0x46, 0x10, 0xf3, 0x0f, 0x11, 0x07, 0xf3, 0x0f, 0x10, 0x46, 0x14, 0xf3, 0x0f, 0x11,
    0x47, 0x04, 0xf3, 0x0f, 0x10, 0x46, 0x18, 0xf3, 0x0f, 0x11, 0x47, 0x08, 0x48, 0x89, 0xf8, 0xc3};
// The scales that move where grass can be drawn at all: only these cut a cell's radius, or the scrub's.
inline constexpr uint32_t GRASS_REACH_SCALES = (1u << SCALE_GRASS_LOD) | (1u << SCALE_GRASS_RADIUS);
// The grass draw's class is the function its return address lies in (ours, pkgb 4.1: every caller calls through the
// rigid node's vtable, so there is no call site to patch). The grass cell loop (GrassCellEntry's site) holds its one
// call, `call rbx` at 0x33fd9a2 (census pkgbc D2); every other return address is the "other" class: buildings,
// props, terrain decals, campaign buildings and props (census D1: 8 call sites in 7 functions).
inline constexpr uintptr_t GRASS_CELL_LOOP = SITES[LABEL_GRASS_CELL_ENTRY].address;
inline constexpr uintptr_t GRASS_CELL_LOOP_BYTES = 0x33fd9cc - GRASS_CELL_LOOP;  // its last byte 0x33fd9cb

// A scrub's radius and bias as the game set them and as the update hook wrote them, and per slot the radius its
// records need. Written by the scrub's update hook before the game's update starts the cell loop on its task threads,
// read by the cell hook there.
struct ScrubState {
  uint64_t updated = 0;  // ScrubStates::updates at its last update; 0: never used
  int32_t game_radius = 0;
  uint32_t game_bias = 0;  // a float's bits
  int32_t written_radius = 0;
  uint32_t written_bias = 0;
  // Per slot: ceil(sqrt(the model's farthest enabled LOD - min(the node's offset, 0))) + 1 m; 0: no enabled LOD;
  // INT32_MAX: no model, or not below written_radius. slot_count 0: none known.
  uint32_t slot_count = 0;
  std::array<int32_t, MAX_SCRUB_SLOTS> slot_radius = {};
};
// Each scrub's own state, by its address: with one state for all, a second scrub updating in turn with the first would
// have our written radius and bias taken for the game's. A state is claimed at a scrub's first update. States are not
// freed (nothing tells when the game frees a scrub, and a freed scrub's memory mostly keeps the values written last),
// so the table is sized for a long session: SCRUB_STATES states (about 1.1 MiB), found by the address's hash
// (Fibonacci hashing: Knuth, The Art of Computer Programming 3, 6.4) within SCRUB_WINDOW states from its home, so the
// cell hook's search is a few keys. A new scrub takes, of its window's states that may be taken, the one longest
// without an update (a never used one first). A state may be taken when it was never used; or it had no update for
// STALE_SCRUB_UPDATES update calls (a scrub the game draws is updated every frame) and its scrub cannot come back
// holding a value of ours: its last update left the game's own values (1x), or its memory holds neither value written
// last (the game set both again, or the scrub is gone: other memory, or none). A scrub that still holds a written
// value may be alive and idle; with its state gone its next update would take our values for the game's and scale
// them again, so it is never taken. With none to take the scrub keeps the game's radius and bias, one log line says
// so, and its window is searched again only SCRUB_SEARCH_INTERVAL update calls later (the search asks the system
// about each stale scrub's memory).
// Not told apart (it needs both floats' exact bits): a new scrub at a freed one's address whose own radius or bias
// is the value written last there, or the game setting such a value again; that value is taken for ours. No field of
// a scrub is known to stay for its life and differ between scrubs, and a wrong guess there would take our values for
// the game's.
inline constexpr size_t SCRUB_STATE_BITS = 10;
inline constexpr size_t SCRUB_STATES = size_t{1} << SCRUB_STATE_BITS;
inline constexpr size_t SCRUB_WINDOW = 16;
inline constexpr uint64_t STALE_SCRUB_UPDATES = 1u << 20;
inline constexpr uint64_t SCRUB_SEARCH_INTERVAL = 1u << 16;
struct ScrubStates {
  std::shared_mutex mutex;
  uint64_t updates = 0;                                  // every update hook call that ran its body
  std::array<const uint8_t*, SCRUB_STATES> scrubs = {};  // beside the states: the searches read these alone
  // Per home: `updates` at the last search of its window that found no state to take; 0: none yet.
  std::array<uint64_t, SCRUB_STATES> failed_searches = {};
  std::array<ScrubState, SCRUB_STATES> states = {};
};
static ScrubStates scrub_states;
static_assert(std::is_trivially_destructible_v<ScrubStates>);
static_assert(SCRUB_BIAS == SCRUB_RADIUS + sizeof(int32_t), "the take rule reads both in one read");
static std::atomic_bool scrub_refused_logged = false;
// The game's grass reach, logged from the first grass area's update: what backs the add-on's "the game: 200 m".
static std::atomic_bool grass_reach_logged = false;
// The first state of a scrub's window.
static size_t ScrubHome(const uint8_t* scrub) noexcept {
  return static_cast<size_t>((reinterpret_cast<uintptr_t>(scrub) * 0x9e3779b97f4a7307ull) >> (64 - SCRUB_STATE_BITS));
}
// The scrub's state, or SCRUB_STATES with none (the caller holds the lock).
static size_t FindScrubState(const uint8_t* scrub) noexcept {
  const size_t home = ScrubHome(scrub);
  for (size_t step = 0; step < SCRUB_WINDOW; ++step) {
    if (const size_t index = (home + step) % SCRUB_STATES; scrub_states.scrubs[index] == scrub) return index;
  }
  return SCRUB_STATES;
}
// The hooks that write game memory run their bodies from their row's first scale that is not neutral on, for the
// process: back at 1x they write the game's values x 1, the game's bits (the 32-bit add-on's models_scaled).
static std::atomic_bool grass_scaled = false;
static std::atomic_bool objects_scaled = false;  // the grass draw's other class: its LOD scale once not 1x
static std::atomic_bool campaign_trees_scaled = false;
// The model node whose scrub's update has just scaled every slot's model (M04, ours: the update hook states the
// invariant the cell loop's draws read): its draws from the cell loop skip the cache and holds(). The game's task
// start orders the update's store before the loop. The update's holds() per slot still finds a model the game set up
// again within one frame, and a scale changed after the update applies from the next one (a slider drag only).
static std::atomic<const uint8_t*> cells_node = nullptr;

// The LOD Caller Trace (SCALE_CALLER_TRACE, gate GB8): while its bit is set (one frame, the add-on's) the grass draw
// counts its calls per return address; the first call after the bit cleared writes one line and empties the table.
// Ours: the census found 9 call sites, so 16 return addresses hold a frame's callers; others are counted together.
inline constexpr size_t TRACED_CALLERS = 16;
struct CallerTrace {
  std::shared_mutex mutex;
  std::array<uintptr_t, TRACED_CALLERS> return_addresses = {};
  std::array<uint64_t, TRACED_CALLERS> calls = {};
  uint64_t other_calls = 0;  // past the table
};
static CallerTrace caller_trace;
static_assert(std::is_trivially_destructible_v<CallerTrace>);
// Calls counted since the last line; stored under the trace's lock, tested without it beside the bit.
static std::atomic_bool caller_trace_open = false;
// Both camera getters hold their code (the update hook reads it every frame: the loader and other plugins write
// game code after our init too).
static std::atomic_bool camera_getters_read = false;
// The grass draw's code from its entry to its no-LOD return is the code that was read (battle_step::Fnv1a, 32 bits;
// the tests pin the same hash on the game file). Set at init, before the site's hook goes in, and again at game start
// (the loader and other plugins write game code after our init too); the hook's own early return stands on it, as
// the 32-bit add-on's draw_scrub_read.
inline constexpr size_t GRASS_DRAW_NO_LOD_BYTES = 0x110;
inline constexpr uint32_t GRASS_DRAW_NO_LOD_HASH = 0xd7a250e2;
inline constexpr const char* GRASS_DRAW_CODE_LINE =
    "renodx_attila64: grass draw: the game's code is not the code that was read, every draw goes to the game";
static std::atomic_bool grass_draw_code_read = false;

// The soldier draw's per-soldier record (r13 at the sprite site), and the display tables it points at: four sprite
// distances by the soldier's size (0-3; a size past 3 takes 0's), their fade widths 0x10 after them.
inline constexpr size_t SOLDIER_DISPLAY = 0xc8;
inline constexpr size_t SOLDIER_FLAGS = soldier_id::RECORD_FLAGS;  // a byte
// Bit 0 clear = dead, from one reader in the game's code: the function at 0xa56720 takes this record (rdx, kept in
// rbx) and, only with the bit clear (0xa56786), divides the record's float at +0x118 by a game constant (0x4e8861c)
// (elf_sites_test holds the test, the read and the divide). The 32-bit game's flags bit 0 is the same rule. Nothing
// clears the bit itself: every draw copies it (0xa502df) from the record's display node, which the per-soldier update
// fills (0xa8837e, 0xa887e0) from the battle entity's alive byte at +0xf9, set when the entity is made (0x801861) and
// cleared by the two death paths that were read (0x792407, 0xe4d210; the code was not searched for another writer of
// +0xf9); elf_sites_test holds these instructions too.
inline constexpr uint8_t SOLDIER_ALIVE = 1;
inline constexpr size_t DISPLAY_SPRITE_DISTANCES = 0x370;
// A soldier's height by its size, metres: the 32-bit add-on's estimates (graphics_hooks.hpp SOLDIER_HEIGHTS: a foot
// soldier, a rider, an elephant, a gun with its crew).
inline constexpr std::array<float, 4> SOLDIER_HEIGHTS = {1.8f, 2.6f, 4.f, 3.f};

// The add-on's unregister stores nullptr into `callbacks`, then waits (bounded) until `calls_in_flight` is 0
// (plugin_block.h has its rules): with this increment-then-load (seq_cst on both sides) no callback starts after that
// wait ends. Two atomics instead of the style guide's std::shared_mutex, one of the two cases where that rule does not
// fit (the other: the scales, plugin_block.h), because of the bounded wait: an exclusive SRW acquire would hang at exit
// behind a thread that died inside a callback, or behind a lock a callback takes. Close it before calling the game's
// original. (A third case is pending its timing: the fatigue memo's state, fatigue_memo.hpp.)
struct CallbackScope {
  CallbackScope() noexcept {
    block.calls_in_flight.fetch_add(1);
    callbacks = block.callbacks.load();
  }
  ~CallbackScope() { block.calls_in_flight.fetch_sub(1); }
  CallbackScope(const CallbackScope&) = delete;
  CallbackScope& operator=(const CallbackScope&) = delete;

  const Callbacks* callbacks = nullptr;
};

// ROW_PARALLEL_EFFECTS, the walk hook's state. Main only, read from the game's code: the walk has two ways in. One is
// its direct caller, which sits in one virtual slot (+0x70) of the node, and that slot's one call chain starts in the
// game's main. The other is a two-byte jump to the walk at 0x32fbf50, 16 bytes before it, which sits in the node's
// slot +0x140: no call through that slot on an effect node was found (every call and load-then-call of a slot +0x140
// was read; none is in effect or scene code), so it counts as not reached, by search and not by proof. So plain values
// without a lock, and the hook's own thread check below for the second way. The game's start writes loader_value and
// stored on the loader's thread before it sets effects_offered (release); the hook reads them only after its acquire
// load.
//
// The mode is two bits of core_wanted (plugin_block.h): Off = no CORE_EFFECTS, Automatic = both, On = CORE_EFFECTS
// alone. Each walk sets the game's flag for the update the walk then runs: Off = the loader's value, On = 1,
// Automatic = per effect type, or this node's state, by the rule below. The flag is stored only when the target is not
// the plugin's last store, or at the first deciding walk in a new mode that is not Off (the loader's own switches may
// have changed the byte meanwhile; they are not supported in Automatic and On). In Off the plugin stores only to undo
// its own store.
enum EffectsMode : uint8_t {
  EFFECTS_OFF,
  EFFECTS_AUTOMATIC,
  EFFECTS_ON,
};
inline constexpr std::array<const char*, 3> EFFECTS_MODE_WORDS = {"Off", "Automatic", "On"};
[[nodiscard]] constexpr EffectsMode EffectsModeOf(uint32_t wanted) {
  if ((wanted & CORE_EFFECTS) == 0) return EFFECTS_OFF;
  return ((wanted & CORE_EFFECTS_AUTO) != 0) ? EFFECTS_AUTOMATIC : EFFECTS_ON;
}
// In Automatic each effect type decides (EffectTypeEntry); with INI_EFFECT_TYPE_LIMIT 0, or without that hook, the node
// does. The node's rule is the 32-bit add-on's (src/games/twattila/effect_update.hpp, its UnitRule and Automatic L1
// note): each walk sums the node's effect instances with the game's own slot test; the node runs parallel from AUTO_ON
// instances on and serial again below AUTO_OFF, never below AUTO_FLOOR; a table with more slots than TABLE_SLOT_LIMIT
// (particle_ahead.hpp) is not summed. The four numbers are that file's, measured on the 32-bit game's own parallel
// walk: no 64-bit number exists yet. Deviations from it, ours: the state is per node (that file has one walk state: its walk has one node),
// in EFFECT_NODE_LIMIT entries (one walk per node and frame and one place that builds effect nodes, so a battle has
// few); a node beyond them leaves the flag as it is. An entry no walk used for EFFECT_NODE_STALE_WALKS walks is taken
// again (ours: a node dies with its battle, and without it the fifth node of a session would end Automatic for good).
// The walks counted are Automatic's own, so a stretch in Off or On ages no entry. A dead node's pointer is only
// compared, never read; a new node at a dead one's address finds its entry and starts with its state (the threshold
// it meets first is then AUTO_OFF, once).
using particle_ahead::TABLE_SLOT_LIMIT;
inline constexpr uint32_t AUTO_FLOOR = 256;
inline constexpr uint32_t AUTO_ON = 20000;
inline constexpr uint32_t AUTO_OFF = 16000;
inline constexpr size_t EFFECT_NODE_LIMIT = particle_ahead::NODE_LIMIT;
inline constexpr uint64_t EFFECT_NODE_STALE_WALKS = 1024;
struct EffectNode {
  const uint8_t* node = nullptr;  // null: free
  uint64_t walked = 0;            // EffectWalk::walks at its last walk
  bool parallel = false;
};
struct EffectWalk {
  uint8_t loader_value = 0;  // the flag as the loader left it at the game's start
  uint8_t stored = 0;        // the plugin's last store; loader_value before any
  EffectsMode mode = EFFECTS_OFF;  // the last deciding walk's
  bool change_logged = false;      // the first state change's line carries the table's capacity and the sum's time
  bool node_limit_logged = false;
  bool slot_limit_logged = false;
  bool type_logged = false;
  // This walk's types decide where they run (EffectTypeEntry): set at the walk's start, so a mode that changes while it
  // runs changes the next one. Then `stored` is the last type's.
  bool by_type = false;
  // From how many effects on a type runs on all cores in Automatic; 0: the rule per node. Written at the game's start,
  // before effects_offered, with the type call's hook in.
  uint32_t type_limit = 0;
  // The rule's two numbers: written at init (ApplyEffectsLimitKey), before effects_offered.
  uint32_t auto_on = AUTO_ON;
  uint32_t auto_off = AUTO_OFF;
  uint64_t walks = 0;  // in Automatic
  std::array<EffectNode, EFFECT_NODE_LIMIT> nodes = {};
};
static EffectWalk effect_walk;
// The thread of the first offered walk. Ours, not the game's or the loader's: the state above is main-only by what
// was read from the game's code, and the walk's second way in is unreached only by search. A walk on another thread
// would race that state, so it gets the game's walk alone (the flag as it is) and one line. On the read path it is
// one thread id compare per walk and changes nothing: every walk is on this thread.
static std::atomic<DWORD> effect_walk_thread = 0;
static std::atomic_bool effect_thread_logged = false;
// The loader's five guards hold their entries and the game's read of the flag is the code that was read: checked once
// at the game's start (main.cpp). Without it the hook only calls the game's walk.
static std::atomic_bool effects_offered = false;

// ROW_PARTICLE_SUM (Cached Particle Count), its three hooks' state. An effects node's draw into a view asks the game
// for the node's visible particle sum (the sum's one live caller, 0x32fd01c): a walk over every effect instance and
// emitter. With the game's Distortion option on, two views of one frame's pass ask, on unchanged effects; the sum's
// hook answers the second from the first [ours: the 32-bit add-on's Cached Particle Count (engine_code.hpp), with a
// table per node, a second epoch and a sentinel].
// - The generation: one number for the process, moved by a relaxed add on every thread at the start of every view pass
//   (ParticlePassEntry), at every update of an effects node (ParticleEpochEntry) and at every effect walk
//   (EffectWalkEntry: the walk's second way in skips the node update's entry). A kept sum answers only its own node in
//   its own generation, so never across a pass or an update. It starts at 1: 0 marks an empty entry.
// - The table: one entry per effects node, EFFECT_NODE_LIMIT of them on purpose (EffectWalk's fact: a battle has few).
//   Plain values of one thread, the thread of the frame's own pass: the pass hook's call whose return address is
//   FRAME_PASS_RETURN (not the first sum's thread, which could be a load-time thread's render-target pass and would
//   then lock the frames' thread out). A sum on another thread, in the game's debug mode (PARTICLE_DEBUG_FLAG, the
//   sum's own first test: it then answers from another object) or after a sentinel mismatch is the game's alone and
//   keeps nothing. The thread is taken once: a frame's pass on another thread afterwards writes one line.
// - The sentinel [ours]: every SENTINEL_HITS-th hit also runs the game's sum (a prime, so that it goes round every
//   place of a frame's fixed order of nodes and questions); a difference ends the cache for the session with one line.
//   It is a sample: one node's number that is wrong in every frame is found within SENTINEL_HITS frames, a single wrong
//   hit with 1 in SENTINEL_HITS; a stale answer lives until the next epoch (one pass at most) and its caller clamps it.
//   In check mode every hit runs the game's sum, which is returned, a difference is counted, and the sum's time goes
//   into saved_qpc (normal mode reads no clock).
// - The line: the counters go to the log from the pass hook at a frame count: in check mode every CHECK_LINE_FRAMES
//   frames, else at FIRST_LINE_FRAMES frames and at each doubling after it [ours: the game has no battle-end call to
//   hook and a bench ends its run by ending the process, so the line cannot wait for an end; a killed check run's last
//   line lacks fewer than CHECK_LINE_FRAMES frames, and a long session writes about twenty lines]. Log only: nothing
//   reads the counters for a UI.
// - The first sum of a frame, ahead: the frame's own pass hands the nodes of the last one to a thread of the plugin's
//   (particle_ahead.hpp), and a sum it has finished in this generation goes into the table and answers as a hit, so the
//   sentinel and check mode compare it too. That thread's fences are the end of the frame's own pass, every node update
//   and every walk (another pass only starts a generation; the walk's second way in is behind one only while the
//   parallel effects row is in). Its share in the line is ahead / (ahead + late + cancelled): sums, not frames.
inline constexpr uintptr_t FRAME_PASS_RETURN = 0x31055de;    // behind the frame's own call of the view pass (0x31055d9)
inline constexpr uintptr_t PARTICLE_DEBUG_FLAG = 0x526318a;  // a byte: the sum tests it first (0x32fba64)
inline constexpr uint64_t SENTINEL_HITS = 257;
inline constexpr uint64_t CHECK_LINE_FRAMES = 256;
inline constexpr uint64_t FIRST_LINE_FRAMES = 1024;
struct DrawnSum {
  const uint8_t* node = nullptr;
  uint64_t generation = 0;  // 0: empty
  uint32_t value = 0;
};
struct ParticleSum {
  bool on = false;     // the add-on's value key CachedParticleCount; final at init
  bool check = false;  // check mode (RENODX_TW_COUNT_CHECK); final at init
  bool ended = false;  // a sentinel mismatch: the game's sum alone from then on
  bool node_limit_logged = false;
  uint64_t frames = 0;  // the frame's own passes on the sum's thread
  uint64_t frame_generation = 0;  // the last of them
  uint64_t hits = 0;
  uint64_t misses = 0;
  uint64_t mismatches = 0;
  int64_t saved_qpc = 0;  // check mode: the time of the game's sums that ran on hits
  std::array<DrawnSum, EFFECT_NODE_LIMIT> sums = {};
};
static ParticleSum particle_sum;
static std::atomic<uint64_t> particle_generation = 1;
static std::atomic<DWORD> particle_sum_thread = 0;
static std::atomic_bool particle_thread_logged = false;

// The calling site's own line (a row with several sites shows which of them the game called).
static void LogFirstCall(SiteLabel label) noexcept {
  if (first_call_logged[label].load(std::memory_order_relaxed) || first_call_logged[label].exchange(true)) return;
  loader->log("renodx_attila64: %s: first call (thread %lu)", LABEL_WORDS[label], GetCurrentThreadId());
}

// The hooks call only noexcept functions, so nothing can leave them by an exception; they are not marked noexcept
// themselves because clang cannot compile a guaranteed tail call out of a noexcept body (its terminate scope).

// ROW_BONE_FLUSH: the add-on's before_pack, then the game's pack, or the soldier pack's (pack_rows.hpp) while that row
// runs. Without the code check by a tail call, with its own frame, as the game made it. Else:
//
// The window (pack_window.hpp), on the drawing thread alone, which the view draw's hook names: the frame's first pack of
// a node starts and ends where the drawn types do. The game's loop goes on by the whole list's count, so it makes its
// left-over turns with nothing to pack; they are free. A flagged pack keeps the whole list.
//
// `flag` packs one animation a row and clears the row first (the far soldiers' pictures). The game's loop then never
// takes the last part when its animation is not in the texture yet: the row after the first is the end of a call with one
// part left, and the view's own loop repeats that call for ever. The same without the flag for an animation wider than a
// row (the largest of the game and the mods we know takes 241 bones of a row's 256; a new mod's could take more). Parts
// of other lists behind it have hidden this so far. Such a call gets a list of its own with the part in it
// twice, as the game's lists hold parts twice too: the animation has one row, both entries its place. On any thread and
// with the view draw's hook out as well: the picking lists behind the part are empty then too. [OURS OP-350: a fault in
// the game's own loop, no published cure.]
//
// A refused map in the first pack: the game leaves the refused texture's parts in the window its views draw from, with
// whatever the texture held. Empty, as a view's own loop leaves the window then, each view packs its own range. On any
// thread too.
//
// The sticky notice for the add-on's log says that a pack did not fit the textures: the first pack used all of them and
// stands in front of its end, or a view made more calls of its own than there are. (Off the drawing thread and without
// the code check any view's own pack, as before.)
static ATTILA64_GAME_CALL bool PackEntry(void* self, void* context, bool flag, void* list, uint32_t texture,
                                         uint32_t* cursor, uint32_t count, uint32_t* written) {
  using battle_step::At;
  LogFirstCall(LABEL_PACK_ENTRY);
  const auto return_address = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
  const bool checked = pack_window::state.on.load(std::memory_order_acquire);
  const bool watched = checked && pack_window::OnDrawingThread();
  const auto leave_notice = [] {
    if ((block.notices.load(std::memory_order_relaxed) & NOTICE_REST_PACK) == 0) {
      block.notices.fetch_or(NOTICE_REST_PACK, std::memory_order_relaxed);
    }
  };
  if (!watched && return_address == REST_PACK_RETURN) {
    leave_notice();
  }
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_BONE_FLUSH)) != 0) {
    CallbackScope scope;
    if (scope.callbacks != nullptr) {
      scope.callbacks->before_pack();
    }
  }
  auto pack = reinterpret_cast<PackFn>(originals[LABEL_PACK_ENTRY]);
  if (const DWORD main_tid = pack_rows::state.main_tid.load(std::memory_order_acquire); main_tid != 0) {
    pack = reinterpret_cast<PackFn>(&pack_rows::Run);
    if (GetCurrentThreadId() == main_tid) {
      pack_rows::state.return_address = return_address;
    }
  }
  if (!checked) {
    [[clang::musttail]] return pack(self, context, flag, list, texture, cursor, count, written);
  }

  const bool first_pack = return_address == pack_rows::PREPARE_RETURN;
  // A scene node for the two callers the window is for.
  uint8_t* const node = static_cast<uint8_t*>(self) - pack_window::NODE_CACHE;
  pack_window::Node* known = nullptr;
  if (watched && (first_pack || return_address == REST_PACK_RETURN)) {
    if (const auto place = std::ranges::find(pack_window::state.nodes, node, &pack_window::Node::node);
        place != pack_window::state.nodes.end()) {
      known = &*place;
    }
  }
  if (first_pack && known != nullptr) {
    if (std::exchange(known->armed, false)) {
      known->cut = false;
      const uint32_t view_type = known->view_type;
      const uint32_t drawn =
          std::exchange(known->drawn, ((view_type < pack_window::VIEW_TYPES) ? 1u << view_type : 0));
      if (pack_window::views.on) {
        pack_window::LogViews(node, drawn);
      }
      if (pack_window::state.drawn_only && !flag) {
        // Read here, not in front of the view's draw: the game has waited for the list's sort in between.
        const uint32_t* const range_first = &At<uint32_t>(node, pack_window::NODE_RANGE_FIRST);
        const uint32_t* const range_end = &At<uint32_t>(node, pack_window::NODE_RANGE_END);
        uint32_t listed = 0;
        uint32_t left_out = 0;
        bool rising = true;
        for (uint32_t type = 0; type < pack_window::VIEW_TYPES; ++type) {
          if (range_first[type] == range_end[type]) continue;
          rising = rising && range_first[type] >= listed && range_end[type] > range_first[type];
          listed = range_end[type];
          left_out += (((drawn & (1u << type)) == 0) ? range_end[type] - range_first[type] : 0);
        }
        const char* refusal = nullptr;
        if (view_type >= pack_window::VIEW_TYPES) {
          refusal = "a view of no known type";
        } else if (!rising || listed > count) {
          refusal = "the list's ranges are not in order";
        } else if (*cursor != 0 || At<uint32_t>(node, pack_window::NODE_WINDOW_FIRST) != 0) {
          refusal = "the frame's first pack does not start at 0";
        }
        if (refusal == nullptr) {
          uint32_t start = 0;
          uint32_t end = 0;
          for (uint32_t type = view_type; type < pack_window::VIEW_TYPES; ++type) {
            if (range_first[type] == range_end[type]) continue;
            if ((drawn & (1u << type)) == 0) break;
            start = ((end == 0) ? range_first[type] : start);
            end = range_end[type];
          }
          At<uint32_t>(node, pack_window::NODE_WINDOW_FIRST) = start;
          *cursor = start;
          known->end = end;
          known->cut = true;
          // Not in a node's first frame, whose set has not seen every view yet.
          if (known->turned && count >= pack_window::BIG_LIST && !pack_window::state.left_out_logged) {
            pack_window::state.left_out_logged = true;
            loader->log("renodx_attila64: soldiers: %u of %u listed parts left out of the first big frame", left_out, count);
          }
        } else if (!pack_window::state.refusal_logged) {
          pack_window::state.refusal_logged = true;
          loader->log("renodx_attila64: soldiers: the game packs every list of a frame (%s)", refusal);
        }
      }
      known->turned = true;
    }
    if (known->cut) {
      count = std::min(count, known->end);
    }
  }

  const uint32_t first = *cursor;
  bool result = false;
  void* const last_part = ((count - first == 1) ? At<void**>(list, pack_rows::LIST_PARTS)[first] : nullptr);
  if (last_part != nullptr
      && (flag || pack_rows::BonesNeeded(At<uint8_t*>(last_part, pack_rows::PART_ANIMATION))
                      > At<uint32_t>(self, pack_rows::CACHE_ROW_BONES))) {
    std::array<void*, 2> twice = {last_part, last_part};
    struct {
      uint32_t capacity = 2;
      uint32_t count = 2;
      void** parts = nullptr;
    } own_list = {.parts = twice.data()};
    static_assert(offsetof(decltype(own_list), count) == pack_rows::LIST_COUNT
                  && offsetof(decltype(own_list), parts) == pack_rows::LIST_PARTS);
    uint32_t own_cursor = 0;
    result = pack(self, context, flag, &own_list, texture, &own_cursor, own_list.count, written);
    if (own_cursor == own_list.count) {
      ++*cursor;
    }
  } else {
    result = pack(self, context, flag, list, texture, cursor, count, written);
  }
  const uint32_t end = *cursor;
  if (known != nullptr) {
    for (uint32_t type = 0; pack_window::views.on && type < pack_window::VIEW_TYPES; ++type) {
      const uint32_t type_first =
          std::max(first, At<uint32_t>(node, pack_window::NODE_RANGE_FIRST + (type * sizeof(uint32_t))));
      const uint32_t type_end = std::min(end, At<uint32_t>(node, pack_window::NODE_RANGE_END + (type * sizeof(uint32_t))));
      if (type_first >= type_end) continue;
      ++pack_window::views.types[type].calls;
      pack_window::views.types[type].parts += type_end - type_first;
    }
    const uint32_t textures = At<uint32_t>(self, pack_rows::CACHE_TEXTURE_COUNT);
    bool too_big = false;
    if (first_pack) {
      too_big = ++known->first_calls >= textures && result && end < count;
    } else {
      too_big = ++known->view_calls > textures;
    }
    // One animation a row says nothing about the room.
    if (too_big && !flag) {
      leave_notice();
    }
  }
  if (first_pack && !result) {
    At<uint32_t>(node, pack_window::NODE_WINDOW_FIRST) = 0;
    At<uint32_t>(node, pack_window::NODE_WINDOW_END) = 0;
  }
  return result;
}

// ROW_SOLDIER_ID: the newest frame's table and movements to the add-on, once, when its Callbacks have soldier_moves
// (soldier_id.hpp; never a frame after a gap), then the log's row. Asked for at every view's draw, so the frame's first
// one does it, whatever its kind [OURS: the design names the first main view. The views of a frame come after all its
// submits; with shadows on, a shadow map's view comes first and draws the same instances, and in every pass the scene
// draws its models' node before its sprites' node, so the first view of any kind is the first that needs the table].
static void HandOverSoldiers(void* view) noexcept {
  // The newest frame, once: a thread that finds it taken already does nothing.
  const soldier_id::Frame frame = soldier_id::Unpack(soldier_id::state.frame.load(std::memory_order_acquire));
  if (soldier_id::state.handed.exchange(frame.number, std::memory_order_relaxed) == frame.number) return;
  const soldier_id::Table& table = soldier_id::state.tables[frame.number % soldier_id::TABLES];
  const soldier_id::Totals totals = soldier_id::TotalsOf(table);
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_SOLDIER_ID)) != 0 && !frame.gap) {
    CallbackScope scope;
    if (scope.callbacks != nullptr
        && scope.callbacks->bytes >= offsetof(Callbacks, soldier_moves) + sizeof(scope.callbacks->soldier_moves)) {
      scope.callbacks->soldier_moves(frame.number, reinterpret_cast<const SoldierKeySlot*>(table.slots), frame.slots,
                                     table.moves, totals.index_end);
    }
  }
  if (soldier_id::log.rows == nullptr) return;
  soldier_id::LogHandOver(
      frame, totals, reinterpret_cast<ViewKindFn>((*static_cast<void* const* const*>(view))[VIEW_KIND_SLOT])(view),
      loader->log);
}

// ROW_PASS_DRAW, in the game's own order: a node the game would skip never reaches the add-on; then pass_begin decides.
// Only a measured call keeps this frame around the original, and its pass_end runs only with the same Callbacks pointer
// as its pass_begin: an add-on that unregistered, or registered another Callbacks, in between gets none (one that
// registered the same address again tells by its epoch in PassMeasure::reserved). Every call first names the drawing
// thread for the render core (battle_core.hpp), whatever the add-on wants, and hands a finished frame of soldiers over.
static ATTILA64_GAME_CALL void ViewDrawEntry(void* node, void* context, void* view) {
  const auto original = reinterpret_cast<ViewDrawFn>(originals[LABEL_VIEW_DRAW_ENTRY]);
  LogFirstCall(LABEL_VIEW_DRAW_ENTRY);
  battle_core::NoteDrawingThread();
  if (static_cast<uint32_t>(soldier_id::state.frame.load(std::memory_order_relaxed))
      != soldier_id::state.handed.load(std::memory_order_relaxed)) {
    HandOverSoldiers(view);
  }
  const bool enabled = *(static_cast<const uint8_t*>(node) + NODE_ENABLED_OFFSET) != 0;
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_PASS_DRAW)) == 0 || !enabled) {
    if (enabled) {
      pack_window::NoteView(static_cast<uint8_t*>(node), view, true);
    }
    [[clang::musttail]] return original(node, context, view);
  }
  PassMeasure measure = {};
  uint32_t pass_kind = 0;
  PassAction action = PASS_DRAW;
  const Callbacks* begin_callbacks = nullptr;
  {
    CallbackScope scope;
    if (scope.callbacks != nullptr) {
      pass_kind = reinterpret_cast<ViewKindFn>((*static_cast<void* const* const*>(view))[VIEW_KIND_SLOT])(view);
      action = scope.callbacks->pass_begin(pass_kind, &measure);
      begin_callbacks = scope.callbacks;
    }
  }
  pack_window::NoteView(static_cast<uint8_t*>(node), view, action != PASS_SKIP);
  switch (action) {
    case PASS_SKIP:
      return;
    case PASS_DRAW_MEASURED:
      break;
    default:
      [[clang::musttail]] return original(node, context, view);
  }
  original(node, context, view);
  CallbackScope scope;
  if (scope.callbacks == begin_callbacks) {
    scope.callbacks->pass_end(pass_kind, measure);
  }
}

// ROW_CPU_PLACEMENT: the battle step's task, run beside the drawing on one of the game's task threads. The placement
// (battle_core.hpp) reads core_wanted itself and ignores hooks_wanted; then the game's step with its own frame (a tail
// call), so no local with a destructor here. Only while the hand-over row measures (hand_over.hpp) the step is a plain
// call between its two stamps: the frame of ours under it is the catch gate's case (pkge_design.md 12.1).
static ATTILA64_GAME_CALL void* StepTaskEntry(void* task) {
  const auto original = reinterpret_cast<TaskExecuteFn>(originals[LABEL_STEP_ENTRY]);
  LogFirstCall(LABEL_STEP_ENTRY);
  battle_core::OnStepStart(&block, *loader);
  if (!hand_over::state.measuring) {
    [[clang::musttail]] return original(task);
  }
  const int64_t start = hand_over::Now();
  hand_over::NoteStepStart(&hand_over::step_stamps, start, GetCurrentThreadId());
  void* result = original(task);
  hand_over::NoteStepEnd(&hand_over::step_stamps, start, hand_over::Now());
  return result;
}

// False from init on when the add-on's value key ListWarm is 0 (main.cpp): the list warm row's hook then prefetches
// nothing.
static bool list_warm_prefetches = true;
// The unit copy row (ROW_UNIT_COPY). start_pending: the row is in, its value key is not 0, init's code check held and
// no game start has taken it yet (main.cpp). live: both write hooks copy; set at the first game start only, cleared
// for the session by a check that found a difference. checks_left: the test key UnitCopyCheck's tasks not taken yet
// (signed: a taker past the last leaves it below 0). Each is a flag of its own, read relaxed once per task.
struct UnitCopy {
  std::atomic<bool> start_pending = false;
  std::atomic<bool> live = false;
  std::atomic<bool> ring_logged = false;
  std::atomic<int32_t> checks_left = 0;
};
static UnitCopy unit_copy;
// What the test key's checked tasks found, summed when each finishes: a one-shot trace of the first tasks, nothing on
// an unchecked task's path.
struct UnitCopyTally {
  uint32_t finished = 0;
  uint32_t soldier_tasks = 0;
  uint32_t unchecked = 0;
  uint32_t sizes_seen = 0;       // a bit per UNIT_RECORD_SIZES entry, the bit behind them for any other size
  uint64_t bytes_read_back = 0;
  int64_t read_back_ticks = 0;   // QueryPerformanceCounter, summed over the tasks
  bool differs = false;
};
struct UnitCopyCheck {
  std::shared_mutex mutex;
  UnitCopyTally tally;
  uint32_t wanted = 0;  // the test key's count, set at init
};
static UnitCopyCheck unit_copy_check;

// Every cache line of [start, start + bytes), once, rising. The lines are counted: a walk by address would not end for
// a range at the top of the address space. A prefetch writes nothing and cannot fault (Intel SDM PREFETCHh, AMD APM
// PREFETCHlevel).
static void PrefetchLines(uintptr_t start, size_t bytes) noexcept {
  const uintptr_t first_line = start & ~uintptr_t{battle_step::CACHE_LINE_BYTES - 1};
  const size_t lines = (start - first_line + bytes + battle_step::CACHE_LINE_BYTES - 1) / battle_step::CACHE_LINE_BYTES;
  for (size_t line = 0; line < lines; ++line) {
    PrefetchRead(reinterpret_cast<const void*>(first_line + (line * battle_step::CACHE_LINE_BYTES)));
  }
}

// ROW_UNIT_COPY: a write task's copy as the game's loop does it: record `index` from sources[index] + source_offset to
// ring + (index - first_ring_index) x record_bytes, the product in 32 bits as the game's imul. No call per record: the
// game's record sizes are copies the compiler must expand inline (a std::memcpy per case is merged back into one call).
// Records in index order, as the game's loop. The record PREFETCH_RECORDS_AHEAD ahead is prefetched [Ainsworth and
// Jones, CGO 2017]. The sfence orders the stores before the task's completion (the ring may be write-combined memory,
// whose stores are weakly ordered: Intel SDM Vol. 3A 11.3.1). A function of its own, not a lambda of CopyTaskRecords:
// the lab builds this text as its kernel (lab_kernel.py cuts it) and gate3.py reads it by name: its second caller.
static void CopyRecords(uint8_t* ring, const uint8_t* const* sources, size_t source_offset, uint32_t first, uint32_t end,
                        uint32_t first_ring_index, uint32_t record_bytes) noexcept {
  for (uint32_t index = first; index < end; ++index) {
    if (end - index > PREFETCH_RECORDS_AHEAD) {
      PrefetchLines(reinterpret_cast<uintptr_t>(sources[index + PREFETCH_RECORDS_AHEAD]) + source_offset, record_bytes);
    }
    uint8_t* destination = ring + static_cast<uint32_t>((index - first_ring_index) * record_bytes);
    const uint8_t* source = sources[index] + source_offset;
    // UNIT_RECORD_SIZES, each with a constant size (the builtin takes no other); any other size is copied too.
    switch (record_bytes) {
      case 120:
        __builtin_memcpy_inline(destination, source, 120);
        break;
      case 112:
        __builtin_memcpy_inline(destination, source, 112);
        break;
      case 108:
        __builtin_memcpy_inline(destination, source, 108);
        break;
      case 64:
        __builtin_memcpy_inline(destination, source, 64);
        break;
      case 56:
        __builtin_memcpy_inline(destination, source, 56);
        break;
      case 28:
        __builtin_memcpy_inline(destination, source, 28);
        break;
      case 16:
        __builtin_memcpy_inline(destination, source, 16);
        break;
      default:
        std::memcpy(destination, source, record_bytes);
        break;
    }
  }
  _mm_sfence();
}

// Whether both write tasks' executes in memory are the code that was read: at init, and again at the game's start
// (another party may write after our init).
[[nodiscard]] static bool CheckUnitCopyCode(const LoaderApi& api) noexcept {
  return battle_step::CheckCodeRanges(UNIT_COPY_CODE_RANGES, {},
                                      "renodx_attila64: unit copy: game code differs (%#x+%#x)", api);
}

// A live write task's range, for both write hooks: copied by CopyRecords, and the game's execute does not run (null
// is what it returns, 0x354ca60 and 0x354d05b). The first call logs the ring's pages, once. A task the test key
// UnitCopyCheck takes is checked instead: its range goes into a block of ours, then the game's execute runs as an
// ordinary call and writes the ring, then each record at its ring address is compared with the block's. The task that
// finishes the key's count logs the check's one line (no check still runs by then); a difference logs its own line
// and ends the unit copy for the session. The line's read-back time tells the ring's cache type, which its pages'
// protection does not: uncached memory reads many times slower than a block of ours.
static void* CopyTaskRecords(void* task, SiteLabel label, uint8_t* ring, const uint8_t* const* sources,
                             size_t source_offset, uint32_t first, uint32_t end, uint32_t first_ring_index,
                             uint32_t record_bytes) noexcept {
  if (!unit_copy.ring_logged.load(std::memory_order_relaxed) && !unit_copy.ring_logged.exchange(true)) {
    MEMORY_BASIC_INFORMATION pages = {};
    VirtualQuery(ring, &pages, sizeof(pages));
    loader->log("renodx_attila64: unit copy: ring memory protect %#lx, type %#lx (its pages, not its cache type)",
                pages.Protect, pages.Type);
  }
  if (unit_copy.checks_left.load(std::memory_order_relaxed) <= 0
      || unit_copy.checks_left.fetch_sub(1, std::memory_order_relaxed) <= 0) {
    CopyRecords(ring, sources, source_offset, first, end, first_ring_index, record_bytes);
    return nullptr;
  }
  const size_t block_bytes = size_t{end - first} * record_bytes;
  uint8_t* block = nullptr;
  if (block_bytes != 0 && block_bytes <= UNIT_COPY_CHECK_TASK_BYTES) {
    block = static_cast<uint8_t*>(VirtualAlloc(nullptr, block_bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  }
  if (block != nullptr) {
    CopyRecords(block, sources, source_offset, first, end, first, record_bytes);
  }
  void* const result = reinterpret_cast<TaskExecuteFn>(originals[label])(task);
  uint32_t differing_record = end;  // `end`: none
  LARGE_INTEGER read_start = {};
  LARGE_INTEGER read_end = {};
  if (block != nullptr) {
    QueryPerformanceCounter(&read_start);
    for (uint32_t index = first; index < end; ++index) {
      if (std::memcmp(ring + static_cast<uint32_t>((index - first_ring_index) * record_bytes),
                      block + (size_t{index - first} * record_bytes), record_bytes)
          != 0) {
        differing_record = index;
        break;
      }
    }
    QueryPerformanceCounter(&read_end);
    VirtualFree(block, 0, MEM_RELEASE);
  }
  const bool soldier_task = (label == LABEL_LIST_WARM_ENTRY);
  UnitCopyTally tally;
  {
    const std::unique_lock lock(unit_copy_check.mutex);
    UnitCopyTally* sum = &unit_copy_check.tally;
    ++sum->finished;
    sum->soldier_tasks += soldier_task ? 1 : 0;
    sum->differs = sum->differs || differing_record != end;
    if (block != nullptr) {
      sum->sizes_seen |= 1u << (std::ranges::find(UNIT_RECORD_SIZES, record_bytes) - UNIT_RECORD_SIZES.begin());
      sum->bytes_read_back += block_bytes;
      sum->read_back_ticks += read_end.QuadPart - read_start.QuadPart;
    } else {
      ++sum->unchecked;
    }
    tally = *sum;
  }
  if (differing_record != end) {
    unit_copy.live.store(false, std::memory_order_relaxed);
    loader->log("renodx_attila64: unit copy: check: differs (size %u, record %u of a %s task), the game's copies run",
                record_bytes, differing_record, (soldier_task ? "soldier" : "rigid"));
  } else if (tally.finished == unit_copy_check.wanted && !tally.differs) {
    char sizes[48] = {};
    size_t sizes_length = 0;
    for (size_t size = 0; size < UNIT_RECORD_SIZES.size(); ++size) {
      if ((tally.sizes_seen & (1u << size)) != 0) {
        sizes_length += std::max(0, std::snprintf(sizes + sizes_length, sizeof(sizes) - sizes_length, " %u",
                                                  UNIT_RECORD_SIZES[size]));
      }
    }
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    loader->log("renodx_attila64: unit copy: check: %u tasks (soldier %u, objects %u), record sizes%s%s, 0 differ, "
                "%llu KB read back in %lld ms, %u unchecked",
                tally.finished, tally.soldier_tasks, tally.finished - tally.soldier_tasks, sizes,
                (((tally.sizes_seen >> UNIT_RECORD_SIZES.size()) != 0) ? " other" : ""),
                static_cast<unsigned long long>(tally.bytes_read_back / 1024),
                static_cast<long long>((tally.read_back_ticks * 1000) / frequency.QuadPart), tally.unchecked);
  }
  return result;
}

// ROW_LIST_WARM: before the game's write task copies its range, every cache line of each instance in the range is
// prefetched on this thread, so that the drawing thread's draw loop over the same range, right after the write, gets
// them from this core's L2 by a transfer inside the core complex (or from its L3 after an eviction) instead of memory
// [OURS: helper-thread prefetching (Collins et al., ISCA 2001) placed in the game's own parallel phase]. It reads only
// what the game's task reads next. While the soldier runs row is live (ROW_SOLDIER_RUNS), the range's parts that can
// start a new draw are marked instead (soldier_runs.hpp MarkRuns; it also reads the part before the range and the
// meshes): the drawing thread then reads the marked parts alone, and the marks and the copy load every line the
// prefetch would, for a chunk that is left to the game's loop too. While the unit copy is live (ROW_UNIT_COPY), the
// range is copied here and the game's execute does not run; else the game's task with its own frame (a tail call).
static ATTILA64_GAME_CALL void* ListWarmEntry(void* task) {
  LogFirstCall(LABEL_LIST_WARM_ENTRY);
  const uint32_t first = battle_step::At<uint32_t>(task, TASK_RANGE_FIRST);
  const uint32_t end = battle_step::At<uint32_t>(task, TASK_RANGE_END);
  const bool copies = unit_copy.live.load(std::memory_order_relaxed);
  const bool runs = soldier_runs::state.live.load(std::memory_order_acquire);
  // The game reads the body only for a range that is not empty (0x354ca22); `<` keeps these loops bounded where the
  // game's `!=` would not, and a reversed range runs the game's own code.
  if (first < end && (list_warm_prefetches || copies || runs)) {
    void* body = battle_step::At<void*>(task, TASK_BODY);
    void* list = battle_step::At<void*>(body, BODY_LIST);
    const uint8_t* const* const instances = battle_step::At<const uint8_t* const*>(list, LIST_ITEMS);
    if (runs) {
      soldier_runs::MarkRuns(list, instances, first, end, battle_step::At<uint32_t>(body, BODY_FIRST_RING_INDEX));
    } else if (list_warm_prefetches) {
      for (uint32_t index = first; index < end; ++index) {
        // 5 lines at 8-byte alignment, 6 at worst.
        PrefetchLines(reinterpret_cast<uintptr_t>(instances[index]), SOLDIER_INSTANCE_BYTES);
      }
    }
    if (copies) {
      void* target = battle_step::At<void*>(body, BODY_TARGET);
      return CopyTaskRecords(task, LABEL_LIST_WARM_ENTRY, battle_step::At<uint8_t*>(target, TARGET_RING_MEMORY),
                             instances, SOLDIER_RECORD_OFFSET, first, end,
                             battle_step::At<uint32_t>(body, BODY_FIRST_RING_INDEX),
                             battle_step::At<uint32_t>(target, TARGET_RECORD_BYTES));
    }
  }
  [[clang::musttail]] return reinterpret_cast<TaskExecuteFn>(originals[LABEL_LIST_WARM_ENTRY])(task);
}

// ROW_SOLDIER_RUNS: the drawing thread's loops over a chunk of soldier parts. A chunk the row plays goes to our copy of
// the game's loop (soldier_runs.hpp PlaceCopies) as the list of its heads alone, or, while it is checked, as it is; any
// other to the game's loop. The copies' draws come to CountedSubmit; nobody else's do.
static ATTILA64_GAME_CALL void SoldierColourLoopEntry(void* node, void* tracker, void* list, void* view, uint32_t begin,
                                                      uint32_t end) {
  LogFirstCall(LABEL_SOLDIER_COLOUR_LOOP);
  const auto original = reinterpret_cast<SoldierColourFn>(originals[LABEL_SOLDIER_COLOUR_LOOP]);
  if (soldier_runs::Begin(tracker, list, begin, end, *loader)) {
    const auto copy = reinterpret_cast<SoldierColourFn>(soldier_runs::state.copies[soldier_runs::LOOP_COLOUR]);
    if (soldier_runs::state.check != nullptr) {
      copy(node, tracker, list, view, begin, end);
    } else {
      copy(node, tracker, &soldier_runs::state.short_list, view, 0, soldier_runs::state.head_count);
    }
    soldier_runs::End(*loader);
    return;
  }
  [[clang::musttail]] return original(node, tracker, list, view, begin, end);
}
static ATTILA64_GAME_CALL void SoldierDepthLoopEntry(void* node, void* tracker, void* list, uint32_t begin, uint32_t end) {
  LogFirstCall(LABEL_SOLDIER_DEPTH_LOOP);
  const auto original = reinterpret_cast<SoldierDepthFn>(originals[LABEL_SOLDIER_DEPTH_LOOP]);
  if (soldier_runs::Begin(tracker, list, begin, end, *loader)) {
    const auto copy = reinterpret_cast<SoldierDepthFn>(soldier_runs::state.copies[soldier_runs::LOOP_DEPTH]);
    if (soldier_runs::state.check != nullptr) {
      copy(node, tracker, list, begin, end);
    } else {
      copy(node, tracker, &soldier_runs::state.short_list, 0, soldier_runs::state.head_count);
    }
    soldier_runs::End(*loader);
    return;
  }
  [[clang::musttail]] return original(node, tracker, list, begin, end);
}
// A call with no parts (the game makes them at a mesh whose first part has a shader set) passes as it is.
static ATTILA64_GAME_CALL void CountedSubmit(void* mesh, void* context, void* view, void* technique, uint8_t* dirty,
                                             uint32_t count, void* buffer, uint32_t* start, uint32_t flags, void* state,
                                             uint32_t skip_draw) {
  if (count != 0) {
    count = soldier_runs::ExpandRuns(mesh, count, start);
  }
  [[clang::musttail]] return reinterpret_cast<MeshSubmitFn>(soldier_runs::MESH_SUBMIT)(
      mesh, context, view, technique, dirty, count, buffer, start, flags, state, skip_draw);
}

// ROW_UNIT_COPY: the rigid instances' write task (all rigid types share it). While the unit copy is live its range is
// copied here and the game's execute does not run; else the game's task with its own frame (a tail call). The game
// reads the body only for a range that is not empty (0x354cff1), and a reversed range runs the game's own code.
static ATTILA64_GAME_CALL void* RigidWriteEntry(void* task) {
  LogFirstCall(LABEL_RIGID_WRITE_ENTRY);
  const uint32_t first = battle_step::At<uint32_t>(task, TASK_RANGE_FIRST);
  const uint32_t end = battle_step::At<uint32_t>(task, TASK_RANGE_END);
  if (first < end && unit_copy.live.load(std::memory_order_relaxed)) {
    void* body = battle_step::At<void*>(task, TASK_BODY);
    void* target = battle_step::At<void*>(body, BODY_TARGET);
    return CopyTaskRecords(task, LABEL_RIGID_WRITE_ENTRY, battle_step::At<uint8_t*>(target, TARGET_RING_MEMORY),
                           battle_step::At<const uint8_t* const*>(target, TARGET_RIGID_RECORDS), 0, first, end, 0,
                           battle_step::At<uint32_t>(target, TARGET_RECORD_BYTES));
  }
  [[clang::musttail]] return reinterpret_cast<TaskExecuteFn>(originals[LABEL_RIGID_WRITE_ENTRY])(task);
}

// ROW_HAND_OVER. The tick function, on the game's main thread: the first one compares the near code init noted, once;
// every one logs what is new in the maths kernels' latches (the game code row's; here because this hook runs on every
// battle tick), and the sound guard's first skip, once;
// while the row measures, its entry is one tick of the 1000-tick line (a point's unit's tick counted as the
// points'); then the game's tick with its own frame (a tail call).
static ATTILA64_GAME_CALL uint32_t TickEntry(uint8_t* battle, void* tick_record) {
  LogFirstCall(LABEL_TICK_ENTRY);
  if (near_code_watch.bytes != 0 && !near_code_watch.compared.load(std::memory_order_relaxed)
      && !near_code_watch.compared.exchange(true)) {
    loader->log("renodx_attila64: near code before the game code row %s since init",
                (battle_step::Fnv1a<uint64_t>(near_code_watch.start, near_code_watch.bytes) == near_code_watch.hash
                     ? "unchanged"
                     : "CHANGED"));
  }
  // The maths kernels' latches (game_code.hpp): which forms' fast paths have stored a result, whenever that changed
  // (at most one line a form), and once the FP state of a call that missed the fast path's gate.
  std::array<uint8_t, FORM_COUNT> maths_used = {};
  for (size_t form = 0; form < FORM_COUNT; ++form) {
    maths_used[form] = maths_latches.used[form].load(std::memory_order_relaxed);
  }
  if (maths_used != maths_logged.used) {
    maths_logged.used = maths_used;
    // atan2_lrint last: with it on, the battle step's atan2 sites set it and only the display's set atan2.
    loader->log("renodx_attila64: game code: x87 maths used (atan2 %d, sincos %d, atan_i16 %d, sin %d, atan2_lrint %d)",
                maths_used[FORM_ATAN2], maths_used[FORM_SINCOS], maths_used[FORM_ATAN_I16], maths_used[FORM_SIN],
                maths_used[FORM_ATAN2_LRINT]);
  }
  if (!maths_logged.fp_state && maths_latches.fp_state_seen.load(std::memory_order_relaxed) != 0) {
    maths_logged.fp_state = true;
    loader->log("renodx_attila64: game code: x87 maths found cw 0x%x mxcsr 0x%x",
                maths_latches.fp_control_word.load(std::memory_order_relaxed),
                maths_latches.mxcsr.load(std::memory_order_relaxed));
  }
  // "Skipped", not a crash stopped: with both gains zero the game's mix returns without touching its buffers, and the
  // relay skips such a call too.
  if (!sound_skip_logged && sound_first_skip.load(std::memory_order_relaxed) != 0) {
    sound_skip_logged = true;
    loader->log("renodx_attila64: sound guard: a mix with a null buffer was skipped (first time since start)");
  }
  if (hand_over::state.measuring) {
    hand_over::OnTick(&hand_over::state, &hand_over::step_stamps, block, battle, hand_over::Now(), *loader);
  }
  [[clang::musttail]] return reinterpret_cast<TickFn>(originals[LABEL_TICK_ENTRY])(battle, tick_record);
}

// ROW_HAND_OVER: the battle's model update, which the game's frame handler calls at the frame's top (in a loop, until
// no tick is due) and each of the row's points calls at most once (hand_over.hpp OnPoint). Its first-call line names
// its thread.
// - While the row's switch is off, or the game's code is not the code that was read (the row out too), the call is
//   passed on as it came (a tail call: no frame of ours for a player with the row off; ours).
// - While it is on, the hook counts the frame, calls the game's function from a frame of ours (gate ce75f0) and notes
//   what the frame's top did, for the points (pkge_design.md 12.2, pkge_addendum_e3.md 8.3).
// - A result a point's unit could not finish (the stash) is returned to the frame handler in place of a call.
static ATTILA64_GAME_CALL void* ModelUpdateEntry(void* result, void* handler) {
  const auto original = reinterpret_cast<ModelUpdateFn>(originals[LABEL_CHECK_ENTRY]);
  LogFirstCall(LABEL_CHECK_ENTRY);
  hand_over::State* point = &hand_over::state;
  // The unit's own check (src: pkge_addendum_e3.md 8.3): neither a frame's top nor the stash's taker.
  if (point->in_unit) {
    [[clang::musttail]] return original(result, handler);
  }
  // src: pkge_design.md 12.2: a call after a point ran is the next frame's top; the calls of one top's loop (the
  // zero-length runs make many) are one frame.
  if (point->point_passed) {
    point->point_passed = false;
    point->handed = false;
    ++point->top_frame;
  }
  // Another handler is another battle.
  const bool new_handler = (handler != point->handler);
  if (new_handler) {
    point->refusal_logged = false;
    point->next_arm = hand_over::TRACE_FIRST_TICK;
    point->armed = false;
  }
  point->handler = static_cast<uint8_t*>(handler);
  point->thread = GetCurrentThreadId();
  // What a result of the frame's top means for this frame's points (pkge_addendum_e3.md 5.2.2 / 5.2.3).
  const auto note_top = [point](void* top_result) {
    point->handed = point->handed || battle_step::At<uint8_t>(top_result, hand_over::RESULT_TICKED) != 0;
    point->top_next = battle_step::At<uint64_t>(top_result, hand_over::RESULT_NEXT);
    point->top_code = battle_step::At<uint32_t>(top_result, hand_over::RESULT_CODE);
    point->top_end = battle_step::At<uint8_t>(top_result, hand_over::RESULT_END);
  };
  // The stash (pkge_addendum_e3.md 5.3.1; ours): before the switch's test, since a stash must reach the frame handler
  // even when the player turned the row off in between. Delivered only to the handler, battle and tick number it
  // was made under (ours: a later battle may get the same addresses, and a stashed battle end must never reach it;
  // the tick number's only writer is the sync, which a stash skips). Ours on top of those three (a later battle can
  // get the same two addresses and stand at the same tick number, 0): never across a change of the top's handler,
  // and only to the handler the frame manager runs now. Every load goes through this call's handler, and only once
  // it is the stash's and the manager's: the stash's own pointers are compared, never loaded through.
  if (point->stash.valid) {
    point->stash.valid = false;
    auto* const manager = *reinterpret_cast<uint8_t* const*>(hand_over::MANAGER_POINTER);
    if (!new_handler && point->stash.handler == handler && manager != nullptr
        && hand_over::TopHandler(manager) == handler) {
      auto* const battle = battle_step::At<uint8_t*>(handler, hand_over::HANDLER_BATTLE);
      if (point->stash.battle == battle
          && point->stash.tick == battle_step::At<uint32_t>(battle, hand_over::BATTLE_TICK_NUMBER)) {
        // The frame handler goes on as after a call of its own: its add, its span and sync, its own exit.
        std::memcpy(result, point->stash.bytes.data(), point->stash.bytes.size());
        note_top(result);
        // Ours: the one part of the row that no other line shows in a bench.
        if (point->measuring) {
          loader->log("renodx_attila64: hand-over: stash taken (code %u, end %u)", point->top_code,
                      uint32_t{point->top_end});
        }
        return result;
      }
    }
    loader->log("renodx_attila64: hand-over: stash dropped (another battle)");
  }
  // The switch off (the row Off, or the code not as read). Nothing here loads through `handler`.
  const bool code_read = hand_over::code_read.load(std::memory_order_relaxed);
  if (!code_read || (block.core_wanted.load(std::memory_order_relaxed) & CORE_HAND_OVER_POINT) == 0) {
    // Ours: a frame's top that was not watched gets no point (R1 holds when the switch turns on between the top and
    // a point; and the second point's bit acts only with the switch on at the frame's top).
    point->handed = true;
    if (code_read) {
      battle_step::SetLane(&block, ENGINE_OFF, ENGINE_HAND_OVER_SHIFT);
    }
    [[clang::musttail]] return original(result, handler);
  }
  // src: pkge_design.md 8.3 R6: off in a multiplayer battle.
  auto* const battle = battle_step::At<uint8_t*>(handler, hand_over::HANDLER_BATTLE);
  if (battle_step::At<uint64_t>(battle, hand_over::BATTLE_MULTIPLAYER) != 0) {
    battle_step::SetLane(&block, ENGINE_MULTIPLAYER, ENGINE_HAND_OVER_SHIFT);
  } else if (const uint32_t lane =
                 (block.engine_status.load(std::memory_order_relaxed) >> ENGINE_HAND_OVER_SHIFT) & ENGINE_LANE_MASK;
             lane == ENGINE_OFF || lane == ENGINE_MULTIPLAYER) {
    battle_step::SetLane(&block, ENGINE_NOT_USED_YET, ENGINE_HAND_OVER_SHIFT);
  }
  void* const returned = original(result, handler);
  note_top(result);
  // The trace's arming (hand_over.hpp TRACE_FIRST_TICK), bench only. `battle` was loaded before the check: the frame
  // handler still runs this handler, whatever the result says.
  if (point->measuring) {
    point->top_tick = battle_step::At<uint32_t>(battle, hand_over::BATTLE_TICK_NUMBER);
    if (!point->armed && point->next_arm <= hand_over::TRACE_LAST_TICK && point->top_tick >= point->next_arm) {
      point->armed = true;
      point->armed_frames = 0;
      point->next_arm += hand_over::TRACE_TICK_STEP;
    }
  }
  return returned;
}

// ROW_HAND_OVER's point sites by point index, inside the frame's draw before and after its engine draw: the one place
// that says which site is which point (the handlers, their gates and their first-call lines all read it).
static constexpr std::array<SiteLabel, hand_over::POINT_COUNT> POINT_LABELS = {LABEL_HANDOVER_POINT_1,
                                                                               LABEL_HANDOVER_POINT_2};
// Either point's handler: called by its site's stub (trampoline.hpp) once a frame, and only while the point's own bit
// is set in core_wanted (MID_SITE_GATES); with it clear the game's own two instructions run with no call. It reads no
// register and leaves `resume` alone: the trampoline runs the site's instructions after it.
template <size_t POINT_INDEX>
static ATTILA64_GAME_CALL void HandOverPointHandler(trampoline::MidContext* /*context*/) noexcept {
  LogFirstCall(POINT_LABELS[POINT_INDEX]);
  hand_over::OnPoint(&hand_over::state, &block, *loader, POINT_INDEX);
}

// The scale rows. Each hook first tests its own bits of scales_active: with none set the game's call goes on as it
// came (a tail call with the incoming registers, no frame of ours), so 1x is the game's result by construction. With
// some set, only the values whose own bit is set change.

// ROW_UNIT_LOD: the game's 18 unit LOD distances, then entries 0-16 x their scales (17, the cap, stays). The 32-bit
// add-on's OnUnitDistances (graphics_hooks.hpp) is the same `min(distance x scale, FLT_MAX)` per entry; there every
// entry is multiplied once any row is active, here only the entries whose scale is not neutral.
static ATTILA64_GAME_CALL float* UnitLodEntry(float* distances, void* display, uintptr_t quality, uintptr_t second,
                                              uintptr_t third, uintptr_t fourth) {
  const auto original = reinterpret_cast<UnitLodFn>(originals[LABEL_UNIT_LOD_ENTRY]);
  LogFirstCall(LABEL_UNIT_LOD_ENTRY);
  const uint32_t active = block.scales_active.load(std::memory_order_relaxed) & UNIT_LOD_SCALES;
  // The sprite shadows row's switch (pkgb_addendum_s0c.md R01): on while the units' shadow distance is scaled to 0,
  // which is the add-on's Shadows Only skipping their casters (only with the rays on). Off while the row is in
  // rows_changed: a guard site or its held code changed after init, so the guards' results are no longer the game's.
  // Stored on a change only: the guards read the byte's cache line on the game's threads at every call.
  if (shadow_guard_switch != nullptr) {
    const uint8_t casters_skipped =
        (((active & (1u << UNIT_SHADOW_DISTANCE)) != 0
          && block.scales[UNIT_SHADOW_DISTANCE].load(std::memory_order_relaxed) == 0.f
          && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_SPRITE_SHADOWS)) == 0)
             ? 1
             : 0);
    if (*shadow_guard_switch != casters_skipped) {
      *shadow_guard_switch = casters_skipped;
    }
  }
  if (active == 0) {
    [[clang::musttail]] return original(distances, display, quality, second, third, fourth);
  }
  float* filled = original(distances, display, quality, second, third, fourth);
  for (uint32_t index = SCALE_UNIT_LOD; index < SCALE_MODEL_DETAIL; ++index) {
    if ((active & (1u << index)) != 0) {
      filled[index] = std::min(filled[index] * block.scales[index].load(std::memory_order_relaxed), FLT_MAX);
    }
  }
  return filled;
}

// ROW_SOLDIER_PARTS (pkgb_design.md 4.4, pkgb_addendum_s0c.md; the numbers are pkgbc_parts.md's): the pick's caller
// that returns to RIGID_ADD_PICK_RETURN is the game's rigid model add, whose frame is six pushes and 0x3d8 bytes of
// locals (the row's first check site and its window), so its own return address lies RIGID_ADD_FRAME above its stack
// pointer at the call. A rigid add called from one of the two functions that draw a soldier's or character's parts
// is the soldier-part class.
inline constexpr uintptr_t RIGID_ADD_PICK_RETURN = 0x33f2cb2;
inline constexpr size_t RIGID_ADD_FRAME = 0x408;
struct PartFunction {
  uint32_t address = 0;  // its first byte
  uint32_t bytes = 0;
};
inline constexpr std::array<PartFunction, 2> SOLDIER_PART_CALLERS = {{
    {.address = 0x33e6100, .bytes = 0x650},
    {.address = 0x33ec790, .bytes = 0x9b5},
}};
static_assert(RIGID_ADD_PICK_RETURN + 6 == SITES[LABEL_PARTS_CALL].address,
              "the second check site follows the pick's call");
static_assert([] {
  // Behind the first check site's six pushes its window holds sub rsp, imm32 (48 81 ec).
  const auto& window = SITES[LABEL_PARTS_PROLOGUE].window;
  const size_t sub = SITE_MARGIN + SITES[LABEL_PARTS_PROLOGUE].length;
  return SITES[LABEL_PARTS_PROLOGUE].length == 10 && window[sub] == 0x48 && window[sub + 1] == 0x81
         && window[sub + 2] == 0xec
         && RIGID_ADD_FRAME
                == (6 * sizeof(uintptr_t))
                       + (window[sub + 3] | (window[sub + 4] << 8) | (window[sub + 5] << 16) | (window[sub + 6] << 24));
}(), "the rigid add's frame: six pushes and its locals");

// ROW_MODEL_DETAIL: the LOD pick of trees and other objects (not battle units) compares the camera's distance squared
// with each LOD's; the add-on's scale is 1 / slider squared, so they keep their detail farther away (the 32-bit
// add-on's stub at the same function: engine_code.hpp MODEL_DETAIL_STUB). Then the game's pick with its own frame.
// ROW_SOLDIER_PARTS: a soldier part's pick takes its own scale instead, while that scale's bit is set and the row's
// two check sites hold; with the bit clear every pick follows Model Detail, as before the row.
static ATTILA64_GAME_CALL void* ModelLodEntry(void* entry, void* next_lod, float distance_squared) {
  LogFirstCall(LABEL_MODEL_LOD_ENTRY);
  const uint32_t active = block.scales_active.load(std::memory_order_relaxed);
  Scale scale = SCALE_MODEL_DETAIL;
  // This call's return slot: it holds the return address, and above it is the caller's stack at its call. Both are
  // read from this one slot.
  // deviation (ours): the design reads them from __builtin_frame_address(0); on a Windows target that is not the
  // address of the saved rbp (the frame pointer is set after the locals), so the return address's own slot is taken.
  const auto* return_slot = static_cast<const uintptr_t*>(_AddressOfReturnAddress());
  if ((active & (1u << SCALE_SOLDIER_PARTS)) != 0 && (block.rows_applied & RowBit(ROW_SOLDIER_PARTS)) != 0
      && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_SOLDIER_PARTS)) == 0
      && *return_slot == RIGID_ADD_PICK_RETURN) {
    // The rigid add's own return address, RIGID_ADD_FRAME above its stack pointer at the pick's call.
    uintptr_t outer = 0;
    std::memcpy(&outer, reinterpret_cast<const uint8_t*>(return_slot + 1) + RIGID_ADD_FRAME, sizeof(outer));
    if (std::ranges::any_of(SOLDIER_PART_CALLERS, [outer](const PartFunction& function) {
          return (outer - function.address) < function.bytes;
        })) {
      scale = SCALE_SOLDIER_PARTS;
    }
  }
  if ((active & (1u << scale)) != 0) {
    distance_squared *= block.scales[scale].load(std::memory_order_relaxed);
  }
  [[clang::musttail]] return reinterpret_cast<ModelLodFn>(originals[LABEL_MODEL_LOD_ENTRY])(entry, next_lod,
                                                                                           distance_squared);
}

// A scale as its hook applies it: neutral without its bit in scales_active.
static float ActiveScale(Scale scale) noexcept {
  return (((block.scales_active.load(std::memory_order_relaxed) & (1u << scale)) != 0)
              ? block.scales[scale].load(std::memory_order_relaxed)
              : NEUTRAL_SCALES[scale]);
}

// The model LOD classes' scales as their hooks apply them (model_lods::Scale takes the larger for a model of several).
// The other class follows Grass Detail Distance while its own scale's bit is clear.
static model_lods::ClassScales LodClassScales() noexcept {
  model_lods::ClassScales class_scales = {};
  class_scales[model_lods::CLASS_GRASS] = ActiveScale(SCALE_GRASS_LOD);
  class_scales[model_lods::CLASS_OBJECT] =
      (((block.scales_active.load(std::memory_order_relaxed) & (1u << SCALE_OBJECT_LOD)) != 0)
           ? block.scales[SCALE_OBJECT_LOD].load(std::memory_order_relaxed)
           : class_scales[model_lods::CLASS_GRASS]);
  class_scales[model_lods::CLASS_CAMPAIGN_TREE] = ActiveScale(SCALE_CAMPAIGN_TREES);
  return class_scales;
}

// Whether the grass row's two hooks run their bodies. A hook cannot be taken out again: when the row's second hook
// was refused its first one stays in, so both test the row itself, whatever the add-on's scales say.
static bool GrassRowRuns() noexcept {
  if ((block.rows_applied & RowBit(ROW_GRASS)) == 0) return false;
  if (grass_scaled.load(std::memory_order_relaxed)) return true;
  if ((block.scales_active.load(std::memory_order_relaxed) & GRASS_SCALES) == 0) return false;
  grass_scaled.store(true, std::memory_order_relaxed);
  return true;
}

// ROW_GRASS, the scrub's update: the radius x Grass Distance and the bias x Grass Distance / Grass Density (the game
// squares the bias, as the LOD distances are squares, so the grass thins out as the game's, farther away; at 2x density
// all of it is drawn near the camera), each from the game's value: anything but the last value written is the game's
// (a new battle's scrub, or the game set it again). The 32-bit add-on's OnScrubUpdate (graphics_hooks.hpp); ours: the
// radius is cut to the models' reach only while a reach scale is active, so that 1x is the game's radius. Then the
// game's update with its own frame.
static ATTILA64_GAME_CALL void GrassUpdateEntry(uint8_t* scrub) {
  LogFirstCall(LABEL_GRASS_UPDATE_ENTRY);
  // Nothing of ours is written into a scrub before its first update: the radius and bias read here are the game's.
  if (!grass_reach_logged.load(std::memory_order_relaxed) && !grass_reach_logged.exchange(true)) {
    int32_t game_radius = 0;
    float game_bias = 0.f;
    std::memcpy(&game_radius, scrub + SCRUB_RADIUS, sizeof(game_radius));
    std::memcpy(&game_bias, scrub + SCRUB_BIAS, sizeof(game_bias));
    loader->log("renodx_attila64: grass: the game's radius %d m, bias %.1f m (the first grass area)", game_radius,
                game_bias);
  }
  if (GrassRowRuns()) {
    camera_getters_read.store(
        std::memcmp(reinterpret_cast<const void*>(GET_SCENE_CAMERA), GET_SCENE_CAMERA_CODE.data(),
                    GET_SCENE_CAMERA_CODE.size()) == 0
            && std::memcmp(reinterpret_cast<const void*>(GET_CAMERA_POSITION), GET_CAMERA_POSITION_CODE.data(),
                           GET_CAMERA_POSITION_CODE.size()) == 0,
        std::memory_order_relaxed);
    const float radius_scale = ActiveScale(SCALE_GRASS_RADIUS);
    const model_lods::ClassScales class_scales = LodClassScales();
    int32_t radius = 0;
    uint32_t bias = 0;
    const uint8_t* node = nullptr;
    uint32_t slot_count = 0;
    const uint32_t* slots = nullptr;
    std::memcpy(&radius, scrub + SCRUB_RADIUS, sizeof(radius));
    std::memcpy(&bias, scrub + SCRUB_BIAS, sizeof(bias));
    std::memcpy(&node, scrub + SCRUB_NODE, sizeof(node));
    std::memcpy(&slot_count, scrub + SCRUB_SLOT_COUNT, sizeof(slot_count));
    std::memcpy(&slots, scrub + SCRUB_SLOTS, sizeof(slots));
    float lod_offset = 0.f;
    if (node != nullptr) {
      std::memcpy(&lod_offset, node + NODE_LOD_OFFSET, sizeof(lod_offset));
    }

    // This scrub's state; else, of its window's states that may be taken (the rule above ScrubStates), the one
    // longest without an update. Under a lock of its own: the game's update is called from here when there is none,
    // with no local of ours alive.
    size_t entry = SCRUB_STATES;
    bool first_update = false;
    {
      const std::scoped_lock lock(scrub_states.mutex);
      ++scrub_states.updates;
      entry = FindScrubState(scrub);
      first_update = (entry == SCRUB_STATES);
      const size_t home = ScrubHome(scrub);
      if (first_update
          && (scrub_states.failed_searches[home] == 0
              || scrub_states.updates - scrub_states.failed_searches[home] >= SCRUB_SEARCH_INTERVAL)) {
        for (size_t step = 0; step < SCRUB_WINDOW; ++step) {
          const size_t index = (home + step) % SCRUB_STATES;
          const ScrubState& state = scrub_states.states[index];
          if (entry != SCRUB_STATES && state.updated >= scrub_states.states[entry].updated) continue;
          bool may_be_taken = (state.updated == 0);
          if (!may_be_taken && scrub_states.updates - state.updated > STALE_SCRUB_UPDATES) {
            may_be_taken = (state.written_radius == state.game_radius && state.written_bias == state.game_bias);
            if (!may_be_taken) {
              // The scrub may be freed: its page is asked for first (committed, no guard page, readable), and the
              // read is the system's, which fails where a read of ours would fault. No answer or no read: not a
              // scrub any more.
              const uint8_t* values = scrub_states.scrubs[index] + SCRUB_RADIUS;
              MEMORY_BASIC_INFORMATION page = {};
              std::array<uint32_t, 2> held = {};  // the radius, the bias
              SIZE_T bytes_read = 0;
              may_be_taken =
                  VirtualQuery(values, &page, sizeof(page)) == 0 || page.State != MEM_COMMIT
                  || (page.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0
                  || ReadProcessMemory(GetCurrentProcess(), values, held.data(), sizeof(held), &bytes_read) == 0
                  || bytes_read != sizeof(held)
                  || (held[0] != static_cast<uint32_t>(state.written_radius) && held[1] != state.written_bias);
            }
          }
          if (may_be_taken) {
            entry = index;
          }
        }
        if (entry == SCRUB_STATES) {
          scrub_states.failed_searches[home] = scrub_states.updates;
        }
      }
      if (entry != SCRUB_STATES) {
        scrub_states.scrubs[entry] = scrub;
        scrub_states.states[entry].updated = scrub_states.updates;
      }
    }
    if (entry == SCRUB_STATES) {
      if (!scrub_refused_logged.exchange(true)) {
        loader->log("renodx_attila64: grass: no state left for a grass area, it keeps the game's radius");
      }
      cells_node.store(nullptr, std::memory_order_relaxed);
      [[clang::musttail]] return reinterpret_cast<GrassUpdateFn>(originals[LABEL_GRASS_UPDATE_ENTRY])(scrub);
    }
    const std::scoped_lock lock(scrub_states.mutex);
    ScrubState& known = scrub_states.states[entry];
    if (first_update || radius != known.written_radius) {
      known.game_radius = radius;
    }
    if (first_update || bias != known.written_bias) {
      known.game_bias = bias;
    }
    known.written_radius = static_cast<int32_t>(std::lround(static_cast<float>(known.game_radius) * radius_scale));
    known.written_bias = std::bit_cast<uint32_t>(std::bit_cast<float>(known.game_bias) * radius_scale
                                                 / ActiveScale(SCALE_GRASS_DENSITY));
    // Per slot the radius its records need, from the model's LODs scaled here first (as its draws would): a record
    // farther than its model's farthest enabled LOD has no LOD (a key is never below its distance squared + min(the
    // node's offset, 0): the bias is a square), so the cell hook leaves it out. A NaN LOD never takes a record; an
    // infinite one leaves the radius as it is.
    known.slot_count = ((node != nullptr && slots != nullptr) ? std::min(slot_count, MAX_SCRUB_SLOTS) : 0);
    float farthest = 0.f;  // distance squared, over every slot
    for (uint32_t slot = 0; slot < known.slot_count; ++slot) {
      known.slot_radius[slot] = INT32_MAX;
      const uint8_t* model =
          model_lods::Scale(node, slots[slot], model_lods::CLASS_GRASS, class_scales, &block.notices);
      if (model == nullptr) continue;
      uint32_t lod_count = 0;
      const uint8_t* const* lods = nullptr;
      std::memcpy(&lod_count, model + model_lods::MODEL_LOD_COUNT, sizeof(lod_count));
      std::memcpy(&lods, model + model_lods::MODEL_LODS, sizeof(lods));
      float slot_farthest = -std::numeric_limits<float>::infinity();
      for (uint32_t lod = 0; lod < lod_count; ++lod) {
        if (lods[lod][model_lods::LOD_ENABLED] == 0) continue;
        float distance_squared = 0.f;
        std::memcpy(&distance_squared, lods[lod] + model_lods::LOD_DISTANCE_SQUARED, sizeof(distance_squared));
        farthest = std::max(farthest, distance_squared);
        slot_farthest = std::max(slot_farthest, distance_squared);
      }
      if (const double reach_squared = static_cast<double>(slot_farthest) - std::min(lod_offset, 0.f);
          !(reach_squared > 0.0)) {
        known.slot_radius[slot] = 0;
      } else if (const double slot_radius = std::ceil(std::sqrt(reach_squared)) + 1.0;
                 slot_radius < known.written_radius) {
        known.slot_radius[slot] = static_cast<int32_t>(slot_radius);
      }
    }
    cells_node.store(((known.slot_count != 0) ? node : nullptr), std::memory_order_relaxed);
    // The cells no farther than 1 m past the farthest enabled LOD of any slot: a cell wholly past it holds no record
    // with a LOD, so the same set is drawn.
    if ((block.scales_active.load(std::memory_order_relaxed) & GRASS_REACH_SCALES) != 0 && farthest > 0.f) {
      if (const double reach = std::ceil(std::sqrt(static_cast<double>(farthest) - std::min(lod_offset, 0.f))) + 1.0;
          reach < known.written_radius) {
        known.written_radius = static_cast<int32_t>(reach);
      }
    }
    if (known.written_radius != radius) {
      std::memcpy(scrub + SCRUB_RADIUS, &known.written_radius, sizeof(radius));
    }
    if (known.written_bias != bias) {
      std::memcpy(scrub + SCRUB_BIAS, &known.written_bias, sizeof(bias));
    }
  }
  [[clang::musttail]] return reinterpret_cast<GrassUpdateFn>(originals[LABEL_GRASS_UPDATE_ENTRY])(scrub);
}

// ROW_GRASS, a model instance's draw through the rigid node (grass and plants from the cell loop, and every other
// caller): its model's LOD distances x its class's scale squared (model_lods.hpp): Grass Distance for the cell loop's
// draws, SCALE_OBJECT_LOD for the others (Grass Distance while its bit is clear). An other-class call goes to the game
// at once until that class's scale was once not 1x (as grass_scaled). Then the game's own pick, before the game: an
// instance past every enabled LOD of its model draws nothing there (the game's code from its entry to that return only
// reads, calls the two camera getters and writes its own frame), so its call is left out, as the 32-bit add-on's
// OnDrawScrub does. The key in the game's order: (dy^2 + dx^2) + dz^2, plus (the instance's bias + the node's offset);
// the first LOD with distance > key that is enabled is taken.
static ATTILA64_GAME_CALL void GrassDrawEntry(const uint8_t* node, const uint32_t* model, const float* transform,
                                              void* clip, const uint8_t* params, uintptr_t flag) {
  const auto original = reinterpret_cast<GrassDrawFn>(originals[LABEL_GRASS_DRAW_ENTRY]);
  LogFirstCall(LABEL_GRASS_DRAW_ENTRY);
  const auto return_address = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
  if (const bool tracing = (block.scales_active.load(std::memory_order_relaxed) & (1u << SCALE_CALLER_TRACE)) != 0;
      tracing || caller_trace_open.load(std::memory_order_relaxed)) {
    std::unique_lock lock(caller_trace.mutex);
    if (tracing) {
      caller_trace_open.store(true, std::memory_order_relaxed);
      size_t entry = 0;
      while (entry < TRACED_CALLERS && caller_trace.return_addresses[entry] != return_address
             && caller_trace.return_addresses[entry] != 0) {
        ++entry;
      }
      if (entry < TRACED_CALLERS) {
        caller_trace.return_addresses[entry] = return_address;
        ++caller_trace.calls[entry];
      } else {
        ++caller_trace.other_calls;
      }
    } else if (caller_trace_open.load(std::memory_order_relaxed)) {
      uint64_t grass_calls = 0;
      const uint64_t past_table_calls = caller_trace.other_calls;
      uint64_t other_calls = past_table_calls;
      std::array<char, 1024> callers = {};
      size_t written = 0;
      for (size_t entry = 0; entry < TRACED_CALLERS && caller_trace.return_addresses[entry] != 0; ++entry) {
        const uintptr_t traced = caller_trace.return_addresses[entry];
        const uint64_t calls = caller_trace.calls[entry];
        const bool grass = (traced - GRASS_CELL_LOOP) < GRASS_CELL_LOOP_BYTES;
        if (grass) {
          grass_calls += calls;
        } else {
          other_calls += calls;
        }
        const int length = std::snprintf(callers.data() + written, callers.size() - written, ", %#llx %s %llu",
                                         static_cast<unsigned long long>(traced), (grass ? "grass" : "other"),
                                         static_cast<unsigned long long>(calls));
        written = std::min(written + static_cast<size_t>(std::max(length, 0)), callers.size() - 1);
      }
      caller_trace.return_addresses = {};
      caller_trace.calls = {};
      caller_trace.other_calls = 0;
      caller_trace_open.store(false, std::memory_order_relaxed);
      // The loader's log writes a file: not under the trace's lock, which the other threads' traced draws wait on.
      lock.unlock();
      loader->log("renodx_attila64: LOD callers, one frame: grass %llu, other %llu (%llu past the table), second-class "
                  "joins since start %u (a model counts again after the game sets it up again)%s",
                  static_cast<unsigned long long>(grass_calls), static_cast<unsigned long long>(other_calls),
                  static_cast<unsigned long long>(past_table_calls),
                  model_lods::second_class_joins.load(std::memory_order_relaxed), callers.data());
    }
  }
  const uint8_t* scaled_model = nullptr;
  if ((return_address - GRASS_CELL_LOOP) < GRASS_CELL_LOOP_BYTES) {
    if (!GrassRowRuns()) {
      [[clang::musttail]] return original(node, model, transform, clip, params, flag);
    }
    if (node == cells_node.load(std::memory_order_relaxed)) {
      scaled_model = model_lods::NodeModel(node, *model);
    } else {
      scaled_model = model_lods::Scale(node, *model, model_lods::CLASS_GRASS, LodClassScales(), &block.notices);
    }
  } else {
    if ((block.rows_applied & RowBit(ROW_GRASS)) == 0) {
      [[clang::musttail]] return original(node, model, transform, clip, params, flag);
    }
    const model_lods::ClassScales class_scales = LodClassScales();
    if (!objects_scaled.load(std::memory_order_relaxed)) {
      if (class_scales[model_lods::CLASS_OBJECT] == 1.f) {
        [[clang::musttail]] return original(node, model, transform, clip, params, flag);
      }
      objects_scaled.store(true, std::memory_order_relaxed);
    }
    scaled_model = model_lods::Scale(node, *model, model_lods::CLASS_OBJECT, class_scales, &block.notices);
  }
  if (scaled_model != nullptr && grass_draw_code_read.load(std::memory_order_relaxed)
      && camera_getters_read.load(std::memory_order_relaxed)) {
    const uint8_t* scene = nullptr;
    std::memcpy(&scene, node + NODE_SCENE, sizeof(scene));
    const uint8_t* camera = scene + SCENE_CAMERA;
    if ((*reinterpret_cast<const uintptr_t* const*>(scene))[SCENE_CAMERA_SLOT] == GET_SCENE_CAMERA
        && (*reinterpret_cast<const uintptr_t* const*>(camera))[CAMERA_POSITION_SLOT] == GET_CAMERA_POSITION) {
      uint32_t lod_count = 0;
      std::memcpy(&lod_count, scaled_model + model_lods::MODEL_LOD_COUNT, sizeof(lod_count));
      // The game reads the instance's bias only for a model with LODs.
      if (lod_count == 0) return;
      const uint8_t* const* lods = nullptr;
      std::array<float, 3> camera_position = {};
      float bias = 0.f;
      float lod_offset = 0.f;
      std::memcpy(&lods, scaled_model + model_lods::MODEL_LODS, sizeof(lods));
      std::memcpy(camera_position.data(), camera + CAMERA_POSITION, sizeof(camera_position));
      std::memcpy(&bias, params + PARAMS_BIAS, sizeof(bias));
      std::memcpy(&lod_offset, node + NODE_LOD_OFFSET, sizeof(lod_offset));
      const float dx = transform[TRANSFORM_POSITION_X / sizeof(float)] - camera_position[0];
      const float dy = transform[(TRANSFORM_POSITION_X + 0x10) / sizeof(float)] - camera_position[1];
      const float dz = transform[(TRANSFORM_POSITION_X + 0x20) / sizeof(float)] - camera_position[2];
      float distance_squared = (dy * dy) + (dx * dx);
      distance_squared = (dz * dz) + distance_squared;
      const float key = (bias + lod_offset) + distance_squared;
      bool picked = false;
      for (uint32_t lod = 0; lod < lod_count && !picked; ++lod) {
        float lod_distance_squared = 0.f;
        std::memcpy(&lod_distance_squared, lods[lod] + model_lods::LOD_DISTANCE_SQUARED, sizeof(lod_distance_squared));
        picked = (lod_distance_squared > key && lods[lod][model_lods::LOD_ENABLED] != 0);
      }
      if (!picked) return;
    }
  }
  [[clang::musttail]] return original(node, model, transform, clip, params, flag);
}

// ROW_GRASS_CELLS, one cell of the scrub's cell loop: the radius (squared) its records are tested against, cut to the
// largest radius the cell's records' slots need (the update hook's, the same proof): the loop sends the same records
// on, the others fail its distance test before their transform and their draw call. Only while the grass row is in
// (its update hook fills the states), a reach scale is active and the update hook holds this scrub's state; speed
// only. The 32-bit add-on's OnScrubCell. Then the game's loop.
static ATTILA64_GAME_CALL void GrassCellEntry(const uint8_t* scrub, const uint8_t* cell, const float* camera,
                                              CellClip clip, float radius_squared, uintptr_t flag) {
  LogFirstCall(LABEL_GRASS_CELL_ENTRY);
  if ((block.rows_applied & RowBit(ROW_GRASS)) != 0
      && (block.scales_active.load(std::memory_order_relaxed) & GRASS_REACH_SCALES) != 0 && cell != nullptr) {
    uint32_t record_count = 0;
    const uint8_t* records = nullptr;
    std::memcpy(&record_count, cell + CELL_RECORD_COUNT, sizeof(record_count));
    std::memcpy(&records, cell + CELL_RECORDS, sizeof(records));
    const std::shared_lock lock(scrub_states.mutex);
    if (const size_t entry = FindScrubState(scrub);
        entry != SCRUB_STATES && scrub_states.states[entry].slot_count != 0) {
      const ScrubState& known = scrub_states.states[entry];
      int32_t radius = 0;
      for (uint32_t record = 0; record < record_count && radius < known.written_radius; ++record) {
        const uint8_t slot = records[(record * RECORD_BYTES) + RECORD_SLOT];
        radius = std::max(radius, ((slot < known.slot_count) ? known.slot_radius[slot] : INT32_MAX));
      }
      if (radius < known.written_radius) {
        radius_squared = std::min(radius_squared, static_cast<float>(int64_t{radius} * radius));
      }
    }
  }
  [[clang::musttail]] return reinterpret_cast<GrassCellFn>(originals[LABEL_GRASS_CELL_ENTRY])(scrub, cell, camera, clip,
                                                                                             radius_squared, flag);
}

// ROW_CAMPAIGN_TREES: a campaign map tree's draw picks its LOD against its model's entries, not through the model LOD
// pick: the model's LOD distances x the add-on's scale (the slider squared; model_lods.hpp), then the game's draw with
// its own frame. The 32-bit add-on's OnDrawTree.
static ATTILA64_GAME_CALL void* CampaignTreeEntry(const uint8_t* node, const uint32_t* model, void* position,
                                                  uintptr_t fourth, uintptr_t fifth, uintptr_t sixth, float first_float,
                                                  float second_float) {
  LogFirstCall(LABEL_CAMPAIGN_TREE_ENTRY);
  if (!campaign_trees_scaled.load(std::memory_order_relaxed)
      && (block.scales_active.load(std::memory_order_relaxed) & (1u << SCALE_CAMPAIGN_TREES)) != 0) {
    campaign_trees_scaled.store(true, std::memory_order_relaxed);
  }
  if (campaign_trees_scaled.load(std::memory_order_relaxed)) {
    model_lods::Scale(node, *model, model_lods::CLASS_CAMPAIGN_TREE, LodClassScales(), &block.notices);
  }
  [[clang::musttail]] return reinterpret_cast<CampaignTreeFn>(originals[LABEL_CAMPAIGN_TREE_ENTRY])(
      node, model, position, fourth, fifth, sixth, first_float, second_float);
}

// ROW_BATTLE_STEP: the battle step's pair resolver (battle_step.hpp), which does the game's work with fewer calls or
// leaves the call to the game's function (a tail call). ResolvePairs calls game code from a frame of ours: no frame
// above this site catches (the generator's catch gate on it), so an exception there ends the game as it would
// without the hook. The row reads core_wanted itself and ignores hooks_wanted.
using PairsFn = void(ATTILA64_GAME_CALL*)(void* manager) noexcept;
static ATTILA64_GAME_CALL void PairsEntry(void* manager) {
  LogFirstCall(LABEL_PAIRS_ENTRY);
  if (battle_step::ResolvePairs(manager, &block, *loader)) return;
  [[clang::musttail]] return reinterpret_cast<PairsFn>(originals[LABEL_PAIRS_ENTRY])(manager);
}

// ROW_CONTACT_SPLIT: the battle step's contact pass (battle_step.hpp), whose detect half runs on the game's task
// threads, or the call is left to the game's function (a tail call; the same signature as the pair resolver's). As
// above: ContactTick calls game code from a frame of ours and no frame above this site catches (the generator's
// catch gate on it); the row reads core_wanted itself and ignores hooks_wanted.
static ATTILA64_GAME_CALL void ContactEntry(void* manager) {
  LogFirstCall(LABEL_CONTACT_ENTRY);
  if (battle_step::ContactTick(manager, &block, *loader,
                               battle_core::state.usable_cores.load(std::memory_order_relaxed))) {
    return;
  }
  [[clang::musttail]] return reinterpret_cast<PairsFn>(originals[LABEL_CONTACT_ENTRY])(manager);
}

// ROW_NODE_CLEARS: the scene-node clear (node_clears.hpp), the game's function transcribed with its big lists'
// per-mesh clears on the plugin's pool and this thread, or the call is left to the game's function (a tail call):
// before the game's start, after a code check that did not hold, without a pool, off the game's main thread, and for
// an entry while one runs. The transcription calls game code from a frame of ours: no frame above this site catches
// (the generator's catch gate on it). Restart-only: the row has no switch.
static ATTILA64_GAME_CALL void NodeClearsEntry(void* node) {
  LogFirstCall(LABEL_NODE_CLEARS_ENTRY);
  early_sort::CheckAtReset(node);
  node_clears::State* state = &node_clears::state;
  const auto original = reinterpret_cast<node_clears::GameCallFn>(originals[LABEL_NODE_CLEARS_ENTRY]);
  const DWORD main_tid = state->main_tid.load(std::memory_order_relaxed);
  if (main_tid == 0) {
    [[clang::musttail]] return original(node);
  }
  // Each of the row's lines once a session, from whichever thread sets its bit first.
  const auto first_time = [state](node_clears::Line line) {
    const uint32_t logged = 1u << line;
    return (state->lines_logged.load(std::memory_order_relaxed) & logged) == 0
           && (state->lines_logged.fetch_or(logged, std::memory_order_relaxed) & logged) == 0;
  };
  if (GetCurrentThreadId() != main_tid) {
    if (first_time(node_clears::LINE_OFF_THREAD)) {
      loader->log("renodx_attila64: node clears: off the render thread (thread %lu), the game's function",
                  GetCurrentThreadId());
    }
    [[clang::musttail]] return original(node);
  }
  // Only this thread comes here: the exchange tells an entry from inside the transcription (a clear that clears a
  // node), which must not publish a split inside a split.
  if (state->busy.exchange(true, std::memory_order_relaxed)) {
    [[clang::musttail]] return original(node);
  }

  wait_count::Frame(&wait_count::node_join, *loader);
  using battle_step::At;
  // A list's count and its parts' used fields, as the game zeroes them: the 11 lists and the node's own.
  const auto zero_parts = [](void* list) {
    At<uint32_t>(list, node_clears::LIST_COUNT) = 0;
    uint32_t parts = At<uint32_t>(list, node_clears::LIST_PART_COUNT);
    for (uint8_t* part = At<uint8_t*>(list, node_clears::LIST_PARTS); parts != 0; --parts) {
      At<uint32_t>(part, node_clears::PART_USED) = 0;
      part += node_clears::PART_BYTES;
    }
  };
  const auto log_game_loop = [&first_time](node_clears::Line line) {
    if (first_time(line)) {
      loader->log("renodx_attila64: node clears: the game's loop for a list (%s)", node_clears::LIST_WORDS[line]);
    }
  };

  *reinterpret_cast<uint8_t*>(node_clears::CLEAR_FLAG) = 1;
  for (const node_clears::ListBlock& list_block : node_clears::LIST_BLOCKS) {
    if (At<uint8_t>(node, list_block.flag) != 0) {
      reinterpret_cast<node_clears::GameCallFn>(node_clears::GROUP_WAIT)(At<void*>(node, list_block.group));
      At<uint8_t>(node, list_block.flag) = 0;
    }
    void* list = At<void*>(node, list_block.list);
    reinterpret_cast<node_clears::GameCallFn>(node_clears::LIST_MERGE)(list);
    // After the merge: one that works replaces the count and the items.
    const uint32_t count = At<uint32_t>(list, node_clears::LIST_COUNT);
    if (node_clears::list_trace.frames_left != 0) {
      node_clears::TraceMeshLists(list_block, list, count, *loader);
    }

    // A split needs the pool, a list of a size worth it, every mesh's clear a reviewed one and no mesh twice. The
    // pre-pass copies the items, each with its clear: no clear writes a node list, so one read is the game's read
    // per mesh.
    bool split = (state->pool_threads != 0 && count >= node_clears::SPLIT_MIN);
    if (split && count > node_clears::MAX_SPLIT) {
      log_game_loop(node_clears::LINE_SIZE);
      split = false;
    }
    if (split) {
      ++state->seen_stamp;
      void* const* list_items = At<void**>(list, node_clears::LIST_ITEMS);
      for (uint32_t index = 0; index < count; ++index) {
        void* mesh = list_items[index];
        const auto reviewed = std::ranges::find(node_clears::REVIEWED_CLEARS,
                                                battle_step::Slot<uintptr_t>(mesh, node_clears::MESH_CLEAR_SLOT),
                                                &node_clears::ReviewedClear::clear);
        if (reviewed == node_clears::REVIEWED_CLEARS.end()) {
          log_game_loop(node_clears::LINE_TYPE);
          split = false;
          break;
        }
        // Open addressing from the pointer's bits above its alignment; an entry of an older stamp is free.
        size_t place = (reinterpret_cast<uintptr_t>(mesh) >> 4) & (node_clears::SEEN_CAPACITY - 1);
        while (node_clears::seen[place].stamp == state->seen_stamp && node_clears::seen[place].mesh != mesh) {
          place = (place + 1) & (node_clears::SEEN_CAPACITY - 1);
        }
        if (node_clears::seen[place].stamp == state->seen_stamp) {
          log_game_loop(node_clears::LINE_TWICE);
          split = false;
          break;
        }
        node_clears::seen[place] = {.mesh = mesh, .stamp = state->seen_stamp};
        node_clears::items[index] = mesh;
        node_clears::types[index] = static_cast<uint8_t>(reviewed - node_clears::REVIEWED_CLEARS.begin());
      }
    }
    if (split) {
      std::memset(node_clears::deferred.data(), 0, count);
      state->any_deferred.store(false, std::memory_order_relaxed);
      state->total = count;
      state->done.store(0, std::memory_order_relaxed);
      ++state->generation;
      if (state->pause != nullptr) {
        state->pause(1);
      }
      // The claim word of the split before is (its generation, n, n): closed, so nothing written above could be
      // claimed before this store.
      const uint32_t chunks = (count + node_clears::CHUNK - 1) / node_clears::CHUNK;
      state->claim.store((uint64_t{state->generation} << node_clears::CLAIM_GENERATION_SHIFT)
                             | (uint64_t{chunks} << node_clears::CLAIM_COUNT_SHIFT),
                         std::memory_order_release);
      state->phase.fetch_add(1, std::memory_order_release);
      WakeByAddressAll(&state->phase);
      node_clears::RunChunks(false);
      // The join: every chunk is claimed by now; the wait is for chunks in flight on the pool's threads.
      wait_count::Wait join(&wait_count::node_join, &wait_count::node_join);
      for (uint32_t spins = 0; state->done.load(std::memory_order_acquire) != chunks; ++spins) {
        if (spins < node_clears::JOIN_SPINS) {
          _mm_pause();
        } else if (spins < node_clears::JOIN_YIELDS) {
          join.Yields();
          SwitchToThread();
        } else {
          join.Sleeps();
          Sleep(0);
        }
      }
      join.End();
      // The meshes with a dirty list, in list order: their merges work, with the game's heap calls in its order.
      if (state->any_deferred.load(std::memory_order_relaxed)) {
        for (uint32_t index = 0; index < count; ++index) {
          if (node_clears::deferred[index] != 0) {
            void* mesh = node_clears::items[index];
            // Through the slot, as the game's loop reads it; the pre-pass read the same value into `types`.
            battle_step::Slot<node_clears::GameCallFn>(mesh, node_clears::MESH_CLEAR_SLOT)(mesh);
          }
        }
      }
    } else {
      // The game's loop: the count read once, the items again for every mesh.
      for (uint32_t index = 0; index < count; ++index) {
        void* mesh = At<void**>(list, node_clears::LIST_ITEMS)[index];
        battle_step::Slot<node_clears::GameCallFn>(mesh, node_clears::MESH_CLEAR_SLOT)(mesh);
      }
    }

    zero_parts(list);
    At<uint8_t>(list, node_clears::LIST_DIRTY) = 0;
    At<uint32_t>(list, node_clears::LIST_MERGED) = 0;
    std::memset(&At<uint8_t>(list, node_clears::LIST_PER_THREAD), 0, node_clears::LIST_PER_THREAD_BYTES);
    At<uint64_t>(list, node_clears::LIST_LAST) = 0;
  }
  zero_parts(static_cast<uint8_t*>(node) + node_clears::NODE_OWN_LIST);
  At<uint8_t>(node, node_clears::NODE_OWN_DIRTY) = 0;
  state->busy.store(false, std::memory_order_relaxed);
}

// ROW_SPRITES, inside the soldier draw: where a soldier turns into a flat sprite. The site's two instructions make that
// distance: xmm0 (the soldier's random value - 0.5) x its size's fade width ([rax]), + its size's sprite distance
// ([rcx]); the game stores the sum and draws a sprite when the camera is farther away.
// - Small Soldiers as Sprites: no farther than where a soldier of its size is the add-on's pixel limit tall (its height
//   x the scale), with the game's spread around it; only for a scale above 0.
// - Dead Unit Detail: x its scale for a dead soldier.
// The 32-bit add-on's OnImposterDistance (graphics_hooks.hpp), in its order; there the spread comes from a second call
// of the game's function, here it is the site's own product. Each part only with its own bit set.
// Called by the site's stub (trampoline.hpp), and only while one of the two bits is set: with none the game's own two
// instructions run, with every register and flag as the game left them. The row has this one site: refused, it is not
// in at all.
static ATTILA64_GAME_CALL void SpriteDistanceHandler(trampoline::MidContext* context) noexcept {
  const uint32_t active = block.scales_active.load(std::memory_order_relaxed) & SPRITE_SCALES;
  // Both bits cleared since the stub read them: on to the game's own instructions.
  if (active == 0) return;
  LogFirstCall(LABEL_SPRITE_DISTANCE);
  const auto* soldier = reinterpret_cast<const uint8_t*>(context->r13);
  float dither = 0.f;
  float fade_width = 0.f;
  float distance = 0.f;
  std::memcpy(&dither, context->xmm[0].data(), sizeof(dither));
  std::memcpy(&fade_width, reinterpret_cast<const void*>(context->rax), sizeof(fade_width));
  std::memcpy(&distance, reinterpret_cast<const void*>(context->rcx), sizeof(distance));
  // The game's mulss and addss, in its order.
  const float spread = dither * fade_width;
  distance = spread + distance;
  if (const float sprite_scale = block.scales[SCALE_SPRITE_DISTANCE].load(std::memory_order_relaxed);
      (active & (1u << SCALE_SPRITE_DISTANCE)) != 0 && sprite_scale > 0.f) {
    uintptr_t display = 0;
    std::memcpy(&display, soldier + SOLDIER_DISPLAY, sizeof(display));
    const size_t size = (context->rcx - display - DISPLAY_SPRITE_DISTANCES) / sizeof(float);
    const float height = SOLDIER_HEIGHTS[(size < SOLDIER_HEIGHTS.size()) ? size : 0];
    distance = std::min(distance, (height * sprite_scale) + spread);
  }
  if ((active & (1u << SCALE_DEAD_UNITS)) != 0 && (soldier[SOLDIER_FLAGS] & SOLDIER_ALIVE) == 0) {
    distance *= block.scales[SCALE_DEAD_UNITS].load(std::memory_order_relaxed);
  }
  // The low float of xmm0, as the two instructions leave the rest of it; then past them.
  std::memcpy(context->xmm[0].data(), &distance, sizeof(distance));
  context->resume = uint64_t{SITES[LABEL_SPRITE_DISTANCE].address} + SITES[LABEL_SPRITE_DISTANCE].length;
}

// The plugin's [Attila64Plugin] EffectsMode key at init, before READY (an A/B without the add-on): absent (-1) no
// change, 0 Off, 1 Automatic, 2 On; another value changes nothing. Then the mode's line; where the key set none, it
// says that the add-on's row sets the mode (the add-on owns the bits from its first frame, link.hpp), so a start
// with the add-on at Automatic does not read as Off.
static void ApplyEffectsModeKey(Block* shared, int key) noexcept {
  if (key == 0) {
    shared->core_wanted.fetch_and(~(CORE_EFFECTS | CORE_EFFECTS_AUTO), std::memory_order_relaxed);
  } else if (key == 1) {
    shared->core_wanted.fetch_or(CORE_EFFECTS | CORE_EFFECTS_AUTO, std::memory_order_relaxed);
  } else if (key == 2) {
    shared->core_wanted.fetch_and(~CORE_EFFECTS_AUTO, std::memory_order_relaxed);
    shared->core_wanted.fetch_or(CORE_EFFECTS, std::memory_order_relaxed);
  } else if (key != -1) {
    loader->log("renodx_attila64: parallel effects: EffectsMode=%d is not 0, 1 or 2 (no change)", key);
  }
  loader->log("renodx_attila64: parallel effects mode %s (ini EffectsMode)%s",
              EFFECTS_MODE_WORDS[EffectsModeOf(shared->core_wanted.load(std::memory_order_relaxed))],
              ((key >= 0 && key <= 2) ? "" : " until the add-on's Effects on All Cores sets it"));
}

// The test key EffectsLimit at init: Automatic on from this number, off below 80 % of it, as AUTO_OFF is of AUTO_ON, and
// never below AUTO_FLOOR.
// Absent (-1): no change and no line.
inline constexpr int EFFECTS_LIMIT_MAX = 1000000;
static void ApplyEffectsLimitKey(int key) noexcept {
  if (key == -1) return;
  if (key < static_cast<int>(AUTO_FLOOR) || key > EFFECTS_LIMIT_MAX) {
    loader->log("renodx_attila64: parallel effects: EffectsLimit=%d is not %u to %d (no change)", key, AUTO_FLOOR,
                EFFECTS_LIMIT_MAX);
    return;
  }
  effect_walk.auto_on = static_cast<uint32_t>(key);
  effect_walk.auto_off = std::max(effect_walk.auto_on * 4 / 5, AUTO_FLOOR);
  loader->log("renodx_attila64: parallel effects: Automatic on from %u, off below %u (test key EffectsLimit, only with "
              "EffectKindLimit 0)",
              effect_walk.auto_on, effect_walk.auto_off);
}

// ROW_PARALLEL_EFFECTS: the walk over a scene node's effect types, once per node and frame on the game's main thread
// (twice for a node the sky's environment bake draws again: the same sum, so no second store). Sets the game's
// parallel flag for this walk (EffectWalk's note), then the game's walk with its own frame.
static ATTILA64_GAME_CALL void EffectWalkEntry(uint8_t* node, float first_float, float second_float) {
  LogFirstCall(LABEL_EFFECT_WALK_ENTRY);
  // The particle sum row's fence and generation (ParticleSum's note): a walk entered by its second way in has passed no
  // epoch.
  particle_ahead::Close();
  particle_generation.fetch_add(1, std::memory_order_relaxed);
  bool on_walk_thread = false;
  if (effects_offered.load(std::memory_order_acquire)) {
    const DWORD thread = GetCurrentThreadId();
    DWORD first_thread = effect_walk_thread.load(std::memory_order_relaxed);
    if (first_thread == 0) {
      // The first offered walk's thread becomes the walks' thread. Lost to another thread's walk, first_thread is
      // that thread's.
      if (effect_walk_thread.compare_exchange_strong(first_thread, thread)) {
        first_thread = thread;
      }
    }
    on_walk_thread = (first_thread == thread);
    if (!on_walk_thread && !effect_thread_logged.exchange(true)) {
      loader->log("renodx_attila64: parallel effects: the effect update ran on thread %lu, not on its usual thread %lu: "
                  "left to the game there",
                  thread, first_thread);
    }
  }
  if (on_walk_thread) {
    EffectWalk* walk = &effect_walk;
    const EffectsMode mode = EffectsModeOf(block.core_wanted.load(std::memory_order_relaxed));
    uint8_t target = ((mode == EFFECTS_ON) ? 1 : walk->loader_value);
    // A walk that cannot decide (a node beyond the entries, a table above the limit) leaves the flag and the last mode
    // as they are, so the first store of a new mode waits for a walk that can.
    bool decided = true;
    walk->by_type = (mode == EFFECTS_AUTOMATIC && walk->type_limit != 0);
    if (walk->by_type) {
      // One effect after the other until a type says otherwise; between two such walks the flag stays the last type's.
      target = ((walk->mode == mode) ? walk->stored : 0);
    } else if (mode == EFFECTS_AUTOMATIC) {
      ++walk->walks;
      auto state = std::ranges::find(walk->nodes, node, &EffectNode::node);
      if (state == walk->nodes.end()) {
        state = std::ranges::min_element(walk->nodes, {}, &EffectNode::walked);
        if (state->node == nullptr || walk->walks - state->walked > EFFECT_NODE_STALE_WALKS) {
          *state = {.node = node};
        } else {
          state = walk->nodes.end();
        }
      }
      const uint32_t capacity = *reinterpret_cast<const uint32_t*>(node + EFFECT_TABLE_CAPACITY);
      decided = (state != walk->nodes.end() && capacity <= TABLE_SLOT_LIMIT);
      if (state == walk->nodes.end()) {
        if (!walk->node_limit_logged) {
          walk->node_limit_logged = true;
          loader->log("renodx_attila64: parallel effects: more than %zu nodes, the others' flag is left as it is",
                      EFFECT_NODE_LIMIT);
        }
      } else {
        state->walked = walk->walks;
      }
      if (decided) {
        LARGE_INTEGER sum_start = {};
        if (!walk->change_logged) {
          QueryPerformanceCounter(&sum_start);
        }
        // The count is the one the game's per-type update reads.
        uint32_t instances = 0;
        particle_ahead::ForEachEffectType(node, [&](const uint8_t* type) {
          instances += *reinterpret_cast<const uint32_t*>(type + EFFECT_TYPE_COUNT);
          return true;
        });
        const bool parallel = (instances >= AUTO_FLOOR
                               && instances >= (state->parallel ? walk->auto_off : walk->auto_on));
        if (parallel != state->parallel) {
          state->parallel = parallel;
          char first_change[64] = "";
          if (!walk->change_logged) {
            walk->change_logged = true;
            LARGE_INTEGER sum_end = {};
            LARGE_INTEGER frequency = {};
            QueryPerformanceCounter(&sum_end);
            QueryPerformanceFrequency(&frequency);
            std::snprintf(first_change, sizeof(first_change), ", table capacity %u, sum %lld us", capacity,
                          (sum_end.QuadPart - sum_start.QuadPart) * 1000000 / frequency.QuadPart);
          }
          loader->log((parallel ? "renodx_attila64: parallel effects: node %td on (%u instances, from %u)%s"
                                : "renodx_attila64: parallel effects: node %td off (%u, below %u)%s"),
                      state - walk->nodes.begin(), instances,
                      (parallel ? walk->auto_on : walk->auto_off), first_change);
        }
        target = (parallel ? 1 : 0);
      } else if (capacity > TABLE_SLOT_LIMIT && !walk->slot_limit_logged) {
        walk->slot_limit_logged = true;
        loader->log("renodx_attila64: parallel effects: a table of %u slots (above %u) is not summed, its flag is left "
                    "as it is",
                    capacity, TABLE_SLOT_LIMIT);
      }
    }
    if (decided) {
      if (target != walk->stored || (mode != walk->mode && mode != EFFECTS_OFF)) {
        *reinterpret_cast<uint8_t*>(EFFECT_FLAG) = target;
        walk->stored = target;
      }
      walk->mode = mode;
    }
  }
  if (on_walk_thread && effect_times::state.on) {
    // The test key's frame around the game's walk: no frame above the site catches (gate 32fbf60).
    effect_times::TimeWalk(node, EFFECTS_MODE_WORDS[EffectsModeOf(block.core_wanted.load(std::memory_order_relaxed))],
                           effect_walk.by_type, *loader, [node, first_float, second_float]() noexcept {
                             reinterpret_cast<EffectWalkFn>(originals[LABEL_EFFECT_WALK_ENTRY])(node, first_float,
                                                                                               second_float);
                           });
    return;
  }
  [[clang::musttail]] return reinterpret_cast<EffectWalkFn>(originals[LABEL_EFFECT_WALK_ENTRY])(node, first_float,
                                                                                             second_float);
}

// The walk's call of the per-type update (effect_calls.hpp TYPE_CALL), once per effect type of the node: in Automatic by
// type the game's flag for this type, which its update reads once on this thread before it hands anything out. Then the
// game's update with its own frame. A walk on another thread leaves all of it alone, as EffectWalkEntry does.
static ATTILA64_GAME_CALL void EffectTypeEntry(uint8_t* type, void* time, void* wind, void* camera) {
  const auto update = reinterpret_cast<EffectTypeFn>(effect_calls::GAME_TYPE_UPDATE);
  if (GetCurrentThreadId() == effect_walk_thread.load(std::memory_order_relaxed)) {
    const uint32_t effects = *reinterpret_cast<const uint32_t*>(type + EFFECT_TYPE_COUNT);
    if (EffectWalk* walk = &effect_walk; walk->by_type) {
      const uint8_t target = ((effects >= walk->type_limit && !effect_calls::RunsAlone(type, effects)) ? 1 : 0);
      if (target != walk->stored) {
        *reinterpret_cast<uint8_t*>(EFFECT_FLAG) = target;
        walk->stored = target;
      }
      if (target != 0 && !walk->type_logged) {
        walk->type_logged = true;
        loader->log("renodx_attila64: parallel effects: first effect type on all cores (%u effects, from %u)", effects,
                    walk->type_limit);
      }
    }
    if (effect_times::state.on) {
      // The test key's frame, inside the one around the walk.
      update(type, time, wind, camera);
      effect_times::CountType(effects);
      return;
    }
  }
  [[clang::musttail]] return update(type, time, wind, camera);
}

// The add-on's value key CachedParticleCount and the check mode at init, with the particle sum row's hooks in, and
// the row's line. Going in starts a generation of its own, so nothing kept before it can answer.
static void ApplyParticleSumKey(bool wanted, bool check) noexcept {
  particle_sum.on = wanted;
  particle_sum.check = wanted && check;
  particle_generation.fetch_add(1, std::memory_order_relaxed);
  loader->log("renodx_attila64: cached particle count: %s (CachedParticleCount in [Attila64Plugin.Values])%s",
              (wanted ? "on" : "off, the game's own sum runs"),
              (particle_sum.check ? ", check mode (RENODX_TW_COUNT_CHECK)" : ""));
}

// ROW_PARTICLE_SUM: the view pass's entry, on any thread: every pass starts a generation (ParticleSum's note). The
// frame's own pass on the sum's thread also counts a frame and, at its frame counts, writes the row's line, and hands
// the last frame's effects nodes out (particle_ahead.hpp). Then the game's pass with its own frame; under this one, with
// the fence behind it, when a job is out: a game exception that leaves the pass ends the game either way (gate 3108cd0).
static ATTILA64_GAME_CALL void ParticlePassEntry(void* render, void* context, const void* viewport, uintptr_t face) {
  LogFirstCall(LABEL_PARTICLE_PASS);
  const uint64_t generation = particle_generation.fetch_add(1, std::memory_order_relaxed) + 1;
  if (particle_sum.on && reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == FRAME_PASS_RETURN) {
    const DWORD thread = GetCurrentThreadId();
    DWORD frame_thread = particle_sum_thread.load(std::memory_order_relaxed);
    // The first frame's thread becomes the sum's thread. Lost to another thread's frame, frame_thread is that thread's.
    if (frame_thread == 0 && particle_sum_thread.compare_exchange_strong(frame_thread, thread)) {
      frame_thread = thread;
    }
    if (frame_thread == thread) {
      wait_count::Frame(&wait_count::particle_fence, *loader);
      ParticleSum* sum = &particle_sum;
      ++sum->frames;
      if (sum->check ? (sum->frames % CHECK_LINE_FRAMES == 0)
                     : (sum->frames >= FIRST_LINE_FRAMES && std::has_single_bit(sum->frames))) {
        char more[192] = "";
        size_t more_length = 0;
        LARGE_INTEGER frequency = {};
        QueryPerformanceFrequency(&frequency);
        if (sum->check) {
          more_length = std::snprintf(more, sizeof(more), ", saved %.4f ms/f",
                                      static_cast<double>(sum->saved_qpc) * 1000.0
                                          / static_cast<double>(frequency.QuadPart) / static_cast<double>(sum->frames));
        }
        if (const particle_ahead::State& job = particle_ahead::state; job.thread_up) {
          std::snprintf(more + more_length, sizeof(more) - more_length,
                        ", ahead %llu, late %llu, cancelled %llu, fence waits %llu (longest %lld us)",
                        job.answered, job.late, job.cancelled.load(std::memory_order_relaxed),
                        job.fence_waits.load(std::memory_order_relaxed),
                        job.fence_longest_qpc.load(std::memory_order_relaxed) * 1000000 / frequency.QuadPart);
        }
        loader->log("renodx_attila64: cached particle count: epochs %llu, frames %llu, hits %llu, misses %llu, "
                    "mismatches %llu, nodes %td%s",
                    particle_generation.load(std::memory_order_relaxed) - 1, sum->frames, sum->hits, sum->misses,
                    sum->mismatches,
                    std::ranges::count_if(sum->sums, [](const DrawnSum& kept) { return kept.node != nullptr; }), more);
      }
      const uint64_t last_frame = std::exchange(sum->frame_generation, generation);
      if (particle_ahead::state.thread_up && !sum->ended
          && *reinterpret_cast<const uint8_t*>(PARTICLE_DEBUG_FLAG) == 0) {
        particle_ahead::Close();
        particle_ahead::State* job = &particle_ahead::state;
        job->count = 0;
        const auto* scene = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(render)
                                                                     + particle_ahead::RENDER_SCENE);
        const std::span nodes(*reinterpret_cast<const uint8_t* const* const*>(scene + particle_ahead::SCENE_NODES),
                              *reinterpret_cast<const uint32_t*>(scene + particle_ahead::SCENE_NODE_COUNT));
        for (const DrawnSum& asked : sum->sums) {
          if (asked.node == nullptr || asked.generation < last_frame || std::ranges::find(nodes, asked.node) == nodes.end()
              || *reinterpret_cast<const uintptr_t*>(asked.node) != particle_ahead::EFFECTS_NODE_TABLE
              || *reinterpret_cast<const uint32_t*>(asked.node + EFFECT_TABLE_CAPACITY) > TABLE_SLOT_LIMIT) {
            continue;
          }
          job->nodes[job->count++].node = asked.node;
        }
        if (job->count != 0) {
          job->generation = generation;
          job->mxcsr = _mm_getcsr();
          __asm__ volatile("fnstcw %0" : "=m"(job->x87));
          job->job.exchange(particle_ahead::READY);
          WakeByAddressSingle(&job->job);
          reinterpret_cast<ViewPassFn>(originals[LABEL_PARTICLE_PASS])(render, context, viewport, face);
          particle_ahead::Close();
          return;
        }
      }
    } else if (!particle_thread_logged.load(std::memory_order_relaxed) && !particle_thread_logged.exchange(true)) {
      loader->log("renodx_attila64: cached particle count: a frame's pass ran on thread %lu, the sums' thread is %lu: "
                  "sums on other threads are the game's own",
                  thread, frame_thread);
    }
  }
  [[clang::musttail]] return reinterpret_cast<ViewPassFn>(originals[LABEL_PARTICLE_PASS])(render, context, viewport,
                                                                                         face);
}

// ROW_PARTICLE_SUM: an effects node's update, on any thread: the fence, a new generation, then the game's update with its
// own frame. (Here and not at the walk: in one scene mode the update changes instances without entering the walk.)
static ATTILA64_GAME_CALL void ParticleEpochEntry(uint8_t* node, float step) {
  LogFirstCall(LABEL_PARTICLE_EPOCH);
  particle_ahead::Close();
  particle_generation.fetch_add(1, std::memory_order_relaxed);
  [[clang::musttail]] return reinterpret_cast<NodeUpdateFn>(originals[LABEL_PARTICLE_EPOCH])(node, step);
}

// ROW_PARTICLE_SUM: the effects node's visible particle sum (ParticleSum's note). A hit returns the number the game or
// particle_ahead.hpp's thread computed for this node in this generation; everything else is the game's own sum, under
// this frame except where the row keeps nothing (a tail call there).
static ATTILA64_GAME_CALL uint32_t ParticleSumEntry(const uint8_t* node) {
  const auto original = reinterpret_cast<ParticleSumFn>(originals[LABEL_PARTICLE_SUM]);
  LogFirstCall(LABEL_PARTICLE_SUM);
  ParticleSum* sum = &particle_sum;
  if (!sum->on || GetCurrentThreadId() != particle_sum_thread.load(std::memory_order_relaxed) || sum->ended
      || *reinterpret_cast<const uint8_t*>(PARTICLE_DEBUG_FLAG) != 0) {
    [[clang::musttail]] return original(node);
  }
  const uint64_t generation = particle_generation.load(std::memory_order_relaxed);
  auto kept = std::ranges::find(sum->sums, node, &DrawnSum::node);
  const auto keep = [&](uint32_t value) {
    if (kept == sum->sums.end()) {
      // A new node takes the entry kept longest ago (the first of equals). One of this generation means more nodes in
      // one pass than entries: only hits are lost (a hit still needs its node and generation).
      kept = std::ranges::min_element(sum->sums, {}, &DrawnSum::generation);
      if (kept->generation == generation && !sum->node_limit_logged) {
        sum->node_limit_logged = true;
        loader->log("renodx_attila64: cached particle count: more than %zu nodes in one pass, the others are summed again",
                    EFFECT_NODE_LIMIT);
      }
    }
    *kept = {.node = node, .generation = generation, .value = value};
  };
  if (particle_ahead::State* job = &particle_ahead::state;
      job->generation == generation && (kept == sum->sums.end() || kept->generation != generation)) {
    const auto end = job->nodes.begin() + job->count;
    if (const auto counted = std::find_if(job->nodes.begin(), end,
                                          [&](const particle_ahead::Job& entry) { return entry.node == node; });
        counted != end && !particle_ahead::Cancel()) {
      const uint32_t seen = job->job.load(std::memory_order_acquire);
      if (seen == particle_ahead::DONE) {
        ++job->answered;
        keep(counted->value);
      } else {
        ++job->late;
        // The number is no longer wanted: the thread leaves at its next type, nobody waits for it here.
        uint32_t running = particle_ahead::RUNNING;
        job->job.compare_exchange_strong(running, particle_ahead::STOPPING, std::memory_order_relaxed);
      }
    }
  }
  if (kept != sum->sums.end() && kept->generation == generation) {
    ++sum->hits;
    if (!sum->check && sum->hits % SENTINEL_HITS != 0) return kept->value;
    LARGE_INTEGER start = {};
    if (sum->check) {
      QueryPerformanceCounter(&start);
    }
    const uint32_t games_value = original(node);
    if (sum->check) {
      LARGE_INTEGER end = {};
      QueryPerformanceCounter(&end);
      sum->saved_qpc += end.QuadPart - start.QuadPart;
    }
    if (games_value != kept->value) {
      ++sum->mismatches;
      // Check mode goes on and counts; a player's session ends the cache here.
      sum->ended = !sum->check;
      if (sum->mismatches == 1) {
        loader->log("renodx_attila64: cached particle count: the game's sum is %u, the kept one %u%s", games_value,
                    kept->value, (sum->check ? "" : ": off for this session"));
      }
    }
    return games_value;
  }
  ++sum->misses;
  const uint32_t value = original(node);
  keep(value);
  return value;
}

// ROW_LIGHT_ID (d_r1942_1216 5.3 R4 item 4, K1's rows; E-ID0's log, 5.4). Each frame the lighting node empties its
// point light lists (the frame clear) and game code submits every point light again by value: the definition submit
// calls the animated one, which calls the plain one, the only writer of the lists. While the add-on wants the row the
// plain submit's hook hands it one row a light and the frame clear's hook one row a clear, the frame boundary. The
// outer hooks name the rows for the length of the game's call: the thread's outermost entry, its tag and its return
// address (an outer hook sets them only when none is set, so the outermost wins, and clears them after the call).
struct LightCaller {
  uint32_t entry = LIGHT_ENTRY_PLAIN;  // LIGHT_ENTRY_PLAIN: no outer entry is open on the thread
  uint64_t tag = 0;
  uintptr_t return_address = 0;
};
static thread_local LightCaller light_caller;
// Frame clears so far, of any node: a submit row's submit frame is the newest clear's.
static std::atomic<uint32_t> light_frames = 0;
// ROW_LIGHT_ID's test arm (plugin_block.h INI_LIGHT_ID_LOG): the rows handed to the add-on in a window, kept for the
// window's file. `rows` and `folder` are final at init (rows null: the arm is off). A hook takes a slot between raising
// and lowering `appenders`; the frame clear that ends the window lowers `open`, then waits until `appenders` reads 0
// and writes the file: CallbackScope's protocol (seq_cst on both sides, atomics because the hooks may not lock). Rows
// past LIGHT_LOG_ROWS are counted only. [OURS: 128 MB, committed at init and touched only as rows come: night1 draws
// 9,593 lights a frame, so about 200 submit frames of it; E-ID0's windows are 128 (8 lead and 120 logged).]
inline constexpr size_t LIGHT_LOG_ROWS = size_t{1} << 21;
inline constexpr size_t LIGHT_LOG_PATH_CAPACITY = 1024;
struct LightLog {
  std::shared_mutex window_mutex;  // a window's start and end (the frame clears, on any thread)
  uint32_t window = 0;             // under window_mutex
  LightIdRow* rows = nullptr;
  std::array<wchar_t, LIGHT_LOG_PATH_CAPACITY> folder = {};  // <exe dir>\ .
  std::atomic<uint64_t> taken = 0;
  std::atomic<uint32_t> appenders = 0;
  std::atomic<bool> open = false;
};
static LightLog light_log;

// One row to the add-on, when its Callbacks have light_row, and to the test arm's open window.
static void HandLightRow(const LightIdRow& row) noexcept {
  {
    CallbackScope scope;
    if (scope.callbacks != nullptr
        && scope.callbacks->bytes >= offsetof(Callbacks, light_row) + sizeof(scope.callbacks->light_row)) {
      scope.callbacks->light_row(row);
    }
  }
  if (light_log.rows == nullptr) return;
  light_log.appenders.fetch_add(1);
  if (light_log.open.load()) {
    if (const uint64_t slot = light_log.taken.fetch_add(1, std::memory_order_relaxed); slot < LIGHT_LOG_ROWS) {
      light_log.rows[slot] = row;
    }
  }
  light_log.appenders.fetch_sub(1);
}

// ROW_LIGHT_ID: the node's frame clear. Every clear counts a frame; while the add-on wants the row a frame row goes
// to it, and the test arm's window starts at the first clear that sees the row wanted and ends at the first that does
// not (a clear runs before its frame's submits, so a window holds whole submit frames). The window's end writes its
// file (LightLogHeader, then its rows) beside the exe and one line, on this thread (a test arm's one stall). Then the
// game's clear with its own frame.
static ATTILA64_GAME_CALL void LightFrameEntry(uint8_t* node) {
  LogFirstCall(LABEL_LIGHT_FRAME_ENTRY);
  const uint32_t frame = light_frames.fetch_add(1, std::memory_order_relaxed) + 1;
  const bool wanted = (block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_LIGHT_ID)) != 0;
  if (light_log.rows != nullptr && wanted != light_log.open.load(std::memory_order_relaxed)) {
    const std::unique_lock lock(light_log.window_mutex);
    if (wanted && !light_log.open.load()) {
      light_log.taken.store(0, std::memory_order_relaxed);
      ++light_log.window;
      light_log.open.store(true);
    } else if (!wanted && light_log.open.load()) {
      light_log.open.store(false);
      // Bounded as the add-on's unregister is (1 s): a hook holds `appenders` up for one copy of a row.
      for (const ULONGLONG start = GetTickCount64();
           light_log.appenders.load() != 0 && GetTickCount64() - start < 1000;) {
        Sleep(0);
      }
      const bool drained = (light_log.appenders.load() == 0);
      const uint64_t taken = light_log.taken.load(std::memory_order_relaxed);
      const uint64_t kept = std::min<uint64_t>(taken, LIGHT_LOG_ROWS);
      const LightLogHeader header = {
          .window = light_log.window, .rows = kept, .dropped = taken - kept, .game_lo = GAME_LO};
      std::array<wchar_t, LIGHT_LOG_PATH_CAPACITY> path = light_log.folder;
      const size_t folder_length = std::wcslen(path.data());
      std::swprintf(path.data() + folder_length, path.size() - folder_length, LIGHT_ID_LOG_FILE_FORMAT,
                    light_log.window);
      const HANDLE file =
          CreateFileW(path.data(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
      DWORD header_written = 0;
      DWORD rows_written = 0;
      const bool written = file != INVALID_HANDLE_VALUE
                           && WriteFile(file, &header, sizeof(header), &header_written, nullptr) != FALSE
                           && WriteFile(file, light_log.rows, static_cast<DWORD>(kept * sizeof(LightIdRow)),
                                        &rows_written, nullptr)
                                  != FALSE
                           && header_written == sizeof(header) && rows_written == kept * sizeof(LightIdRow);
      if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
      }
      loader->log("renodx_attila64: light id: window %u, %llu rows (%llu past the log's room)%s %s %ls",
                  light_log.window, kept, taken - kept, (drained ? "" : ", a hook still writing after 1 s"),
                  (written ? "written to" : "NOT written to"), path.data());
    }
  }
  if (wanted) {
    HandLightRow({.entry = LIGHT_ENTRY_FRAME,
                  .submit_frame = frame,
                  .node = reinterpret_cast<uintptr_t>(node),
                  .thread = GetCurrentThreadId()});
  }
  [[clang::musttail]] return reinterpret_cast<LightFrameFn>(originals[LABEL_LIGHT_FRAME_ENTRY])(node);
}

// ROW_LIGHT_ID: the plain submit. While the add-on wants the row, its row: the outermost entry's kind and tag (none
// open: LIGHT_ENTRY_PLAIN, tag 0, this call's return address), the place's bits and the reach as this call got them,
// and E-ID0's columns (the place's address and whether it lies on the thread's stack at or above this hook's return
// address, so in a caller's frame; the return address as an offset into the game). Then the game's submit with its own
// frame.
static ATTILA64_GAME_CALL uintptr_t LightPlainEntry(uint8_t* node, const float* place, const float* colour, float reach,
                                                    uintptr_t quality, uintptr_t falloff, uintptr_t flag) {
  LogFirstCall(LABEL_LIGHT_PLAIN_ENTRY);
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_LIGHT_ID)) != 0) {
    const LightCaller caller = light_caller;
    const uintptr_t return_address = ((caller.entry == LIGHT_ENTRY_PLAIN)
                                          ? reinterpret_cast<uintptr_t>(__builtin_return_address(0))
                                          : caller.return_address);
    const bool caller_in_game = (return_address >= GAME_LO && return_address < GAME_HI_MIN);
    ULONG_PTR stack_low = 0;
    ULONG_PTR stack_high = 0;
    GetCurrentThreadStackLimits(&stack_low, &stack_high);
    const auto stack_pointer = reinterpret_cast<uintptr_t>(_AddressOfReturnAddress());
    const auto place_address = reinterpret_cast<uintptr_t>(place);
    uint32_t flags = (caller_in_game ? LIGHT_ROW_CALLER_IN_GAME : 0u)
                     | ((static_cast<uint32_t>(falloff) != 0) ? LIGHT_ROW_FALLOFF : 0u)
                     | (static_cast<uint32_t>(static_cast<uint8_t>(quality)) << LIGHT_ROW_QUALITY_SHIFT);
    if (stack_pointer < stack_low || stack_pointer >= stack_high) {
      flags |= LIGHT_ROW_STACK_UNKNOWN;
    } else if (place_address >= stack_pointer && place_address < stack_high) {
      flags |= LIGHT_ROW_PLACE_ON_STACK;
    }
    LightIdRow row = {.entry = caller.entry,
                    .submit_frame = light_frames.load(std::memory_order_relaxed),
                    .tag = caller.tag,
                    .reach_bits = std::bit_cast<uint32_t>(reach),
                    .node = reinterpret_cast<uintptr_t>(node),
                    .place_address = place_address,
                    .caller_offset = (caller_in_game ? return_address - GAME_LO : return_address),
                    .flags = flags,
                    .thread = GetCurrentThreadId()};
    std::memcpy(row.place_bits.data(), place, sizeof(row.place_bits));
    HandLightRow(row);
  }
  [[clang::musttail]] return reinterpret_cast<LightPlainFn>(originals[LABEL_LIGHT_PLAIN_ENTRY])(
      node, place, colour, reach, quality, falloff, flag);
}

// ROW_LIGHT_ID: the animated submit (tag: its parameters' address) names the rows of the game's call while the add-on
// wants the row and no outer entry is open on the thread; else the game's submit with its own frame.
static ATTILA64_GAME_CALL uintptr_t LightAnimatedEntry(uint8_t* node, const void* params, const float* place,
                                                       float first, float second, float third, uintptr_t flag) {
  const auto original = reinterpret_cast<LightAnimatedFn>(originals[LABEL_LIGHT_ANIMATED_ENTRY]);
  LogFirstCall(LABEL_LIGHT_ANIMATED_ENTRY);
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_LIGHT_ID)) == 0
      || light_caller.entry != LIGHT_ENTRY_PLAIN) {
    [[clang::musttail]] return original(node, params, place, first, second, third, flag);
  }
  light_caller = {.entry = LIGHT_ENTRY_ANIMATED,
                  .tag = reinterpret_cast<uintptr_t>(params),
                  .return_address = reinterpret_cast<uintptr_t>(__builtin_return_address(0))};
  const uintptr_t result = original(node, params, place, first, second, third, flag);
  light_caller = {};
  return result;
}

// ROW_LIGHT_ID: the submit by definition (tag: the definition's number, a dword), as the animated one.
static ATTILA64_GAME_CALL uintptr_t LightDefinitionEntry(uint8_t* node, uintptr_t definition, const float* place,
                                                         float first, float second, uintptr_t flag) {
  const auto original = reinterpret_cast<LightDefinitionFn>(originals[LABEL_LIGHT_DEFINITION_ENTRY]);
  LogFirstCall(LABEL_LIGHT_DEFINITION_ENTRY);
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_LIGHT_ID)) == 0
      || light_caller.entry != LIGHT_ENTRY_PLAIN) {
    [[clang::musttail]] return original(node, definition, place, first, second, flag);
  }
  light_caller = {.entry = LIGHT_ENTRY_DEFINITION,
                  .tag = static_cast<uint32_t>(definition),
                  .return_address = reinterpret_cast<uintptr_t>(__builtin_return_address(0))};
  const uintptr_t result = original(node, definition, place, first, second, flag);
  light_caller = {};
  return result;
}

// ROW_SOLDIER_ID: the submit of one soldier's drawing, on one of the game's worker threads. The row works with its
// memory, while the add-on wants it or the log still takes rows. Then the instances the game adds inside the call are
// this soldier's (SkinnedAddEntry, RigidPartHandler), and after it the soldier's movement and, where it was drawn as a
// card, its card's key are kept. The thread's outer submit is put back, not cleared: a submit run inside another leaves
// the outer one's later adds its own. An instance of another task the thread ran inside a submit would be keyed as the
// soldier's: no direct call from the submit or from the model, instance and mesh adds reaches the game's task-group wait
// (where a waiting worker runs other tasks); their virtual calls are not followed, and the log does not hold the keys.
static ATTILA64_GAME_CALL void SoldierSubmitEntry(const uint8_t* display, const void* soldier, const uint8_t* record,
                                                  uintptr_t handle, const float* first, const float* second, float third,
                                                  float fourth, uintptr_t flag) {
  const auto original = reinterpret_cast<SoldierSubmitFn>(originals[LABEL_SOLDIER_SUBMIT_ENTRY]);
  LogFirstCall(LABEL_SOLDIER_SUBMIT_ENTRY);
  soldier_id::Submit submit;
  if (soldier_id::state.last == nullptr
      || ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_SOLDIER_ID)) == 0
          && (soldier_id::log.rows == nullptr || soldier_id::log.closed.load(std::memory_order_relaxed)))
      || !soldier_id::Begin(display, soldier, record, &submit)) {
    [[clang::musttail]] return original(display, soldier, record, handle, first, second, third, fourth, flag);
  }
  soldier_id::Submit* const outer = soldier_id::OpenSubmit();
  TlsSetValue(soldier_id::state.submit_slot, &submit);
  original(display, soldier, record, handle, first, second, third, fourth, flag);
  TlsSetValue(soldier_id::state.submit_slot, outer);
  soldier_id::End(&submit);
}

// ROW_SOLDIER_ID: an instance of a skinned mesh is added. Inside a soldier's submit its rows are the soldier's; then the
// game's add with its own frame.
static ATTILA64_GAME_CALL void SkinnedAddEntry(const void* mesh, const void* handle, void* bones, void* bone_rows,
                                               const float* rows, const void* clip, const void* params,
                                               uintptr_t flag) {
  LogFirstCall(LABEL_SKINNED_ADD_ENTRY);
  if (soldier_id::Submit* const submit = soldier_id::OpenSubmit(); submit != nullptr) {
    soldier_id::AddInstance(submit, mesh, rows);
  }
  [[clang::musttail]] return reinterpret_cast<SkinnedAddFn>(originals[LABEL_SKINNED_ADD_ENTRY])(
      mesh, handle, bones, bone_rows, rows, clip, params, flag);
}

// The mesh classes whose add copies the 48 bytes of the rows into its instance bit for bit (read in the game's code:
// standard, terrain blend, unlit, tiled dirt map, ambient occlusion, decal, decal with dirt map, dirt map, rope,
// vertex cloth, collision). Not keyed: the projected decal's add (it reads the rows as single floats and rearranges
// them), the texture blend's (the translation only), and the classes not read. The weighted meshes' add calls the
// skinned add, which keys them (SkinnedAddEntry).
inline constexpr auto RIGID_PART_ADDS = std::to_array<uint64_t>(
    {0x3406c30, 0x3407e60, 0x34085b0, 0x3408de0, 0x3409820, 0x340a2f0, 0x340aed0, 0x340bb90, 0x3414740, 0x34167b0, 0x341dd40});
// Where the final rows stand in the rigid model add's frame, from the game's rsp at both sites.
inline constexpr uintptr_t RIGID_PART_ROWS = 0x250;

// ROW_SOLDIER_ID with its test arm INI_SOLDIER_ID_RIGID (without it both sites keep the game's bytes: nobody reads the
// rigid parts' keys): a rigid part of a model is added. The rigid model add hands each of its meshes the rows it computed
// for that mesh (the model's, by the part's override or the mesh's pivot); both sites stand right before those two
// calls: the mesh in rdi, its class's add in rax, the 12 final row floats at the game's rsp + RIGID_PART_ROWS (the call
// hands them over in rdx). Called only inside a soldier's submit on this thread (its gate, MID_SITE_GATES), so they are
// the soldier's part (a soldier's model add runs on its submit's thread, elf_sites_test); a part added outside one
// gets no key. The two sites are a refusal group of their own (sites.h): with one of them refused the soldiers keep
// their identity without their rigid parts (soldier_id::state.rigid_parts). It reads the registers and writes none.
// Their windows were checked offline against PerfFix 7.5's part cull rows; against 7.7.1's (not re-read) they rest on
// init's window check, which refuses a site whose window holds a byte not the game's. The game's start only reports a
// site changed after its write (`changed after we patched it`): the row then leaves the add-on's rows, its bytes stay.
template <SiteLabel LABEL>
static ATTILA64_GAME_CALL void RigidPartHandler(trampoline::MidContext* context) noexcept {
  LogFirstCall(LABEL);
  if (!soldier_id::state.rigid_parts || std::ranges::find(RIGID_PART_ADDS, context->rax) == RIGID_PART_ADDS.end()) {
    return;
  }
  soldier_id::AddInstance(soldier_id::OpenSubmit(), reinterpret_cast<const void*>(context->rdi),
                          reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(context) + sizeof(*context)
                                                         + trampoline::RED_ZONE + RIGID_PART_ROWS));
}

// ROW_FORMATION_SORT: the men of a unit sorted to the places of its formation (formation_sort.hpp Run), or the game's own
// sort by a tail call. Ours has written every pair when it returns true, and writes no other memory of the game's.
static ATTILA64_GAME_CALL bool FormationSortEntry(const formation_sort::EmptyCosts* empty_costs, formation_sort::Pair* first,
                                                  formation_sort::Pair* last, void* calculator, uint32_t passes,
                                                  float limit) {
  LogFirstCall(LABEL_FORMATION_SORT_ENTRY);
  const auto original = reinterpret_cast<formation_sort::SortFn>(originals[LABEL_FORMATION_SORT_ENTRY]);
  if (formation_sort::Run(original, empty_costs, first, last, calculator, passes, limit, *loader)) return true;
  [[clang::musttail]] return original(empty_costs, first, last, calculator, passes, limit);
}

// ROW_CAMERA_CUT: one update of the battle camera's change from one camera to another, on the thread that draws, before
// the frame's draw calls. It moves the view a step on its way, or onto the target at once (the instant method), and
// answers whether it is still running; after a no its caller takes the target camera in the same frame. So the view
// jumps in
// - the object's first update (its time is still the 0 of its constructor) with the instant method; and in
// - an update of a stopped object, which moves nothing and answers no, unless the instant method's first update has put
//   the view on the target before.
// A smooth change that runs to its end raises none (where it starts from another camera than the last view, as the
// tactical map's can, the add-on's limit decides), nor does one its first step ends: a replay with a recorded camera
// starts a short one every tick, and a slow frame would end each at once; the limit decides there too. [REF: Unity
// Cinemachine 3 CameraCutEvent: a cut is a camera change without a blend] is the instant method; [OURS: the stopped
// change; reason: this game takes the target at once there, read in its code; no source has a blend that is stopped].
// The add-on gets each jump in the frame that shows it: NVIDIA's form, the application says that the frame before has no
// connection to this one [NV: Streamline ProgrammingGuide.md:1207-1208 Constants::reset; DLSS Programming Guide 310.9.16
// 3.13]. The object's state is read as whole numbers, so no floating-point flag changes, and the game's answer goes on
// as it came.
// Not told here, so the limit decides (camera_cut.hpp): the end of the camera that follows a projectile and a script's
// camera track change the current camera without such an object.
using CameraChangeFn = bool(ATTILA64_GAME_CALL*)(uint8_t* change, float seconds, float other) noexcept;
inline constexpr size_t CAMERA_CHANGE_PLACE = 0x10;     // three floats, the view's place
inline constexpr size_t CAMERA_CHANGE_TARGET = 0x1c;    // three floats, the point it looks at
inline constexpr size_t CAMERA_CHANGE_STOPPED = 0x16c;  // a byte
inline constexpr size_t CAMERA_CHANGE_METHOD = 0x1d8;   // a dword; 0: instant
inline constexpr size_t CAMERA_CHANGE_TIME = 0x1e0;     // a float, the seconds so far
static std::atomic<uint32_t> camera_jumps = 0;
static ATTILA64_GAME_CALL bool CameraChangeEntry(uint8_t* change, float seconds, float other) {
  LogFirstCall(LABEL_CAMERA_CHANGE_ENTRY);
  const auto original = reinterpret_cast<CameraChangeFn>(originals[LABEL_CAMERA_CHANGE_ENTRY]);
  if ((block.hooks_wanted.load(std::memory_order_relaxed) & RowBit(ROW_CAMERA_CUT)) == 0) {
    [[clang::musttail]] return original(change, seconds, other);
  }
  const bool stopped = change[CAMERA_CHANGE_STOPPED] != 0;
  const bool instant = *reinterpret_cast<const uint32_t*>(change + CAMERA_CHANGE_METHOD) == 0;
  const bool first = *reinterpret_cast<const uint32_t*>(change + CAMERA_CHANGE_TIME) == 0;
  const bool running = original(change, seconds, other);
  const bool jumped = (stopped ? (!instant || first) : (first && instant));
  if (jumped) {
    CameraCut cut = {.serial = camera_jumps.fetch_add(1, std::memory_order_relaxed) + 1, .thread = GetCurrentThreadId()};
    std::memcpy(cut.place.data(), change + CAMERA_CHANGE_PLACE, sizeof(cut.place));
    std::memcpy(cut.target.data(), change + CAMERA_CHANGE_TARGET, sizeof(cut.target));
    CallbackScope scope;
    if (scope.callbacks != nullptr
        && scope.callbacks->bytes >= offsetof(Callbacks, camera_cut) + sizeof(scope.callbacks->camera_cut)) {
      scope.callbacks->camera_cut(cut);
    }
  }
  return running;
}

// The ground's two draw functions (ground_tiles.hpp; sites and a step of their own).
template <bool CUSTOM>
static ATTILA64_GAME_CALL void GroundDrawEntry(void* node, void* context, void* view, const uint8_t* list) {
  const ground_tiles::DrawFn original = (CUSTOM ? ground_tiles::state.custom : ground_tiles::state.plain);
  if ((block.scales_active.load(std::memory_order_relaxed) & (1u << SCALE_GROUND_TILES)) == 0
      || !ground_tiles::state.on.load(std::memory_order_acquire)) {
    [[clang::musttail]] return original(node, context, view, list);
  }
  ground_tiles::Run(original, node, context, view, list, CUSTOM, [](const GroundTile* tiles, uint32_t count) {
    CallbackScope scope;
    if (scope.callbacks != nullptr
        && scope.callbacks->bytes >= offsetof(Callbacks, ground_tiles) + sizeof(scope.callbacks->ground_tiles)
        && scope.callbacks->ground_tiles != nullptr) {
      scope.callbacks->ground_tiles(tiles, count);
    }
  });
}

// ROW_STEADY_SHADOWS: the sun shadow maps' splits, and the light's camera of one map (steady_shadows.hpp). The row reads
// core_wanted itself and ignores hooks_wanted.
static ATTILA64_GAME_CALL void SteadySplitsEntry(uint8_t* view) {
  LogFirstCall(LABEL_STEADY_SPLITS);
  steady_shadows::RunSplits(reinterpret_cast<steady_shadows::SplitsFn>(originals[LABEL_STEADY_SPLITS]), view,
                            block.core_wanted.load(std::memory_order_relaxed));
}
static ATTILA64_GAME_CALL void SteadyLightCameraEntry(uint8_t* view, uint8_t* light, const float* corners,
                                                      const float* rotation, float start, const float* forward) {
  LogFirstCall(LABEL_STEADY_LIGHT_CAMERA);
  steady_shadows::RunLightCamera(reinterpret_cast<steady_shadows::LightCameraFn>(originals[LABEL_STEADY_LIGHT_CAMERA]),
                                 view, light, corners, rotation, start, forward,
                                 block.core_wanted.load(std::memory_order_relaxed));
}

// ROW_SOLDIERS_OUT_OF_VIEW: which views hold one soldier (soldiers_out_of_view.hpp Run), with the reach, or the game's own
// answer by a tail call.
static ATTILA64_GAME_CALL bool SoldierViewEntry(void* display, void* soldier, void* picture, const float* camera,
                                                uint8_t* answer) {
  const auto original = reinterpret_cast<soldiers_out_of_view::QuestionFn>(originals[LABEL_SOLDIER_VIEW_ENTRY]);
  if ((block.scales_active.load(std::memory_order_relaxed) & (1u << SCALE_SOLDIER_REACH)) == 0 || !soldiers_out_of_view::state.on) {
    [[clang::musttail]] return original(display, soldier, picture, camera, answer);
  }
  LogFirstCall(LABEL_SOLDIER_VIEW_ENTRY);
  return soldiers_out_of_view::Run(original, display, soldier, picture, camera, answer,
                                   block.scales[SCALE_SOLDIER_REACH].load(std::memory_order_relaxed));
}

// ROW_SOLDIERS_OUT_OF_VIEW: the game's fade of a soldier close to the camera, behind the step that leaves his distance along
// the view in xmm1 (soldiers_out_of_view.hpp NOT_NEAR_METRES). Its gate is the reach's bit: without a reach the entry above
// writes no mark either.
static ATTILA64_GAME_CALL void SoldierFadeHandler(trampoline::MidContext* context) noexcept {
  if (!soldiers_out_of_view::state.on) return;
  const auto* const answer = reinterpret_cast<const soldiers_out_of_view::Answer*>(
      reinterpret_cast<const uint8_t*>(context) + sizeof(trampoline::MidContext) + trampoline::RED_ZONE
      + soldiers_out_of_view::DRAW_ANSWER);
  // One the game never asked about has no main view here, and his mark may be the last soldier's.
  if (answer->main_view != soldiers_out_of_view::VIEW_INSIDE || answer->added != soldiers_out_of_view::ADDED) return;
  LogFirstCall(LABEL_SOLDIER_FADE);
  std::memcpy(context->xmm[1].data(), &soldiers_out_of_view::NOT_NEAR_METRES, sizeof(soldiers_out_of_view::NOT_NEAR_METRES));
}

// Each hook site's hook and each mid-function site's handler, by SiteLabel; a patch site has none (patcher_test checks
// that each label holds its own).
static const std::array<void*, LABEL_COUNT> REPLACEMENTS = [] {
  std::array<void*, LABEL_COUNT> hooks = {};
  hooks[LABEL_PACK_ENTRY] = reinterpret_cast<void*>(&PackEntry);
  hooks[LABEL_VIEW_DRAW_ENTRY] = reinterpret_cast<void*>(&ViewDrawEntry);
  hooks[LABEL_STEP_ENTRY] = reinterpret_cast<void*>(&StepTaskEntry);
  hooks[LABEL_UNIT_LOD_ENTRY] = reinterpret_cast<void*>(&UnitLodEntry);
  hooks[LABEL_MODEL_LOD_ENTRY] = reinterpret_cast<void*>(&ModelLodEntry);
  hooks[LABEL_GRASS_UPDATE_ENTRY] = reinterpret_cast<void*>(&GrassUpdateEntry);
  hooks[LABEL_GRASS_DRAW_ENTRY] = reinterpret_cast<void*>(&GrassDrawEntry);
  hooks[LABEL_GRASS_CELL_ENTRY] = reinterpret_cast<void*>(&GrassCellEntry);
  hooks[LABEL_CAMPAIGN_TREE_ENTRY] = reinterpret_cast<void*>(&CampaignTreeEntry);
  hooks[LABEL_SPRITE_DISTANCE] = reinterpret_cast<void*>(&SpriteDistanceHandler);
  hooks[LABEL_EFFECT_WALK_ENTRY] = reinterpret_cast<void*>(&EffectWalkEntry);
  hooks[LABEL_PAIRS_ENTRY] = reinterpret_cast<void*>(&PairsEntry);
  hooks[LABEL_CONTACT_ENTRY] = reinterpret_cast<void*>(&ContactEntry);
  hooks[LABEL_CHECK_ENTRY] = reinterpret_cast<void*>(&ModelUpdateEntry);
  hooks[LABEL_TICK_ENTRY] = reinterpret_cast<void*>(&TickEntry);
  hooks[POINT_LABELS[0]] = reinterpret_cast<void*>(&HandOverPointHandler<0>);
  hooks[POINT_LABELS[1]] = reinterpret_cast<void*>(&HandOverPointHandler<1>);
  hooks[LABEL_NODE_CLEARS_ENTRY] = reinterpret_cast<void*>(&NodeClearsEntry);
  hooks[LABEL_LIST_WARM_ENTRY] = reinterpret_cast<void*>(&ListWarmEntry);
  hooks[LABEL_PARTICLE_PASS] = reinterpret_cast<void*>(&ParticlePassEntry);
  hooks[LABEL_PARTICLE_EPOCH] = reinterpret_cast<void*>(&ParticleEpochEntry);
  hooks[LABEL_PARTICLE_SUM] = reinterpret_cast<void*>(&ParticleSumEntry);
  hooks[LABEL_RIGID_WRITE_ENTRY] = reinterpret_cast<void*>(&RigidWriteEntry);
  hooks[LABEL_LIGHT_FRAME_ENTRY] = reinterpret_cast<void*>(&LightFrameEntry);
  hooks[LABEL_LIGHT_PLAIN_ENTRY] = reinterpret_cast<void*>(&LightPlainEntry);
  hooks[LABEL_LIGHT_ANIMATED_ENTRY] = reinterpret_cast<void*>(&LightAnimatedEntry);
  hooks[LABEL_LIGHT_DEFINITION_ENTRY] = reinterpret_cast<void*>(&LightDefinitionEntry);
  hooks[LABEL_CAMERA_CHANGE_ENTRY] = reinterpret_cast<void*>(&CameraChangeEntry);
  hooks[LABEL_SOLDIER_SUBMIT_ENTRY] = reinterpret_cast<void*>(&SoldierSubmitEntry);
  hooks[LABEL_SKINNED_ADD_ENTRY] = reinterpret_cast<void*>(&SkinnedAddEntry);
  hooks[LABEL_RIGID_PART_ADD_1] = reinterpret_cast<void*>(&RigidPartHandler<LABEL_RIGID_PART_ADD_1>);
  hooks[LABEL_RIGID_PART_ADD_2] = reinterpret_cast<void*>(&RigidPartHandler<LABEL_RIGID_PART_ADD_2>);
  hooks[LABEL_SOLDIER_COLOUR_LOOP] = reinterpret_cast<void*>(&SoldierColourLoopEntry);
  hooks[LABEL_SOLDIER_DEPTH_LOOP] = reinterpret_cast<void*>(&SoldierDepthLoopEntry);
  hooks[LABEL_FORMATION_SORT_ENTRY] = reinterpret_cast<void*>(&FormationSortEntry);
  hooks[LABEL_STEADY_SPLITS] = reinterpret_cast<void*>(&SteadySplitsEntry);
  hooks[LABEL_STEADY_LIGHT_CAMERA] = reinterpret_cast<void*>(&SteadyLightCameraEntry);
  hooks[LABEL_SOLDIER_VIEW_ENTRY] = reinterpret_cast<void*>(&SoldierViewEntry);
  hooks[LABEL_SOLDIER_FADE] = reinterpret_cast<void*>(&SoldierFadeHandler);
  return hooks;
}();
// Each mid-function site's gate: its handler is called only while it is open (trampoline.hpp MidGate). The sprite
// site's: its scales in scales_active. The hand-over points': their switches in core_wanted, so each stub is its
// point's live switch. The rigid parts': the calling thread's open soldier submit (soldier_id::OpenSubmit), whether the
// add-on's want or the test arm opened it; a part drawn on a thread without one (a building's, a prop's) runs the
// game's own instructions behind the closed gate [OURS: no SDK form for a hook inside a game function; the gate per
// thread because a word for every thread sent every rigid part of the scene through the handler while the row was
// wanted, measured on one thread +13.7 to 14.2 ns a part, against +0.4 ns behind this gate (soldier_id_test -bench)].
static constexpr std::array<trampoline::MidGate, LABEL_COUNT> MID_SITE_GATES = [] {
  std::array<trampoline::MidGate, LABEL_COUNT> gates = {};
  gates[LABEL_SPRITE_DISTANCE] = {.word = &block.scales_active, .mask = SPRITE_SCALES};
  gates[POINT_LABELS[0]] = {.word = &block.core_wanted, .mask = CORE_HAND_OVER_POINT};
  gates[POINT_LABELS[1]] = {.word = &block.core_wanted, .mask = CORE_HAND_OVER_POINT_2};
  gates[LABEL_RIGID_PART_ADD_1] = {.thread_slot = &soldier_id::state.submit_slot};
  gates[LABEL_RIGID_PART_ADD_2] = {.thread_slot = &soldier_id::state.submit_slot};
  gates[LABEL_SOLDIER_FADE] = {.word = &block.scales_active, .mask = 1u << SCALE_SOLDIER_REACH};
  return gates;
}();

}  // namespace twattila::attila64_plugin
