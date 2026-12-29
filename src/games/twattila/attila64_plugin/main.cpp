/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// renodx_attila64.dll: a plugin of the 64-bit Attila loader (it runs the game's Linux build on Windows) that hooks game
// functions: two for the Attila add-on (plugin_block.h), the battle step's task, to keep a CPU core free for it and
// one for the render thread (battle_core.hpp; that row works without the add-on), the scale rows' (hooks.hpp; one
// of them inside a function, through the plugin's own trampoline: trampoline.hpp), and the battle step's pair
// resolver and contact pass (battle_step.hpp; they work without the add-on too). It also checks the game's engine
// values for the add-on, writes the restart-only ones, sets the loader's frame cap (tweaks.hpp), writes the shadow map
// sizes and cascade counts the add-on's keys ask for into the game's shadow setup, stores the animation cache's page
// count the add-on's key asks for into the game's data, puts hand-made stubs in front of game code and maths kernels
// behind x87 windows, and writes the game's square root calls as sqrtss in place (game_code.hpp: the same results,
// faster), and guards the game's sound mix against a null buffer (sound_guard.hpp), and gives each thread its own
// blocks of the game's soldier pool (soldier_pool.hpp), of its scenery pool (rigid_pool.hpp), of its vegetation pool
// (vegetation_pool.hpp) and of its two detail pools (detail_pool.hpp; all on block_pool.hpp's kernel), sorts the
// game's scenery draw lists with a sort of its own (list_sort.hpp), sorts a unit's men to their places
// (formation_sort.hpp), writes its own forms over the float-to-integer blocks PerfFix 7.7.1 placed (game_code.hpp,
// perffix_module.hpp), starts the soldier lists' sort before the scene's update (early_sort.hpp), puts the battle
// step's last pieces of work first in the game's task queue (step_pieces.hpp), and keeps the sun shadow maps' texels
// where they are in the world while the camera moves (steady_shadows.hpp). A failed check of its own ends the game
// with a line in the loader's log and a small dump, never with a window (failed_check.hpp). The loader loads it from its
// plugins folder, after its own patches and before any game code runs; the add-on finds its block once ReShade loads
// it. Built by build.ps1.

#include <windows.h>

#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "../module_version.hpp"
#if defined(CONTACT_BENCH)
#error "CONTACT_BENCH is the contact bench's define (battle_step_test.cpp): the DLL is never built with it"
#endif
#include "battle_core.hpp"
#include "battle_step.hpp"
#include "block_pool.hpp"
#include "cpu_isa.hpp"
#include "detail_pool.hpp"
#include "early_sort.hpp"
#if !defined(CONTROL_CHECK_BOX)  // the control of tests\failed_check_test.cpp: the C library's own box and ends
#include "failed_check.hpp"
#endif
#include "fatigue_memo.hpp"
#include "formation_sort.hpp"
#include "game_code.hpp"
#include "hooks.hpp"
#include "list_sort.hpp"
#include "loader_api.h"
#include "los_lanes.hpp"
#include "node_clears.hpp"
#include "pack_rows.hpp"
#include "patcher.hpp"
#include "path_count.hpp"
#include "perffix_module.hpp"
#include "plugin_block.h"
#include "pose_multiply.hpp"
#include "rigid_pool.hpp"
#include "sites.h"
#include "soldier_id.hpp"
#include "soldier_pool.hpp"
#include "soldier_runs.hpp"
#include "soldiers_out_of_view.hpp"
#include "sound_guard.hpp"
#include "steady_shadows.hpp"
#include "step_pieces.hpp"
#include "trampoline.hpp"
#include "tweaks.h"
#include "tweaks.hpp"
#include "vegetation_pool.hpp"

#if !defined(CONTROL_CHECK_BOX)
// What a failed assert calls, in place of the C library's (the linker takes this definition and leaves the library's
// assert.obj, the one part of it that opens a window, out of the DLL; one that pulled it in would not link): one line
// with the check's text, file and line, a dump, the end (failed_check.hpp Stop). From the DLL's first instruction on, so
// a check that fails before the init opens no window either. Not inlined: a check's function keeps its own code and
// stack, a call on the failed side as before.
// [OURS] Microsoft's route (_set_error_mode(_OUT_TO_STDERR), then a SIGABRT handler; the DLAA helper's form) writes the
// text to stderr and hands the handler none of it: a windowed game has no stderr, the plugin has no log file of its own
// to point stderr at, and the loader's log, where the line has to go, is not reached.
extern "C" __declspec(noinline) void __cdecl _wassert(const wchar_t* expression, const wchar_t* file, unsigned int line) {
  const wchar_t* name = file;
  for (const wchar_t* letter = file; *letter != L'\0'; ++letter) {
    if (*letter == L'\\' || *letter == L'/') {
      name = letter + 1;
    }
  }
  std::array<char, 384> what = {};
  std::snprintf(what.data(), what.size(), "check failed: %ls, %ls line %u", expression, name, line);
  twattila::attila64_plugin::failed_check::Stop(twattila::attila64_plugin::failed_check::EXIT_FAILED_CHECK,
                                                what.data());
}
// What abort calls, in place of the C library's; std::terminate's default and a pure call end here too (the library's
// terminate and _purecall call abort). As with _wassert, the linker takes this definition and leaves the library's
// abort.obj out: nothing else of the library needs that object, and one that pulled it in would not link.
// [OURS] Microsoft's form is a SIGABRT handler, which raise calls after it has set SIGABRT back to its default (ucrt
// misc\signal.cpp): a second abort meanwhile finds the default and ends in the library's fail-fast (Windows Error
// Reporting, maybe a window, no line). _set_abort_behavior(0, _CALL_REPORTFAULT) only swaps that end for _exit(3): the
// process still ends at once, with no line and the first abort's dump cut off. This one goes to Stop at once, so aborts
// are one writer like the checks.
extern "C" __declspec(noreturn) __declspec(noinline) void __cdecl abort() {
  twattila::attila64_plugin::failed_check::Stop(twattila::attila64_plugin::failed_check::EXIT_ABORT,
                                                "the plugin's code called abort");
}
#endif

namespace {

using namespace twattila::attila64_plugin;

inline constexpr char PLUGIN_VERSION[] = "2";
// One array of fixed-size words, not pointers to literals: each word then is a whole string in the DLL file (a zero
// byte before and after), which the batch tool matches. A literal may be stored as the end of a longer one: "battle
// step" was, of the battle core's "no battle step".
inline constexpr size_t ROW_WORD_CAPACITY = 32;  // a longer word does not compile
inline constexpr std::array<std::array<char, ROW_WORD_CAPACITY>, ROW_COUNT> ROW_WORDS = {{
    {"bone flush"}, {"pass draw"},        {"battle core"}, {"unit lod"},       {"model detail"},
    {"shadow map"}, {"grass"},            {"grass cells"}, {"campaign trees"}, {"sprites"},
    {"game code"},  {"parallel effects"}, {"battle step"}, {"contact split"},  {"sprite shadows"},
    {"soldier parts"}, {"hand over"}, {"animation pages"}, {"node clears"}, {"list warm"}, {"sound guard"},
    {"particle sum"}, {"unit copy"}, {"light id"}, {"soldier id"}, {"soldier runs"},
    {"formation sort"}, {"step pieces"}, {"camera cut"}, {"steady shadows"},
    {"menu open"}, {"soldiers out of view"}}};
static_assert(std::ranges::none_of(ROW_WORDS, [](const auto& word) { return word.front() == 0 || word.back() != 0; }),
              "a word for every row, with its zero byte");
// The rows with a site in this build; the rows line shows the others as "-".
inline constexpr uint32_t ROWS_WITH_SITES = [] {
  uint32_t rows = 0;
  for (const Site& site : SITES) {
    rows |= RowBit(static_cast<Row>(site.row));
  }
  return rows;
}();
inline constexpr size_t ROWS_LINE_CAPACITY = 640;
static_assert([] {
  size_t length = 1;  // the terminating zero
  for (const auto& word : ROW_WORDS) {
    length += std::string_view(word.data()).size() + std::string_view(", ").size() + std::string_view(" off").size();
  }
  return length <= ROWS_LINE_CAPACITY;
}(), "the rows line holds every row");
// The site loop refuses the soldier parts row when the model detail row is not in by then.
static_assert([] {
  bool parts_seen = false;
  for (const Site& site : SITES) {
    parts_seen = parts_seen || site.row == ROW_SOLDIER_PARTS;
    if (parts_seen && site.row == ROW_MODEL_DETAIL) return false;
  }
  return true;
}(), "the model detail row's sites come before the soldier parts row's");
// And the soldier identity row when the pass draw row is not in by then.
static_assert(std::ranges::find(SITES, uint8_t{ROW_SOLDIER_ID}, &Site::row)
                      > std::ranges::find(SITES, uint8_t{ROW_PASS_DRAW}, &Site::row)
                  && std::ranges::count(SITES, uint8_t{ROW_PASS_DRAW}, &Site::row) == 1,
              "the soldier identity row's sites come behind the pass draw row's one site");
// The two blocks of code this file writes into code near the game (patcher.hpp WriteNearCode); the maths kernels'
// pointer slots go there too.
static_assert(game_code::LAYOUT.bytes <= PAGE_BYTES && game_code::SHADOW_GUARDS.size() <= PAGE_BYTES,
              "the game code row's stubs and the sprite shadows row's guards are each no bigger than a page");
// The game code row's list sort step writes every slot call site; one of another row would be checked and never
// written.
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
                return site.kind != SITE_SLOT_CALL || site.row == ROW_GAME_CODE;
              }),
              "a slot call site belongs to the game code row");
// The install loop skips every accepted hand-made stub's site: only these two rows' steps write theirs. Another row's
// would never be written, yet its row would turn on.
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  return site.kind != SITE_RAW_STUB || site.row == ROW_GAME_CODE || site.row == ROW_SPRITE_SHADOWS;
}), "a hand-made stub's site belongs to the game code row or the sprite shadows row");
// The sprite shadows row's step loops over the guards, not over the row's sites: a hand-made stub's site of the row
// without a guard would be checked, never written and never logged (game_code.hpp's assert: each guard is such a site).
static_assert(static_cast<size_t>(std::ranges::count_if(SITES, [](const Site& site) {
  return site.kind == SITE_RAW_STUB && site.row == ROW_SPRITE_SHADOWS;
})) == game_code::GUARDS.size(), "the sprite shadows row's hand-made stub sites are the guards' and no more");
// A contact mask over a call site holds that site's written bytes at run time (the maths step stores their hash).
static_assert(std::ranges::all_of(battle_step::CONTACT_MASKS, [](const battle_step::ContactMask& mask) {
  return std::ranges::all_of(CALL_SITES, [&mask](const CallSite& call) {
    const Site& site = SITES[call.label];
    return mask.start != site.address || (mask.size == site.length && mask.value_count == 1);
  });
}), "a contact mask that starts at a call site spans its written bytes and has one value");
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  return (site.kind == SITE_DATA) == (site.label == LABEL_ANIM_PAGES);
}), "the one data site is the animation pages': the site loop stores the page count at every data site");
// A hook cannot come out (init's withdraw loop), and the sum's hook answers from its table only between the two
// epochs' bumps: its site goes in behind both, so a start that loses the sum's site leaves two hooks that only count.
static_assert(SITES[LABEL_PARTICLE_PASS].row == ROW_PARTICLE_SUM && SITES[LABEL_PARTICLE_EPOCH].row == ROW_PARTICLE_SUM
                  && std::ranges::none_of(SITES, [](const Site& site) {
                       return site.row == ROW_PARTICLE_SUM && site.label > LABEL_PARTICLE_SUM;
                     }),
              "the particle sum row's last site is the sum's own, behind both epochs'");
inline constexpr DWORD PATH_CAPACITY = 1024;
inline constexpr wchar_t INI_FILE[] = L"ReShade.ini";
// MODULE_NAME for the loader's narrow file names (ASCII).
inline constexpr auto MODULE_NAME_NARROW = [] {
  std::array<char, std::size(MODULE_NAME)> name = {};
  for (size_t index = 0; index < name.size(); ++index) {
    name[index] = static_cast<char>(MODULE_NAME[index]);
  }
  return name;
}();

std::array<AppliedSite, SITES.size()> applied_sites = {};
// The plugin's own blocks of code near the game (the game code row's stubs, the mid-function sites' stubs, the sprite
// shadows row's guards, the call sites' pointer slots, the sound relay, the line-of-sight slot, the pose multiply's jump, the copies of the soldier
// loops): one region of the plugin's own, handed out front to back through LoaderApi::code_near_game's contract (init's
// `near_api`). The loader's page is 8 KiB for its own code and every plugin's, and what was left of it no longer held
// these blocks (loader_api.h LOADER_PAGE_BYTES): only the loader's own block for each entry hook is taken from it now.
// Init alone asks for blocks, on one thread. The region is never given back: its blocks run until the process ends, and an
// init that fails after taking it leaves 64 KiB unused.
inline constexpr size_t OWN_NEAR_CODE_BYTES = 0x10000;
inline constexpr uintptr_t OWN_NEAR_CODE_BOUNDARY = 0x100000;
struct OwnNearCode {
  uint8_t* next = nullptr;
  uint8_t* end = nullptr;
};
OwnNearCode own_near_code;
void* OwnCodeNearGame(size_t bytes) noexcept {
  if (bytes > static_cast<size_t>(own_near_code.end - own_near_code.next)) return nullptr;
  return std::exchange(own_near_code.next, own_near_code.next + bytes);
}
// The PerfFix blocks init wrote its own form over (sites.h PFX_BLOCKS, by index): the game's start looks at them again.
std::array<bool, PFX_BLOCKS.size()> pfx_written = {};
// PFX_BLOCKS as the step and the game's start read it: through a volatile pointer, so every pin is read from the
// DLL's data when they run and none is folded into the code at build time (a table without pins would compile the
// writing away; the tests write stand-in pins into a loaded copy's table). Nothing writes the pointer.
const PfxBlock* const volatile pfx_blocks = PFX_BLOCKS.data();
// A PerfFix block's column in the step's line: A1 (floor and ceil), K, K-S; a block without a form has none.
inline constexpr std::array<uint8_t, 5> PFX_LINE_COLUMNS = {0, 0, 0, 1, 2};
static_assert(PFX_FORM_KS == PFX_LINE_COLUMNS.size() - 1 && PFX_LINE_COLUMNS[PFX_FORM_K] == 1
              && PFX_LINE_COLUMNS[PFX_FORM_A1_CEIL] == 0);
constexpr bool PfxFormRounds(uint8_t form) {
  return form == PFX_FORM_A1_FLOOR || form == PFX_FORM_A1_CEIL;
}
// The calling thread's floating-point control state, and whether it is the default our forms need: x87 rounding to
// nearest with its six exceptions masked, and MXCSR with its six masked and denormals-are-zero clear (precision
// control, MXCSR's rounding and flush-to-zero and the sticky flags do not count). The game's block ORs its mode into
// the thread's rounding bits, so from another mode than nearest a rounding form of ours differs, and it rounds a
// denormal away from zero where the rounding form with denormals-are-zero gives 0; with an exception unmasked the
// game's block and ours trap at different inputs. tests\perffix_blocks_test.cpp T-P2 runs the states that can run:
// 0 differ with precision control 64-bit and with MXCSR's rounding or flush-to-zero set (proven free, not assumed),
// and the rounding forms differ in the cells its table marks; it runs no state with an exception unmasked (a trap
// cannot run there), those are refused unproven. MXCSR's rule is battle_step.hpp's (FP_MXCSR_MASK). The x87 rule is
// this step's own, not FP_X87_MASK: precision control is free here (fld m32 and fistp do not read it) and rounding
// down is not. Both are the tests the design read from PerfFix 7.7.1's install and watcher (design d_pfx_1208 1.2
// "Gates" and 1.3: x87 & 0xc3f == 0x3f, MXCSR & 0x1fc0 == 0x1f80), so a state the step accepts is one his watcher
// leaves alone.
inline constexpr uint32_t PFX_X87_MASK = 0x0c3f;
inline constexpr uint32_t PFX_X87_WANTED = 0x003f;
struct FpControl {
  uint16_t x87 = 0;
  uint32_t mxcsr = 0;
  bool is_default = false;
};
inline FpControl ReadFpControl() {
  FpControl control = {.mxcsr = _mm_getcsr()};
  __asm__ volatile("fnstcw %0" : "=m"(control.x87));
  control.is_default = (control.x87 & PFX_X87_MASK) == PFX_X87_WANTED
                       && (control.mxcsr & battle_step::FP_MXCSR_MASK) == battle_step::FP_MXCSR_WANTED;
  return control;
}
// The maths kernels as init placed them (game_code.hpp): their block, memory of the plugin's own, and the forms'
// pointer slots in code near the game; nullptr = none placed. The block lives for the process: the call sites reach
// it for as long as the game runs, so nothing frees it but init's own withdraw loop, before any game code runs.
// maths_slot_count: the forms that got a slot, in slot order (game_code.hpp FORM_SLOT) from the first on: every form
// the start asked for (all but atan2_lrint, and without SSE4.1 all but STLF_SSE41_FORMS too), or fewer from the last
// asked one down to the maths forms alone when the code near the game had no room.
// maths_lrint_slot: atan2_lrint's slot, right behind the asked forms' in the first request's grant, not at its number
// in FORM_SLOT; nullptr: it has none.
uint8_t* maths_kernels = nullptr;
const uintptr_t* maths_slots = nullptr;
size_t maths_slot_count = 0;
const uintptr_t* maths_lrint_slot = nullptr;
// The slot a form's sites call through; nullptr: the form has none.
const uintptr_t* MathsFormSlot(size_t form) {
  if (form == FORM_ATAN2_LRINT) return maths_lrint_slot;
  if (game_code::FORM_SLOT[form] >= maths_slot_count) return nullptr;
  return maths_slots + game_code::FORM_SLOT[form];
}
// The square root sites (sites.h): each table with the opcode the game holds at its sites (then the rel32 to
// SQRT_PLT) and the bytes the game code row's last step writes there (game_code.hpp).
struct SqrtTable {
  std::span<const uint32_t> sites;
  uint8_t game_opcode = 0;
  std::array<uint8_t, game_code::SQRT_CALL_BYTES.size()> bytes = {};
};
inline constexpr std::array<SqrtTable, 2> SQRT_TABLES = {{
    {.sites = SQRT_CALLS, .game_opcode = 0xe8, .bytes = game_code::SQRT_CALL_BYTES},
    {.sites = SQRT_TAIL_JUMPS, .game_opcode = 0xe9, .bytes = game_code::SQRT_TAIL_BYTES},
}};
// How many of them init wrote, for the game-start check; 0 = none (the row out, the value 0, SqrtInPlace 0, a first
// check that failed).
size_t sqrt_written = 0;
// The sound guard's relay is in and its sites point at it (sound_guard.hpp), for the game-start check.
bool sound_guard_in = false;
// The step pieces row's relay is in and its site points at it (step_pieces.hpp), the same.
bool step_pieces_in = false;
// The line-of-sight lanes as init placed them (los_lanes.hpp), for the game-start check.
los_lanes::Placement los_placement;
// The pose multiply as init placed it (pose_multiply.hpp), for the game-start check.
pose_multiply::Placement pose_placement;
// The fatigue memo's two sites as its hooks left them (fatigue_memo.hpp), for the game-start check.
std::array<std::array<uint8_t, fatigue_memo::ENTRY_BYTES>, fatigue_memo::ENTRY_COUNT> memo_site_bytes = {};
// A game start has run the soldier pool's checks (soldier_pool.hpp): only the first one can turn the pool on. The
// scenery pool's (rigid_pool.hpp) and the vegetation pool's (vegetation_pool.hpp) the same.
bool soldier_pool_started = false;
bool scenery_pool_started = false;
bool vegetation_pool_started = false;
// Each pool's entry as the loader's hook left it (the pool's step writes it), for the game-start compare.
AppliedSite soldier_pool_site;
AppliedSite scenery_pool_site;
AppliedSite vegetation_pool_site;
// The effect update's two calls (effect_calls.hpp), and from how many effects a type runs on all cores, as the key has it.
AppliedSite particle_add_site;
AppliedSite effect_type_site;
uint32_t effect_type_limit = 0;
bool effect_calls_started = false;
// A detail pool (detail_pool.hpp) across the game's starts: its entry as the loader's hook left it, whether a start
// has run its checks, and the bytes the first start's probe of its list sort ran through (the sort call window, then
// the first bytes at the window's two game functions and at a rewrite's function, zero without one).
constexpr size_t SORT_ENTRY_BYTES = 15;
struct DetailPoolStart {
  AppliedSite site;
  bool started = false;
  std::array<uint8_t, rigid_pool::SORT_WINDOW_BYTES + (3 * SORT_ENTRY_BYTES)> sort_bytes = {};
};
DetailPoolStart decal_dirt_pool_start;
DetailPoolStart billboard_pool_start;
// The early soldier sort's two sites as its hooks left them (early_sort.hpp), for the game-start compare.
AppliedSite scene_update_site;
AppliedSite node_free_site;
AppliedSite ground_plain_site;
AppliedSite ground_custom_site;
// The picking lists' site the same way (pack_window.hpp).
AppliedSite scene_views_site;

// The engine rows (battle_step.hpp, hand_over.hpp): each with its switch in core_wanted, its lane of engine_status,
// and the check of the game code its reasoning stands on, at init and again at the game's start.
struct EngineRow {
  Row row = ROW_COUNT;
  uint32_t core_bit = 0;
  uint32_t lane_shift = 0;
  std::atomic<bool>* code_read = nullptr;
  bool (*check_code)(const LoaderApi& loader) noexcept = nullptr;
  // Ours (ATN 11-27): set by a check whose only misses were another mod's known spots.
  const bool* other_mod = nullptr;
};
inline constexpr std::array<EngineRow, 3> ENGINE_ROWS = {{
    {.row = ROW_BATTLE_STEP,
     .core_bit = CORE_STEP,
     .lane_shift = ENGINE_STEP_SHIFT,
     .code_read = &battle_step::state.code_read,
     .check_code = &battle_step::CheckGameCode},
    {.row = ROW_CONTACT_SPLIT,
     .core_bit = CORE_SPLIT,
     .lane_shift = ENGINE_SPLIT_SHIFT,
     .code_read = &battle_step::contact.code_read,
     .check_code = &battle_step::CheckContactCode,
     .other_mod = &battle_step::contact.other_mod},
    {.row = ROW_HAND_OVER,
     .core_bit = CORE_HAND_OVER_POINT,
     .lane_shift = ENGINE_HAND_OVER_SHIFT,
     .code_read = &hand_over::code_read,
     .check_code = &hand_over::CheckGameCode},
}};
// Ours (ATN 11-27): the lane of an engine row whose code check did not hold, at init or at the game's start.
EngineState RefusedLane(const EngineRow& engine) noexcept {
  if (engine.other_mod != nullptr && *engine.other_mod) return ENGINE_OTHER_MOD;
  return ENGINE_CODE_DIFFERS;
}

// A restart-only value's key in [Attila64Plugin.Values], read at init for the game's start.
struct RestartKey {
  bool present = false;
  bool eight_hex_digits = false;
  uint32_t bits = 0;
};
std::array<RestartKey, TWEAKS.size()> restart_keys = {};
std::array<TweakSlot, TWEAKS.size()> tweak_slots = {};
bool dx11_route = false;

// Whether the soldier pack's game code is the code that was read (pack_rows.hpp), beside what the game code row wrote in it.
[[nodiscard]] bool PackCodeRead(const LoaderApi& api) {
  const AppliedSite& push = applied_sites[LABEL_STLF_34F37F6];
  return pack_rows::CheckGameCode(GetModuleHandleW(L"perffix64.dll") != nullptr,
                                  (push.applied ? push.bytes.data() : nullptr), api);
}

}  // namespace

extern "C" __declspec(dllexport) int attila64_plugin_init(const LoaderApi* api) {
  loader = api;
  // The add-on stores only the scales it changes.
  for (size_t scale = 0; scale < SCALE_COUNT; ++scale) {
    block.scales[scale].store(NEUTRAL_SCALES[scale], std::memory_order_relaxed);
  }
  const auto refuse = [](Status status, const char* why) {
    loader->log("renodx_attila64: not used: %s", why);
    block.status.store(status, std::memory_order_release);
    return 1;
  };
  // The loader keeps a plugin loaded for the process; pinned so that no FreeLibrary can drop the hooked code.
  HMODULE module = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                         reinterpret_cast<LPCWSTR>(&attila64_plugin_init), &module)
      == FALSE) {
    return refuse(STATUS_WRONG_LOADER, "the plugin's module could not be pinned");
  }
#if !defined(CONTROL_CHECK_BOX)
  failed_check::Install(*api);
