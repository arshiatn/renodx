/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./attila64_plugin_link.hpp"
#include "./device_loss.hpp"
#include "./fast_geometry_shader.hpp"
#include "./object_motion.hpp"

// 64-bit Attila's soldiers (R-2397): their draws keep the game's vertex shaders, which hand on the numbers of the record and the
// triangle, and the passes after them make the motion (soldier_motion.hpp, soldier_passes.hpp). The triangle's number comes from
// NVIDIA's fast geometry shader where the card passes its checks (fast_geometry_shader.hpp), from the vertex number while they run; on
// other cards, and where that shader can't be had for good, from SV_PrimitiveID in the pixel shader. ReShade.ini, read at the start, for tests: [Attila] SoldierMotion=old (in the draws,
// as before), SoldierNumber=vertex (always that), primitive (SV_PrimitiveID on every card), first (NVIDIA's geometry shader, SV_PrimitiveID
// instead of the vertex number while its checks run) or nvidia (its geometry shader tried again once where the mark locks it).
namespace twattila::soldier_host {

namespace internal {

static bool installed = false;

inline void Step(ID3D11Device* device, ID3D11DeviceContext* native, bool drew) {
  if (drew) {
    fast_geometry_shader::NoteSoldierFrame();
  }
  fast_geometry_shader::Step(device, native);
}

inline void Refuse() { fast_geometry_shader::Refuse("its numbers named other triangles than the drawn ones"); }

// The plugin's table is valid during the call alone.
inline void TakeKeys(uint32_t frame, const attila64_plugin::SoldierKeySlot* keys, uint32_t key_slots, const attila64_plugin::SoldierMove* moves,
                     uint32_t count) {
  static_assert(sizeof(attila64_plugin::SoldierMove) == sizeof(std::array<float, 4>));
  object_motion::SetSoldierKeys(frame, std::span(keys, key_slots), std::span(reinterpret_cast<const std::array<float, 4>*>(moves), count));
}

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  fast_geometry_shader::OnDestroyDevice(reinterpret_cast<ID3D11Device*>(device->get_native()));
}

}  // namespace internal

// Whether the passes make the soldiers' motion: the plugin's table is wanted then, where the motion is.
inline bool WantsKeys() { return internal::installed && object_motion::Active(); }

// object_motion::Shaders::soldiers for the host's Install, which comes after this; none: SoldierMotion=old.
inline std::optional<soldier_motion::GeometryNumbers> Install(const soldier_motion::PassShaders& passes, const fast_geometry_shader::Shaders& checks) {
  std::string motion;
  std::string number;
  const auto read = [](const char* key, std::string* value) {
    std::array<char, 16> text = {};
    size_t size = text.size() - 1;
    if (reshade::get_config_value(nullptr, "Attila", key, text.data(), &size)) {
      *value = text.data();
    }
  };
  read("SoldierMotion", &motion);
  read("SoldierNumber", &number);
  if (motion == "old") {
    renodx::utils::log::i("[Total War] Object motion: the soldiers' as before (SoldierMotion=old).");
    return std::nullopt;
  }
  soldier_motion::GeometryNumbers numbers = {
      .primitive_id = (number == "vertex"      ? soldier_motion::PrimitiveId::NEVER
                       : number == "primitive" ? soldier_motion::PrimitiveId::EVERY_CARD
                                               : soldier_motion::PrimitiveId::OTHER_CARDS),
      .primitive_id_first = number == "first",
      .passes = passes,
  };
  if (number != "vertex" && number != "primitive") {
    fast_geometry_shader::shaders = checks;
    fast_geometry_shader::lift_mark = number == "nvidia";
    numbers.ask = fast_geometry_shader::Ask;
    numbers.find = fast_geometry_shader::Find;
    numbers.gone = fast_geometry_shader::Gone;
    numbers.step = internal::Step;
    numbers.refuse = internal::Refuse;
    device_loss::note_removed.store(fast_geometry_shader::NoteDeviceLoss, std::memory_order_release);
    // Before the motion's objects go with the device (anti_aliasing.hpp's own handler).
    reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  }
  attila64_plugin_link::soldier_moves_reader.store(internal::TakeKeys, std::memory_order_release);
  internal::installed = true;
  return numbers;
}

// The add-on's unload, before anything of the device goes.
inline void Uninstall() {
  attila64_plugin_link::soldier_moves_reader.store(nullptr, std::memory_order_release);
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  device_loss::note_removed.store(nullptr, std::memory_order_release);
  fast_geometry_shader::Uninstall();
  internal::installed = false;
}

}  // namespace twattila::soldier_host
