/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <shared_mutex>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <include/reshade.hpp>

#include "../../mods/shader.hpp"
#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"

// Skip the Game's Sun Shadow Maps (Experimental, with the ray-traced sun shadows): the draws into the game's sun shadow
// maps are left out. The game clears each map before its casters, and its mask passes (sunshadow00-18) clamp the
// receiver's depth below 1, so a map without casters shadows nothing: the sun's shadow mask then holds the rays' alone
// (contact_shadows.hpp max-blends them in before the tiled lighting). The maps are learned from those mask passes, each
// reading one at t2 (the frame before's are skipped): 00 / 01 the two nearest cascades and the character's own map,
// 02 / 03 the middle cascade (three quarters of the sun's caster draws in the R0 traces), 04 the far map the game keeps
// between its rare redraws (never skipped: no cost a frame, and its shadows of what is out of view stay). Besides the mask
// passes these read the maps themselves, and lose the sun's shadow where a map is skipped (the R0 traces and the packs'
// shader declarations):
// - the hair's blended strands (six permutations of its forward pass in the traces: depthMapSampler0 / 1);
// - the water's fog (eight shaders: ps 0x31AB6933, 0xE1C958F6, 0xCF3D93D0, 0x91A72BC2, 0x499389A0, 0x4C4390BB, 0x6E25396F,
//   0xB1752331; a test at the water's surface; not a march);
// - smoke and dust, in their VERTEX or DOMAIN shaders (312 vs + 44 ds of the packs; ten vs, 15-21 draws a frame, in the
//   traces): the sun's colour times the map's test at each corner;
// - the fog's shadow march where a level has one (ps 0x28D63039, 0xD0A40029, 0x77599CB5, 0x1DCF5BA6; the last in the old
//   traces of the forest at night).
// The eyes and the hair's first pass read the mask. The 16384 atlas is the lights' shadow pool (torches, fires), not the
// sun's: never learned. Only while the rays shadowed the mask the frame before (a frame without them draws the maps
// again). The draws are left out through command_action's
// bypass, not a draw event's skip: a draw that any command_action callback gives a post callback is drawn by
// command_action itself and reaches the GPU whatever a later draw event returns (rt_core's OnAnyDraw captures before the
// draw since 300fd8323, so the scene's capture no longer does that).
namespace rysesonofrome::shadow_skip {

using Microsoft::WRL::ComPtr;

// The row's values.
enum Choice : uint8_t {
  OFF = 0,
  MIDDLE_CASCADE = 1,
  ALL = 2,
};

namespace internal {

// What the mask passes read a map as this frame (bits).
constexpr uint8_t NEAR_MAP = 1;
constexpr uint8_t MIDDLE_MAP = 2;
constexpr uint8_t KEPT_MAP = 4;

// The mask passes (the add-on's sunshadow00-18) and what the map each reads at t2 is. The other shadow settings' passes
// read the maps the same way: near ones with the edge mask, a cascade's second pass blended by distance. With fewer taps the
// middle cascade's first pass is the far map's shader too: KEPT_MAP then, and its second pass tells it apart (OnPresent).
constexpr std::array<std::pair<uint32_t, uint8_t>, 18> MASK_PASSES = {{
    {0xE9264ADE, NEAR_MAP},
    {0xB5DC6E36, NEAR_MAP},
    {0xF2B4EF30, MIDDLE_MAP},
    {0xF864A048, MIDDLE_MAP},
    {0xF81C7168, KEPT_MAP},
    {0x361344F1, NEAR_MAP},
    {0x3D8309D7, NEAR_MAP},
    {0x954DEA3C, NEAR_MAP},
    {0x3017167D, NEAR_MAP},
    {0x51BA8CEA, NEAR_MAP},
    {0xC7EEE343, NEAR_MAP},
    {0xC3C994D9, MIDDLE_MAP},
    {0x2324CF7A, MIDDLE_MAP},
    {0x34BADB04, MIDDLE_MAP},
    {0x64E43791, MIDDLE_MAP},
    {0xAB2EF5E5, MIDDLE_MAP},
    {0xD52F4576, KEPT_MAP},
    {0xD8BC3AE2, KEPT_MAP},
}};

struct State {
  std::shared_mutex mutex;
  std::unordered_map<uint64_t, uint8_t> read;  // this frame's maps, by resource
  std::unordered_set<uint64_t> skipped;        // the maps whose draws this frame leaves out
  std::unordered_set<uint64_t> sun_maps;       // the frame before's, but the kept far map (SunMap)
  uint64_t frame = 0;                          // presents so far
  uint64_t rays_frame = UINT64_MAX;            // the last frame the rays' sun shadows went into the mask
  size_t most_logged = 0;                      // the most maps skipped at once so far (logged when it grows)
};
static State state;
static std::atomic_bool any_skipped = false;
// The command list whose bound targets are a skipped map alone (null: none). One list at a time: the game records into
// its deferred context too, and a draw is only ever left out on the list that bound the map (a second list binding one
// meanwhile keeps its draws: less saved, nothing lost).
static std::atomic<reshade::api::command_list*> skipping = nullptr;

inline void OnBindTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* rtvs,
                          reshade::api::resource_view dsv) {
  bool skip = false;
  if (any_skipped.load(std::memory_order_relaxed) && dsv.handle != 0
      && std::all_of(rtvs, rtvs + count, [](reshade::api::resource_view view) { return view.handle == 0; })) {
    const uint64_t map = cmd_list->get_device()->get_resource_from_view(dsv).handle;
    const std::shared_lock lock(state.mutex);
    skip = state.skipped.contains(map);
  }
  if (skip) {
    skipping.store(cmd_list, std::memory_order_relaxed);
  } else {
    reshade::api::command_list* bound = cmd_list;
    skipping.compare_exchange_strong(bound, nullptr, std::memory_order_relaxed);
  }
}

// Draws, indexed draws and indirect draws on the list that bound a skipped map alone.
constexpr auto OnDraw = []<typename Context>(Context& context) -> renodx::utils::command_action::CallbackResult<Context> {
  if (skipping.load(std::memory_order_relaxed) != context.cmd_list) return {};
  if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::IndirectArguments>) {
    if (context.arguments.command == reshade::api::indirect_command::dispatch) return {};
  }
  return {.bypass = true};
};

}  // namespace internal