#endif

  // The loader and the game build the sites were made for. The loader's range first, and no byte of the game is read
  // before it holds: with another game range nothing has to be mapped at our game start (an access fault in the
  // loader's process).
  if (api->api_version < LOADER_API_VERSION || api->game_lo != GAME_LO || api->game_hi < GAME_HI_MIN) {
    return refuse(STATUS_WRONG_LOADER, "loader interface or game range not as written for");
  }
  if (std::memcmp(reinterpret_cast<const void*>(GAME_LO), ELF_MAGIC.data(), ELF_MAGIC.size()) != 0
      || std::memcmp(reinterpret_cast<const void*>(BUILD_ID_NOTE_ADDRESS), BUILD_ID_NOTE.data(), BUILD_ID_NOTE.size())
             != 0) {
    return refuse(STATUS_WRONG_GAME, "another game build");
  }
  // The loader loads plugins in file-name order and another plugin may check the game's code at its own init: a renamed
  // file would come before it and change bytes it expects.
  wchar_t path[PATH_CAPACITY];
  const DWORD path_length = GetModuleFileNameW(module, path, PATH_CAPACITY);
  if (path_length == 0 || path_length == PATH_CAPACITY) {
    return refuse(STATUS_WRONG_LOADER, "the plugin's file path could not be read");
  }
  if (const wchar_t* file_name = std::wcsrchr(path, L'\\');
      file_name == nullptr || lstrcmpiW(file_name + 1, MODULE_NAME) != 0) {
    return refuse(STATUS_WRONG_LOADER, "the file was renamed (the loader's plugin order needs the shipped name)");
  }

  // <exe dir>\<file>; false when the path does not fit.
  const auto beside_exe = [](std::wstring_view file, wchar_t* file_path) {
    const DWORD exe_length = GetModuleFileNameW(nullptr, file_path, PATH_CAPACITY);
    if (exe_length == 0 || exe_length == PATH_CAPACITY) return false;
    wchar_t* exe_name = std::wcsrchr(file_path, L'\\');
    if (exe_name == nullptr || static_cast<size_t>(exe_name + 1 - file_path) + file.size() + 1 > PATH_CAPACITY) {
      return false;
    }
    std::wmemcpy(exe_name + 1, file.data(), file.size());
    exe_name[1 + file.size()] = L'\0';
    return true;
  };
  // Without a path every key keeps its default.
  wchar_t ini[PATH_CAPACITY];
  const bool has_ini = beside_exe(INI_FILE, ini);
  const auto ini_int = [&](const wchar_t* key, int default_value) {
    if (!has_ini) return default_value;
    return static_cast<int>(GetPrivateProfileIntW(INI_SECTION, key, default_value, ini));
  };
  // A whole-number key of [Attila64Plugin.Values]; its default without it.
  const auto values_int = [&](const wchar_t* key, int default_value) {
    return (has_ini ? static_cast<int>(GetPrivateProfileIntW(INI_VALUES_SECTION, key, default_value, ini))
                    : default_value);
  };
  if (ini_int(INI_ENABLED, ENABLED_DEFAULT) == 0) {
    return refuse(STATUS_OFF, "[Attila64Plugin] Enabled=0 in ReShade.ini");
  }

  // Logged only: the loader exe's file version and the plugins folder's other DLLs (fixed buffers: nothing here may
  // throw into the loader). `perffix`, his module or his mutex when he is loaded under another name, is init's one
  // answer on whether PerfFix is there: the log line's, and the one the site check below hands to both stand-aside
  // rules (patcher.hpp OtherCodeAt). His version is another question (perffix_module.hpp, his module's text only).
  const auto exe_version = twattila::ModuleFileVersion(nullptr).value_or(std::array<uint16_t, 4>{});

  bool perffix = GetModuleHandleW(L"perffix64.dll") != nullptr;
  if (!perffix) {
    wchar_t mutex_name[64];
    std::swprintf(mutex_name, std::size(mutex_name), L"Local\\AttilaEngineFix_%lu", GetCurrentProcessId());
    if (HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, mutex_name); mutex != nullptr) {
      perffix = true;
      CloseHandle(mutex);
    }
  }

  // Without a path for the loader's note the route counts as not DirectX 11: nothing restart-only is written.
  wchar_t route_note[PATH_CAPACITY];
  const tweaks::Route route =
      (beside_exe(tweaks::ROUTE_NOTE_FILE, route_note) ? tweaks::FindRoute(route_note) : tweaks::ROUTE_NO_NOTE);
  dx11_route = (route == tweaks::ROUTE_DX11_SWITCH || route == tweaks::ROUTE_DX11_NOTE);

  char other_plugins[512] = "none";
  size_t other_length = 0;
  char pattern[PATH_CAPACITY];
  std::snprintf(pattern, sizeof(pattern), "%s\\*.dll", api->plugin_dir);
  WIN32_FIND_DATAA found;
  if (HANDLE search = FindFirstFileA(pattern, &found); search != INVALID_HANDLE_VALUE) {
    do {
      if (lstrcmpiA(found.cFileName, MODULE_NAME_NARROW.data()) == 0) continue;
      if (other_length >= sizeof(other_plugins)) continue;
      const int written = std::snprintf(other_plugins + other_length, sizeof(other_plugins) - other_length, "%s%s",
                                        ((other_length == 0) ? "" : ", "), found.cFileName);
      other_length += std::max(written, 0);
    } while (FindNextFileA(search, &found));
    FindClose(search);
  }

  loader->log(
      "renodx_attila64 %s: game build ok, loader api %u (%s) / exe %u.%u.%u.%u, game end %p, graphics %s, "
      "perffix64 %s, other plugins: %s. Changes drawing, sound memory and CPU core use only; battles, replays and "
      "multiplayer stay the same.",
      PLUGIN_VERSION, api->api_version, api->engine_version, exe_version[0], exe_version[1], exe_version[2],
      exe_version[3], reinterpret_cast<void*>(api->game_hi), tweaks::ROUTE_WORDS[route], (perffix ? "loaded" : "off"),
      other_plugins);

  // The restart-only keys the add-on wrote for this start. The loader reads its frame cap on the first frame, after
  // this init.
  const HMODULE loader_c_library = tweaks::ImportedFrom(GetModuleHandleW(nullptr), "getenv");
  tweaks::SetLoaderFrameCap(values_int(INI_SOL_FRAME_CAP, 0) == 1, loader_c_library, *api);
  if (ini_int(INI_TWEAKS, TWEAKS_DEFAULT) != 0) {
    for (size_t index = 0; index < TWEAKS.size(); ++index) {
      if (!has_ini || !TWEAKS[index].restart_only) continue;
      wchar_t key[TWEAK_NAME_CAPACITY] = {};
      std::ranges::copy(std::string_view(TWEAKS[index].name), key);
      wchar_t text[16];
      if (GetPrivateProfileStringW(INI_VALUES_SECTION, key, L"", text, static_cast<DWORD>(std::size(text)), ini) == 0) {
        continue;
      }
      restart_keys[index].present = true;
      restart_keys[index].eight_hex_digits = tweaks::ParseKeyBits(text, &restart_keys[index].bits);
    }
    block.tweaks_status.store(TWEAKS_PENDING, std::memory_order_relaxed);
  }

  grass_draw_code_read.store(
      battle_step::Fnv1a<uint32_t>(reinterpret_cast<const uint8_t*>(uintptr_t{SITES[LABEL_GRASS_DRAW_ENTRY].address}),
                                   GRASS_DRAW_NO_LOD_BYTES)
          == GRASS_DRAW_NO_LOD_HASH,
      std::memory_order_relaxed);
  const bool hand_over_measure = ini_int(INI_HAND_OVER_MEASURE, 0) == 1;
  const bool soldier_rigid_parts_wanted = ini_int(INI_SOLDIER_ID_RIGID, 0) == 1;
  // The first refusal of each group, under its lead's label (sites.h Site::group); REFUSAL_NONE: in so far. The game
  // code row is in while one of its groups is (set after its steps). Any other row is one group: its bit goes into
  // rows_refused with its first refusal. But for the soldier identity row's rigid parts, a group of their own inside
  // the row: their refusal leaves the row in.
  std::array<Refusal, SITES.size()> group_refusals = {};
  const auto refuse_site = [&group_refusals](const Site& site, Refusal refusal) {
    if (group_refusals[site.group] == REFUSAL_NONE) {
      group_refusals[site.group] = refusal;
    }
    if (site.row != ROW_GAME_CODE && site.group != LABEL_RIGID_PART_ADD_1) {
      block.rows_refused |= RowBit(static_cast<Row>(site.row));
    }
  };
  // Also true for a row that a rule of its own took out (its bit alone).
  const auto group_out = [&group_refusals](const Site& site) {
    return group_refusals[site.group] != REFUSAL_NONE
           || (block.rows_refused & RowBit(static_cast<Row>(site.row))) != 0;
  };
  // Every site is checked before any is written: a group goes in whole or not at all (every row but the game code row
  // is one group), and one site's bytes can lie in another's window (the shadow sizes and cascade counts).
  std::array<SiteCheck, SITES.size()> site_checks = {};
  // The sound guard row's sites another guard holds (sound_guard.hpp OtherGuardAt), and their ranges, one bit each in
  // SOUND_RANGES' order.
  std::array<bool, SITES.size()> other_guard_sites = {};
  uint32_t other_guard_ranges = 0;
  // The list sort windows that hold another party's sort (list_sort.hpp OtherSortAt).
  std::array<bool, SITES.size()> other_sort_sites = {};
  for (size_t index = 0; index < SITES.size(); ++index) {
    const auto row = static_cast<Row>(SITES[index].row);
    site_checks[index] = {.refusal = REFUSAL_OFF};
    if (ini_int(ROW_INI_KEYS[row], ((ROWS_OFF_BY_DEFAULT & RowBit(row)) != 0) ? 0 : ROW_INSTALL_DEFAULT) != 0) {
      block.rows_tried |= RowBit(row);
      site_checks[index] = CheckSite(SITES[index], FOREIGN);
      // A hand-made stub or a call site stands on all of its group's held game code: the sprite rows' stub computes
      // what the half's function computes, so the two are one group (sites.h). A call site's window is held the same
      // way, and is a group of its own. A slot call site's held code is the two game functions its window called.
      if (site_checks[index].refusal == REFUSAL_NONE && StandsOnHeldCode(SITES[index])
          && !std::ranges::all_of(HELD_RANGES, [index](const HeldRange& range) {
               return SITES[range.label].group != SITES[index].group || HeldRangeUnchanged(range, false);
             })) {
        site_checks[index].refusal = REFUSAL_HELD;
        for (const HeldRange& range : HELD_RANGES) {
          if (range.label != index) continue;
          LogChangedMaskRegions(*api, range);
        }
      }
    }
    // The soldier identity row's rigid parts are a test arm's (plugin_block.h INI_SOLDIER_ID_RIGID): their group is off
    // like a row without its key, the row stays in.
    if (SITES[index].group == LABEL_RIGID_PART_ADD_1 && !soldier_rigid_parts_wanted) {
      site_checks[index] = {.refusal = REFUSAL_OFF};
    }
    // Two kinds of site stand aside for another party's code in them, both by one rule (patcher.hpp OtherCodeAt, with
    // init's own answer on PerfFix) and with nothing written there.
    // A list sort window that holds another party's sort is no refusal: the sort's step stands aside there (the
    // window's group is in, the list keeps that party's sort). Nothing of ours stands on the window's two game
    // functions then, so their held ranges are not asked. Only a window whose margins are the game's (DIFFERS).
    if (SITES[index].kind == SITE_SLOT_CALL && site_checks[index].refusal == REFUSAL_DIFFERS
        && list_sort::OtherSortAt(*api, SITES[index], perffix)) {
      site_checks[index] = {};
      other_sort_sites[index] = true;
    }
    // A sound guard site that another guard holds is no refusal: the row stands aside for it below (CheckGameCode).
    if (row == ROW_SOUND_GUARD
        && (site_checks[index].refusal == REFUSAL_DIFFERS || site_checks[index].refusal == REFUSAL_NEIGHBOUR)) {
      const auto range = std::ranges::find(SOUND_RANGES, SITES[index].address, &SoundRange::field);
      if (sound_guard::OtherGuardAt(*api, SITES[index], *range, perffix)) {
        site_checks[index] = {};
        other_guard_ranges |= 1u << (range - SOUND_RANGES.begin());
        other_guard_sites[index] = true;
      }
    }
    if (site_checks[index].refusal != REFUSAL_NONE) {
      refuse_site(SITES[index], site_checks[index].refusal);
    }
  }
  // The shadow row stands on Medium's own cascade writes too, whatever the keys say: part of the row's check.
  // deviation: the 32-bit add-on then only leaves the cascade counts alone (graphics_hooks.hpp shadow_map::Set), here
  // the row stays out, because a row goes in whole or not at all (rt_port_64.md R2.4).
  if ((block.rows_tried & RowBit(ROW_SHADOW_MAP)) != 0
      && std::memcmp(reinterpret_cast<const void*>(MEDIUM_CASCADES_ADDRESS), MEDIUM_CASCADES.data(),
                     MEDIUM_CASCADES.size())
             != 0) {
    block.rows_refused |= RowBit(ROW_SHADOW_MAP);
    loader->log("renodx_attila64: shadow cascades: Medium's own writes at %#x are not the game's, "
                "the shadow map row stays out",
                static_cast<uint32_t>(MEDIUM_CASCADES_ADDRESS));
  }
  // The soldier identity row keeps each thread's open submit in a TLS slot of its own, before its hooks and stubs are
  // written (soldier_id.hpp OpenSubmit): an index past the TEB's own slots has no place its stubs' gate can read, and
  // the row stays out.
  if ((block.rows_tried & ~block.rows_refused & RowBit(ROW_SOLDIER_ID)) != 0) {
    const DWORD slot = TlsAlloc();
    if (slot < TLS_MINIMUM_AVAILABLE) {
      soldier_id::state.submit_slot = slot;
    } else {
      if (slot != TLS_OUT_OF_INDEXES) {
        TlsFree(slot);
      }
      block.rows_refused |= RowBit(ROW_SOLDIER_ID);
      loader->log("renodx_attila64: soldier id: no TLS slot among the thread's own 64 (%#lx), the soldier id row stays "
                  "out",
                  slot);
    }
  }
  // The sound guard row's own check (sound_guard.hpp), with the row tried and each of its sites the game's or another
  // guard's: whether its step below writes them. When it does not, the site loop takes them as patch sites with
  // nothing to write (checked, the bytes that stand there kept) and the row is in: standing aside for another guard
  // is no refusal.
  // The add-on's value key SoundGuard (the row's install key has the same name in its own section) set to 0 is the
  // same state by the player's choice: nothing is written, the row stays in. No key, or any other number: on.
  bool sound_guard_written = false;
  if ((block.rows_tried & ~block.rows_refused & RowBit(ROW_SOUND_GUARD)) != 0) {
    if (values_int(INI_SOUND_GUARD, 1) != 0) {
      SYSTEM_INFO system = {};
      GetSystemInfo(&system);
      sound_guard_written = sound_guard::CheckGameCode(
          *api, SOUND_RANGES, reinterpret_cast<uintptr_t>(system.lpMinimumApplicationAddress),
          other_guard_ranges);
    } else {
      loader->log("renodx_attila64: sound guard: SoundGuard 0 in [Attila64Plugin.Values], ours left out, sites "
                  "checked only");
    }
  }
  // The step pieces row's own check (step_pieces.hpp), with the row tried and its site the game's: whether its step
  // below writes the site. When it does not (the add-on's value key is 0, or the game code the row stands on is
  // not the game's), the site loop takes it as a patch site with nothing to write, and the row is in.
  bool step_pieces_written = false;
  if ((block.rows_tried & ~block.rows_refused & RowBit(ROW_STEP_PIECES_FIRST)) != 0) {
    if (values_int(INI_STEP_PIECES_FIRST, STEP_PIECES_FIRST_DEFAULT) != 0) {
      step_pieces_written = step_pieces::CheckGameCode(*api, STEP_PIECES_RANGES, "init");
    } else {
      loader->log("renodx_attila64: step pieces first: off (StepPiecesFirst in [Attila64Plugin.Values])");
    }
  }
  // The steady shadow maps row (steady_shadows.hpp) runs only on the game's code as read: here, with the row tried and its
  // sites the game's, and again at the game's start.
  const bool steady_shadows_read = (block.rows_tried & ~block.rows_refused & RowBit(ROW_STEADY_SHADOWS)) != 0
                                   && steady_shadows::CheckGameCode(*api);
  // Without its code the row is refused before its sites are written: neither hook goes in, and the add-on hides the row.
  if ((block.rows_tried & ~block.rows_refused & RowBit(ROW_STEADY_SHADOWS)) != 0 && !steady_shadows_read) {
    block.rows_refused |= RowBit(ROW_STEADY_SHADOWS);
  }
  // Soldiers Out of View (soldiers_out_of_view.hpp) by the same rule.
  const bool soldier_view_read = (block.rows_tried & ~block.rows_refused & RowBit(ROW_SOLDIERS_OUT_OF_VIEW)) != 0
                                 && soldiers_out_of_view::CheckGameCode(*api);
  if ((block.rows_tried & ~block.rows_refused & RowBit(ROW_SOLDIERS_OUT_OF_VIEW)) != 0 && !soldier_view_read) {
    block.rows_refused |= RowBit(ROW_SOLDIERS_OUT_OF_VIEW);
  }
  steady_shadows::state.game_widths = (values_int(INI_STEADY_SHADOW_SPLITS, 0) == 1);
  // Shadow Map Size, restart-only like the engine values: the add-on's key. The sizes are written before the add-on is
  // loaded, so what Automatic stands for is settled here (plugin_block.h INI_STEADY_SHADOW_MAPS).
  int shadow_map_size = values_int(INI_SHADOW_MAP_SIZE, SHADOW_MAP_SIZE_AUTOMATIC);
  const bool shadow_size_automatic = (shadow_map_size == SHADOW_MAP_SIZE_AUTOMATIC);
  if (shadow_size_automatic && steady_shadows_read) {
    wchar_t addon[PATH_CAPACITY];
    const bool first_start = beside_exe(ADDON_FILE, addon) && GetFileAttributesW(addon) != INVALID_FILE_ATTRIBUTES && has_ini
                             && GetPrivateProfileIntW(INI_ADDON_SECTION, INI_ADDON_RAYS_SHADOW_THE_SUN, 0, ini) == 0;
    shadow_map_size = ((values_int(INI_STEADY_SHADOW_MAPS, (first_start ? 1 : 0)) == 1) ? 1 : 0);
  } else if (shadow_map_size == SHADOW_MAP_SIZE_GAME) {
    shadow_map_size = 0;
  }
  const bool shadow_size_in_range = (shadow_map_size >= 1 && shadow_map_size <= SHADOW_MAP_SIZE_STEPS);
  const bool shadow_sizes_written = (shadow_size_in_range && dx11_route);
  // Two Shadow Cascades Under Rays, the same way: the add-on's key is 1 while its row and the rays' shadows are on.
  const int shadow_cascades = values_int(INI_SHADOW_CASCADES, 0);
  const bool shadow_cascades_written = (shadow_cascades == 1 && dx11_route);
  // The animation cache's page count, the same way. The game reads it only when it makes the cache's pages (its scene
  // start, an options change), so the one store below at init holds for the whole run.
  const int animation_pages = values_int(INI_ANIMATION_PAGES, 0);
  const bool animation_pages_in_range =
      (animation_pages >= ANIMATION_PAGES_MIN && animation_pages <= ANIMATION_PAGES_MAX);
  const bool animation_pages_written = (animation_pages_in_range && dx11_route);
  const auto animation_pages_bits = static_cast<uint32_t>(animation_pages);  // the bytes the data site gets
  // The plugin's own region for its blocks near the game (OwnCodeNearGame): the first free 64 KiB from the first
  // 1 MiB boundary above the game on (where the loader's own page lies, 1.3.56: the bytes between the game's end and
  // that boundary are left as they are), the whole of it within a jmp rel32 of the game's first byte, so of every
  // site (each block's own reach is checked where it is placed, as before). Without one every block of ours is left
  // out, each step in its own words (NO_MEMORY). It is committed without write access: every block's write opens and
  // closes its own bytes (patcher.hpp WriteNearCode), so nothing else can write the code. The test key
  // OwnNearCodeArm 0 takes the blocks from the loader's page instead; a value above 1 is a test's too, the bytes the
  // region hands out.
  // The loader's interface with code_near_game the plugin's own: what every step that places a block of ours is given.
  LoaderApi near_api = *api;
  const int own_near_code_arm = ini_int(INI_OWN_NEAR_CODE_ARM, 1);
  const bool own_near_code_wanted = own_near_code_arm != 0;
  if (own_near_code_wanted) {
    near_api.code_near_game = &OwnCodeNearGame;
    SYSTEM_INFO system_info = {};
    GetSystemInfo(&system_info);
    const uintptr_t granularity = system_info.dwAllocationGranularity;
    for (uintptr_t base = (api->game_hi + (OWN_NEAR_CODE_BOUNDARY - 1)) & ~(OWN_NEAR_CODE_BOUNDARY - 1);
         own_near_code.next == nullptr && trampoline::InJumpReach(api->game_lo, base + OWN_NEAR_CODE_BYTES);
         base += granularity) {
      own_near_code.next = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(base), OWN_NEAR_CODE_BYTES,
                                                              MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READ));
    }
    if (own_near_code.next != nullptr) {
      own_near_code.end = own_near_code.next
                          + ((own_near_code_arm > 1) ? std::min<size_t>(own_near_code_arm, OWN_NEAR_CODE_BYTES)
                                                     : OWN_NEAR_CODE_BYTES);
      loader->log("renodx_attila64: near code: the plugin's own blocks at %p, %#zx bytes",
                  static_cast<void*>(own_near_code.next), static_cast<size_t>(own_near_code.end - own_near_code.next));
    } else {
      loader->log("renodx_attila64: near code: no free memory in reach above the game, the plugin's own blocks are "
                  "left out");
    }
  } else {
    loader->log("renodx_attila64: near code: OwnNearCodeArm 0, the plugin's own blocks in the loader's page");
  }
  // The plugin's own code near the game so far and where the first of it starts (game_code.hpp LEAD_GAP_BYTES). The
  // loader's hook blocks count only where our blocks follow them in its page (OwnNearCodeArm 0).
  size_t near_code_ours = 0;
  const uint8_t* near_code_first = nullptr;
  const auto count_near_code = [&near_code_ours, &near_code_first](const void* taken, size_t bytes) {
    if (near_code_ours == 0) {
      near_code_first = static_cast<const uint8_t*>(taken);
    }
    near_code_ours += bytes;
  };
  // The loader's entry hook at a site CheckSite accepted (the site loop's, and the soldier pool's own step).
  // Without an original: no code memory while the site still holds the game's bytes, else a write that failed under
  // us. With one the site must no longer hold the game's bytes (the loader's jump is its own, so that is all there
  // is to compare): a "hooked" from the loader is not taken on trust.
  const auto apply_hook = [&](const Site& site, void* replacement, AppliedSite* applied) {
    const uint8_t* expect = site.window.data() + SITE_MARGIN;
    void* original = api->hook(site.address, expect, site.length, replacement);
    const bool unchanged =
        std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), expect, site.length) == 0;
    // Null with the site changed has no way back and gets none: the loader's hook returns null only before it writes
    // (the bytes differ, no memory near the game), and init runs alone, so no other writer comes between.
    if (original == nullptr) return (unchanged ? REFUSAL_NO_MEMORY : REFUSAL_WRITE_FAILED);
    if (unchanged) return REFUSAL_WRITE_FAILED;
    applied->original = original;
    std::memcpy(applied->bytes.data(), reinterpret_cast<const void*>(uintptr_t{site.address}), site.length);
    applied->applied = true;
    if (!own_near_code_wanted) {
      count_near_code(original, LOADER_HOOK_BYTES);
    }
    return REFUSAL_NONE;
  };
  // The soldier runs row with its value key 0: its sites are checked and keep the game's bytes, so the game's own loops
  // run without a hook of ours, and the row is in (the player's choice is no refusal).
  const bool soldier_runs_wanted = values_int(INI_SOLDIER_RUNS, SOLDIER_RUNS_DEFAULT) != 0;
  for (size_t index = 0; index < SITES.size(); ++index) {
    const Site& site = SITES[index];
    const auto row = static_cast<Row>(site.row);
    const bool checked_only = (row == ROW_SOLDIER_RUNS && !soldier_runs_wanted);
    SiteCheck check = site_checks[index];
    // The soldier parts row's scale is applied by the model detail row's hook (hooks.hpp ModelLodEntry), whose site
    // comes first in the table: with that row off or refused the soldier parts row stays out, with a line of its own.
    if (row == ROW_SOLDIER_PARTS && (block.rows_refused & RowBit(ROW_SOLDIER_PARTS)) == 0
        && (block.rows_applied & ~block.rows_refused & RowBit(ROW_MODEL_DETAIL)) == 0) {
      block.rows_refused |= RowBit(ROW_SOLDIER_PARTS);
      loader->log("renodx_attila64: soldier parts: the model detail row is not in, the soldier parts row stays out");
    }
    // The soldier identity row's table goes to the add-on from the pass draw row's hook (hooks.hpp HandOverSoldiers), so
    // without that row it stays out the same way.
    if (row == ROW_SOLDIER_ID && (block.rows_refused & RowBit(ROW_SOLDIER_ID)) == 0
        && (block.rows_applied & ~block.rows_refused & RowBit(ROW_PASS_DRAW)) == 0) {
      block.rows_refused |= RowBit(ROW_SOLDIER_ID);
      loader->log("renodx_attila64: soldier id: the pass draw row is not in, the soldier id row stays out");
    }
    if (check.refusal == REFUSAL_NONE && group_out(site)) {
      check.refusal = (((block.rows_refused & RowBit(row)) != 0) ? REFUSAL_ROW : REFUSAL_GROUP);
    }
    // A size site's two floats become the key's size at every level, a cascade site's number Medium's (2 cascades, 0), as
    // the 32-bit add-on writes them (graphics_hooks.hpp shadow_map::Set; its sizes keep Medium at half), the shadow
    // length's a no-op (steady_shadows.hpp). A site whose key asks for nothing is only checked: the row is in once all of
    // its sites are the game's, so a later key applies at the next start.
    const bool size_rewritten = (shadow_sizes_written && IsShadowSizeSite(site));
    // The four cascade sites by name: another patch site of the row would not get a cascade number.
    const uint8_t* own_bytes = nullptr;
    if (site.label == LABEL_SHADOW_LENGTH_UNDER) {
      own_bytes = steady_shadows::POINT_SKIPPED.data();
    }
    if (shadow_cascades_written) {
      switch (site.label) {
        case LABEL_SHADOW_COUNT_HIGH:
        case LABEL_SHADOW_COUNT_MAX:  own_bytes = MEDIUM_CASCADES.data() + MEDIUM_COUNT_OFFSET; break;
        case LABEL_SHADOW_EXTRA_HIGH:
        case LABEL_SHADOW_EXTRA_MAX:  own_bytes = MEDIUM_CASCADES.data() + MEDIUM_EXTRA_OFFSET; break;
        default:                      break;
      }
    }
    // A hand-made stub's site, a call site, a slot call site, a rewrite in place (the game code row's patches), and a
    // sound guard site or the step pieces row's when it will be written, belong to their row's steps after this loop,
    // which take their code memory after this loop's rows.
    if (check.refusal == REFUSAL_NONE
        && (site.kind == SITE_RAW_STUB || site.kind == SITE_CALL || site.kind == SITE_SLOT_CALL
            || (site.kind == SITE_PATCH && row == ROW_GAME_CODE) || (row == ROW_SOUND_GUARD && sound_guard_written)
            || (row == ROW_STEP_PIECES_FIRST && step_pieces_written))) {
      continue;
    }
    if (check.refusal == REFUSAL_NONE && site.kind == SITE_HOOK && !checked_only) {
      check.refusal = apply_hook(site, REPLACEMENTS[site.label], &applied_sites[index]);
    } else if (check.refusal == REFUSAL_NONE && site.kind == SITE_MID) {
      check.refusal = ApplyMidSite(near_api, site, reinterpret_cast<trampoline::MidHandler>(REPLACEMENTS[site.label]),
                                   MID_SITE_GATES[site.label], &applied_sites[index]);
      if (check.refusal == REFUSAL_NONE) {
        count_near_code(static_cast<const uint8_t*>(applied_sites[index].original) - trampoline::MID_GATE_BYTES,
                        trampoline::MID_STUB_FIXED_BYTES + site.length);
      }
    } else if (check.refusal == REFUSAL_NONE && site.kind == SITE_DATA) {
      ApplyData(site, (animation_pages_written ? reinterpret_cast<const uint8_t*>(&animation_pages_bits) : nullptr),
                &applied_sites[index]);
    } else if (check.refusal == REFUSAL_NONE) {
      std::array<uint8_t, PATCH_SITE_LONGEST> written = {};
      if (size_rewritten) {
        std::array<float, 2> size = {};
        std::memcpy(size.data(), site.window.data() + SITE_MARGIN, sizeof(size));
        // The size the menu names, at every level: Medium's game size is half of the others'.
        const int step = shadow_map_size + ((site.label == LABEL_SHADOW_SIZE_MEDIUM) ? 1 : 0);
        size[0] *= static_cast<float>(1 << step);
        size[1] *= static_cast<float>(1 << step);
        std::memcpy(written.data(), size.data(), sizeof(size));
      } else if (own_bytes != nullptr) {
        std::memcpy(written.data(), own_bytes, site.length);
      }
      check.refusal = ApplyPatch(*api, site, ((size_rewritten || own_bytes != nullptr) ? written.data() : nullptr),
                                 &applied_sites[index]);
    }
    if (check.refusal == REFUSAL_NONE) {
      originals[site.label] = applied_sites[index].original;
      block.rows_applied |= RowBit(row);
      // A patch site that was only checked is in too (the game-start count is the sites in), with its own words; a
      // check site is only ever checked. A data site with nothing to store the same.
      if (((site.kind == SITE_PATCH || site.kind == SITE_CHECK) && !size_rewritten && own_bytes == nullptr)
          || (site.kind == SITE_DATA && !animation_pages_written) || checked_only) {
        // Two whole lines, each as one string in the file (the tests read them there).
        loader->log((other_guard_sites[index] ? "renodx_attila64: site %s %#x: applied (another guard's bytes kept)"
                                              : "renodx_attila64: site %s %#x: applied (game's bytes kept)"),
                    LABEL_WORDS[site.label], site.address);
      } else {
        loader->log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
      }
    } else {
      // The site's one line: its row's steps below say nothing more of it (the lambda behind this loop).
      site_checks[index].refusal = check.refusal;
      refuse_site(site, check.refusal);
      const bool foreign = (check.refusal == REFUSAL_FOREIGN);
      loader->log("renodx_attila64: site %s %#x: skipped (%s%s%s)", LABEL_WORDS[site.label], site.address,
                  REFUSAL_WORDS[check.refusal], (foreign ? " " : ""), (foreign ? OWNER_WORDS[check.owner] : ""));
    }
  }
  // The rigid parts' handlers add keys only with both of their sites in (a site written before the other's refusal
  // stays), and with the row.
  if ((block.rows_applied & ~block.rows_refused & RowBit(ROW_SOLDIER_ID)) != 0) {
    soldier_id::state.rigid_parts = !group_out(SITES[LABEL_RIGID_PART_ADD_1]);
    if (soldier_rigid_parts_wanted && !soldier_id::state.rigid_parts) {
      loader->log("renodx_attila64: soldier id: the rigid parts' sites are out, the soldiers keep their identity "
                  "without them");
    }
  }
  // A site of a group that is out: one `skipped (GROUP)` line unless the site loop printed its own, and no write.
  const auto group_skipped = [&group_out, &site_checks](const Site& site) {
    if (!group_out(site)) return false;
    if (site_checks[site.label].refusal == REFUSAL_NONE) {
      loader->log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                  REFUSAL_WORDS[REFUSAL_GROUP]);
    }
    return true;
  };
  // A hand-made stub's jump back into the game, for where the stub will run: the rel32 at `rel32_offset` of `code`,
  // which will lie at `code_address`. False: the target is out of a rel32's reach.
  const auto link_exit = [](std::span<uint8_t> code, size_t rel32_offset, uintptr_t code_address, uintptr_t target) {
    const uintptr_t jump = code_address + rel32_offset - 1;
    const auto displacement = static_cast<uint32_t>(target - (jump + trampoline::JUMP_BYTES));
    std::memcpy(code.data() + rel32_offset, &displacement, sizeof(displacement));
    return trampoline::InJumpReach(jump, target);
  };
  // The add-on's value key of the game code row, for both of its steps (0: its sites are checked, nothing written).
  const bool game_code_wanted = values_int(INI_FASTER_GAME_CODE, FASTER_GAME_CODE_DEFAULT) != 0;
  // The CPU's instruction sets, read once for every piece behind the game code row that asks (the sprite rows' form
  // here, the line-of-sight lanes below), and only when that row is tried: nothing else reads the answer.
  cpu_isa::IsaSupport isa = (((block.rows_tried & RowBit(ROW_GAME_CODE)) != 0)
                                 ? cpu_isa::SupportedIsa(cpu_isa::ReadCpuFeatures())
                                 : cpu_isa::IsaSupport{});
  const int stlf_sse41_arm = ini_int(INI_STLF_SSE41_ARM, 1);
  if (stlf_sse41_arm == STLF_SSE41_ARM_NO_CPU_BIT) {
    isa.sse41 = cpu_isa::ISA_NO_CPU_BIT;
  }
  // The game code row, after the loop's rows have their code memory and before the sprite shadows row's step: when
  // no code memory near the game is left, only these two rows' stubs stay out. All of its stubs go into one piece of
  // code memory, whole before the first site points at it, then the sites one by one; a site that fails takes its
  // group out (the loop below takes the group's earlier sites out again) and the other groups go on. With the
  // add-on's value key 0 nothing is written and the row is in: its checks passed, and the key is the player's own.
  if ((block.rows_tried & RowBit(ROW_GAME_CODE)) != 0) {
    // The stubs' form (game_code.hpp StubForm). The add-on's value key GameCodeAvx2 = 0 keeps every form past SSE2
    // out: the AVX-512 stub runs AVX2 instructions too. With it on: AVX-512 where the value key GameCodeAvx512 wants
    // it, the CPU and Windows have what it needs and the test arm SpriteRowsAvx512Arm is not 0; else AVX2 where the
    // CPU and Windows have it; else SSE2. No answer refuses anything; the stubs' line below names the form placed.
    const bool avx2_wanted = values_int(INI_GAME_CODE_AVX2, GAME_CODE_AVX2_DEFAULT) != 0;
    game_code::StubForm form = game_code::STUB_FORM_SSE2;
    if (avx2_wanted && values_int(INI_GAME_CODE_AVX512, GAME_CODE_AVX512_DEFAULT) != 0
        && isa.avx512vl == cpu_isa::ISA_USABLE && ini_int(INI_SPRITE_ROWS_AVX512_ARM, 1) != 0) {
      form = game_code::STUB_FORM_AVX512;
    } else if (avx2_wanted && isa.avx2 == cpu_isa::ISA_USABLE) {
      form = game_code::STUB_FORM_AVX2;
    }
    // The stubs this start writes: the form's, each with its own key on.
    const std::array<bool, game_code::STUB_KEY_COUNT> stub_keys = {
        true, values_int(INI_HAS_ITEMS, HAS_ITEMS_DEFAULT) != 0, values_int(INI_FLAG_AHEAD, FLAG_AHEAD_DEFAULT) != 0,
        values_int(INI_SOLDIERS_AHEAD, SOLDIERS_AHEAD_DEFAULT) != 0, values_int(INI_PART_COPY, PART_COPY_DEFAULT) != 0};
    const auto stub_wanted = [form, &stub_keys](const Site& site) {
      const game_code::Stub& stub = game_code::STUBS[form][site.label];
      return !stub.code.empty() && stub_keys[stub.key];
    };
    // The stubs' one piece of code memory failed: each hand-made stub's site says so, and its group is out.
    Refusal stubs_refusal = REFUSAL_NONE;
    uintptr_t stubs_address = 0;
    // With no stub to place (every stub's group out by now) no code memory is taken.
    if (game_code_wanted && std::ranges::any_of(SITES, [&group_out, &stub_wanted](const Site& site) {
          return site.row == ROW_GAME_CODE && stub_wanted(site) && !group_out(site);
        })) {
      // In front of the stubs, the part of the gap the plugin's earlier blocks do not cover (std::min: with more of
      // them than the gap the lead is 0, not a wrapped size). First with that lead, then without it (ours: without the
      // gap the results are the same, only the speed rule of game_code.hpp's LEAD_GAP_BYTES is not kept); with no lead
      // there is no smaller request to make, and the row stays out.
      size_t lead = game_code::LEAD_GAP_BYTES - std::min(game_code::LEAD_GAP_BYTES, near_code_ours);
      const size_t aligned_bytes = (game_code::BLOCK_ALIGNMENT - 1) + game_code::LAYOUT.bytes;
      auto* memory = static_cast<uint8_t*>(near_api.code_near_game(lead + aligned_bytes));
      if (memory == nullptr && lead != 0) {
        lead = 0;
        memory = static_cast<uint8_t*>(near_api.code_near_game(aligned_bytes));
      }
      stubs_address = (reinterpret_cast<uintptr_t>(memory) + lead + (game_code::BLOCK_ALIGNMENT - 1))
                      & ~uintptr_t{game_code::BLOCK_ALIGNMENT - 1};
      std::array<uint8_t, game_code::LAYOUT.bytes> code = game_code::CODE[form];
      bool in_reach = true;
      for (const Site& site : SITES) {
        const game_code::Stub& stub = game_code::STUBS[form][site.label];
        // A stub whose group is out is not jumped to: where it would reach is nothing to the groups that are in.
        if (!stub_wanted(site) || group_out(site)) continue;
        const size_t offset = game_code::LAYOUT.offsets[site.label];
        in_reach = in_reach && trampoline::InJumpReach(site.address, stubs_address + offset);
        for (const game_code::StubExit& stub_exit : stub.exits) {
          in_reach = link_exit(std::span(code).subspan(offset), stub_exit.rel32_offset, stubs_address + offset,
                               stub_exit.target)
                     && in_reach;
        }
      }
      DWORD close_error = 0;
      if (memory == nullptr || !in_reach) {
        stubs_refusal = REFUSAL_NO_MEMORY;
      } else if (!WriteNearCode(reinterpret_cast<uint8_t*>(stubs_address), code, &close_error)) {
        stubs_refusal = REFUSAL_WRITE_FAILED;
      } else if (close_error != 0) {
        loader->log("renodx_attila64: game code stubs: their code near the game stays writable (error %lu)", close_error);
      }
    }
    char stub_words[448] = {};
    size_t stub_words_length = 0;
    for (size_t index = 0; index < SITES.size(); ++index) {
      const Site& site = SITES[index];
      // The row's call sites and rewrites in place are the maths step's, below; its check site is in since the loop
      // above compared it.
      if (site.row != ROW_GAME_CODE || site.kind != SITE_RAW_STUB || group_skipped(site)) continue;
      const game_code::Stub& stub = game_code::STUBS[form][site.label];
      const uintptr_t stub_address = stubs_address + game_code::LAYOUT.offsets[site.label];
      const bool written = (game_code_wanted && stub_wanted(site) && stubs_refusal == REFUSAL_NONE);
      // A stub that this start does not want is not missed when the code memory failed: its site is checked only.
      Refusal refusal = ((stub.code.empty() || stub_wanted(site)) ? stubs_refusal : REFUSAL_NONE);
      if (written) {
        refusal = ApplyJump(*api, site, stub_address, &applied_sites[index]);
      }
      if (refusal != REFUSAL_NONE) {
        loader->log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                    REFUSAL_WORDS[refusal]);
        // Its group's later sites are skipped (group_skipped); the other groups go on.
        refuse_site(site, refusal);
      } else if (written) {
        loader->log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
        const int words = std::snprintf(stub_words + stub_words_length, sizeof(stub_words) - stub_words_length,
                                        "%s%s %#x bytes at %#zx", ((stub_words_length == 0) ? "" : ", "), stub.word,
                                        static_cast<uint32_t>(stub.code.size()), stub_address);
        stub_words_length = std::min(stub_words_length + std::max(words, 0), sizeof(stub_words) - 1);
      } else if (game_code_wanted && stub_keys[stub.key]) {
        // The half's site, which has no stub of its own: it and its held code stay watched for the sprite rows' stub.
        loader->log("renodx_attila64: site %s %#x: checked (check only)", LABEL_WORDS[site.label], site.address);
      } else {
        // The row's value key or the stub's own key is 0: nothing of ours stands on the site.
        loader->log("renodx_attila64: site %s %#x: checked (value 0)", LABEL_WORDS[site.label], site.address);
      }
    }
    // The two walk stubs' own lines: on, or off and why.
    for (const auto& [key, name] : {std::pair{game_code::STUB_KEY_SOLDIERS_AHEAD, "soldiers ahead"},
                                    std::pair{game_code::STUB_KEY_PART_COPY, "part copy"}}) {
      size_t places = 0;
      size_t written = 0;
      bool built = false;
      for (const Site& site : SITES) {
        const game_code::Stub& stub = game_code::STUBS[form][site.label];
        if (stub.key != key) continue;
        ++places;
        written += (applied_sites[site.label].applied ? 1 : 0);
        built = built || !stub.code.empty();
      }
      const char* reason = "";
      if (!game_code_wanted) {
        reason = " (Faster Game CPU Code is 0)";
      } else if (!stub_keys[key]) {
        reason = " (its key is 0)";
      } else if (!built) {
        reason = " (AVX2 Game Code is off or not usable)";
      } else if (written < places) {
        reason = " (the site's line says why)";
      }
      loader->log("renodx_attila64: %s: %s, %zu of %zu places%s", name, ((written != 0) ? "on" : "off"), written, places,
                  reason);
    }
    // Where our code is, for a crash address or a profiler's samples.
    if (stub_words_length != 0) {
      loader->log("renodx_attila64: game code stubs %#zx..%#zx (%s)", stubs_address,
                  stubs_address + game_code::LAYOUT.bytes, stub_words);
      // The plugin's earlier blocks as they are now, for the first battle tick's compare (game_code.hpp
      // LEAD_GAP_BYTES). The tick reads them on the game's main thread, so they are noted only when they are one
      // run in front of the stubs, no longer than the loader's page, and every byte up to the stubs is committed
      // memory that can be read; anything else is not read, here or there, and said here.
      const auto* stubs_start = reinterpret_cast<const uint8_t*>(stubs_address);
      if (near_code_first != nullptr) {
        const char* unread = nullptr;
        if (near_code_first >= stubs_start || static_cast<size_t>(stubs_start - near_code_first) > LOADER_PAGE_BYTES) {
          unread = "not one run in front of its stubs";
        }
        for (const uint8_t* region_start = near_code_first; unread == nullptr && region_start < stubs_start;) {
          constexpr DWORD READABLE = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ
                                     | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
          MEMORY_BASIC_INFORMATION region = {};
          if (VirtualQuery(region_start, &region, sizeof(region)) == 0 || region.State != MEM_COMMIT
              || (region.Protect & PAGE_GUARD) != 0 || (region.Protect & READABLE) == 0) {
            unread = "not all readable memory up to its stubs";
          }
          region_start = static_cast<const uint8_t*>(region.BaseAddress) + region.RegionSize;
        }
        if (unread == nullptr) {
          near_code_watch.start = near_code_first;
          near_code_watch.bytes = static_cast<size_t>(stubs_start - near_code_first);
          near_code_watch.hash = battle_step::Fnv1a<uint64_t>(near_code_watch.start, near_code_watch.bytes);
        } else {
          loader->log("renodx_attila64: near code before the game code row: %s (from %p), not compared", unread,
                      static_cast<const void*>(near_code_first));
        }
      }
    }
  }
  // The sprite shadows row (pkgb_addendum_s0c.md R01 / B10), after the game code row: its two guards in one piece of
  // code memory, whole before a site points at it, each with the address of the switch they read (a byte of the
  // plugin's own: hooks.hpp shadow_switch). The switch is UnitLodEntry's to store, so the row is in only with the unit
  // LOD row. The builder's site is written only with its own key (the add-on's, off until
  // a game run shows no stale sprite drawn); without it the site and its held code are still watched.
  if ((block.rows_tried & RowBit(ROW_SPRITE_SHADOWS)) != 0 && (block.rows_refused & RowBit(ROW_SPRITE_SHADOWS)) == 0) {
    Refusal row_refusal = REFUSAL_NONE;
    uintptr_t guards_address = 0;
    // Taken once: the guards' code, the hook's pointer and the log line below all hold this one value.
    const auto switch_address = reinterpret_cast<uintptr_t>(&shadow_switch.casters_skipped);
    if ((block.rows_applied & ~block.rows_refused & RowBit(ROW_UNIT_LOD)) != 0) {
      auto* memory =
          static_cast<uint8_t*>(near_api.code_near_game((game_code::BLOCK_ALIGNMENT - 1) + game_code::SHADOW_GUARDS.size()));
      guards_address = (reinterpret_cast<uintptr_t>(memory) + (game_code::BLOCK_ALIGNMENT - 1))
                       & ~uintptr_t{game_code::BLOCK_ALIGNMENT - 1};
      std::array<uint8_t, game_code::SHADOW_GUARDS.size()> code = game_code::SHADOW_GUARDS;
      bool in_reach = (memory != nullptr);
      for (const game_code::Guard& guard : game_code::GUARDS) {
        const Site& site = SITES[guard.label];
        std::memcpy(code.data() + guard.offset + game_code::GUARD_SWITCH_ADDRESS_OFFSET, &switch_address,
                    sizeof(switch_address));
        in_reach = trampoline::InJumpReach(site.address, guards_address + guard.offset)
                   && link_exit(std::span(code).subspan(guard.offset), size_t{guard.site_offset} + site.length + 1,
                                guards_address + guard.offset, uintptr_t{site.address} + site.length)
                   && in_reach;
      }
      DWORD close_error = 0;
      if (!in_reach) {
        row_refusal = REFUSAL_NO_MEMORY;
      } else if (!WriteNearCode(reinterpret_cast<uint8_t*>(guards_address), code, &close_error)) {
        row_refusal = REFUSAL_WRITE_FAILED;
      } else if (close_error != 0) {
        loader->log("renodx_attila64: sprite shadow guards: their code near the game stays writable (error %lu)",
                    close_error);
      }
    } else {
      row_refusal = REFUSAL_ROW;
      loader->log("renodx_attila64: sprite shadows: the unit lod row is not in, the sprite shadows row stays out");
    }
    const bool build_wanted = values_int(INI_SPRITE_SHADOW_BUILD, 0) == 1;
    for (const game_code::Guard& guard : game_code::GUARDS) {
      const Site& site = SITES[guard.label];
      const bool written = (row_refusal == REFUSAL_NONE && (guard.label != LABEL_SHADOW_BUILD || build_wanted));
      Refusal refusal = row_refusal;
      if (written) {
        refusal = ApplyJump(*api, site, guards_address + guard.offset, &applied_sites[guard.label]);
      }
      if (refusal != REFUSAL_NONE) {
        loader->log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                    REFUSAL_WORDS[refusal]);
        // The row's later site is not tried.
        row_refusal = (written ? REFUSAL_ROW : row_refusal);
        block.rows_refused |= RowBit(ROW_SPRITE_SHADOWS);
      } else if (written) {
        loader->log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
      } else {
        loader->log("renodx_attila64: site %s %#x: checked (SpriteShadowBuild not 1)", LABEL_WORDS[site.label],
                    site.address);
      }
    }
    if (row_refusal == REFUSAL_NONE) {
      block.rows_applied |= RowBit(ROW_SPRITE_SHADOWS);
      shadow_guard_switch = reinterpret_cast<uint8_t*>(switch_address);
      // Where our code is, as the game code row's line says it, and the switch in the plugin's own data.
      loader->log("renodx_attila64: sprite shadow guards %#zx..%#zx (queue%s), switch byte at %#zx", guards_address,
                  guards_address + game_code::SHADOW_GUARDS.size(), (build_wanted ? ", builder" : ""),
                  switch_address);
    }
  }
  // A call site's contact mask (battle_step.hpp CONTACT_MASKS: the contact split's code check reads the three call
  // sites of one of its ranges): the hash of the site's written bytes, which hold this run's slot address, in the
  // check's run-time values; with nullptr the game's own back. A site without a mask: nothing.
  const auto set_maths_mask = [](const Site& site, const AppliedSite* written) {
    size_t value_index = 0;
    for (const battle_step::ContactMask& mask : battle_step::CONTACT_MASKS) {
      if (mask.start == site.address) {
        battle_step::contact.mask_values[value_index] =
            ((written != nullptr) ? battle_step::Fnv1a<uint64_t>(written->bytes.data(), site.length)
                                  : battle_step::CONTACT_MASK_VALUES[value_index]);
        return;
      }
      value_index += mask.value_count;
    }
  };
  if ((block.rows_tried & RowBit(ROW_GAME_CODE)) == 0) {
    // The list sort's one line of a start, here for the row left out: the sort step below has the other four.
    loader->log("renodx_attila64: scenery sort: off (the game code row is out)");
  }
  // The maths kernels (game_code.hpp), the game code row's second step, after the sprite shadows row's so that a region
  // of ours without room costs only this step: the kernels into memory of the plugin's own, executable before anything
  // points at it; each form's pointer slot into code near the game; the call sites one by one through the loader; each
  // written site's contact mask value, before the contact split's code check below reads them. Without memory for the
  // kernels or the slots nothing is written, the sites are only checked and their groups stay in. A site the loader
  // refuses is out alone (a call site is a group of its own) and the later ones go on. With the add-on's value key 0
  // nothing is written, as for the row's stubs.
  // The block also holds the call-only forms' kernels (sort result, entry copy, 16-byte copy, sort entry, the three
  // line-of-sight multiplies: their sites are the call alone, or the call and one nop), each with a slot of its own
  // behind the maths forms'.
  // First the row's rewrites in place (sites.h CODE_PATCHES). They need no kernel and no slot, so they go in with or
  // without the kernels.
  // The line-of-sight cell copy (two sites that follow each other, CELL_COPY_3064CFB then CELL_COPY_3064D08): the
  // game loads a cell's 8 bytes right after its caller stored them as two dwords, which the CPU cannot forward from
  // the store buffer; the second site copies the two dwords one by one. That takes the bytes of the game's null
  // check, so the first site repeats the check as a short jump to the game's own jump behind both (a check site).
  // The first site alone is the game's code with the check done twice; the second alone would drop the check. So the
  // table's order writes the first one first, and the second only when the first is in (one group, sites.h).
  // The store-forward rows (STLF_*, a check site behind each): a function stores two floats one by one and its caller
  // loads both as 8 bytes right after, which the CPU cannot forward from the store buffer either; the site stores
  // them as 8 bytes (unpcklps, movq). And two thunks store their product into their own push slot ([rsp + 4]) only
  // to load it again before pop rax; ret: a register move, and the thunk ends there.
  // What these rest on, outside the windows: no caller of a pair's function reads lanes 1..3 of the pair's first
  // register after the call (unpcklps leaves the second float, the first's lane 1 and the second's lane 1 there; the
  // game's stores keep them), and no caller of a thunk reads rax after it (the game's pop leaves the pushed rax's
  // lower half with the product above it, ours the block's address) or the slot below its own rsp. The generator
  // proves the first over every call. For the second it proves that the thunks are reached only through their table
  // slots, by calls that take a float back in xmm0, where the ABI leaves rax and that slot dead. A changed window
  // must keep both.
  // Each pair or thunk rewrite and the check site behind it are one group of one rewrite: a refusal takes out that
  // group alone and nothing of it is written. With [Attila64Plugin] StlfPairArm 0 (a test arm) the three pair rewrites
  // are only checked, and their groups stay in (they hold no row: nothing of them is written).
  // The 20-byte element copy (STLF_DEFC29 and the three sites behind it, one group, then their check site): the game
  // copies an element's last 8 bytes with one load right after its callers stored them as two floats; the four sites
  // together copy the element as five dwords through edx. They leave rdx and xmm0 with other values than the game's:
  // both are dead behind the copy and for both callers of its function (the generator walks them). Only the sites
  // from the first on are right code: the third starts with the store of the second's last load, and the fourth
  // copies the last dword alone. So the table's order writes them first to last, each only when the ones before it
  // are in, and the loop that takes a group out keeps a site whose site behind it could not be put back.
  if ((block.rows_tried & RowBit(ROW_GAME_CODE)) != 0) {
    const bool pair_forms_wanted = ini_int(INI_STLF_PAIR_ARM, 1) != 0;
    if (game_code_wanted && !pair_forms_wanted) {
      loader->log("renodx_attila64: game code: stlf pair forms: StlfPairArm 0, their sites checked only");
    }
    for (const CodePatch& patch : CODE_PATCHES) {
      const Site& site = SITES[patch.label];
      if (group_skipped(site)) continue;
      const char* words = "applied";
      if (!game_code_wanted) {
        words = "checked (value 0)";
      } else if (!pair_forms_wanted
                 && (patch.label == LABEL_STLF_3004F8B || patch.label == LABEL_STLF_3020033
                     || patch.label == LABEL_STLF_AC356A)) {
        words = "checked (check only)";
      } else if (const Refusal refusal = ApplyPatch(*api, site, patch.bytes.data(), &applied_sites[patch.label]);
                 refusal != REFUSAL_NONE) {
        loader->log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                    REFUSAL_WORDS[refusal]);
        refuse_site(site, refusal);
        continue;
      }
      loader->log("renodx_attila64: site %s %#x: %s", LABEL_WORDS[site.label], site.address, words);
    }
    // The scenery list sorts (list_sort.hpp): each window, the game's two calls of its own sort of one draw list,
    // becomes `call qword [rip + 2]; jmp short +8` and, in its last 8 bytes, the address of that window's entry: no
    // slot and no code near the game. A window is a group of its own with the two game functions it called as its
    // held code, so one that is refused keeps the game's calls and the others go on. Written only with neither value
    // key 0; else the windows are checked and their groups stay in. A window that holds another party's sort is left
    // to it, whatever the keys say.
    {
      const bool list_sort_key = values_int(INI_OBJECT_LIST_SORT, OBJECT_LIST_SORT_DEFAULT) != 0;
      list_sort::loader_log = loader->log;
      // The test arm SortCensus: each window that is written (below: only with neither value key 0) gets its census
      // entry, which leaves the list to the window's own game functions and sorts a copy (list_sort.hpp
      // CensusListEntry); the one-frame file goes beside the loader's exe.
      const bool census = ini_int(INI_SORT_CENSUS, 0) == 1;
      if (wchar_t trace_path[PATH_CAPACITY]; census && beside_exe(SORT_CENSUS_FILE, trace_path)) {
        list_sort::census.trace_path = trace_path;
      }
      size_t windows_written = 0;
      size_t windows_left = 0;
      for (const list_sort::Entry& entry : list_sort::ENTRIES) {
        const Site& site = SITES[entry.label];
        if (group_skipped(site)) continue;
        if (other_sort_sites[entry.label]) {
          ++windows_left;
          loader->log("renodx_attila64: site %s %#x: checked (another party's sort kept)", LABEL_WORDS[site.label],
                      site.address);
          continue;
        }
        if (!list_sort_key || !game_code_wanted) {
          loader->log("renodx_attila64: site %s %#x: checked (value 0)", LABEL_WORDS[site.label], site.address);
          continue;
        }
        std::array<uint8_t, SLOT_CALL_SITE_LENGTH> bytes = {0xff, 0x15, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x08};
        const auto entry_address = reinterpret_cast<uintptr_t>((census ? entry.census_function : entry.function));
        std::memcpy(bytes.data() + (bytes.size() - sizeof(entry_address)), &entry_address, sizeof(entry_address));
        if (const Refusal refusal = ApplyPatch(*api, site, bytes.data(), &applied_sites[entry.label]);
            refusal != REFUSAL_NONE) {
          loader->log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                      REFUSAL_WORDS[refusal]);
          refuse_site(site, refusal);
          continue;
        }
        ++windows_written;
        loader->log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
      }
      if (!list_sort_key) {
        loader->log("renodx_attila64: scenery sort: switched off");
      } else if (game_code_wanted && windows_left == 0) {
        loader->log("renodx_attila64: scenery sort: %zu of %zu windows", windows_written, list_sort::ENTRIES.size());
      } else if (game_code_wanted) {
        loader->log("renodx_attila64: scenery sort: %zu of %zu windows, %zu left to another party's sort",
                    windows_written, list_sort::ENTRIES.size(), windows_left);
      } else {
        loader->log("renodx_attila64: scenery sort: off (the game code row is off)");
      }
      if (census && windows_written != 0) {
        loader->log("renodx_attila64: scenery sort census: on (each list by its window's own sort, a copy by ours; "
                    "one frame to %ls)",
                    list_sort::census.trace_path.c_str());
      }
    }
    // Why no call site is written: each site's words in the log. The kernels and their slots are made only while a
    // call site's group is in: with all of them out nothing is asked of Windows or for code near the game.
    const char* unwritten = nullptr;
    size_t slots_request_bytes = 0;
    const bool lrint_wanted = ini_int(INI_MATHS_LRINT_ARM, MATHS_LRINT_ARM_DEFAULT) != 0;
    if (!game_code_wanted) {
      unwritten = "checked (value 0)";
    } else if (std::ranges::any_of(CALL_SITES, [&group_out](const CallSite& call) {
                 return !group_out(SITES[call.label]);
               })) {
      char why[96] = {};
      auto* kernels = static_cast<uint8_t*>(
          VirtualAlloc(nullptr, game_code::KERNEL_BLOCK_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
      if (kernels != nullptr) {
        // With the test arm on the atan2 core reaches the lrint kernel's dispatches, whether or not atan2_lrint gets
        // its slot below: without it its sites are plain atan2 and the dispatches do what the core did.
        const auto& block = (lrint_wanted ? game_code::KERNEL_BLOCK_LRINT : game_code::KERNEL_BLOCK_PLAIN);
        std::ranges::copy(block, kernels);
        const auto latches = reinterpret_cast<uintptr_t>(&maths_latches);
        for (const uint16_t offset : game_code::MATHS_LATCH_ADDRESSES) {
          std::memcpy(kernels + offset, &latches, sizeof(latches));
        }
        DWORD protection = 0;
        if (VirtualProtect(kernels, game_code::KERNEL_BLOCK_BYTES, PAGE_EXECUTE_READ, &protection) == FALSE
            || FlushInstructionCache(GetCurrentProcess(), kernels, game_code::KERNEL_BLOCK_BYTES) == FALSE) {
          std::snprintf(why, sizeof(why), "its kernels not made executable (error %lu)", GetLastError());
        }
      } else {
        std::snprintf(why, sizeof(why), "no memory for its kernels (error %lu)", GetLastError());
      }
      // The SSE4.1 forms (game_code.hpp STLF_SSE41_FORMS, the last forms: their kernels use insertps) are asked a slot
      // only with the test key's yes and then the CPU's; without one of them their sites are only checked, as a
      // form's that the code near the game had no room for. The key first: with its 0 the CPU's answer is not looked at.
      const char* sse41_forms_off = nullptr;
      if (stlf_sse41_arm == 0) {
        sse41_forms_off = "SSE4.1 arm off";
      } else if (isa.sse41 != cpu_isa::ISA_USABLE) {
        sse41_forms_off = "no SSE4.1";
      }
      if (sse41_forms_off != nullptr) {
        loader->log("renodx_attila64: game code: stlf sse4.1 forms: %s, their sites checked only", sse41_forms_off);
      }
      const size_t forms_asked =
          game_code::SLOT_FORM_COUNT - ((sse41_forms_off != nullptr) ? game_code::STLF_SSE41_FORMS : 0);
      uintptr_t slots_address = 0;
      uintptr_t lrint_slot = 0;
      size_t slot_count = forms_asked;
      if (why[0] == '\0') {
        // Every asked form's slot, else one form fewer from the last asked form down to the maths forms alone: a form
        // without a slot has its sites only checked, so a later form's slot never costs an earlier form the room it
        // had without it. A request the loader refuses takes nothing from its page. The forms' slots no longer fit
        // one cache line, so none is asked for.
        // Those requests count every asked form but atan2_lrint, with the test arm on or off. With it on one request
        // comes first, for one slot more: granted, atan2_lrint's slot is the one behind the asked forms'; refused, the
        // page gives every other form what it gives without atan2_lrint, whose sites are then written as plain atan2.
        uint8_t* memory = nullptr;
        if (lrint_wanted) {
          slots_request_bytes = (sizeof(uintptr_t) - 1) + ((forms_asked + 1) * sizeof(uintptr_t));
          memory = static_cast<uint8_t*>(near_api.code_near_game(slots_request_bytes));
        }
        for (size_t count = forms_asked; memory == nullptr && count >= FORM_MATHS_COUNT; --count) {
          slot_count = count;
          slots_request_bytes = (sizeof(uintptr_t) - 1) + (slot_count * sizeof(uintptr_t));
          memory = static_cast<uint8_t*>(near_api.code_near_game(slots_request_bytes));
        }
        const auto grant = reinterpret_cast<uintptr_t>(memory);
        slots_address = (grant + (sizeof(uintptr_t) - 1)) & ~(sizeof(uintptr_t) - 1);
        // Only the first request's grant holds the 8 bytes behind every other asked form's slot.
        if (const uintptr_t behind = slots_address + (forms_asked * sizeof(uintptr_t));
            lrint_wanted && memory != nullptr && behind + sizeof(uintptr_t) <= grant + slots_request_bytes) {
          lrint_slot = behind;
        }
        // The slots that are written, one run of bytes: the other forms' from slots_address on, atan2_lrint's right
        // behind them.
        const size_t slots_bytes = (slot_count + ((lrint_slot != 0) ? 1 : 0)) * sizeof(uintptr_t);
        const auto slot_address = [slots_address, slot_count, lrint_slot](size_t form) -> uintptr_t {
          if (form == FORM_ATAN2_LRINT) return lrint_slot;
          if (game_code::FORM_SLOT[form] >= slot_count) return 0;
          return slots_address + (game_code::FORM_SLOT[form] * sizeof(uintptr_t));
        };
        std::array<uint8_t, FORM_COUNT * sizeof(uintptr_t)> slots = {};
        for (size_t form = 0; form < FORM_COUNT; ++form) {
          const uintptr_t address = slot_address(form);
          if (address == 0) continue;
          const uintptr_t entry = reinterpret_cast<uintptr_t>(kernels) + game_code::MATHS_ENTRIES[form];
          std::memcpy(slots.data() + (address - slots_address), &entry, sizeof(entry));
        }
        // Each site's call reaches its slot with a 32-bit displacement (an atan2_lrint site without a slot: atan2's).
        const bool in_reach = memory != nullptr && std::ranges::all_of(CALL_SITES, [&slot_address](const CallSite& call) {
          uintptr_t address = slot_address(call.form);
          if (address == 0 && call.form == FORM_ATAN2_LRINT) {
            address = slot_address(FORM_ATAN2);
          }
          return address == 0
                 || std::in_range<int32_t>(
                     static_cast<int64_t>(address)
                     - static_cast<int64_t>(SITES[call.label].address + game_code::CALL_SITE_SLOT_END));
        });
        // Only bytes of the grant are written, and of a grant of single slots only the slots that were asked for: the
        // bytes behind them are not this step's.
        DWORD close_error = 0;
        if (!in_reach
            || !WriteNearCode(reinterpret_cast<uint8_t*>(slots_address), std::span(slots).first(slots_bytes),
                              &close_error)) {
          std::snprintf(why, sizeof(why), "no code near the game for its slots (%zu bytes asked)", slots_request_bytes);
        } else if (close_error != 0) {
          loader->log("renodx_attila64: game code: x87 maths slots: their code near the game stays writable (error %lu)",
                      close_error);
        }
      }
      if (why[0] == '\0') {
        maths_kernels = kernels;
        maths_slots = reinterpret_cast<const uintptr_t*>(slots_address);
        maths_slot_count = slot_count;
        maths_lrint_slot = reinterpret_cast<const uintptr_t*>(lrint_slot);
        if (maths_lrint_slot == nullptr) {
          loader->log("renodx_attila64: game code: x87 maths: atan2_lrint off (%s), its %zu sites as atan2",
                      (lrint_wanted ? "no room for its slot" : "MathsLrintArm=0"),
                      static_cast<size_t>(std::ranges::count(CALL_SITES, FORM_ATAN2_LRINT, &CallSite::form)));
        }
      } else {
        // Nothing points at the block yet.
        if (kernels != nullptr) {
          VirtualFree(kernels, 0, MEM_RELEASE);
        }
        loader->log("renodx_attila64: game code: x87 maths: %s, its sites checked only", why);
        unwritten = "checked (check only)";
      }
    }
    std::array<size_t, FORM_COUNT> sites_written = {};
    for (const CallSite& call : CALL_SITES) {
      const Site& site = SITES[call.label];
      if (group_skipped(site)) continue;
      // A form without a slot (the code near the game had room for the forms before it only): its sites are only
      // checked.
      // An atan2_lrint site without its form's slot is no such site: it is written as a plain atan2 site, through
      // atan2's slot, which every grant holds, to its atan2 window's end; the game's own tail runs behind it.
      MathsForm form = static_cast<MathsForm>(call.form);
      if (form == FORM_ATAN2_LRINT && MathsFormSlot(form) == nullptr) {
        form = FORM_ATAN2;
      }
      const uintptr_t* slot = MathsFormSlot(form);
      const char* site_unwritten = unwritten;
      if (site_unwritten == nullptr && slot == nullptr) {
        site_unwritten = "checked (check only)";
      }
      if (site_unwritten != nullptr) {
        loader->log("renodx_attila64: site %s %#x: %s", LABEL_WORDS[site.label], site.address, site_unwritten);
        continue;
      }
      // call qword ptr [rip + displacement]: the form's slot. A maths form's site then jmp short: the window's end,
      // and the words; a call-only form's site is the call alone, its kernel returns behind it: into the game's next
      // instruction, or (a site longer than the call) onto the one nop of sites.h CALL_PADS that fills its length.
      // A jump entry form's site is jmp qword ptr [rip + displacement] instead: its kernel returns to the function's
      // caller, or jumps behind the site.
      std::array<uint8_t, CALL_SITE_LONGEST> bytes = {0xff, 0x15};
      if (FORM_JUMP_ENTRY[call.form]) {
        bytes[1] = 0x25;
      }
      const auto displacement =
          static_cast<int32_t>(reinterpret_cast<uintptr_t>(slot)
                               - (uintptr_t{site.address} + game_code::CALL_SITE_SLOT_END));
      std::memcpy(bytes.data() + 2, &displacement, sizeof(displacement));
      if (!FORM_CALL_ONLY[call.form]) {
        const uint32_t jump_end = ((form == call.form) ? call.window_end : call.plain_end);
        bytes[game_code::CALL_SITE_SLOT_END] = 0xeb;
        bytes[game_code::CALL_SITE_SLOT_END + 1] =
            static_cast<uint8_t>(jump_end - (site.address + game_code::CALL_SITE_FIXED_BYTES));
        std::memcpy(bytes.data() + game_code::CALL_SITE_FIXED_BYTES, call.words.data(),
                    sizeof(int16_t) * call.word_count);
      } else if (const auto pad =
                     std::ranges::find(CALL_PADS, site.length - game_code::CALL_SITE_SLOT_END, &CallPad::length);
                 pad != CALL_PADS.end()) {
        std::memcpy(bytes.data() + game_code::CALL_SITE_SLOT_END, pad->bytes.data(), pad->length);
      }
      if (const Refusal refusal = ApplyPatch(*api, site, bytes.data(), &applied_sites[call.label]);
          refusal != REFUSAL_NONE) {
        loader->log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                    REFUSAL_WORDS[refusal]);
        refuse_site(site, refusal);
        continue;
      }
      set_maths_mask(site, &applied_sites[call.label]);
      ++sites_written[form];
      loader->log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
    }
    // Where the kernels are, for a crash address or a profiler's samples (they are in no module): the maths kernels
    // and their sites, then the sort result kernel alone, which a profile counts with the sort's own function, then
    // the append kernels: three places, the 16-bit list's, the pointer list's and the entry copy's, a 0 for the place
    // of a form without a written site, and what the slots took; then the store-forward kernels, one place a kernel
    // in the forms' order (the 16-byte copy's, then the three line-of-sight multiplies'), a 0 for the place of a form
    // without a written site; then the sort entry kernel alone, which a profile counts with the sort's own function
    // as well.
    if (const size_t maths_sites_written =
            std::reduce(sites_written.begin(), sites_written.begin() + FORM_MATHS_COUNT)
            + sites_written[FORM_ATAN2_LRINT];
        maths_sites_written != 0) {
      const auto slots_address = reinterpret_cast<uintptr_t>(maths_slots);
      loader->log("renodx_attila64: game code: x87 maths slots %#zx..%#zx, kernels %#zx (%zu bytes), %zu sites",
                  slots_address, slots_address + (maths_slot_count * sizeof(uintptr_t)),
                  reinterpret_cast<uintptr_t>(maths_kernels), game_code::MATHS_KERNELS.size(), maths_sites_written);
    }
    if (sites_written[FORM_SORT_RESULT] != 0) {
      loader->log("renodx_attila64: game code: sort result kernel %#zx (%zu bytes)",
                  reinterpret_cast<uintptr_t>(maths_kernels) + game_code::SORT_RESULT_ENTRY,
                  game_code::SORT_RESULT_KERNEL.size());
    }
    const auto kernel = [&sites_written](size_t form) -> uintptr_t {
      if (sites_written[form] == 0) return 0;
      return reinterpret_cast<uintptr_t>(maths_kernels) + game_code::MATHS_ENTRIES[form];
    };
    if (sites_written[FORM_PB_U16] + sites_written[FORM_PB_PTR] + sites_written[FORM_PB_ENT] != 0) {
      loader->log(
          "renodx_attila64: game code: push_back kernels %#zx %#zx %#zx (%zu, %zu, %zu bytes; slots asked %zu B, "
          "granted %zu of %zu forms)",
          kernel(FORM_PB_U16), kernel(FORM_PB_PTR), kernel(FORM_PB_ENT), game_code::PB_U16_KERNEL.size(),
          game_code::PB_PTR_KERNEL.size(), game_code::PB_ENT_KERNEL.size(), slots_request_bytes, maths_slot_count,
          game_code::SLOT_FORM_COUNT);
    }
    if (sites_written[FORM_STLF_34F37F6] + sites_written[FORM_STLF_DCD0EB] + sites_written[FORM_STLF_DCD785]
            + sites_written[FORM_STLF_DCD83E]
        != 0) {
      loader->log("renodx_attila64: game code: stlf kernels %#zx %#zx %#zx %#zx (%zu, %zu, %zu, %zu bytes)",
                  kernel(FORM_STLF_34F37F6), kernel(FORM_STLF_DCD0EB), kernel(FORM_STLF_DCD785),
                  kernel(FORM_STLF_DCD83E), game_code::STLF_34F37F6_KERNEL.size(), game_code::STLF_DCD0EB_KERNEL.size(),
                  game_code::STLF_DCD785_KERNEL.size(), game_code::STLF_DCD83E_KERNEL.size());
    }
    if (sites_written[FORM_SORT_ENTRY] != 0) {
      loader->log("renodx_attila64: game code: sort entry kernel %#zx (%zu bytes)",
                  reinterpret_cast<uintptr_t>(maths_kernels) + game_code::SORT_ENTRY_ENTRY,
                  game_code::SORT_ENTRY_KERNEL.size());
    }
    if (sites_written[FORM_ATAN2_LRINT] != 0) {
      loader->log("renodx_attila64: game code: lrint kernel %#zx (%zu bytes), slot %#zx",
                  reinterpret_cast<uintptr_t>(maths_kernels) + game_code::LRINT_BASE, game_code::LRINT_KERNEL.size(),
                  reinterpret_cast<uintptr_t>(maths_lrint_slot));
    }
  }
  // The game code row is in while one of its groups is written (each went in whole or not at all above); with none the
  // row is refused, and the loop below takes the written sites of its groups out. A row that was not tried (its install
  // key 0) has every group out too. A group whose sites were only checked (a key of its own or a test arm at 0, no
  // SSE4.1, no memory for the kernels or a form's slot) counts as in for the line and holds no row: with every other
  // group out nothing of the row is there, and the row's later steps must not run. With the row's value key 0 nothing
  // is written at all, and the row is in while a group is.
  {
    size_t groups = 0;
    size_t groups_in = 0;
    bool row_held = false;
    const Site* first_out = nullptr;
    for (const Site& site : SITES) {
      if (site.row != ROW_GAME_CODE) continue;
      const bool group_in = (group_refusals[site.group] == REFUSAL_NONE);
      // A check site's `applied` says that it was compared: nothing is written there.
      const bool written = (site.kind != SITE_CHECK && applied_sites[site.label].applied);
      row_held = row_held || (group_in && (written || !game_code_wanted));
      if (site.group != site.label) continue;
      ++groups;
      if (group_in) {
        ++groups_in;
      } else if (first_out == nullptr) {
        first_out = &site;
      }
    }
    if (row_held) {
      block.rows_applied |= RowBit(ROW_GAME_CODE);
    } else {
      block.rows_refused |= RowBit(ROW_GAME_CODE);
    }
    // One line for the row's groups, each format whole (a log reader matches it): the menu shows the row on while one
    // group is in, so only this line and the sites' own say what is out. No line for a row that was not tried: its
    // sites said `skipped (OFF)`.
    const bool tried = (block.rows_tried & RowBit(ROW_GAME_CODE)) != 0;
    if (tried && first_out == nullptr) {
      loader->log("renodx_attila64: game code: %zu of %zu groups in", groups_in, groups);
    } else if (tried) {
      loader->log("renodx_attila64: game code: %zu of %zu groups in, first out %s (%s)", groups_in, groups,
                  LABEL_WORDS[first_out->label], REFUSAL_WORDS[group_refusals[first_out->label]]);
    }
  }
  // The PerfFix blocks step: our forms over the float-to-integer blocks PerfFix 7.7.1 placed (sites.h PFX_BLOCKS,
  // game_code.hpp), behind the game code row's groups line and in front of the loop that takes sites out and of the
  // engine rows' code checks, which then read the final bytes (the contact masks over his blocks take ours as a
  // value). His init ran before ours (the loader's file-name order) and no game code runs yet, so no thread is inside
  // a block. Each block is judged alone by its bytes in memory: his pinned bytes are written over; the game's own and
  // anything else are left, and so are his where the block has no form, a chop form (K, K-S: never written, see the
  // loop) or its form's instruction set is off. The step refuses no row, takes no memory and nothing of it is put
  // back: the game code row's bits stay its groups' alone.
  // Same results, and the floating-point state they hold in (ReadFpControl above): our forms give the game's block's
  // integer for every float in the default state only; with another x87 rounding mode, denormals-are-zero or an
  // unmasked exception a rounding form differs (the chop forms differ only by a trap). Which state the game's threads
  // are in at these blocks:
  // - Windows starts every thread at x87 0x27f and MXCSR 0x1f80 (Microsoft, "x64 calling convention": FpCsr, MxCsr),
  //   and the battle step's thread was measured there (1.3.40: x87 0x27f, mxcsr 0x1fb2 = 0x1f80 + sticky flags).
  // - The game's code: its only x87 control-word writes are these blocks themselves (2,973 blocks, each loads the
  //   saved word again at its end), it imports nothing of fenv, and its only MXCSR write is the sound engine's
  //   flush-to-zero pair on the audio thread, put back (our read of the game's file).
  // - The loader 1.3.40: no CRT control function imported (_controlfp, _control87, _fpreset, _clearfp, fenv), no
  //   ldmxcsr; 8 fnstcw, each followed by a set and a restoring fldcw around one fistp; one fninit (0x37f: rounding
  //   to nearest, masked) (its import table and an opcode count, nothing else of it read).
  // - D3D11 has no D3D9-style precision switch; another module in the process (an overlay, a driver, another mod)
  //   is not proven.
  // So no state other than the default is known to occur, and it is not assumed: init runs on the loader's thread
  // before any game code and before the game starts a thread (each of those begins at Windows' default), and the
  // step writes nothing unless this thread's state is the default; the game's start reads its thread's again and
  // counts the row as changed where a rounding block of ours stands in another state; and
  // PerfFix 7.7.1 (required above) samples every game thread and writes the game's block back over the rounding
  // blocks, ours as his own, where one stays off the default: the game's block is right in every state (the game's
  // start counts those). Between such a thread's change and his put-back (he looks every 10 s) a rounding block of
  // ours gives what his gives, not what the game's gives.
  // The test arm PerfFixCensus writes one line per block to a file instead, and no block: it needs the game code row
  // in, as the step does, and runs whatever the row's other keys, PerfFix's version and this thread's state say.
  {
    const std::span<const PfxBlock> pfx_table(pfx_blocks, PFX_BLOCKS.size());
    const bool census = ini_int(INI_PERFFIX_CENSUS, 0) == 1;
    const FpControl fp_control = ReadFpControl();
    char off[96] = {};
    uint64_t text_hash = 0;
    perffix_module::ModuleState perffix_state = perffix_module::PERFFIX_NOT_LOADED;
    if ((block.rows_tried & RowBit(ROW_GAME_CODE)) == 0) {
      std::snprintf(off, sizeof(off), "the game code row is out");
    } else if ((block.rows_applied & ~block.rows_refused & RowBit(ROW_GAME_CODE)) == 0) {
      std::snprintf(off, sizeof(off), "the game code row is refused");
    } else if (!census && values_int(INI_PERFFIX_BLOCKS, PERFFIX_BLOCKS_DEFAULT) == 0) {
      std::snprintf(off, sizeof(off), "switched off");
    } else {
      perffix_state = perffix_module::PerfFixModuleState(&text_hash);
      if (!census) {
        if (perffix_state == perffix_module::PERFFIX_NOT_LOADED) {
          std::snprintf(off, sizeof(off), "PerfFix not loaded");
        } else if (perffix_state == perffix_module::PERFFIX_OTHER_VERSION) {
          std::snprintf(off, sizeof(off), "PerfFix is not 7.7.1 (text %016llx)", text_hash);
        } else if (std::ranges::none_of(pfx_table, [](const PfxBlock& pfx) { return pfx.his_hash != 0; })) {
          std::snprintf(off, sizeof(off), "no 7.7.1 pins yet, checked only");
        } else if (!game_code_wanted) {
          std::snprintf(off, sizeof(off), "checked only");
        } else if (!fp_control.is_default) {
          std::snprintf(off, sizeof(off), "floating-point state not the default (x87 %#x, mxcsr %#x)",
                        uint32_t{fp_control.x87}, fp_control.mxcsr);
        }
      }
    }
    // One pass per block: [mode store, end) copied, the store compared with the game's, the block hashed.
    struct LiveBlock {
      std::array<uint8_t, game_code::PFX_STORE_LONGEST + game_code::PFX_BLOCK_CAPACITY> bytes = {};
      bool store_is_games = false;
      uint64_t hash = 0;
    };
    const auto read_live = [](const PfxBlock& pfx) {
      LiveBlock live = {};
      std::memcpy(live.bytes.data(), reinterpret_cast<const void*>(uintptr_t{pfx.fld} - pfx.store_back),
                  size_t{pfx.store_back} + pfx.length);
      live.store_is_games = game_code::PfxStoreIsGames(pfx, live.bytes.data());
      live.hash = battle_step::Fnv1a<uint64_t>(live.bytes.data() + pfx.store_back, pfx.length);
      return live;
    };
    if (off[0] != '\0') {
      loader->log("renodx_attila64: perffix blocks: %s, nothing written", off);
    } else if (census) {
      char module_words[32] = "not loaded";
      if (perffix_state != perffix_module::PERFFIX_NOT_LOADED) {
        std::snprintf(module_words, sizeof(module_words), "text %016llx", text_hash);
      }
      wchar_t census_path[PATH_CAPACITY];
      std::FILE* census_file = nullptr;
      if (beside_exe(PERFFIX_CENSUS_FILE, census_path) && _wfopen_s(&census_file, census_path, L"wb") == 0) {
        std::fprintf(census_file, "# perffix %s\nfld\tstore\thash\tstate\n", module_words);
        for (const PfxBlock& pfx : pfx_table) {
          const LiveBlock live = read_live(pfx);
          std::fprintf(census_file, "%#x\t%s\t%016llx\t%s\n", pfx.fld, (live.store_is_games ? "game" : "changed"),
                       live.hash, ((live.hash == pfx.game_hash) ? "GAME" : "NOT_GAME"));
        }
        std::fclose(census_file);
        loader->log("renodx_attila64: perffix blocks: census of %zu rows (PerfFix %s; x87 %#x, mxcsr %#x) to %ls",
                    pfx_table.size(), module_words, uint32_t{fp_control.x87}, fp_control.mxcsr, census_path);
      } else {
        loader->log("renodx_attila64: perffix blocks: the census file could not be opened, nothing written");
      }
    } else {
      // The rounding form needs AVX-512F: the game code row's one CPU read (`isa`, above; this branch is reached
      // only with that row tried, so the read was made).
      const char* avx512_off = nullptr;
      if (values_int(INI_GAME_CODE_AVX512, GAME_CODE_AVX512_DEFAULT) == 0) {
        avx512_off = "the key";
      } else if (isa.avx512f != cpu_isa::ISA_USABLE) {
        avx512_off = ((isa.avx512f == cpu_isa::ISA_NO_SYSTEM_STATE) ? "no AVX-512 state" : "no AVX-512F");
      }
      std::array<size_t, 3> pinned = {};
      std::array<size_t, 3> written = {};
      size_t games_own = 0;
      size_t his_kept = 0;
      size_t changed = 0;
      size_t write_failed = 0;
      uint32_t first_changed = 0;
      for (size_t index = 0; index < pfx_table.size(); ++index) {
        const PfxBlock& pfx = pfx_table[index];
        const LiveBlock live = read_live(pfx);
        const bool pinned_his = pfx.his_hash != 0 && live.hash == pfx.his_hash;
        if (pfx.form != PFX_FORM_NONE && pfx.his_hash != 0) {
          ++pinned[PFX_LINE_COLUMNS[pfx.form]];
        }
        if (!live.store_is_games || (!pinned_his && live.hash != pfx.game_hash)) {
          ++changed;
          if (first_changed == 0) {
            first_changed = pfx.fld;
          }
        } else if (!pinned_his) {
          ++games_own;
        } else if (!PfxFormRounds(pfx.form) || avx512_off != nullptr) {
          // His chop blocks (the table's K and K-S rows) stay his: the b11 runs found our chop forms no faster than
          // his (ETL G-P4k, G-P4s), only the rounding form (A1) is.
          ++his_kept;
        } else if (api->patch(pfx.fld, live.bytes.data() + pfx.store_back, game_code::EncodePfxBlock(pfx).bytes.data(),
                              pfx.length)
                   != 0) {
          // The loader compared the block with the bytes hashed above before it wrote.
          ++written[PFX_LINE_COLUMNS[pfx.form]];
          pfx_written[index] = true;
        } else {
          ++write_failed;
        }
      }
      char first_words[32] = {};
      if (first_changed != 0) {
        std::snprintf(first_words, sizeof(first_words), " (first %#x)", first_changed);
      }
      char avx512_words[48] = {};
      if (avx512_off != nullptr) {
        std::snprintf(avx512_words, sizeof(avx512_words), ", AVX-512 off: %s", avx512_off);
      }
      loader->log("renodx_attila64: perffix blocks: PerfFix 7.7.1 (text %016llx): A1 %zu of %zu written, K %zu of %zu "
                  "written, K-S %zu of %zu written, the game's own %zu, his kept %zu, changed %zu%s, write failed "
                  "%zu%s",
                  text_hash, written[0], pinned[0], written[1], pinned[1], written[2], pinned[2], games_own, his_kept,
                  changed, first_words, write_failed, avx512_words);
    }
  }
  // The sound guard row's step (sound_guard.hpp), after the maths step: the last row's request for code near the game
  // of this init (only the step pieces row's below and the pieces of their own behind the game code row ask later: the
  // line-of-sight lanes, the soldier pool and the fatigue memo), so code memory that runs out costs only this row and
  // those. Before the loop below, which takes the row's written sites out again when a later one failed. It refuses no
  // other row and writes nothing of theirs.
  if (sound_guard_written) {
    const auto first_skip_byte = reinterpret_cast<uintptr_t>(&sound_first_skip);
    uintptr_t relay_address = 0;
    if (sound_guard::Install(near_api, first_skip_byte, applied_sites, &relay_address) == REFUSAL_NONE) {
      block.rows_applied |= RowBit(ROW_SOUND_GUARD);
      sound_guard_in = true;
      // Where our code and the byte are, as the stubs' and guards' lines say it.
      loader->log("renodx_attila64: sound guard: in (%zu sites), relay %#zx..%#zx, byte at %#zx", sound_guard::SITE_COUNT,
                  relay_address, relay_address + sound_guard::RELAY.size(), first_skip_byte);
    } else {
      block.rows_refused |= RowBit(ROW_SOUND_GUARD);
    }
  }
  // The step pieces row's step (step_pieces.hpp): its relay behind the sound guard's, then its one site.
  if (step_pieces_written) {
    if (step_pieces::Install(near_api, *api, ini_int(INI_STEP_PIECES_CHECK, 0) == 1, applied_sites) == REFUSAL_NONE) {
      block.rows_applied |= RowBit(ROW_STEP_PIECES_FIRST);
      step_pieces_in = true;
    } else {
      block.rows_refused |= RowBit(ROW_STEP_PIECES_FIRST);
    }
  }
  // A group is in only when all of its sites are (every row but the game code row is one group). A patch, check,
  // hand-made stub's, call or slot call site that went in before a later site of its group failed comes out again (the stub's
  // code and the maths slots stay, unused: code near the game is never given back); when the loader cannot put its
  // bytes back, the group stays out and its log line names the site. A call site that is out gets its contact mask's
  // own value back. A data site never comes out: its row has no other site (patcher.hpp).
  // A hook cannot come out (a mid-function site is left in like one): a refused row's hook stays in and the game keeps
  // calling it, with the row's bit clear in rows_applied. So the add-on sets a row's scales_active bits only while the
  // row is in rows_applied, final from here on. Two rows have more than one such site: the grass row tests its bit in
  // rows_applied itself (hooks.hpp GrassRowRuns); the hand-over row's two hooks and its two points (the second is the
  // row's last site: in only with both hooks and the first point in; a first point left in without it stands on a row
  // that is out) pass their calls on while the row is out, since its game code then counts as not read (hooks.hpp
  // ModelUpdateEntry, TickEntry; hand_over.hpp OnPoint).
  // The sites come out last in, first out: of two patch sites that follow each other (the cell copy's), the second
  // is tried first.
  block.rows_applied &= ~block.rows_refused;
  bool call_site_left = false;
  for (size_t index = SITES.size(); index-- > 0;) {
    const Site& site = SITES[index];
    if ((site.kind != SITE_PATCH && site.kind != SITE_CHECK && site.kind != SITE_RAW_STUB && site.kind != SITE_CALL
         && site.kind != SITE_SLOT_CALL)
        || !applied_sites[index].applied || !group_out(site)) {
      continue;
    }
    // A patch site right behind this one, in the same group, that does not hold the game's bytes (its put-back just
    // failed): this site stays written, since the one behind it runs right only with it. The site's memory is
    // compared, not its `applied`, which RevertPatch clears before it tries. This site's own `applied` stays set: its
    // bytes are still ours, and the game's start looks at them again.
    if (site.kind == SITE_PATCH && index + 1 < SITES.size()) {
      const Site& behind = SITES[index + 1];
      if (behind.kind == SITE_PATCH && behind.group == site.group && behind.address == site.address + site.length
          && std::memcmp(reinterpret_cast<const void*>(uintptr_t{behind.address}), behind.window.data() + SITE_MARGIN,
                         behind.length)
                 != 0) {
        loader->log("renodx_attila64: site %s %#x: kept (the site behind it could not be put back)",
                    LABEL_WORDS[site.label], site.address);
        continue;
      }
    }
    if (RevertPatch(*api, site, &applied_sites[index])) {
      // A check site was only compared: nothing of ours comes out, the game's start just no longer looks at it.
      // The game code row's sites say "group": its other groups stay in. But for a check site of a group that was only
      // checked: it goes out with the row.
      // Each text whole: a log reader matches it.
      const bool by_group = (site.row == ROW_GAME_CODE && group_refusals[site.group] != REFUSAL_NONE);
      const char* words = (by_group ? "withdrawn (a later site of its group failed)"
                                    : "withdrawn (a later site of its row failed)");
      if (site.kind == SITE_CHECK) {
        words = (by_group ? "check dropped (a site of its group failed)" : "check dropped (a site of its row failed)");
      }
      loader->log("renodx_attila64: site %s %#x: %s", LABEL_WORDS[site.label], site.address, words);
      if (site.kind == SITE_CALL) {
        set_maths_mask(site, nullptr);
      }
    } else {
      loader->log("renodx_attila64: site %s %#x: its bytes could not be put back", LABEL_WORDS[site.label], site.address);
      call_site_left = call_site_left || site.kind == SITE_CALL;
    }
  }
  // The maths kernels' only free: no call site is in any more (every call group out, with the row out or in) and none
  // is left calling the block, and no game code has run yet (loader_api.h). A site whose bytes could not be put back
  // still calls into the block: it stays.
  if (maths_kernels != nullptr && !call_site_left
      && std::ranges::none_of(CALL_SITES, [](const CallSite& call) { return applied_sites[call.label].applied; })) {
    VirtualFree(maths_kernels, 0, MEM_RELEASE);
    maths_kernels = nullptr;
    maths_slots = nullptr;
    maths_slot_count = 0;
    maths_lrint_slot = nullptr;
  }
  // The game's calls of the C library's square root, each as sqrtss in place (game_code.hpp).
  // [build.ps1 marker: the next line, word for word; its test fails when a line behind it refuses the row.]
  // The last write of ROW_GAME_CODE: no later step may refuse the row. So nothing here is ever put back.
  // Each site stands alone (no shared code, slot or state): one whose bytes are not the game's is skipped and keeps
  // calling the loader's function, whose result is the same.
  if ((block.rows_applied & RowBit(ROW_GAME_CODE)) != 0) {
    const size_t site_count = SQRT_CALLS.size() + SQRT_TAIL_JUMPS.size();
    const auto game_bytes = [](const SqrtTable& table, uint32_t address) {
      std::array<uint8_t, game_code::SQRT_CALL_BYTES.size()> bytes = {table.game_opcode};
      const auto displacement = static_cast<int32_t>(SQRT_PLT - (address + bytes.size()));
      std::memcpy(bytes.data() + 1, &displacement, sizeof(displacement));
      return bytes;
    };
    const auto* image = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto image_lo = reinterpret_cast<uintptr_t>(image);
    const uintptr_t image_hi =
        image_lo
        + reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew)
              ->OptionalHeader.SizeOfImage;
    // What the game's calls reach: the loader binds the import's slot to its own function before it loads a plugin.
    uintptr_t shim = 0;
    std::memcpy(&shim, reinterpret_cast<const void*>(uintptr_t{SQRT_GOT}), sizeof(shim));
    // Its own value key, SqrtInPlace, beside the row's: with it 0 the game keeps calling the loader's function.
    if (!game_code_wanted || values_int(INI_SQRT_IN_PLACE, SQRT_IN_PLACE_DEFAULT) == 0) {
      size_t checked = 0;
      for (const SqrtTable& table : SQRT_TABLES) {
        for (const uint32_t address : table.sites) {
          const auto expect = game_bytes(table, address);
          if (std::memcmp(reinterpret_cast<const void*>(uintptr_t{address}), expect.data(), expect.size()) == 0) {
            ++checked;
          }
        }
      }
      loader->log("renodx_attila64: game code: sqrt sites %zu of %zu checked (%s)", checked, site_count,
                  (game_code_wanted ? "SqrtInPlace 0" : "value 0"));
    } else if (std::memcmp(reinterpret_cast<const void*>(uintptr_t{SQRT_PLT}), SQRT_PLT_BYTES.data(),
                           SQRT_PLT_BYTES.size())
                   != 0
               || shim < image_lo || shim >= image_hi) {
      loader->log("renodx_attila64: game code: sqrt sites not written (sqrtf's PLT entry or slot is not the loader's)");
    } else {
      // The running loader's function must answer as sqrtss does, bit for bit, in the input classes where C libraries
      // differ: both zeros, the denormal ends, the infinities, negative values, NaNs by sign, payload and quieting
      // (any correctly rounded sqrtf agrees on the other positive values). It is a pure function of xmm0, the one the
      // game calls at every site once it starts.
      constexpr std::array<uint32_t, 16> PROBE_INPUTS = {0x00000000, 0x80000000, 0x3f800000, 0x40000000,
                                                         0x40400000, 0x3f800001, 0x00000001, 0x007fffff,
                                                         0x7f7fffff, 0x7f800000, 0xbf800000, 0xff800000,
                                                         0x80000001, 0x7fc12345, 0xffc12345, 0x7f812345};
      using SqrtFn = float(ATTILA64_GAME_CALL*)(float) noexcept;
      bool shim_is_sqrtss = true;
      // The probe compares values, and its inputs raise the invalid, denormal and inexact exceptions on purpose: with
      // one of them unmasked on this thread it trapped here (MXCSR 0x1e80: at the first denormal input). So MXCSR's
      // six exceptions are masked for the probe's length, with its rounding, flush-to-zero and denormals-are-zero
      // bits as they are, and MXCSR is put back as it was, sticky flags too.
      const uint32_t mxcsr = _mm_getcsr();
      _mm_setcsr(mxcsr | _MM_MASK_MASK);
      for (const uint32_t probe_input : PROBE_INPUTS) {
        // volatile: the square root is taken by the CPU at run time, under this thread's MXCSR as the loader's is; a
        // compiler that worked it out at build time would use its own NaN rules.
        volatile uint32_t input_bits = probe_input;
        float input = 0.f;
        const uint32_t run_time_bits = input_bits;
        std::memcpy(&input, &run_time_bits, sizeof(input));
        const float shim_result = reinterpret_cast<SqrtFn>(shim)(input);
        const float sqrtss_result = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(input)));
        uint32_t shim_bits = 0;
        uint32_t sqrtss_bits = 0;
        std::memcpy(&shim_bits, &shim_result, sizeof(shim_bits));
        std::memcpy(&sqrtss_bits, &sqrtss_result, sizeof(sqrtss_bits));
        if (shim_bits == sqrtss_bits) continue;
        loader->log("renodx_attila64: game code: sqrt sites not written (the loader's sqrtf gives %#x for %#x, sqrtss %#x)",
                    shim_bits, run_time_bits, sqrtss_bits);
        shim_is_sqrtss = false;
        break;
      }
      _mm_setcsr(mxcsr);
      if (shim_is_sqrtss) {
        LARGE_INTEGER frequency = {};
        LARGE_INTEGER write_start = {};
        LARGE_INTEGER write_end = {};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&write_start);
        uint32_t first_skipped = 0;
        for (const SqrtTable& table : SQRT_TABLES) {
          for (const uint32_t address : table.sites) {
            const auto expect = game_bytes(table, address);
            if (api->patch(address, expect.data(), table.bytes.data(), table.bytes.size()) != 0) {
              ++sqrt_written;
            } else if (first_skipped == 0) {
              first_skipped = address;
            }
          }
        }
        QueryPerformanceCounter(&write_end);
        const auto microseconds = static_cast<unsigned long long>(((write_end.QuadPart - write_start.QuadPart) * 1000000)
                                                                  / frequency.QuadPart);
        if (sqrt_written == site_count) {
          loader->log("renodx_attila64: game code: sqrt sites %zu of %zu written in %llu us, shim attila64+%#zx",
                      sqrt_written, site_count, microseconds, shim - image_lo);
        } else {
          loader->log(
              "renodx_attila64: game code: sqrt sites %zu of %zu written in %llu us, %zu not the game's bytes "
              "(first at %#x), shim attila64+%#zx",
              sqrt_written, site_count, microseconds, site_count - sqrt_written, first_skipped,
              shim - image_lo);
        }
      }
    }
  }
  // The line-of-sight lanes (los_lanes.hpp): a site of its own behind the game code row, which is final here. It
  // refuses no row and nothing of a row is put back for it: left out, the game's own cell loop runs. The CPU's answer
  // is the game code row's one read (`isa`, above).
  if (const bool lanes_wanted = values_int(INI_LOS_LANES, LOS_LANES_DEFAULT) != 0;
      lanes_wanted || (block.rows_applied & RowBit(ROW_GAME_CODE)) != 0) {
    const char* off = nullptr;
    if (!lanes_wanted) {
      off = "LineOfSightLanes 0";
    } else if ((block.rows_applied & RowBit(ROW_GAME_CODE)) == 0) {
      off = "the game code row is not in";
    } else if (!game_code_wanted) {
      off = "FasterGameCpuCode 0";
    } else if (values_int(INI_GAME_CODE_AVX2, GAME_CODE_AVX2_DEFAULT) == 0) {
      off = "GameCodeAvx2 0";
    } else if (isa.avx2 != cpu_isa::ISA_USABLE) {
      off = ((isa.avx2 == cpu_isa::ISA_NO_SYSTEM_STATE) ? "Windows keeps the AVX register state off"
                                                        : "this CPU has no AVX2");
    }
    if (off != nullptr) {
      loader->log("renodx_attila64: line of sight lanes: off (%s), site not written", off);
    } else {
      los_lanes::Install(near_api, los_lanes::LANES, &los_placement);
    }
  }
  // The pose multiply (pose_multiply.hpp): a call of its own behind the game code row, as the lanes above. Left out, the
  // game's own function runs.
  if ((block.rows_applied & RowBit(ROW_GAME_CODE)) != 0) {
    const char* off = nullptr;
    if (ini_int(INI_POSE_MULTIPLY, POSE_MULTIPLY_DEFAULT) == 0
        || values_int(INI_POSE_MULTIPLY, POSE_MULTIPLY_DEFAULT) == 0) {
      off = "PoseMultiply 0";
    } else if (!game_code_wanted) {
      off = "FasterGameCpuCode 0";
    } else if (values_int(INI_GAME_CODE_AVX2, GAME_CODE_AVX2_DEFAULT) == 0) {
      off = "GameCodeAvx2 0";
    } else if (isa.avx2 != cpu_isa::ISA_USABLE) {
      off = "no usable AVX2";
    }
    if (off != nullptr) {
      loader->log("renodx_attila64: pose multiply: off (%s)", off);
    } else {
      pose_multiply::Install(near_api, &pose_placement);
    }
  }
  // The block pools (block_pool.hpp): the soldier pool (soldier_pool.hpp), then the scenery pool (rigid_pool.hpp), then
  // the vegetation pool (vegetation_pool.hpp), then the two detail pools (detail_pool.hpp: the decal-dirt list's and
  // the billboard list's, both behind one value key), each a step of its own behind the game code row, with a value
  // key. Only the early sort, the soldier runs, the effect update's two jumps, the path count and the fatigue memo ask
  // for code near the game after them. A step never writes rows_applied, rows_refused or rows_changed and no other
  // site: whatever refuses a pool leaves the row, every site of it and the other pools as they are, and the row's own
  // refusals never reach a pool's site (it is not in SITES). The hook stays the game's own function until the game's
  // start has checked the code and the list sort (block_pool::review). `functions`: the entry's replacement, then
  // its code out of line (a take function per object); `lists`: the code line's word for more than one object.
  const auto pool_step = [&](const char* name, const wchar_t* key, int key_default, const Site& site,
                             std::span<const battle_step::CodeRange> ranges,
                             std::span<const battle_step::TableWord> words, const char* code_line,
                             std::span<const uintptr_t> functions, const char* lists, AppliedSite* applied,
                             block_pool::PoolFn* original) {
    if ((block.rows_applied & RowBit(ROW_GAME_CODE)) == 0) return;
    if (!game_code_wanted) {
      loader->log("renodx_attila64: %s pool: off (Faster Game CPU Code 0)", name);
      return;
    }
    if (values_int(key, key_default) == 0) {
      loader->log("renodx_attila64: %s pool: off (key)", name);
      return;
    }
    Refusal refusal = CheckSite(site, FOREIGN).refusal;
    // Game code the pool would not run on gets no jump in front of it.
    if (refusal == REFUSAL_NONE && !battle_step::CheckCodeRanges(ranges, words, code_line, *api)) {
      refusal = REFUSAL_DIFFERS;
    }
    if (refusal == REFUSAL_NONE) {
      refusal = apply_hook(site, reinterpret_cast<void*>(functions[0]), applied);
    }
    if (refusal != REFUSAL_NONE) {
      loader->log("renodx_attila64: %s pool: not used (%s)", name, REFUSAL_WORDS[refusal]);
      return;
    }
    *original = reinterpret_cast<block_pool::PoolFn>(applied->original);
    loader->log("renodx_attila64: %s pool: site %#x: applied", name, site.address);
    // Where the pool's code is, for a profile's samples: its functions, each as the DLL's own unwind table has it
    // (offset in the DLL, length), and the loader's block every call runs through (in the loader's page).
    std::array<char, 96> code = {};
    size_t code_length = 0;
    for (const uintptr_t function : functions) {
      DWORD64 image_base = 0;
      uintptr_t offset = 0;
      uint32_t length = 0;
      if (const RUNTIME_FUNCTION* entry = RtlLookupFunctionEntry(function, &image_base, nullptr); entry != nullptr) {
        offset = entry->BeginAddress;
        length = entry->EndAddress - entry->BeginAddress;
      }
      code_length += static_cast<size_t>(std::snprintf(code.data() + code_length, code.size() - code_length, "%s+%#zx+%#x",
                                                       ((code_length == 0) ? "" : ", "), offset, length));
      code_length = std::min(code_length, code.size() - 1);
    }
    loader->log("renodx_attila64: game code: %s pool %u blocks per take%s, threads up to %u, code renodx_attila64%s, "
                "trampoline %#zx+%zu",
                name, block_pool::BLOCKS_PER_TAKE, lists, block_pool::MAX_THREADS, code.data(),
                reinterpret_cast<uintptr_t>(applied->original), LOADER_HOOK_BYTES);
  };
  pool_step("soldier", INI_SOLDIER_POOL, SOLDIER_POOL_DEFAULT, soldier_pool::SITE, soldier_pool::CODE_RANGES,
            soldier_pool::TABLE_WORDS, soldier_pool::CODE_LINE,
            std::array{reinterpret_cast<uintptr_t>(&soldier_pool::PoolEntry),
                       reinterpret_cast<uintptr_t>(&block_pool::TakeBatch<soldier_pool::BLOCK_DATA, soldier_pool::POOL>)},
            "", &soldier_pool_site, &soldier_pool::way_back.original);
  pool_step("scenery", INI_SCENERY_POOL, SCENERY_POOL_DEFAULT, rigid_pool::SITE, rigid_pool::CODE_RANGES,
            rigid_pool::TABLE_WORDS, rigid_pool::CODE_LINE,
            std::array{reinterpret_cast<uintptr_t>(&rigid_pool::RigidPoolEntry),
                       reinterpret_cast<uintptr_t>(&block_pool::TakeBatch<rigid_pool::BLOCK_DATA, rigid_pool::RIGID_POOL>),
                       reinterpret_cast<uintptr_t>(&block_pool::TakeBatch<rigid_pool::BLOCK_DATA, rigid_pool::DECAL_POOL>)},
            " (2 lists)", &scenery_pool_site, &rigid_pool::way_back.original);
  pool_step("vegetation", INI_VEGETATION_POOL, VEGETATION_POOL_DEFAULT, vegetation_pool::SITE,
            vegetation_pool::CODE_RANGES, vegetation_pool::TABLE_WORDS, vegetation_pool::CODE_LINE,
            std::array{reinterpret_cast<uintptr_t>(&vegetation_pool::VegetationEntry),
                       reinterpret_cast<uintptr_t>(
                           &block_pool::TakeBatch<vegetation_pool::BLOCK_DATA, vegetation_pool::POOL>)},
            "", &vegetation_pool_site, &vegetation_pool::way_back.original);
  pool_step("decal-dirt", INI_DETAIL_POOL, DETAIL_POOL_DEFAULT, detail_pool::decal_dirt::SITE,
            detail_pool::decal_dirt::CODE_RANGES, detail_pool::decal_dirt::TABLE_WORDS, detail_pool::decal_dirt::CODE_LINE,
            std::array{reinterpret_cast<uintptr_t>(&detail_pool::DecalDirtPoolEntry),
                       reinterpret_cast<uintptr_t>(
                           &block_pool::TakeBatch<detail_pool::decal_dirt::BLOCK_DATA, detail_pool::decal_dirt::POOL>)},
            "", &decal_dirt_pool_start.site, &detail_pool::decal_dirt::way_back.original);
  pool_step("billboard", INI_DETAIL_POOL, DETAIL_POOL_DEFAULT, detail_pool::billboard::SITE,
            detail_pool::billboard::CODE_RANGES, detail_pool::billboard::TABLE_WORDS, detail_pool::billboard::CODE_LINE,
            std::array{reinterpret_cast<uintptr_t>(&detail_pool::BillboardPoolEntry),
                       reinterpret_cast<uintptr_t>(
                           &block_pool::TakeBatch<detail_pool::billboard::BLOCK_DATA, detail_pool::billboard::POOL>)},
            "", &billboard_pool_start.site, &detail_pool::billboard::way_back.original);
  // The early soldier sort (early_sort.hpp), a piece of its own behind the node clears row, whose hook holds the entry
  // of the list reset it counts on. Both hooks or nothing works: the free's first, so the lists' early start is never
  // hooked without it, and either alone only passes on. The game's first start turns it on.
  if (const int early_key = values_int(INI_EARLY_SOLDIER_SORT, EARLY_SOLDIER_SORT_DEFAULT); early_key == 0) {
    loader->log("renodx_attila64: early soldier sort: off (key)");
  } else if ((block.rows_applied & RowBit(ROW_NODE_CLEARS)) == 0) {
    loader->log("renodx_attila64: early soldier sort: off (node clears row out)");
  } else {
    early_sort::state.loader = loader;
    Refusal refusal = CheckSite(early_sort::FREE_SITE, FOREIGN).refusal;
    if (refusal == REFUSAL_NONE) {
      refusal = CheckSite(early_sort::UPDATE_SITE, FOREIGN).refusal;
    }
    if (refusal == REFUSAL_NONE && !early_sort::CheckGameCode(*loader)) {
      refusal = REFUSAL_DIFFERS;
    }
    if (refusal == REFUSAL_NONE) {
      refusal = apply_hook(early_sort::FREE_SITE, reinterpret_cast<void*>(&early_sort::NodeFreeEntry), &node_free_site);
      early_sort::state.node_free = reinterpret_cast<early_sort::NodeFreeFn>(node_free_site.original);
    }
    if (refusal == REFUSAL_NONE) {
      refusal =
          apply_hook(early_sort::UPDATE_SITE, reinterpret_cast<void*>(&early_sort::SceneUpdateEntry), &scene_update_site);
      early_sort::state.scene_update = reinterpret_cast<early_sort::SceneUpdateFn>(scene_update_site.original);
    }
    if (refusal != REFUSAL_NONE) {
      loader->log("renodx_attila64: early soldier sort: not used (%s)", REFUSAL_WORDS[refusal]);
    } else {
      loader->log("renodx_attila64: early soldier sort: sites %#x, %#x: applied", early_sort::UPDATE_SITE.address,
                  early_sort::FREE_SITE.address);
      early_sort::state.wanted.store(
          ((early_key == EARLY_SOLDIER_SORT_CHECK) ? early_sort::MODE_CHECK : early_sort::MODE_ON),
          std::memory_order_relaxed);
    }
  }
  // The ground's tiles (ground_tiles.hpp): both hooks or nothing works, either alone only passes on. The game's first start
  // turns them on.
  {
    Refusal refusal = CheckSite(ground_tiles::PLAIN_SITE, FOREIGN).refusal;
    if (refusal == REFUSAL_NONE) {
      refusal = CheckSite(ground_tiles::CUSTOM_SITE, FOREIGN).refusal;
    }
    if (refusal == REFUSAL_NONE && !ground_tiles::CheckGameCode(*api)) {
      refusal = REFUSAL_DIFFERS;
    }
    if (refusal == REFUSAL_NONE) {
      refusal = apply_hook(ground_tiles::PLAIN_SITE, reinterpret_cast<void*>(&GroundDrawEntry<false>), &ground_plain_site);
      ground_tiles::state.plain = reinterpret_cast<ground_tiles::DrawFn>(ground_plain_site.original);
    }
    if (refusal == REFUSAL_NONE) {
      refusal = apply_hook(ground_tiles::CUSTOM_SITE, reinterpret_cast<void*>(&GroundDrawEntry<true>), &ground_custom_site);
      ground_tiles::state.custom = reinterpret_cast<ground_tiles::DrawFn>(ground_custom_site.original);
    }
    if (refusal != REFUSAL_NONE) {
      block.ground_status.store(GROUND_REFUSED, std::memory_order_relaxed);
      loader->log("renodx_attila64: ground tiles: not used (%s)", REFUSAL_WORDS[refusal]);
    } else {
      loader->log("renodx_attila64: ground tiles: sites %#x, %#x: applied", ground_tiles::PLAIN, ground_tiles::CUSTOM);
      ground_tiles::state.start_pending.store(true, std::memory_order_relaxed);
    }
  }
  // The picking lists (pack_window.hpp), a piece of its own behind the bone flush row, whose hook takes a flagged pack's
  // last part: with an empty picking list behind it the game would never end such a pack. Its hook leaves the word alone
  // until the game's start has checked that row's code.
  if (const int picking_key = values_int(INI_PICKING_LISTS, PICKING_LISTS_DEFAULT); picking_key == 0) {
    loader->log("renodx_attila64: picking lists: the game's (PickingLists 0 in [Attila64Plugin.Values])");
  } else if ((block.rows_applied & RowBit(ROW_BONE_FLUSH)) == 0) {
    loader->log("renodx_attila64: picking lists: the game's (the bone flush row is out)");
  } else {
    Refusal refusal = CheckSite(pack_window::SCENE_VIEWS_SITE, FOREIGN).refusal;
    if (refusal == REFUSAL_NONE
        && !battle_step::CheckCodeRanges(pack_window::SCENE_VIEWS_CODE, {},
                                         "renodx_attila64: picking lists: game code differs (%#x+%#x)", *loader)) {
      refusal = REFUSAL_DIFFERS;
    }
    if (refusal == REFUSAL_NONE) {
      refusal = apply_hook(pack_window::SCENE_VIEWS_SITE, reinterpret_cast<void*>(&pack_window::SceneViewsEntry),
                           &scene_views_site);
      pack_window::state.scene_views = reinterpret_cast<pack_window::SceneViewsFn>(scene_views_site.original);
    }
    if (refusal != REFUSAL_NONE) {
      loader->log("renodx_attila64: picking lists: the game's (%s)", REFUSAL_WORDS[refusal]);
    }
  }
  // The soldier runs row: the block for its copies of the game's two loops, which the game's first start fills
  // (soldier_runs.hpp PlaceCopies). Its code is checked there alone: both other parties that write into the two loops do
  // so after this init. Here, before the memo's step, because nothing may take code memory behind that one.
  if ((block.rows_applied & RowBit(ROW_SOLDIER_RUNS)) != 0) {
    if (!soldier_runs_wanted) {
      loader->log("renodx_attila64: soldier runs: SoldierRuns 0 in [Attila64Plugin.Values], no hook, the game's loops run");
    } else if (void* const memory =
                   near_api.code_near_game((soldier_runs::COPY_ALIGNMENT - 1) + soldier_runs::COPY_BYTES);
               memory == nullptr) {
      loader->log("renodx_attila64: soldier runs: off (no code memory near the game for the loops' copies)");
    } else {
      soldier_runs::state.code = reinterpret_cast<uint8_t*>(
          (reinterpret_cast<uintptr_t>(memory) + (soldier_runs::COPY_ALIGNMENT - 1)) & ~(soldier_runs::COPY_ALIGNMENT - 1));
      soldier_runs::state.start_pending.store(true, std::memory_order_relaxed);
      if (const int check_key = std::max(-1, values_int(INI_SOLDIER_RUNS_CHECK, -1)); check_key >= 0) {
        soldier_runs::state.checks[soldier_runs::CHECK_BIG].left = static_cast<uint32_t>(check_key);
        soldier_runs::state.checks[soldier_runs::CHECK_SMALL].left = 0;
        soldier_runs::state.check_parts = 0;
        loader->log("renodx_attila64: soldier runs: test key SoldierRunsCheck=%d", check_key);
      }
    }
  }
  // The effect update's two calls (effect_calls.hpp), each a step of its own behind the parallel effects row, with a value
  // key: our jump near the game whole first, then the call's rel32 to it. They pass every call on to the game's function
  // until the game's start has checked the code again (below, attila64_plugin_game_started). Nothing here refuses,
  // applies or changes a row.
  if ((block.rows_applied & RowBit(ROW_PARALLEL_EFFECTS)) != 0) {
    const auto call_step = [&](const effect_calls::Call& call, uintptr_t function, AppliedSite* applied) {
      Refusal refusal = CheckSite(call.site, FOREIGN).refusal;
      if (refusal == REFUSAL_NONE && !battle_step::CheckCodeRanges(call.ranges, call.words, call.code_line, *api)) {
        refusal = REFUSAL_DIFFERS;
      }
      uint8_t* jump = nullptr;
      DWORD close_error = 0;
      if (refusal == REFUSAL_NONE) {
        jump = static_cast<uint8_t*>(near_api.code_near_game(effect_calls::JUMP_BLOCK_BYTES));
        std::array<uint8_t, effect_calls::JUMP.size() + sizeof(function)> bytes = {};
        std::ranges::copy(effect_calls::JUMP, bytes.begin());
        std::memcpy(bytes.data() + effect_calls::JUMP.size(), &function, sizeof(function));
        // The site is the rel32 of a 5-byte call.
        if (jump == nullptr || !trampoline::InJumpReach(call.site.address - 1, reinterpret_cast<uintptr_t>(jump))) {
          refusal = REFUSAL_NO_MEMORY;
        } else if (!WriteNearCode(jump, bytes, &close_error)) {
          refusal = REFUSAL_WRITE_FAILED;
        } else {
          const auto displacement = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(jump)
                                                          - (uintptr_t{call.site.address} + call.site.length));
          refusal = ApplyPatch(*api, call.site, reinterpret_cast<const uint8_t*>(&displacement), applied);
        }
      }
      if (refusal == REFUSAL_NONE) {
        loader->log("renodx_attila64: effect calls: %s: site %#x: applied, jump %#zx", call.name, call.site.address,
                    reinterpret_cast<uintptr_t>(jump));
      } else {
        loader->log("renodx_attila64: effect calls: %s: not used (%s)", call.name, REFUSAL_WORDS[refusal]);
      }
      if (close_error != 0) {
        loader->log("renodx_attila64: effect calls: %s: its code near the game stays writable (error %lu)", call.name,
                    close_error);
      }
    };
    if (values_int(INI_PARTICLE_ADD, PARTICLE_ADD_DEFAULT) == 0) {
      loader->log("renodx_attila64: effect calls: particle add: off (ParticleAddWithoutLock 0)");
    } else {
      call_step(effect_calls::ADD_CALL, reinterpret_cast<uintptr_t>(&effect_calls::AddParticle), &particle_add_site);
    }
    const int limit_key = values_int(INI_EFFECT_TYPE_LIMIT, EFFECT_TYPES_DEFAULT);
    if (limit_key == 0) {
      loader->log("renodx_attila64: effect calls: effect type: off (EffectKindLimit 0)");
    } else if (limit_key < 0 || limit_key > EFFECT_TYPE_LIMIT_MAX) {
      loader->log("renodx_attila64: effect calls: EffectKindLimit=%d is not 0 to %d (%d is used)", limit_key,
                  EFFECT_TYPE_LIMIT_MAX, EFFECT_TYPE_LIMIT_DEFAULT);
      effect_type_limit = EFFECT_TYPE_LIMIT_DEFAULT;
    } else {
      effect_type_limit = ((limit_key == EFFECT_TYPES_DEFAULT) ? EFFECT_TYPE_LIMIT_DEFAULT : static_cast<uint32_t>(limit_key));
    }
    // With the key 0 the test key EffectsTimes still needs the call, for its count of new particles.
    if (effect_type_limit != 0 || ini_int(INI_EFFECTS_TIMES, 0) == 1) {
      call_step(effect_calls::TYPE_CALL, reinterpret_cast<uintptr_t>(&EffectTypeEntry), &effect_type_site);
    }
  }
  // The path count (path_count.hpp), a test key's: two entry hooks of a step of its own, both or no count. Without the key
  // nothing is checked, written or said.
  if (ini_int(path_count::INI_PATH_COUNT, 0) == 1) {
    Refusal refusal = CheckSite(path_count::SEARCH_SITE, FOREIGN).refusal;
    if (refusal == REFUSAL_NONE) {
      refusal = CheckSite(path_count::TURN_SITE, FOREIGN).refusal;
    }
    if (refusal == REFUSAL_NONE && !battle_step::CheckCodeRanges(path_count::CODE_RANGES, {}, path_count::CODE_LINE, *api)) {
      refusal = REFUSAL_DIFFERS;
    }
    if (refusal == REFUSAL_NONE) {
      path_count::state.entries = static_cast<path_count::Entry*>(VirtualAlloc(
          nullptr, path_count::ENTRY_COUNT * sizeof(path_count::Entry), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
      refusal = ((path_count::state.entries == nullptr) ? REFUSAL_NO_MEMORY : REFUSAL_NONE);
    }
    AppliedSite turn_site;
    AppliedSite search_site;
    if (refusal == REFUSAL_NONE) {
      refusal = apply_hook(path_count::TURN_SITE, reinterpret_cast<void*>(&path_count::TurnEntry), &turn_site);
      path_count::state.turn_started = reinterpret_cast<path_count::TurnFn>(turn_site.original);
    }
    if (refusal == REFUSAL_NONE) {
      LARGE_INTEGER frequency = {};
      QueryPerformanceFrequency(&frequency);
      path_count::state.frequency = frequency.QuadPart;
      refusal = apply_hook(path_count::SEARCH_SITE, reinterpret_cast<void*>(&path_count::SearchEntry), &search_site);
      path_count::state.search = reinterpret_cast<path_count::SearchFn>(search_site.original);
    }
    loader->log("renodx_attila64: path count: %s", ((refusal == REFUSAL_NONE) ? "on" : REFUSAL_WORDS[refusal]));
  }
  // The fatigue memo (fatigue_memo.hpp), a piece of its own behind the game code row, which is final here, and the
  // last taker of the loader's page in this init: a full page costs only the memo. Its two entry hooks are no sites of
  // the row: nothing here refuses, applies or changes a row, and the row's loops never see them; left out, the game's
  // own lookup runs. In order: the game's code as read (both sites, the held code); the hook of the tables' free, then
  // the lookup's (a refused second hook leaves a free hook that only ends generations, and the lookup is never hooked
  // without it); the lookup's original probed; the gate.
  {
    char why[96] = {};
    if (values_int(INI_FATIGUE_MEMO, FATIGUE_MEMO_DEFAULT) == 0) {
      std::snprintf(why, sizeof(why), "FatigueMemo 0");
    } else if ((block.rows_applied & RowBit(ROW_GAME_CODE)) == 0) {
      std::snprintf(why, sizeof(why), "game code row not applied");
    } else if (!game_code_wanted) {
      std::snprintf(why, sizeof(why), "FasterGameCpuCode 0");
    } else if (const uint32_t changed =
                   fatigue_memo::ChangedCode({fatigue_memo::ENTRY_SITES[fatigue_memo::ENTRY_TABLES_FREE].bytes.data(),
                                              fatigue_memo::ENTRY_SITES[fatigue_memo::ENTRY_LOOKUP].bytes.data()});
               changed != 0) {
      std::snprintf(why, sizeof(why), "game code differs at %#x", changed);
    }
    for (size_t entry = 0; entry < fatigue_memo::ENTRY_COUNT && why[0] == '\0'; ++entry) {
      const fatigue_memo::EntrySite& site = fatigue_memo::ENTRY_SITES[entry];
      // The loader's answer is not taken on trust, as for a row's entry hook above.
      void* original = api->hook(site.address, site.bytes.data(), fatigue_memo::ENTRY_BYTES, fatigue_memo::HOOKS[entry]);
      const bool unchanged = std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), site.bytes.data(),
                                         fatigue_memo::ENTRY_BYTES)
                             == 0;
      if (original == nullptr || unchanged) {
        std::snprintf(why, sizeof(why), "%s at %#x",
                      ((original == nullptr && unchanged) ? "no hook memory" : "bytes differ"), site.address);
      } else {
        fatigue_memo::state.originals[entry] = original;
        std::memcpy(memo_site_bytes[entry].data(), reinterpret_cast<const void*>(uintptr_t{site.address}),
                    fatigue_memo::ENTRY_BYTES);
      }
    }
    const fatigue_memo::EntrySite& lookup = fatigue_memo::ENTRY_SITES[fatigue_memo::ENTRY_LOOKUP];
    if (why[0] == '\0') {
      // The running loader's original must answer as the game's lookup: the hook's copied bytes hold the lookup's
      // `xor eax, eax`, whose result an empty table returns, so a trampoline that came back through rax would hand out
      // its own jump target as a record. Tables in the game's layout with no record, one that matches, two with the
      // second matching, and a key that matches none.
      struct ProbeRecord {
        uint32_t stat = 0;
        float value = 0.f;
        uint32_t fatigue = 0;
      };
      struct ProbeTable {
        std::array<uint8_t, fatigue_memo::TABLE_COUNT> head = {};
        uint32_t count = 0;
        const ProbeRecord* const* records = nullptr;
      };
      static_assert(offsetof(ProbeTable, count) == fatigue_memo::TABLE_COUNT
                    && offsetof(ProbeTable, records) == fatigue_memo::TABLE_RECORDS
                    && offsetof(ProbeRecord, stat) == fatigue_memo::RECORD_STAT
                    && offsetof(ProbeRecord, fatigue) == fatigue_memo::RECORD_FATIGUE);
      struct ProbeCase {
        ProbeTable table;
        uint32_t fatigue = 0;
        const ProbeRecord* expected = nullptr;
      };
      constexpr uint32_t PROBE_STAT = 24;
      constexpr uint32_t PROBE_FATIGUE = 3;
      const std::array<ProbeRecord, 2> records = {{{.stat = 9, .fatigue = PROBE_FATIGUE},
                                                   {.stat = PROBE_STAT, .fatigue = PROBE_FATIGUE}}};
      const std::array<const ProbeRecord*, 2> pointers = {&records[0], &records[1]};
      const std::array<ProbeCase, 4> cases = {{
          {.table = {.count = 0, .records = pointers.data()}, .fatigue = PROBE_FATIGUE, .expected = nullptr},
          {.table = {.count = 1, .records = pointers.data() + 1}, .fatigue = PROBE_FATIGUE, .expected = &records[1]},
          {.table = {.count = 2, .records = pointers.data()}, .fatigue = PROBE_FATIGUE, .expected = &records[1]},
          {.table = {.count = 2, .records = pointers.data()}, .fatigue = PROBE_FATIGUE + 1, .expected = nullptr},
      }};
      const auto original =
          reinterpret_cast<fatigue_memo::LookupFn>(fatigue_memo::state.originals[fatigue_memo::ENTRY_LOOKUP]);
      for (uint32_t index = 0; index < cases.size() && why[0] == '\0'; ++index) {
        if (const void* answer = original(&cases[index].table, cases[index].fatigue, PROBE_STAT);
            answer != cases[index].expected) {
          std::snprintf(why, sizeof(why), "the loader's original differs (%p for case %u)", answer, index);
        }
      }
      // With a wrong original the gate alone is not enough (the hook passes calls on through that original): the
      // game's bytes go back over the hook and the game's own lookup runs. No thread is in it: no game code has run.
      if (why[0] != '\0') {
        const bool put_back = api->patch(lookup.address, memo_site_bytes[fatigue_memo::ENTRY_LOOKUP].data(),
                                         lookup.bytes.data(), fatigue_memo::ENTRY_BYTES)
                                  != 0
                              && std::memcmp(reinterpret_cast<const void*>(uintptr_t{lookup.address}),
                                             lookup.bytes.data(), fatigue_memo::ENTRY_BYTES)
                                     == 0;
        if (!put_back) {
          loader->log(
              "renodx_attila64: fatigue memo: site %s %#x: its bytes could not be put back, lookups go "
              "through an original that failed its probe",
              lookup.word, lookup.address);
        }
      }
    }
    if (why[0] == '\0') {
      fatigue_memo::state.on.store(true);
      // Where the lookup's hook block and handler are, for a profiler's samples, and what is left of the loader's
      // page behind that block: the page is one piece at an allocation's start, handed out front to back
      // (loader_api.h), and the block starts at the original the loader returned (as in 1.3.28), so anything else
      // reads as unknown.
      const auto hook_block = reinterpret_cast<uintptr_t>(fatigue_memo::state.originals[fatigue_memo::ENTRY_LOOKUP]);
      SYSTEM_INFO system_info = {};
      GetSystemInfo(&system_info);
      const uintptr_t page_used =
          (hook_block + LOADER_HOOK_BYTES) - (hook_block & ~(uintptr_t{system_info.dwAllocationGranularity} - 1));
      char page_left[24] = "unknown";
      if (page_used <= LOADER_PAGE_BYTES) {
        std::snprintf(page_left, sizeof(page_left), "%zu", LOADER_PAGE_BYTES - page_used);
      }
      loader->log("renodx_attila64: fatigue memo: on (%#x, %#x; block %p; handler %p; near page %s B left)",
                  lookup.address, fatigue_memo::ENTRY_SITES[fatigue_memo::ENTRY_TABLES_FREE].address,
                  reinterpret_cast<void*>(hook_block), fatigue_memo::HOOKS[fatigue_memo::ENTRY_LOOKUP], page_left);
    } else {
      loader->log("renodx_attila64: fatigue memo: off (%s)", why);
    }
  }
  if ((block.rows_applied & RowBit(ROW_SHADOW_MAP)) != 0) {
    if (shadow_sizes_written) {
      // The size at Max and High (Medium's is the same), from the site's own float.
      float game_size = 0.f;
      std::memcpy(&game_size, SITES[LABEL_SHADOW_SIZE_MAX].window.data() + SITE_MARGIN, sizeof(game_size));
      loader->log("renodx_attila64: shadow map %u: patched", static_cast<uint32_t>(game_size) << shadow_map_size);
      if (shadow_size_automatic) {
        block.notices.fetch_or(NOTICE_STEADY_MAP_SIZE, std::memory_order_relaxed);
      }
    } else if (shadow_map_size == 0) {
      loader->log("renodx_attila64: shadow map: game's size");
    } else if (shadow_size_in_range) {
      loader->log("renodx_attila64: shadow map: game's size (ShadowMapSize=%d not written: not DX11)", shadow_map_size);
    } else {
      loader->log("renodx_attila64: shadow map: game's size (ShadowMapSize=%d out of range)", shadow_map_size);
    }
    if (shadow_cascades_written) {
      loader->log("renodx_attila64: shadow cascades %u: patched", uint32_t{MEDIUM_CASCADES[MEDIUM_COUNT_OFFSET]});
    } else if (shadow_cascades == 0) {
      loader->log("renodx_attila64: shadow cascades: game's counts");
    } else if (shadow_cascades == 1) {
      loader->log("renodx_attila64: shadow cascades: game's counts (ShadowCascades=1 not written: not DX11)");
    } else {
      loader->log("renodx_attila64: shadow cascades: game's counts (ShadowCascades=%d out of range)", shadow_cascades);
    }
  }
  if ((block.rows_applied & RowBit(ROW_ANIM_PAGES)) != 0) {
    if (animation_pages_written) {
      loader->log("renodx_attila64: animation pages %u: written", static_cast<uint32_t>(animation_pages));
    } else if (animation_pages == 0) {
      loader->log("renodx_attila64: animation pages: game's count");
    } else if (animation_pages_in_range) {
      loader->log("renodx_attila64: animation pages: game's count (AnimationPages=%d not written: not DX11)",
                  animation_pages);
    } else {
      loader->log("renodx_attila64: animation pages: game's count (AnimationPages=%d out of range)", animation_pages);
    }
  }
  if ((block.rows_applied & RowBit(ROW_GRASS)) != 0 && !grass_draw_code_read.load(std::memory_order_relaxed)) {
    loader->log(GRASS_DRAW_CODE_LINE);
  }
  // The battle core's status is built (not 0) only with its hook in; battle_core.hpp writes it from the first step on.
  // The render core's the same, with its switch.
  if ((block.rows_applied & RowBit(ROW_CPU_PLACEMENT)) != 0) {
    block.core_status.store(uint64_t{CORE_WAITING} << CORE_STATE_SHIFT, std::memory_order_relaxed);
    battle_core::ApplyRenderCoreKey(&block, ini_int(INI_RENDER_CORE, -1));
  }
  if ((block.rows_applied & RowBit(ROW_PARALLEL_EFFECTS)) != 0) {
    ApplyEffectsModeKey(&block, ini_int(INI_EFFECTS_MODE, -1));
    ApplyEffectsLimitKey(ini_int(INI_EFFECTS_LIMIT, -1));
    effect_times::state.on = ini_int(INI_EFFECTS_TIMES, 0) == 1;
    if (effect_times::state.on) {
      loader->log("renodx_attila64: effects times: on (test key EffectsTimes)");
    }
  }
  // The engine rows: each one's lane of engine_status from here on (not 0: the add-on shows the row), and its switch.
  // Its install key 0 left the site out above, 1 sets the row's bit for a start without the add-on, anything else
  // keeps the build's default (every engine row's default holds its bit, so key 1 changes nothing and no test can tell
  // it from no key). A row runs only with its sites in and the game's code as read (checked again at the game's
  // start); with the key 0 nothing is read and no line is written.
  for (const EngineRow& engine : ENGINE_ROWS) {
    const int install_key = ini_int(ROW_INI_KEYS[engine.row], -1);
    if (install_key == 1) {
      block.core_wanted.fetch_or(engine.core_bit, std::memory_order_relaxed);
    }
    EngineState lane = ENGINE_OFF_INI;
    if (install_key != 0) {
      const bool code_read = (block.rows_applied & RowBit(engine.row)) != 0 && engine.check_code(*api);
      engine.code_read->store(code_read, std::memory_order_relaxed);
      lane = RefusedLane(engine);
      if (code_read) {
        lane = ENGINE_OFF;
        if ((block.core_wanted.load(std::memory_order_relaxed) & engine.core_bit) != 0) {
          lane = ENGINE_NOT_USED_YET;
        }
      }
    }
    battle_step::SetLane(&block, lane, engine.lane_shift);
  }
  // The node clears row (node_clears.hpp) runs only on the game's code as read: here once its hook is in, and again
  // at the game's start, where its pool is made. No thread is made under this init.
  // With the add-on's value key 0 the row stays in and checked (the code check runs and logs either way), and no start
  // makes its pool: the hook stays the game's function.
  if ((block.rows_applied & RowBit(ROW_NODE_CLEARS)) != 0) {
    const bool code_read = node_clears::CheckGameCode(*api);
    // A test key (node_clears.hpp, the list trace): which node clear with a big list is traced; under 0 is off.
    node_clears::list_trace.frames_left = static_cast<uint32_t>(std::max(0, ini_int(node_clears::INI_LIST_TRACE, 0)));
    if (node_clears::list_trace.frames_left != 0) {
      loader->log("renodx_attila64: list trace: NodeClearsListTrace %u (%u big node clears with fills before it)",
                  node_clears::list_trace.frames_left,
                  std::min(node_clears::list_trace.frames_left - 1, node_clears::TRACE_MARK_FRAMES));
    }
    if (values_int(INI_PARALLEL_NODE_CLEARS, PARALLEL_NODE_CLEARS_DEFAULT) != 0) {
      node_clears::state.start_pending.store(code_read, std::memory_order_relaxed);
    } else {
      loader->log("renodx_attila64: node clears: ParallelNodeClears 0, the game's own clears run");
    }
  }
  // What the bone flush row's hook does to the game's pack beside the soldier pack (pack_window.hpp), by the same rule:
  // the game's code here, and again at the game's start.
  const bool pack_code_read = (block.rows_applied & RowBit(ROW_BONE_FLUSH)) != 0 && PackCodeRead(*api);
  pack_window::state.start_pending.store(pack_code_read, std::memory_order_relaxed);
  pack_window::state.loader = loader;
  pack_window::state.drawn_only = values_int(INI_PACK_DRAWN_ONLY, PACK_DRAWN_ONLY_DEFAULT) != 0;
  pack_window::views.on = ini_int(pack_window::INI_VIEWS, 0) == 1;
  if (!pack_window::state.drawn_only) {
    loader->log("renodx_attila64: soldiers: PackDrawnOnly 0 in [Attila64Plugin.Values], the game packs every list of a frame");
  } else if ((block.rows_applied & RowBit(ROW_PASS_DRAW)) == 0) {
    loader->log("renodx_attila64: soldiers: the game packs every list of a frame (the pass draw row is out)");
  }
  // The soldier pack (pack_rows.hpp) behind the same hook, on the node clears' pool and by the same rule.
  if (const int pack_key = values_int(INI_PACK_ROWS, PACK_ROWS_DEFAULT); pack_key == 0) {
    loader->log("renodx_attila64: pack rows: PackRows 0 in [Attila64Plugin.Values], the game's own loop runs");
  } else if ((block.rows_applied & RowBit(ROW_BONE_FLUSH)) == 0) {
    loader->log("renodx_attila64: pack rows: off (the bone flush row is out)");
  } else {
    pack_rows::state.check = (pack_key == PACK_ROWS_CHECK);
    // Test keys (pack_rows.hpp).
    pack_rows::state.wait_arm = static_cast<pack_rows::WaitArm>(
        std::clamp<int>(ini_int(pack_rows::INI_WAIT_ARM, pack_rows::WAIT_ARM_DEFAULT), pack_rows::WAIT_ONLY,
                        pack_rows::WAIT_RAISED));
    pack_rows::state.keep = ini_int(pack_rows::INI_KEEP, 0) == 1;
    pack_rows::state.times_on = ini_int(pack_rows::INI_TIMES, 0) == 1;
    pack_rows::state.start_pending.store(pack_code_read, std::memory_order_relaxed);
  }
  // The formation sort row (formation_sort.hpp) runs only on the game's code as read: here once its hook is in, and
  // again at the game's start. With its value key 0 nothing is read and its hook stays the game's function.
  if ((block.rows_applied & RowBit(ROW_FORMATION_SORT)) != 0) {
    if (const int sort_key = values_int(INI_FORMATION_SORT, FORMATION_SORT_DEFAULT); sort_key == 0) {
      loader->log("renodx_attila64: formation sort: FormationSort 0 in [Attila64Plugin.Values], the game's own sort runs");
    } else {
      formation_sort::state.check = (sort_key == FORMATION_SORT_CHECK);
      formation_sort::state.start_pending.store(formation_sort::CheckGameCode(*api), std::memory_order_relaxed);
    }
  }
  steady_shadows::state.start_pending.store(
      steady_shadows_read && (block.rows_applied & RowBit(ROW_STEADY_SHADOWS)) != 0, std::memory_order_relaxed);
  soldiers_out_of_view::state.start_pending.store(
      soldier_view_read && (block.rows_applied & RowBit(ROW_SOLDIERS_OUT_OF_VIEW)) != 0, std::memory_order_relaxed);
  // The list warm row the same way: with its value key 0 its hook stays in and prefetches nothing.
  if ((block.rows_applied & RowBit(ROW_LIST_WARM)) != 0 && values_int(INI_LIST_WARM, LIST_WARM_DEFAULT) == 0) {
    list_warm_prefetches = false;
    loader->log("renodx_attila64: list warm: ListWarm 0 in [Attila64Plugin.Values], nothing is prefetched");
  }
  // The particle sum row the same way: with its value key 0 its three hooks stay in and pass every
  // call on. RENODX_TW_COUNT_CHECK (set at all; a bench's, never a player's) is its check
  // mode, under the 32-bit add-on's name for the same check.
  if ((block.rows_applied & RowBit(ROW_PARTICLE_SUM)) != 0) {
    ApplyParticleSumKey(values_int(INI_CACHED_PARTICLE_COUNT, CACHED_PARTICLE_COUNT_DEFAULT) != 0,
                        GetEnvironmentVariableW(L"RENODX_TW_COUNT_CHECK", nullptr, 0) != 0);
    // Its thread (particle_ahead.hpp) runs only on the game's code as read: here, and again at the game's start, where
    // it is made. RENODX_TW_COUNT_AHEAD=0 is a bench's, never a player's: the row without the thread.
    if (particle_sum.on) {
      wchar_t ahead[2] = {};
      if (GetEnvironmentVariableW(L"RENODX_TW_COUNT_AHEAD", ahead, 2) == 1 && ahead[0] == L'0') {
        loader->log("renodx_attila64: particles ahead: off (RENODX_TW_COUNT_AHEAD=0)");
      } else {
        particle_ahead::state.start_pending.store(particle_ahead::CheckGameCode(*api), std::memory_order_relaxed);
      }
    }
  }
  // The light identity row's test arm (hooks.hpp LightLog), only with the row in: its room committed here (128 MB,
  // touched only as rows come) and the exe's folder for the windows' files.
  if ((block.rows_applied & RowBit(ROW_LIGHT_ID)) != 0 && ini_int(INI_LIGHT_ID_LOG, 0) == 1) {
    static_assert(LIGHT_LOG_PATH_CAPACITY == PATH_CAPACITY);
    if (beside_exe(L"", light_log.folder.data())) {
      light_log.rows = static_cast<LightIdRow*>(
          VirtualAlloc(nullptr, LIGHT_LOG_ROWS * sizeof(LightIdRow), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    }
    loader->log("renodx_attila64: light id: test arm LightIdLog=1: %s",
                ((light_log.rows != nullptr) ? "the rows of each window the add-on wants are written beside the exe"
                                             : "no room or no path, nothing is logged"));
  }
  // The soldier identity row's three tables (soldier_id.hpp, 30 MB, touched only as far as a battle's soldiers need),
  // committed here because its hooks may not allocate. Without them the hooks only pass their calls on, and the row is
  // out for the add-on. Then its test arm, with room for its log (403 MB, touched only as rows come).
  if ((block.rows_applied & RowBit(ROW_SOLDIER_ID)) != 0) {
    auto* memory = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, soldier_id::MEMORY_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (memory == nullptr) {
      block.rows_applied &= ~RowBit(ROW_SOLDIER_ID);
      block.rows_refused |= RowBit(ROW_SOLDIER_ID);
      loader->log("renodx_attila64: soldier id: no memory for its tables, its hooks pass every call on");
    } else {
      soldier_id::UseMemory(memory);
      if (const int first_frame = ini_int(INI_SOLDIER_ID_LOG, 0); first_frame > 0) {
        static_assert(soldier_id::LOG_PATH_CAPACITY == PATH_CAPACITY);
        soldier_id::log.first_frame = static_cast<uint32_t>(first_frame);
        if (beside_exe(SOLDIER_ID_LOG_FILE, soldier_id::log.path.data())) {
          soldier_id::log.rows = static_cast<SoldierLogRow*>(VirtualAlloc(
              nullptr, soldier_id::LOG_ROWS * sizeof(SoldierLogRow), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        }
        loader->log("renodx_attila64: soldier id: test arm SoldierIdLog=%d: %s", first_frame,
                    ((soldier_id::log.rows != nullptr) ? "600 frames of submits from that one on are written beside the exe"
                                                       : "no room or no path, nothing is logged"));
      }
    }
  }
  // The unit copy row (hooks.hpp CopyRecords) by the node clears row's rule: with its value key 0 (the default until
  // its bar has passed) its hook stays in and passes every task on; else it copies only on the game's code as read,
  // checked here and again at the game's first start. A test key: how many of the first tasks are checked against the
  // game's own copy.
  if ((block.rows_applied & RowBit(ROW_UNIT_COPY)) != 0) {
    if (values_int(INI_UNIT_COPY, UNIT_COPY_DEFAULT) == 0) {
      loader->log("renodx_attila64: unit copy: UnitCopy 0 in [Attila64Plugin.Values], the game's copies run");
    } else {
      unit_copy.start_pending.store(CheckUnitCopyCode(*api), std::memory_order_relaxed);
      if (const int check_key = std::clamp(values_int(INI_UNIT_COPY_CHECK, 0), 0, UNIT_COPY_CHECK_MAX);
          check_key > 0) {
        unit_copy_check.wanted = static_cast<uint32_t>(check_key);
        unit_copy.checks_left.store(check_key, std::memory_order_relaxed);
        loader->log("renodx_attila64: unit copy: test key UnitCopyCheck=%d", check_key);
      }
    }
  }
  // A test key: the core count the contact split's helper cap uses in place of the CPU's. With the row's site in,
  // whatever its code check said; nothing else reads the key. And the row's value key, as the list warm row's: 0 keeps
  // the split and prefetches nothing; else the parts test key picks the parts that prefetch.
  if ((block.rows_applied & RowBit(ROW_CONTACT_SPLIT)) != 0) {
    if (values_int(INI_CONTACT_PREFETCH, CONTACT_PREFETCH_DEFAULT) == 0) {
      battle_step::contact.prefetch_parts = 0;
      loader->log("renodx_attila64: contact split: ContactPrefetch 0, nothing is prefetched");
    } else if (const int parts_arm = ini_int(INI_CONTACT_PREFETCH_PARTS_ARM, std::numeric_limits<int>::min());
               parts_arm >= 1 && parts_arm <= 7) {
      battle_step::contact.prefetch_parts = static_cast<uint32_t>(parts_arm) & battle_step::PREFETCH_PARTS;
      loader->log("renodx_attila64: contact split: ContactPrefetchPartsArm %d, prefetch parts %u", parts_arm,
                  battle_step::contact.prefetch_parts);
    } else if (parts_arm != std::numeric_limits<int>::min()) {
      loader->log("renodx_attila64: contact split: ContactPrefetchPartsArm=%d is not 1..7 (no change)", parts_arm);
    }
    if (const int cores_key = ini_int(INI_CONTACT_CORES, 0); cores_key > 0) {
      battle_step::contact.cores_key.store(static_cast<uint32_t>(cores_key), std::memory_order_relaxed);
      loader->log("renodx_attila64: contact split: test key ContactCores=%d", cores_key);
    }
  }
  // The hand-over row (hand_over.hpp), one of the engine rows above. Its 1000-tick line and trace lines only with the
  // test key and the row in; the line's step stamps are the battle core row's hook's.
  hand_over::state.measuring = hand_over_measure && (block.rows_applied & RowBit(ROW_HAND_OVER)) != 0;
  if ((block.rows_applied & RowBit(ROW_HAND_OVER)) != 0) {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    hand_over::state.frequency = frequency.QuadPart;
    loader->log("renodx_attila64: hand-over: sites in (switch %s, measure %s)",
                (((block.core_wanted.load(std::memory_order_relaxed) & CORE_HAND_OVER_POINT) != 0) ? "on" : "off"),
                (hand_over::state.measuring ? "on" : "off"));
    // A test key: the row's second point on (k = 3). Only with the row in: with it out the point's site is out too
    // (the row's last site), so the bit would gate nothing.
    if (ini_int(INI_HAND_OVER_POINTS, 1) == 2) {
      block.core_wanted.fetch_or(CORE_HAND_OVER_POINT_2, std::memory_order_relaxed);
      loader->log("renodx_attila64: hand-over: test key HandOverPoints=2");
    }
    if (hand_over::state.measuring && (block.rows_applied & RowBit(ROW_CPU_PLACEMENT)) == 0) {
      loader->log("renodx_attila64: hand-over: the battle core row is not in: wait, h and other threads print -");
    }
  } else if (hand_over_measure) {
    loader->log("renodx_attila64: hand-over: HandOverMeasure=1, but the row is not in: no lines");
  }
  char rows[ROWS_LINE_CAPACITY] = {};
  size_t rows_length = 0;
  for (uint32_t row = 0; row < ROW_COUNT && rows_length < sizeof(rows); ++row) {
    const uint32_t bit = RowBit(static_cast<Row>(row));
    const bool on = (block.rows_applied & bit) != 0;
    const char* state = (((ROWS_WITH_SITES & bit) != 0) ? (on ? "on" : "off") : "-");
    const int written = std::snprintf(rows + rows_length, sizeof(rows) - rows_length, "%s%s %s",
                                      ((row == 0) ? "" : ", "), ROW_WORDS[row].data(), state);
    rows_length += std::max(written, 0);
  }
  loader->log("renodx_attila64: rows: %s", rows);
  block.status.store(STATUS_READY, std::memory_order_release);
  return 0;
}

// After the loader's late writes and before the game's main: our bytes must still be ours (nothing can be undone but the
// stubs with put_back, below).
extern "C" __declspec(dllexport) void attila64_plugin_game_started(const LoaderApi* /*api*/) {
  if (block.status.load(std::memory_order_relaxed) != STATUS_READY) return;
  // The loader's own image: a hook of its own jumps into it (patcher.hpp LoaderHooked).
  const auto* image = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
  const auto* dos_header = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
  const auto* nt_headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + dos_header->e_lfanew);
  const auto image_lo = reinterpret_cast<uintptr_t>(image);
  const uintptr_t image_hi = image_lo + nt_headers->OptionalHeader.SizeOfImage;
  // A stub with put_back leaves the game when the game code it stands on has changed since init: another party's patch
  // there would be stepped over, or would not keep what the stub needs. No game code has run yet. Where another party's
  // bytes stand on the site itself nothing is written: the loops below say it.
  for (const HeldRange& range : HELD_RANGES) {
    const Site& site = SITES[range.label];
    AppliedSite& applied = applied_sites[range.label];
    const game_code::Stub& stub = game_code::STUBS[game_code::STUB_FORM_AVX2][range.label];
    if (!stub.put_back || !applied.applied || !SiteUnchanged(site, applied) || HeldRangeUnchanged(range, true)) continue;
    if (RevertPatch(*loader, site, &applied)) {
      loader->log("renodx_attila64: %s: off, the game code at %#x..%#x changed after our init: the game's bytes are back",
                  stub.word, range.lo, range.hi);
    } else {
      block.rows_changed.fetch_or(RowBit(static_cast<Row>(range.row)));
      loader->log("renodx_attila64: site %s %#x: its bytes could not be put back", LABEL_WORDS[site.label], site.address);
    }
  }
  uint32_t unchanged = 0;
  for (size_t index = 0; index < SITES.size(); ++index) {
    const Site& site = SITES[index];
    if (!applied_sites[index].applied) continue;
    if (SiteUnchanged(site, applied_sites[index])) {
      ++unchanged;
    } else {
      block.rows_changed.fetch_or(RowBit(static_cast<Row>(site.row)));
      loader->log("renodx_attila64: site %s changed after we patched it", LABEL_WORDS[site.label]);
    }
  }
  // The game code a written stub or call site of its group stands on (with none written, no code of ours runs on it;
  // a group that is out is not looked at): the range without our bytes where its site is written, the whole range
  // where the site was only checked. No count: a line only on a change.
  for (const HeldRange& range : HELD_RANGES) {
    const bool group_written = std::ranges::any_of(SITES, [&range](const Site& site) {
      return site.group == SITES[range.label].group && StandsOnHeldCode(site) && applied_sites[site.label].applied;
    });
    if (!group_written || HeldRangeUnchanged(range, applied_sites[range.label].applied)) continue;
    block.rows_changed.fetch_or(RowBit(static_cast<Row>(range.row)));
    loader->log("renodx_attila64: site %s changed after we patched it", LABEL_WORDS[range.label]);
  }
  // The maths kernels' pointer slots, which every call site jumps through: each still its kernel's address. Only the
  // slots init wrote: the bytes behind them are not ours.
  for (size_t form = 0; form < FORM_COUNT; ++form) {
    const uintptr_t* slot = MathsFormSlot(form);
    if (slot == nullptr || *slot == reinterpret_cast<uintptr_t>(maths_kernels) + game_code::MATHS_ENTRIES[form]) {
      continue;
    }
    block.rows_changed.fetch_or(RowBit(ROW_GAME_CODE));
    loader->log("renodx_attila64: x87 maths slot %s changed after we wrote it", FORM_WORDS[form]);
  }
  // The soldier parts row's scale is applied by the model detail row's hook (hooks.hpp ModelLodEntry): with that row's
  // site changed the soldier parts row stops too.
  if ((block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_MODEL_DETAIL)) != 0
      && (block.rows_applied & RowBit(ROW_SOLDIER_PARTS)) != 0) {
    block.rows_changed.fetch_or(RowBit(ROW_SOLDIER_PARTS));
    loader->log("renodx_attila64: soldier parts: the model detail row's site changed, the soldier parts row stops too");
  }
  // Medium's own cascade writes once more where the counts were written (a count site in with other bytes than the
  // game's): the written numbers stand on them, as a stub on its held range. src: the 32-bit add-on compares them at
  // every Set (graphics_hooks.hpp shadow_map).
  if (const AppliedSite& count = applied_sites[LABEL_SHADOW_COUNT_HIGH];
      count.applied
      && std::memcmp(count.bytes.data(), SITES[LABEL_SHADOW_COUNT_HIGH].window.data() + SITE_MARGIN,
                     SITES[LABEL_SHADOW_COUNT_HIGH].length)
             != 0
      && std::memcmp(reinterpret_cast<const void*>(MEDIUM_CASCADES_ADDRESS), MEDIUM_CASCADES.data(),
                     MEDIUM_CASCADES.size())
             != 0) {
    block.rows_changed.fetch_or(RowBit(ROW_SHADOW_MAP));
    loader->log("renodx_attila64: shadow cascades: Medium's own writes changed after we patched the counts");
  }
  // The game code the sound guard stands beside once more, where its relay is in. Read only: with another guard's
  // bytes there now both guards run, and a mix with buffers passes both.
  if (sound_guard_in) {
    if (const uint32_t differing = sound_guard::DifferingRanges(SOUND_RANGES); differing == 0) {
      loader->log("renodx_attila64: sound guard: in, game code unchanged");
    } else {
      loader->log("renodx_attila64: sound guard: in, game code at %#x changed after our init (another guard; ranges "
                  "%#x): both on",
                  SOUND_RANGES[std::countr_zero(differing)].lo, differing);
    }
  }
  // The game code the step pieces row stands on once more; when it changed, its site gets the game's bytes back.
  if (step_pieces_in
      && !step_pieces::RecheckAtGameStart(*loader, STEP_PIECES_RANGES, &applied_sites[LABEL_STEP_PIECES_FETCH])) {
    step_pieces_in = false;
    block.rows_changed.fetch_or(RowBit(ROW_STEP_PIECES_FIRST));
  }
  if (los_placement.in) {
    los_lanes::RecheckAtGameStart(*loader, &los_placement);
  }
  if (pose_placement.in) {
    pose_multiply::RecheckAtGameStart(*loader, &pose_placement);
  }
  // The block pools, at every start with a pool's hook in: the hook's bytes, the game code once more after the
  // loader's late writes, each object's first word (the game's static init has run), then the list sort that runs on
  // this start, the game's or another mod's. Only the first start can turn a pool on; every start can turn it off.
  // The hook stays in either way and passes every call on.
  const auto pool_holds = [](const char* name, const Site& site, const AppliedSite& applied,
                             std::span<const battle_step::CodeRange> ranges,
                             std::span<const battle_step::TableWord> words,
                             std::span<const battle_step::TableWord> object_words, const char* code_line) {
    if (!SiteUnchanged(site, applied)) {
      loader->log("renodx_attila64: %s pool: site %#x changed after we wrote it: not used", name, site.address);
      return false;
    }
    if (!battle_step::CheckCodeRanges(ranges, words, code_line, *loader)
        || !battle_step::CheckCodeRanges({}, object_words, code_line, *loader)) {
      loader->log("renodx_attila64: %s pool: not used after game start", name);
      return false;
    }
    return true;
  };
  // The probe of a list sort: the same records (a serial number at `serial_at`, keys from `write_keys`, not in key
  // order, with equal keys) at two address layouts, sorted by `sort`; both results must be in key order (`in_order`
  // of each neighbouring pair), each every record once, and the two the same order of records. A sort that orders
  // by address fails the last.
  const auto sort_ignores_addresses = [](const char* name, const char* list_word, size_t serial_at,
                                         const auto& write_keys, const auto& sort, const auto& in_order) {
    bool holds = true;
    for (size_t count_index = 0; holds && count_index < block_pool::PROBE_COUNTS.size(); ++count_index) {
      const uint32_t count = block_pool::PROBE_COUNTS[count_index];
      std::array<std::array<uint32_t, block_pool::PROBE_COUNTS[1]>, block_pool::PROBE_LAYOUTS> serials = {};
      uint32_t failed_item = 0;
      for (uint32_t layout = 0; holds && layout < block_pool::PROBE_LAYOUTS; ++layout) {
        auto& records = block_pool::probe_lists.records[(count_index * block_pool::PROBE_LAYOUTS) + layout];
        auto& list = block_pool::probe_lists.lists[(count_index * block_pool::PROBE_LAYOUTS) + layout];
        records.fill(0);
        for (uint32_t item = 0; item < count; ++item) {
          // The first layout in list order, the second with the records' addresses reversed.
          const uint32_t place = ((layout == 0) ? item : (count - 1 - item));
          uint8_t* record = records.data() + (place * block_pool::PROBE_RECORD_STRIDE);
          battle_step::At<uint32_t>(record, serial_at) = item;
          write_keys(record, item);
          list[item] = record;
        }
        sort(list.data(), list.data() + count);
        std::array<bool, block_pool::PROBE_COUNTS[1]> seen = {};
        for (uint32_t item = 0; holds && item < count; ++item) {
          const auto offset = static_cast<size_t>(static_cast<uint8_t*>(list[item]) - records.data());
          // An unsigned offset: a pointer below the records is far above them.
          holds = offset < count * block_pool::PROBE_RECORD_STRIDE && offset % block_pool::PROBE_RECORD_STRIDE == 0;
          if (holds) {
            const uint32_t serial = battle_step::At<uint32_t>(list[item], serial_at);
            // The item before passed the offset test in its own turn.
            holds = serial < count && !seen[serial] && (item == 0 || in_order(list[item - 1], list[item]));
            if (holds) {
              seen[serial] = true;
              serials[layout][item] = serial;
            }
          }
          failed_item = item;
        }
      }
      for (uint32_t item = 0; holds && item < count; ++item) {
        holds = serials[0][item] == serials[1][item];
        failed_item = item;
      }
      if (!holds) {
        loader->log("renodx_attila64: %s pool: the %s sort orders by address (%u items, item %u): not used", name,
                    list_word, count, failed_item);
      }
    }
    return holds;
  };
  // The depth a prepare hands its list's sort: twice the count's top bit.
  const auto sort_depth = [](void** first, void** last) {
    return 2 * static_cast<uint64_t>(std::bit_width(static_cast<uint64_t>(last - first)) - 1);
  };
  // A list sort as the game's prepares call it: the sort with its depth, then its final pass; whatever stands at the
  // two entries runs.
  const auto two_part_sort = [&sort_depth](uintptr_t sort, uintptr_t finish) {
    return [sort, finish, &sort_depth](void** first, void** last) {
      reinterpret_cast<block_pool::ListSortFn>(sort)(first, last, sort_depth(first, last));
      reinterpret_cast<block_pool::ListSortFinishFn>(finish)(first, last);
    };
  };
  // A rewritten sort call window's one function, as the window calls it: the list, and the depth the prepare computed
  // for the game's sort still in its register.
  const auto one_call_sort = [&sort_depth](uintptr_t function) {
    return [function, &sort_depth](void** first, void** last) {
      reinterpret_cast<block_pool::ListSortFn>(function)(first, last, sort_depth(first, last));
    };
  };
  // What a list's sort call window (rigid_pool.hpp: 16 bytes) calls: 0 for the game's two calls of `sort` and
  // `finish` with `mov rdi, r` and `mov rsi, r` between them, the one function of a known rewrite
  // (rigid_pool::REWRITTEN_SORT_HEAD, then its address), or nothing for any other bytes.
  const auto window_sort = [](uint32_t window, uintptr_t sort, uintptr_t finish) -> std::optional<uintptr_t> {
    const auto* bytes = reinterpret_cast<const uint8_t*>(uintptr_t{window});
    const auto calls = [bytes, window](size_t at, uintptr_t target) {
      int32_t displacement = 0;
      std::memcpy(&displacement, bytes + at + 1, sizeof(displacement));
      return bytes[at] == 0xe8 && window + at + 5 + displacement == target;
    };
    // The two moves: REX.W (with or without REX.R), 89, a register form.
    if (calls(0, sort) && (bytes[5] & 0xfb) == 0x48 && bytes[6] == 0x89 && (bytes[7] & 0xc7) == 0xc7
        && (bytes[8] & 0xfb) == 0x48 && bytes[9] == 0x89 && (bytes[10] & 0xc7) == 0xc6 && calls(11, finish)) {
      return uintptr_t{0};
    }
    uintptr_t function = 0;
    if (std::memcmp(bytes, rigid_pool::REWRITTEN_SORT_HEAD.data(), rigid_pool::REWRITTEN_SORT_HEAD.size()) == 0) {
      std::memcpy(&function, bytes + rigid_pool::REWRITTEN_SORT_HEAD.size(), sizeof(function));
    }
    if (function == 0) return std::nullopt;
    return function;
  };
  // A key out of three values per record, in neither layout's key order.
  constexpr std::array<uint64_t, 3> PROBE_KEYS = {0x4000000000000300, 0x0000000100000000, 0x2000080000000001};
  // A second key of the decal and the vegetation records, a float out of three values.
  constexpr std::array<float, 3> PROBE_DEPTHS = {0.5F, 0.0F, 1.0F};
  const auto key_ascends = [](size_t key_at) {
    return [key_at](void* before, void* item) {
      return battle_step::At<uint64_t>(before, key_at) <= battle_step::At<uint64_t>(item, key_at);
    };
  };
  // The soldier pool: its lists' sort as their two callers call it (0x34183aa..0x34183ca).
  if (soldier_pool_site.applied) {
    std::atomic<bool>& reviewed = block_pool::review<soldier_pool::BLOCK_DATA, soldier_pool::POOL>.reviewed;
    // A later start of a pool that is off asks the sort nothing and prints no sort line: it cannot turn the pool on.
    const bool holds =
        pool_holds("soldier", soldier_pool::SITE, soldier_pool_site, soldier_pool::CODE_RANGES, soldier_pool::TABLE_WORDS,
                   soldier_pool::OBJECT_WORDS, soldier_pool::CODE_LINE)
        && (!soldier_pool_started || reviewed.load(std::memory_order_relaxed))
        && sort_ignores_addresses(
            "soldier", "list", 0,
            [&PROBE_KEYS](uint8_t* record, uint32_t item) {
              battle_step::At<uint64_t>(record, soldier_pool::PROBE_KEY) = PROBE_KEYS[((item * 7) + 1) % PROBE_KEYS.size()];
            },
            two_part_sort(soldier_pool::LIST_SORT, soldier_pool::LIST_SORT_FINISH), key_ascends(soldier_pool::PROBE_KEY));
    if (holds) {
      loader->log("renodx_attila64: soldier pool: list sort checked (%u / %u items, order free of addresses)",
                  block_pool::PROBE_COUNTS[0], block_pool::PROBE_COUNTS[1]);
    }
    reviewed.store(holds, std::memory_order_relaxed);
    soldier_pool_started = true;
  }
  // The scenery pool: one hook, two lists, each list on or off by its own sort's probe. The rigid list's sort is
  // read from its four call windows (rigid_pool.hpp): the game's two calls, or a known rewrite's one function; each
  // sort found is probed once, and any other bytes leave the rigid list the game's. The decal list's sort as its
  // prepare calls it.
  if (scenery_pool_site.applied) {
    std::atomic<bool>& rigid_reviewed = block_pool::review<rigid_pool::BLOCK_DATA, rigid_pool::RIGID_POOL>.reviewed;
    std::atomic<bool>& decal_reviewed = block_pool::review<rigid_pool::BLOCK_DATA, rigid_pool::DECAL_POOL>.reviewed;
    const bool holds = pool_holds("scenery", rigid_pool::SITE, scenery_pool_site, rigid_pool::CODE_RANGES,
                                  rigid_pool::TABLE_WORDS, rigid_pool::OBJECT_WORDS, rigid_pool::CODE_LINE);
    // A later start of a list that is off asks its sort nothing: it cannot turn the list on.
    bool rigid_holds = holds && (!scenery_pool_started || rigid_reviewed.load(std::memory_order_relaxed));
    bool decal_holds = holds && (!scenery_pool_started || decal_reviewed.load(std::memory_order_relaxed));
    const bool probes_run = rigid_holds || decal_holds;
    // The sorts probed so far: 0 is the game's two calls, else a rewrite's function.
    std::array<uintptr_t, rigid_pool::RIGID_SORT_WINDOWS.size()> probed = {};
    size_t probed_count = 0;
    bool game_sort = false;
    bool rewritten_sort = false;
    for (size_t index = 0; rigid_holds && index < rigid_pool::RIGID_SORT_WINDOWS.size(); ++index) {
      const uint32_t window = rigid_pool::RIGID_SORT_WINDOWS[index];
      const std::optional<uintptr_t> called =
          window_sort(window, rigid_pool::RIGID_SORT, rigid_pool::RIGID_SORT_FINISH);
      if (!called.has_value()) {
        rigid_holds = false;
        loader->log("renodx_attila64: scenery pool: the rigid list's sort call at %#x is not a known one: rigid list "
                    "not used",
                    window);
        continue;
      }
      const uintptr_t sort = *called;
      if (std::find(probed.begin(), probed.begin() + probed_count, sort) != probed.begin() + probed_count) continue;
      probed[probed_count++] = sort;
      game_sort = game_sort || sort == 0;
      rewritten_sort = rewritten_sort || sort != 0;
      rigid_holds = sort_ignores_addresses(
          "scenery", "rigid list", rigid_pool::RIGID_PROBE_SERIAL,
          [&PROBE_KEYS](uint8_t* record, uint32_t item) {
            battle_step::At<uint64_t>(record, rigid_pool::RIGID_PROBE_KEY) = PROBE_KEYS[((item * 7) + 1) % PROBE_KEYS.size()];
          },
          [sort, &two_part_sort, &one_call_sort](void** first, void** last) {
            if (sort == 0) {
              two_part_sort(rigid_pool::RIGID_SORT, rigid_pool::RIGID_SORT_FINISH)(first, last);
            } else {
              one_call_sort(sort)(first, last);
            }
          },
          key_ascends(rigid_pool::RIGID_PROBE_KEY));
    }
    // Two values of the dword and three of the float per record: ties in each.
    decal_holds = decal_holds
                  && sort_ignores_addresses(
                      "scenery", "decal list", rigid_pool::DECAL_PROBE_SERIAL,
                      [&PROBE_DEPTHS](uint8_t* record, uint32_t item) {
                        battle_step::At<int32_t>(record, rigid_pool::DECAL_PROBE_KEY) = (((item * 5) % 3 == 0) ? 3 : 0);
                        battle_step::At<float>(record, rigid_pool::DECAL_PROBE_DEPTH) =
                            PROBE_DEPTHS[((item * 7) + 1) % PROBE_DEPTHS.size()];
                      },
                      two_part_sort(rigid_pool::DECAL_SORT, rigid_pool::DECAL_SORT_FINISH), [](void* before, void* item) {
                        const int32_t key_before = battle_step::At<int32_t>(before, rigid_pool::DECAL_PROBE_KEY);
                        const int32_t key = battle_step::At<int32_t>(item, rigid_pool::DECAL_PROBE_KEY);
                        return key_before > key
                               || (key_before == key
                                   && battle_step::At<float>(before, rigid_pool::DECAL_PROBE_DEPTH)
                                          <= battle_step::At<float>(item, rigid_pool::DECAL_PROBE_DEPTH));
                      });
    if (probes_run) {
      const char* rigid_word = "off";
      if (rigid_holds && game_sort && rewritten_sort) {
        rigid_word = "game + R5";
      } else if (rigid_holds && rewritten_sort) {
        rigid_word = "R5";
      } else if (rigid_holds) {
        rigid_word = "game";
      }
      loader->log("renodx_attila64: scenery pool: probes: rigid %s, decal %s", rigid_word, (decal_holds ? "game" : "off"));
    }
    rigid_reviewed.store(rigid_holds, std::memory_order_relaxed);
    decal_reviewed.store(decal_holds, std::memory_order_relaxed);
    scenery_pool_started = true;
  }
  // The vegetation pool: its list's sort as the list's prepare calls it (0x35171f8..0x3517218). Two values of the
  // key and three of the float per record: ties in each.
  if (vegetation_pool_site.applied) {
    std::atomic<bool>& reviewed = block_pool::review<vegetation_pool::BLOCK_DATA, vegetation_pool::POOL>.reviewed;
    // A later start of a pool that is off asks the sort nothing and prints no sort line: it cannot turn the pool on.
    const bool holds =
        pool_holds("vegetation", vegetation_pool::SITE, vegetation_pool_site, vegetation_pool::CODE_RANGES,
                   vegetation_pool::TABLE_WORDS, vegetation_pool::OBJECT_WORDS, vegetation_pool::CODE_LINE)
        && (!vegetation_pool_started || reviewed.load(std::memory_order_relaxed))
        && sort_ignores_addresses(
            "vegetation", "list", vegetation_pool::PROBE_SERIAL,
            [&PROBE_KEYS, &PROBE_DEPTHS](uint8_t* record, uint32_t item) {
              battle_step::At<uint64_t>(record, vegetation_pool::PROBE_KEY) = PROBE_KEYS[((item * 5) % 3 == 0) ? 0 : 1];
              battle_step::At<float>(record, vegetation_pool::PROBE_DEPTH) =
                  PROBE_DEPTHS[((item * 7) + 1) % PROBE_DEPTHS.size()];
            },
            two_part_sort(vegetation_pool::LIST_SORT, vegetation_pool::LIST_SORT_FINISH), [](void* before, void* item) {
              const uint64_t key_before = battle_step::At<uint64_t>(before, vegetation_pool::PROBE_KEY);
              const uint64_t key = battle_step::At<uint64_t>(item, vegetation_pool::PROBE_KEY);
              return key_before < key
                     || (key_before == key
                         && battle_step::At<float>(before, vegetation_pool::PROBE_DEPTH)
                                <= battle_step::At<float>(item, vegetation_pool::PROBE_DEPTH));
            });
    if (holds) {
      loader->log("renodx_attila64: vegetation pool: list sort checked (%u / %u items, order free of addresses)",
                  block_pool::PROBE_COUNTS[0], block_pool::PROBE_COUNTS[1]);
    }
    reviewed.store(holds, std::memory_order_relaxed);
    vegetation_pool_started = true;
  }
  // A detail pool: its list's sort is read from the list's one sort call window. The game's two calls: the two-part
  // sort is probed, whatever stands at the two entries. A known rewrite, where the pool knows one (`rewrite_known`):
  // its function is probed, and the two-part sort too, which that function falls back to. PerfFix's rewrite of the
  // decal-dirt window counts as known while his module is loaded in the version whose sort was read (7.7.1: the key at
  // +0x50 only; the probe runs it at the start on records of ours, which a later version's might not take) and the call
  // leads to code of his (a module of his in reach of a near call: not seen yet, no test has it) or outside every
  // module; whether his function falls back is not known, so both sorts are probed there too, his behind a line of its
  // own, so that a fault in it names its cause. Any other bytes, and any other version, leave the list the game's. A
  // later start also compares the bytes the first start's probe ran through: the window and the first bytes of each
  // function it called; a change turns the list off for good.
  const auto detail_pool_start = [&](const char* name, const Site& site, std::span<const battle_step::CodeRange> ranges,
                                     std::span<const battle_step::TableWord> words,
                                     std::span<const battle_step::TableWord> object_words, const char* code_line,
                                     std::atomic<bool>* reviewed, DetailPoolStart* start, uint32_t window,
                                     uintptr_t sort, uintptr_t finish, bool rewrite_known, size_t serial_at,
                                     const auto& write_keys, const auto& in_order) {
    if (!start->site.applied) return;
    // A later start of a pool that is off asks the sort nothing and prints no probes line: it cannot turn the pool on.
    const bool probes_run = pool_holds(name, site, start->site, ranges, words, object_words, code_line)
                            && (!start->started || reviewed->load(std::memory_order_relaxed));
    bool holds = probes_run;
    uintptr_t rewrite = 0;
    bool perffix_sort = false;
    if (holds) {
      std::optional<uintptr_t> called = window_sort(window, sort, finish);
      const HMODULE perffix = GetModuleHandleW(L"perffix64.dll");
      const auto* bytes = reinterpret_cast<const uint8_t*>(uintptr_t{window});
      constexpr std::span<const uint8_t> TAIL = detail_pool::decal_dirt::PERFFIX_SORT_TAIL;
      if (!called.has_value() && bytes[0] == 0xe8
          && std::memcmp(bytes + trampoline::JUMP_BYTES, TAIL.data(), TAIL.size()) == 0
          && perffix_module::PerfFixModuleState() == perffix_module::PERFFIX_771) {
        int32_t displacement = 0;
        std::memcpy(&displacement, bytes + 1, sizeof(displacement));
        const uintptr_t target = uintptr_t{window} + trampoline::JUMP_BYTES + displacement;
        // Readable too: the first bytes there are kept for the later starts' compare.
        constexpr DWORD RUNS = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        MEMORY_BASIC_INFORMATION memory = {};
        if ((target < loader->game_lo || target >= loader->game_hi)
            && VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) != 0
            && memory.State == MEM_COMMIT && (memory.Protect & RUNS) != 0 && (memory.Protect & PAGE_GUARD) == 0
            && (memory.Type != MEM_IMAGE || memory.AllocationBase == perffix)
            && reinterpret_cast<uintptr_t>(memory.BaseAddress) + memory.RegionSize >= target + SORT_ENTRY_BYTES) {
          called = target;
          perffix_sort = true;
        }
      }
      if (called.has_value() && (*called == 0 || rewrite_known)) {
        rewrite = *called;
      } else {
        holds = false;
        loader->log("renodx_attila64: %s pool: the list's sort call at %#x is not a known one: not used", name, window);
      }
    }
    if (holds) {
      decltype(start->sort_bytes) sort_bytes = {};
      std::memcpy(sort_bytes.data(), reinterpret_cast<const void*>(uintptr_t{window}), rigid_pool::SORT_WINDOW_BYTES);
      uint8_t* entry_bytes = sort_bytes.data() + rigid_pool::SORT_WINDOW_BYTES;
      for (const uintptr_t function : {sort, finish, rewrite}) {
        if (function != 0) {
          std::memcpy(entry_bytes, reinterpret_cast<const void*>(function), SORT_ENTRY_BYTES);
        }
        entry_bytes += SORT_ENTRY_BYTES;
      }
      if (!start->started) {
        start->sort_bytes = sort_bytes;
      } else if (sort_bytes != start->sort_bytes) {
        holds = false;
        loader->log("renodx_attila64: %s pool: sort changed since the first start: not used", name);
      }
    }
    holds = holds && sort_ignores_addresses(name, "list", serial_at, write_keys, two_part_sort(sort, finish), in_order);
    if (holds && rewrite != 0) {
      if (perffix_sort) {
        loader->log("renodx_attila64: %s pool: asking PerfFix's sort at %#zx", name, rewrite);
      }
      holds = sort_ignores_addresses(name, "list", serial_at, write_keys, one_call_sort(rewrite), in_order);
    }
    if (probes_run) {
      const char* word = "off";
      if (holds && perffix_sort) {
        word = "game + PerfFix";
      } else if (holds) {
        word = ((rewrite != 0) ? "game + R5" : "game");
      }
      loader->log("renodx_attila64: %s pool: probes: %s", name, word);
    }
    reviewed->store(holds, std::memory_order_relaxed);
    start->started = true;
  };
  detail_pool_start(
      "decal-dirt", detail_pool::decal_dirt::SITE, detail_pool::decal_dirt::CODE_RANGES,
      detail_pool::decal_dirt::TABLE_WORDS, detail_pool::decal_dirt::OBJECT_WORDS, detail_pool::decal_dirt::CODE_LINE,
      &block_pool::review<detail_pool::decal_dirt::BLOCK_DATA, detail_pool::decal_dirt::POOL>.reviewed,
      &decal_dirt_pool_start, detail_pool::decal_dirt::SORT_WINDOW, detail_pool::decal_dirt::LIST_SORT,
      detail_pool::decal_dirt::LIST_SORT_FINISH, true, rigid_pool::RIGID_PROBE_SERIAL,
      [&PROBE_KEYS](uint8_t* record, uint32_t item) {
        battle_step::At<uint64_t>(record, rigid_pool::RIGID_PROBE_KEY) = PROBE_KEYS[((item * 7) + 1) % PROBE_KEYS.size()];
      },
      key_ascends(rigid_pool::RIGID_PROBE_KEY));
  // Three values of the billboard key per record, in neither layout's key order; the largest has its top bit set (the
  // game's compare is unsigned).
  constexpr std::array<uint32_t, 3> BILLBOARD_PROBE_KEYS = {0x80000300, 0x00000001, 0x20080000};
  detail_pool_start(
      "billboard", detail_pool::billboard::SITE, detail_pool::billboard::CODE_RANGES,
      detail_pool::billboard::TABLE_WORDS, detail_pool::billboard::OBJECT_WORDS, detail_pool::billboard::CODE_LINE,
      &block_pool::review<detail_pool::billboard::BLOCK_DATA, detail_pool::billboard::POOL>.reviewed,
      &billboard_pool_start, detail_pool::billboard::SORT_WINDOW, detail_pool::billboard::LIST_SORT,
      detail_pool::billboard::LIST_SORT_FINISH, false, detail_pool::billboard::PROBE_SERIAL,
      [&BILLBOARD_PROBE_KEYS](uint8_t* record, uint32_t item) {
        battle_step::At<uint32_t>(record, detail_pool::billboard::PROBE_KEY) =
            BILLBOARD_PROBE_KEYS[((item * 7) + 1) % BILLBOARD_PROBE_KEYS.size()];
      },
      [](void* before, void* item) {
        return battle_step::At<uint32_t>(before, detail_pool::billboard::PROBE_KEY)
               <= battle_step::At<uint32_t>(item, detail_pool::billboard::PROBE_KEY);
      });
  loader->log("renodx_attila64: game started: %u sites unchanged", unchanged);
  // The square root sites init wrote: each still ours, and the import's slot still the loader's. A site another
  // writer changed runs what that writer put there, and every other part of the row is still right: a line, the row
  // stays. With the slot moved, every written site differs from what the game would call now: the row counts as
  // changed.
  if (sqrt_written != 0) {
    size_t sqrt_unchanged = 0;
    for (const SqrtTable& table : SQRT_TABLES) {
      for (const uint32_t address : table.sites) {
        if (std::memcmp(reinterpret_cast<const void*>(uintptr_t{address}), table.bytes.data(), table.bytes.size())
            == 0) {
          ++sqrt_unchanged;
        }
      }
    }
    uintptr_t shim = 0;
    std::memcpy(&shim, reinterpret_cast<const void*>(uintptr_t{SQRT_GOT}), sizeof(shim));
    const bool slot_moved = shim < image_lo || shim >= image_hi;
    if (slot_moved) {
      block.rows_changed.fetch_or(RowBit(ROW_GAME_CODE));
    }
    if (slot_moved || sqrt_unchanged < sqrt_written) {
      loader->log("renodx_attila64: game code: sqrt sites changed after we wrote them (%zu of %zu, slot %s)",
                  sqrt_unchanged, sqrt_written, (slot_moved ? "moved" : "kept"));
    }
    loader->log("renodx_attila64: game started: sqrt sites %zu of %zu unchanged", sqrt_unchanged, sqrt_written);
  }
  // The PerfFix blocks init wrote (his rounding blocks only: init leaves his chop blocks his): each still ours, or the
  // game's own again: PerfFix's watcher thread writes the game's blocks back over his rounding blocks when a thread's
  // floating-point state is not the default, and the game's block is right in every state. Anything else counts as
  // changed, and the row with it (shown only). Both ours and put-back rounding blocks: his put-back ran into init's
  // writes, and the line says so. This thread's own state is read as init read its thread's: a rounding block of ours
  // under another state than the default gives other integers than the game's, so the row counts as changed too.
  if (std::ranges::count(pfx_written, true) != 0) {
    size_t ours = 0;
    size_t rounding_ours = 0;
    size_t put_back = 0;
    size_t changed = 0;
    uint32_t first_changed = 0;
    const std::span<const PfxBlock> pfx_table(pfx_blocks, PFX_BLOCKS.size());
    for (size_t index = 0; index < pfx_table.size(); ++index) {
      if (!pfx_written[index]) continue;
      const PfxBlock& pfx = pfx_table[index];
      const auto* live = reinterpret_cast<const uint8_t*>(uintptr_t{pfx.fld});
      const bool rounding = PfxFormRounds(pfx.form);
      if (std::memcmp(live, game_code::EncodePfxBlock(pfx).bytes.data(), pfx.length) == 0) {
        ++ours;
        rounding_ours += (rounding ? 1 : 0);
      } else if (rounding && battle_step::Fnv1a<uint64_t>(live, pfx.length) == pfx.game_hash) {
        ++put_back;
      } else {
        ++changed;
        if (first_changed == 0) {
          first_changed = pfx.fld;
        }
      }
    }
    char first_words[32] = {};
    if (changed != 0) {
      block.rows_changed.fetch_or(RowBit(ROW_GAME_CODE));
      std::snprintf(first_words, sizeof(first_words), " (first %#x)", first_changed);
    }
    char state_words[96] = {};
    if (const FpControl fp_control = ReadFpControl(); rounding_ours != 0 && !fp_control.is_default) {
      block.rows_changed.fetch_or(RowBit(ROW_GAME_CODE));
      std::snprintf(state_words, sizeof(state_words), ", floating-point state not the default (x87 %#x, mxcsr %#x)",
                    uint32_t{fp_control.x87}, fp_control.mxcsr);
    }
    loader->log("renodx_attila64: perffix blocks at game start: %zu ours, %zu put back by PerfFix, %zu changed%s%s%s",
                ours, put_back, changed, first_words, ((rounding_ours != 0 && put_back != 0) ? ", partly put back" : ""),
                state_words);
  }
  // The fatigue memo's two sites as its hooks left them and the game code it stands on, once more, while its gate is
  // set (after an "off" at init nothing of its is in to compare). A change clears the gate for good: the lookup's
  // hook then passes every call on. No row changes with it.
  if (fatigue_memo::state.on.load()) {
    if (const uint32_t changed = fatigue_memo::ChangedCode({memo_site_bytes[fatigue_memo::ENTRY_TABLES_FREE].data(),
                                                            memo_site_bytes[fatigue_memo::ENTRY_LOOKUP].data()});
        changed != 0) {
      fatigue_memo::state.on.store(false);
      loader->log("renodx_attila64: fatigue memo: off at game start (game code differs at %#x)", changed);
    }
  }
  // The hand-over row: what stands at the game's task fetch on this loader (census pkge_census_cs D2: the 1.3.28
  // loader hooks it). Logged only; the row has no site there.
  if ((block.rows_applied & RowBit(ROW_HAND_OVER)) != 0) {
    const auto* fetch = reinterpret_cast<const uint8_t*>(hand_over::FETCH_ENTRY);
    if (LoaderHooked(std::array{hand_over::FETCH_ENTRY}, image_lo, image_hi)) {
      loader->log("renodx_attila64: hand-over: task fetch %#llx: the loader's hook",
                  static_cast<unsigned long long>(hand_over::FETCH_ENTRY));
    } else if (std::memcmp(fetch, hand_over::FETCH_ENTRY_BYTES.data(), hand_over::FETCH_ENTRY_BYTES.size()) == 0) {
      loader->log("renodx_attila64: hand-over: task fetch %#llx: the game's bytes",
                  static_cast<unsigned long long>(hand_over::FETCH_ENTRY));
    } else {
      loader->log("renodx_attila64: hand-over: task fetch %#llx: other bytes %02x %02x %02x %02x %02x",
                  static_cast<unsigned long long>(hand_over::FETCH_ENTRY), fetch[0], fetch[1], fetch[2], fetch[3],
                  fetch[4]);
    }
  }
  // The grass draw's code once more, after the loader's late writes: our jump is in its first bytes now, so the
  // site's own bytes stand in for them.
  if ((block.rows_applied & RowBit(ROW_GRASS)) != 0 && grass_draw_code_read.load(std::memory_order_relaxed)) {
    const Site& draw = SITES[LABEL_GRASS_DRAW_ENTRY];
    std::array<uint8_t, GRASS_DRAW_NO_LOD_BYTES> code = {};
    std::memcpy(code.data(), reinterpret_cast<const void*>(uintptr_t{draw.address}), code.size());
    std::memcpy(code.data(), draw.window.data() + SITE_MARGIN, draw.length);
    if (battle_step::Fnv1a<uint32_t>(code.data(), code.size()) != GRASS_DRAW_NO_LOD_HASH) {
      grass_draw_code_read.store(false, std::memory_order_relaxed);
      loader->log(GRASS_DRAW_CODE_LINE);
    }
  }
  // The engine rows' code once more, after the loader's late writes, for each row whose check held at init; its site
  // was re-checked above.
  for (const EngineRow& engine : ENGINE_ROWS) {
    if (engine.code_read->load(std::memory_order_relaxed)
        && ((block.rows_changed.load(std::memory_order_relaxed) & RowBit(engine.row)) != 0
            || !engine.check_code(*loader))) {
      engine.code_read->store(false, std::memory_order_relaxed);
      battle_step::SetLane(&block, RefusedLane(engine), engine.lane_shift);
    }
  }
  // The node clears row by the same rule, at the first start only (it takes init's result): its code after the
  // loader's late writes, then its pool. With both, this thread is the game's main thread, from which on the row's
  // hook runs the transcription; without a pool the hook stays the game's function, as the transcription could never
  // split. A second start changes nothing. The exchange comes first on purpose: every start takes the flag. The soldier
  // pack is the pool's second user, each behind its own code check: either makes the pool.
  const bool clears_start = node_clears::state.start_pending.exchange(false, std::memory_order_relaxed)
                            && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_NODE_CLEARS)) == 0
                            && node_clears::CheckGameCode(*loader);
  const bool pack_wanted = pack_rows::state.start_pending.exchange(false, std::memory_order_relaxed);
  const bool window_wanted = pack_window::state.start_pending.exchange(false, std::memory_order_relaxed);
  const bool pack_code_read = (pack_wanted || window_wanted)
                              && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_BONE_FLUSH)) == 0
                              && PackCodeRead(*loader);
  const bool pack_start = pack_wanted && pack_code_read;
  if (window_wanted) {
    pack_window::state.on.store(pack_code_read, std::memory_order_release);
    if (!pack_code_read) {
      loader->log("renodx_attila64: soldiers: the game packs every list of a frame (its code changed since init)");
    }
    if (scene_views_site.applied) {
      const bool off = pack_code_read && SiteUnchanged(pack_window::SCENE_VIEWS_SITE, scene_views_site);
      loader->log("renodx_attila64: picking lists: %s", (off ? "off" : "the game's (code changed since init)"));
    }
  }
  if (clears_start || pack_start) {
    if (pack_start) {
      node_clears::state.help = &pack_rows::Help;
    }
    node_clears::StartPool(*loader);
  }
  if (clears_start && node_clears::state.pool_threads != 0) {
    node_clears::state.main_tid.store(GetCurrentThreadId(), std::memory_order_release);
  }
  if (pack_start) {
    pack_rows::Start(reinterpret_cast<PackFn>(originals[LABEL_PACK_ENTRY]), *loader);
  }
  // The particle sum row's thread by the same rule.
  if (particle_ahead::state.start_pending.exchange(false, std::memory_order_relaxed)
      && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_PARTICLE_SUM)) == 0
      && particle_ahead::CheckGameCode(*loader)) {
    particle_ahead::StartThread(*loader);
  }
  // The formation sort row by the same rule.
  if (formation_sort::state.start_pending.exchange(false, std::memory_order_relaxed)
      && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_FORMATION_SORT)) == 0
      && formation_sort::CheckGameCode(*loader)) {
    formation_sort::state.on = true;
    loader->log("renodx_attila64: formation sort: on%s", (formation_sort::state.check ? ", each sort checked" : ""));
  }
  // The steady shadow maps row by the same rule; whether its hooks do anything is the add-on's live switch.
  if (steady_shadows::state.start_pending.exchange(false, std::memory_order_relaxed)
      && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_STEADY_SHADOWS)) == 0) {
    if (steady_shadows::CheckGameCode(*loader)) {
      steady_shadows::state.on = true;
      loader->log(steady_shadows::state.game_widths ? "renodx_attila64: steady shadow maps: ready, the game's split widths (test)"
                                                    : "renodx_attila64: steady shadow maps: ready");
    } else {
      block.rows_changed.fetch_or(RowBit(ROW_STEADY_SHADOWS));  // the add-on then hides the row
    }
  }
  // Soldiers Out of View by the same rule; its hook asks further only with the add-on's reach.
  if (soldiers_out_of_view::state.start_pending.exchange(false, std::memory_order_relaxed)
      && (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_SOLDIERS_OUT_OF_VIEW)) == 0) {
    if (soldiers_out_of_view::CheckGameCode(*loader)) {
      soldiers_out_of_view::state.on = true;
      loader->log("renodx_attila64: soldiers out of view: ready");
    } else {
      block.rows_changed.fetch_or(RowBit(ROW_SOLDIERS_OUT_OF_VIEW));
    }
  }
  // The early soldier sort by the same rule, at the first start only: its own two sites, the list reset's (the node
  // clears row's), and the game's code after the loader's late writes.
  if (const early_sort::Mode mode = early_sort::state.wanted.exchange(early_sort::MODE_OFF, std::memory_order_relaxed);
      mode != early_sort::MODE_OFF) {
    if (!SiteUnchanged(early_sort::UPDATE_SITE, scene_update_site)
        || !SiteUnchanged(early_sort::FREE_SITE, node_free_site)
        || (block.rows_changed.load(std::memory_order_relaxed) & RowBit(ROW_NODE_CLEARS)) != 0) {
      loader->log("renodx_attila64: early soldier sort: off (site changed after we patched it)");
    } else if (early_sort::CheckGameCode(*loader)) {
      loader->log((mode == early_sort::MODE_ON)
                      ? "renodx_attila64: early soldier sort: on"
                      : "renodx_attila64: early soldier sort: check only (the game starts the sort, both places counted)");
      early_sort::state.mode.store(mode, std::memory_order_release);
    }
  }
  // The ground's tiles by the same rule, at the first start only.
  if (ground_tiles::state.start_pending.exchange(false, std::memory_order_relaxed)) {
    const bool ours = SiteUnchanged(ground_tiles::PLAIN_SITE, ground_plain_site)
                      && SiteUnchanged(ground_tiles::CUSTOM_SITE, ground_custom_site);
    if (ours && ground_tiles::CheckGameCode(*loader)) {
      ground_tiles::state.on.store(true, std::memory_order_release);
      block.ground_status.store(GROUND_READY, std::memory_order_release);
      loader->log("renodx_attila64: ground tiles: ready");
    } else {
      block.ground_status.store(GROUND_REFUSED, std::memory_order_release);
      loader->log("renodx_attila64: ground tiles: off (the game's code or a site changed after we patched it)");
    }
  }
  // The unit copy row by the same rule, at the first start only (it takes init's result; a later start changes
  // nothing, so a copy a check has ended stays off): neither its own site nor the list warm row's, whose hook holds
  // the soldier copy, changed after we patched it, and both executes' code after the loader's late writes. Without
  // the list warm row the rigid task alone is copied.
  if (unit_copy.start_pending.exchange(false, std::memory_order_relaxed)) {
    if ((block.rows_changed.load(std::memory_order_relaxed) & (RowBit(ROW_UNIT_COPY) | RowBit(ROW_LIST_WARM))) != 0) {
      loader->log("renodx_attila64: unit copy: off (site changed after we patched it)");
    } else if (CheckUnitCopyCode(*loader)) {
      loader->log(((block.rows_applied & RowBit(ROW_LIST_WARM)) != 0)
                      ? "renodx_attila64: unit copy: on (soldiers and objects)"
                      : "renodx_attila64: unit copy: on (objects only: list warm row out)");
      unit_copy.live.store(true, std::memory_order_release);
    }
  }
  // The soldier runs row by the same rule: neither its two sites nor the list warm row's, whose hook makes the marks,
  // changed after we patched them, and the code of both loops, the submit function and their driver after everybody's
  // late writes; then the loops' copies. The on line says where our functions are in the DLL and where the copies are (in
  // no module), for a profile's samples: the two hooks, their two halves, the count function and its part, and the write
  // task's hook and its marks.
  if (soldier_runs::state.start_pending.exchange(false, std::memory_order_relaxed)) {
    if ((block.rows_applied & RowBit(ROW_LIST_WARM)) == 0) {
      loader->log("renodx_attila64: soldier runs: off (list warm row out)");
    } else if ((block.rows_changed.load(std::memory_order_relaxed) & (RowBit(ROW_SOLDIER_RUNS) | RowBit(ROW_LIST_WARM)))
               != 0) {
      loader->log("renodx_attila64: soldier runs: off (site changed after we patched it)");
    } else if (soldier_runs::CheckGameCode(GetModuleHandleW(L"perffix64.dll") != nullptr,
                                           &soldier_runs::state.sets_merge, *loader)
               && soldier_runs::PlaceCopies(reinterpret_cast<void*>(&CountedSubmit), *loader)) {
      const std::array<void*, 8> functions = {
          REPLACEMENTS[LABEL_SOLDIER_COLOUR_LOOP], REPLACEMENTS[LABEL_SOLDIER_DEPTH_LOOP],
          reinterpret_cast<void*>(&soldier_runs::Begin), reinterpret_cast<void*>(&soldier_runs::End),
          reinterpret_cast<void*>(&CountedSubmit), reinterpret_cast<void*>(&soldier_runs::ExpandRuns),
          REPLACEMENTS[LABEL_LIST_WARM_ENTRY], reinterpret_cast<void*>(&soldier_runs::MarkRuns)};
      std::array<char, 256> code = {};
      size_t code_length = 0;
      for (void* const function : functions) {
        void* image = nullptr;
        RtlPcToFileHeader(function, &image);
        DWORD64 image_base = 0;
        const RUNTIME_FUNCTION* entry = RtlLookupFunctionEntry(reinterpret_cast<uintptr_t>(function), &image_base, nullptr);
        const auto offset =
            static_cast<uint32_t>(static_cast<const uint8_t*>(function) - static_cast<const uint8_t*>(image));
        const DWORD length = ((entry != nullptr) ? entry->EndAddress - entry->BeginAddress : 0);  // 0: no frame
        code_length += std::max(0, std::snprintf(code.data() + code_length, code.size() - code_length, "%s+%#x+%#lx",
                                                 ((code_length != 0) ? ", " : ""), offset, length));
      }
      loader->log("renodx_attila64: soldier runs: on (sets merge %s), copies %p+%#zx, code renodx_attila64 %s",
                  (soldier_runs::state.sets_merge ? "yes" : "no"), static_cast<void*>(soldier_runs::state.code),
                  soldier_runs::COPY_BYTES, code.data());
      soldier_runs::state.live.store(true, std::memory_order_release);
    }
  }
  // The effect update's two calls by the same rule: neither changed after we patched it, and the code behind each after
  // the loader's late writes. At the first start only, before any game thread runs: no walk and no add is under way when
  // they turn on, and one that stays off stays so.
  if (!std::exchange(effect_calls_started, true)) {
    const auto call_unchanged = [](const effect_calls::Call& call, const AppliedSite& applied) {
      if (!SiteUnchanged(call.site, applied)) {
        loader->log("renodx_attila64: effect calls: %s: off (site changed after we patched it)", call.name);
        return false;
      }
      return battle_step::CheckCodeRanges(call.ranges, call.words, call.code_line, *loader);
    };
    if (particle_add_site.applied && call_unchanged(effect_calls::ADD_CALL, particle_add_site)) {
      effect_calls::add_without_lock.store(true, std::memory_order_relaxed);
      loader->log("renodx_attila64: effect calls: particle add: on (no lock)");
    }
    if (effect_type_site.applied && effect_type_limit != 0 && call_unchanged(effect_calls::TYPE_CALL, effect_type_site)) {
      effect_walk.type_limit = effect_type_limit;
      loader->log("renodx_attila64: effect calls: effect type: on (all cores from %u effects)", effect_type_limit);
    }
  }
  // The engine values, once: the game's static constructors have built them, and its sound start (the reader of the
  // restart-only ones) comes later in its main.
  if (block.tweaks_status.load(std::memory_order_relaxed) == TWEAKS_PENDING) {
    uint32_t checked = 0;
    uint32_t ok = 0;
    uint32_t restart_applied = 0;
    for (size_t index = 0; index < TWEAKS.size(); ++index) {
      const TweakEntry& entry = TWEAKS[index];
      TweakSlot* slot = &tweak_slots[index];
      tweaks::CheckTweak(entry, slot);
      // The game's parallel effect flag is offered (OK) only while the loader's own hooks guard the code that flag
      // turns on and the game's one read of it is the code that was read; else it is ABSENT, the add-on hides its row
      // and the walk hook stays inert.
      static_assert(TWEAKS[tweaks::LOADER_FLAG_TWEAK].object + TWEAK_KINDS[TWEAK_BOOL].value_offset == EFFECT_FLAG);
      if (index == tweaks::LOADER_FLAG_TWEAK && slot->verdict == VERDICT_OK) {
        if ((block.rows_applied & RowBit(ROW_PARALLEL_EFFECTS)) == 0) {
          loader->log("renodx_attila64: parallel effects: not offered (its row is off)");
          slot->verdict = VERDICT_ABSENT;
        } else if (!LoaderHooked(EFFECT_GUARD_ENTRIES, image_lo, image_hi)) {
          const auto not_the_loaders = std::ranges::find_if(EFFECT_GUARD_ENTRIES, [&](uintptr_t guard) {
            return !LoaderHooked(std::array{guard}, image_lo, image_hi);
          });
          loader->log("renodx_attila64: parallel effects: not offered (%#llx not the loader's)",
                      static_cast<unsigned long long>(*not_the_loaders));
          slot->verdict = VERDICT_ABSENT;
        } else if (std::memcmp(reinterpret_cast<const void*>(EFFECT_FLAG_READ_ADDRESS), EFFECT_FLAG_READ.data(),
                               EFFECT_FLAG_READ.size())
                   != 0) {
          loader->log("renodx_attila64: parallel effects: not offered (flag read differs)");
          slot->verdict = VERDICT_ABSENT;
        } else {
          loader->log("renodx_attila64: parallel effects: offered (loader guards in place)");
          effect_walk.loader_value = static_cast<uint8_t>(slot->default_bits);
          effect_walk.stored = effect_walk.loader_value;
          effects_offered.store(true, std::memory_order_release);
        }
      }
      if (slot->verdict == VERDICT_ABSENT) continue;
      ++checked;
      if (slot->verdict != VERDICT_OK) {
        loader->log("renodx_attila64: tweak %s: refused (%s, value 0x%x)", entry.name,
                    tweaks::VERDICT_WORDS[slot->verdict], slot->default_bits);
        continue;
      }
      ++ok;
      const RestartKey& key = restart_keys[index];
      if (!key.present) continue;
      if (!key.eight_hex_digits) {
        slot->restart_state = RESTART_OUT_OF_RANGE;
        loader->log("renodx_attila64: tweak %s: key not 8 hex digits, the game's value kept", entry.name);
        continue;
      }
      const RestartState state = tweaks::WriteRestartValue(entry, key.bits, dx11_route, slot);
      if (state == RESTART_APPLIED) {
        ++restart_applied;
      }
      loader->log("renodx_attila64: tweak %s: 0x%08x %s", entry.name, key.bits, tweaks::RESTART_WORDS[state]);
    }
    block.tweak_count = static_cast<uint32_t>(tweak_slots.size());
    block.tweaks = tweak_slots.data();
    loader->log("renodx_attila64: tweaks: %u checked, %u ok, %zu absent, restart-only: %u applied", checked, ok,
                TWEAKS.size() - checked, restart_applied);
    block.tweaks_status.store(TWEAKS_READY, std::memory_order_release);
  } else if (block.tweaks_status.load(std::memory_order_relaxed) == TWEAKS_NONE) {
    loader->log("renodx_attila64: parallel effects: not offered (Tweaks=0)");
  }
  // This thread goes on to run the game's main: the render thread.
  if ((block.rows_applied & RowBit(ROW_CPU_PLACEMENT)) != 0) {
    battle_core::SetRenderThread(&block, *loader);
  }
}

extern "C" __declspec(dllexport) Block* renodx_attila64_block() { return &block; }
