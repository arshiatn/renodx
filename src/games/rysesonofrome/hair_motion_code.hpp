/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "./engine_memory.hpp"

// The game draws its blended hair's motion (hair_motion.hpp) only for its own motion blur: with Motion Blur off, and at its
// lowest shader quality, those draws are missing. Small changes in its code, on while an anti-aliasing mode is, keep them
// coming for the upscalers. The player's Motion Blur setting (r_MotionBlur) is only read: the game's menu and its settings
// file read the variable back, and the blur itself stays off by itself.
namespace rysesonofrome::hair_motion {

namespace internal {

// cmp [r_MotionBlur], 2; ...; setge bl: the blended objects' motion draws. The 2 becomes a 0.
constexpr std::string_view BLENDED_DRAWS_CODE = "83 3D ?? ?? ?? ?? 02 48 8B 3D ?? ?? ?? ?? 0F 9D C3";
// bt ebx, 13 (a moving object); jae; cmp [r_MotionBlur], 0; je: whether that object's shaders get last frame's place. The
// je becomes a two-byte nop.
constexpr std::string_view LAST_PLACE_CODE = "0F BA E3 0D 73 17 83 3D ?? ?? ?? ?? 00 74 0E";
// cmp [r_MotionBlur], eax (0); jne; cmp [r_DepthOfField], eax: the effect that holds those draws, left out when both are off.
// The jne becomes a jmp, the way it goes with depth of field on.
constexpr std::string_view BLUR_EFFECT_CODE = "85 C0 75 2F 39 05 ?? ?? ?? ?? 75 08 39 05";
// The lowest quality (q_Renderer 0 or q_ShaderPostProcess 0) leaves the draws out: two tests before them, the same two before
// the renderer leaves that pass. Each cmp ..., 1 becomes a cmp ..., 0.
constexpr std::string_view QUALITY_BEGIN_CODE =
    "83 B9 AC 52 00 00 01 0F 8C ?? ?? ?? ?? 48 8B 01 BA 09 00 00 00 FF 90 F0 03 00 00 83 F8 01 0F 8C ?? ?? ?? ?? 83 3D "
    "?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 48 8D 0D";
constexpr std::string_view QUALITY_END_CODE =
    "41 83 BB AC 52 00 00 01 0F 8C ?? ?? ?? ?? 49 8B 03 BA 09 00 00 00 49 8B CB FF 90 F0 03 00 00 83 F8 01 7C";

// Applies all of `patches` in order, or takes all back in the opposite order (also when one cannot be applied).
inline bool Set(std::span<engine_memory::CodePatch> patches, bool on) {
  const bool done = on && std::ranges::all_of(patches, [](auto& patch) { return engine_memory::ApplyCodePatch(&patch, true); });
  if (!done) {
    for (auto& patch : std::views::reverse(patches)) {
      if (patch.applied && !engine_memory::ApplyCodePatch(&patch, false)) return false;  // what depends on it stays in too
    }
  }
  return done == on && std::ranges::none_of(patches, [on](const auto& patch) { return patch.applied != on; });
}

}  // namespace internal

// Present thread, which is the game's render thread: none of the changed code runs meanwhile.
struct GameCode {
  bool searched = false;
  int* motion_blur = nullptr;  // r_MotionBlur, the player's, only read: 0 off, 1 the camera's alone, 2 and more the objects' too
  bool on = false;                   // asked for, last
  // The draws last: they come only with all that they need.
  std::array<engine_memory::CodePatch, 3> draws;
  // The end's tests first: a begin without its end would leave the renderer in its motion pass for everything it
  // draws after.
  std::array<engine_memory::CodePatch, 4> lowest_quality;
  std::string details;  // what was found; for the log
};

// Once the game runs (engine_memory.hpp). All of `draws` or none.
inline void Find(GameCode* code) {
  code->searched = true;
  std::array<std::string, 5> at;
  uint8_t* blended_draws = engine_memory::FindPattern(internal::BLENDED_DRAWS_CODE, &at[0]);
  uint8_t* last_place = engine_memory::FindPattern(internal::LAST_PLACE_CODE, &at[1]);
  uint8_t* blur_effect = engine_memory::FindPattern(internal::BLUR_EFFECT_CODE, &at[2]);
  uint8_t* quality_begin = engine_memory::FindPattern(internal::QUALITY_BEGIN_CODE, &at[3]);
  uint8_t* quality_end = engine_memory::FindPattern(internal::QUALITY_END_CODE, &at[4]);
  code->details = std::format("draws {}, last frame's place {}, effect {}, quality tests {} and {}", at[0], at[1], at[2], at[3], at[4]);
  if (blended_draws == nullptr || last_place == nullptr || blur_effect == nullptr) return;
  // The variable each compares: the displacement at `offset`, from the instruction's `end`.
  const auto variable = [](const uint8_t* site, size_t offset, size_t end) {
    int32_t displacement;
    std::memcpy(&displacement, site + offset, sizeof(displacement));
    return reinterpret_cast<int*>(const_cast<uint8_t*>(site) + end + displacement);
  };
  int* motion_blur = variable(blended_draws, 2, 7);
  if (motion_blur != variable(last_place, 8, 13) || motion_blur != variable(blur_effect, 6, 10)) {
    code->details += "; they read different variables, left alone";
    return;
  }
  code->motion_blur = motion_blur;
  const auto patch = [](uint8_t* address, std::vector<uint8_t> original, std::vector<uint8_t> replacement) {
    return engine_memory::CodePatch{.address = address, .original = std::move(original), .replacement = std::move(replacement)};
  };
  code->draws = {
      patch(last_place + 13, {0x74, 0x0E}, {0x66, 0x90}),
      patch(blur_effect + 10, {0x75}, {0xEB}),
      patch(blended_draws + 6, {0x02}, {0x00}),
  };
  if (quality_begin == nullptr || quality_end == nullptr) return;
  code->lowest_quality = {
      patch(quality_end + 33, {0x01}, {0x00}),
      patch(quality_end + 7, {0x01}, {0x00}),
      patch(quality_begin + 29, {0x01}, {0x00}),
      patch(quality_begin + 6, {0x01}, {0x00}),
  };
}

// The changes in (true) or taken back; what became of them for the log, empty when nothing changed.
inline std::string Use(GameCode* code, bool on) {
  if (code->on == on) return {};
  code->on = on;
  if (code->motion_blur == nullptr) return on ? "only while the game's Motion Blur is on (its code was not found)" : "";
  if (!on) {
    // The begin's tests back before the end's.
    const bool quality = internal::Set(code->lowest_quality, false);
    return (internal::Set(code->draws, false) && quality) ? "as the game draws it" : "the game's code could not be put back";
  }
  if (!internal::Set(code->draws, true)) return "only while the game's Motion Blur is on (its code could not be changed)";
  return internal::Set(code->lowest_quality, true) ? "at every Motion Blur setting and quality"
                                                   : "at every Motion Blur setting, not at the lowest shader quality";
}

}  // namespace rysesonofrome::hair_motion