// The rays' sun shadows went into this frame's mask (contact_shadows::Apply drew them).
inline void NoteRays() {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.rays_frame = internal::state.frame;
}

// Every present: what the next frame skips, from this frame's maps (`choice`: the row's; OFF without the rays' sun shadows).
inline void OnPresent(Choice choice) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  state.skipped.clear();
  state.sun_maps.clear();
  const bool skips = choice != OFF && state.rays_frame == state.frame;
  for (const auto& [map, kinds] : state.read) {
    if (kinds == internal::KEPT_MAP) continue;
    state.sun_maps.insert(map);
    if (skips && (choice == ALL || (kinds & internal::NEAR_MAP) == 0)) state.skipped.insert(map);
  }
  state.read.clear();
  ++state.frame;
  internal::any_skipped.store(!state.skipped.empty(), std::memory_order_relaxed);
  if (state.skipped.size() > state.most_logged) {
    state.most_logged = state.skipped.size();
    renodx::utils::log::i(std::format("[Ryse] Skip the Game's Sun Shadow Maps: {} maps without casters.", state.most_logged));
  }
}

// Whether this frame's casters were left out of a map of the sun: the game's shadow mask is lit there whatever stands in it.
inline bool Skips() { return internal::any_skipped.load(std::memory_order_relaxed); }

// Whether `map` is one of the sun's maps the game draws every frame (the cascades and the characters' own, as the mask
// passes read them the frame before; not the far map it keeps): ray_tracing.hpp's casters out of view.
inline bool SunMap(uint64_t map) {
  const std::shared_lock lock(internal::state.mutex);
  return internal::state.sun_maps.contains(map);
}

// The game's device is going away: its maps with it.
inline void Release() {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  state.read.clear();
  state.skipped.clear();
  state.sun_maps.clear();
  internal::any_skipped.store(false, std::memory_order_relaxed);
  internal::skipping.store(nullptr, std::memory_order_relaxed);
}

// With the ray tracing (at launch): the mask passes note their maps (before mods::shader::Use takes `shaders`), the
// draws into the skipped ones are left out (registered before command_action's attach and the fast dispatch's opt-in).
inline void Install(renodx::mods::shader::CustomShaders* shaders) {
  for (const auto& [hash, kind] : internal::MASK_PASSES) {
    const auto pass = shaders->find(hash);
    if (pass == shaders->end()) continue;
    pass->second.on_draw = [kind](reshade::api::command_list* cmd_list) {
      auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&context);
      ComPtr<ID3D11ShaderResourceView> view;
      if (context != nullptr) context->PSGetShaderResources(2, 1, view.GetAddressOf());
      if (!view) return true;
      ComPtr<ID3D11Resource> map;
      view->GetResource(map.GetAddressOf());
      const std::unique_lock lock(internal::state.mutex);
      internal::state.read[reinterpret_cast<uintptr_t>(map.Get())] |= kind;
      return true;
    };
  }
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindTargets);
  renodx::utils::command_action::Register(
      internal::OnDraw,
      {.command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
  renodx::utils::command_action::fast::SetGate(internal::OnDraw, {.active = [](reshade::api::command_list* cmd_list) {
                                                  return internal::skipping.load(std::memory_order_relaxed) == cmd_list;
                                                }});
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindTargets);
  renodx::utils::command_action::fast::ClearGate(internal::OnDraw);
  renodx::utils::command_action::Unregister(internal::OnDraw);
  Release();
}

}  // namespace rysesonofrome::shadow_skip
