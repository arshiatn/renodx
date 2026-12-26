/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../twattila/dxbc.hpp"

// The game's waters read the picture of the bed (and the depth beneath it) aside by their wave. That bend is a share of the view, but
// 20 of them add it to a uv of the whole texture: below 100% (the game's Resolution Scale, or Upscaling Mode, which writes it) the view is
// its targets' top-left part and the bed moves 1 / scale too far. Each of these reads becomes
//   min(bend x g_viewport_dimensions.xy + pixel, g_viewport_dimensions.xy - 2) x g_screen_size.zw:
// the game's own form (6716AC3E bends the view's share, then turns it by these two factors), stopped two render pixels inside the drawn
// part and one at the left and top (a wrapping sampler would come out at the undrawn far side), as at 100% the texture's ends stop it. Two:
// the bed's picture is half size and its drawn part rounded down, so at odd sizes one pixel inside still reads beside it. The six battle
// waters are right but for their four reads around the bent one.
// Their other read of the bed, without a bend (where the bent one would meet something above the water, and all that the two waters of
// the lowest setting have), takes in undrawn texels in the last column and row, at odd sizes in the last two. Its place, and no other
// use of that uv, is held between the middles of the first and the last drawn texel:
//   max(min(floor(g_viewport_dimensions.xy / 2) x 2 - 1, pixel), 1) x g_screen_size.zw.
// At the draw below 100% alone, as a copy of the shader: at 100% the game's own is bound (this form changes last bits there).
namespace twwarhammer3::water_bend {

using Microsoft::WRL::ComPtr;

enum class Form : uint8_t {
  VIEW_SHARE,  // `mad result, v0.xy, g_screen_size.zw, bend`
  RIVER,       // `mad result, bend, 1 / 120, uv`, the uv v0.xy x g_screen_size.zw
  AROUND,      // `mul result.xyz, bend, l(0.003, -0.0015, 0.0015)`: a battle water's four reads around its own
  STILL,       // none
};
// The one instruction of that form that the shader holds, by its own operands, and its reads of the bed without a bend.
struct BedRead {
  uint32_t hash = 0;
  uint32_t bed = 0;              // the bed's texture slot
  uint32_t sampler = 0;          // and its sampler's
  uint32_t still = 0;            // the read without a bend: the register of v0.xy x g_screen_size.zw
  uint32_t still_swizzle = 0x4;  // and its swizzle, two bits a component: .xyxx
  uint32_t spare = 0;            // Form::RIVER (this read takes the bed's w alone): a register whose .xy the next instruction overwrites
  Form form = Form::VIEW_SHARE;
  uint32_t result = 0;          // that instruction's register
  uint32_t first = 0;           // `result`'s component that holds x
  uint32_t second = 1;          // and the one that holds y
  uint32_t bend = 0;            // the bend's register
  uint32_t bend_swizzle = 0x4;  // and its swizzle
  bool bed_height = false;      // 88AC7B3D: its bed's height from the texture's uv too
};
constexpr std::array<BedRead, 28> READS = {{
    {.hash = 0x034010C4, .bed = 12, .sampler = 5, .still = 4, .still_swizzle = 0x5D, .result = 11, .first = 2, .second = 3, .bend = 5, .bend_swizzle = 0xC0},  // rigid_campaign_sea (traced)
    {.hash = 0x6D223EA5, .bed = 9, .sampler = 3, .still = 4, .still_swizzle = 0x5D, .result = 11, .first = 2, .second = 3, .bend = 5, .bend_swizzle = 0xC0},  // rigid_campaign_sea
    {.hash = 0x0468A49E, .bed = 6, .sampler = 5, .still = 2, .result = 14, .bend = 10, .bend_swizzle = 0xAE},  // fx_ocean
    {.hash = 0x1618909A, .bed = 9, .sampler = 7, .still = 2, .result = 14, .first = 2, .second = 3, .bend = 14, .bend_swizzle = 0x40},
    {.hash = 0x2DD3026D, .bed = 8, .sampler = 6, .still = 4, .result = 11, .bend = 5},  // fx_waterplane
    {.hash = 0xE7FC60E9, .bed = 8, .sampler = 6, .still = 4, .result = 11, .bend = 5},
    {.hash = 0xE668E3BD, .bed = 5, .sampler = 4, .still = 4, .result = 10, .bend = 5},
    {.hash = 0xEB1CCC82, .bed = 5, .sampler = 4, .still = 4, .result = 10, .bend = 5},
    {.hash = 0x83A40ABC, .bed = 2, .sampler = 1, .still = 1, .result = 3, .first = 2, .second = 3, .bend = 2, .bend_swizzle = 0x40},  // depth fade example
    {.hash = 0x9568DAF1, .bed = 10, .sampler = 4, .still = 3, .result = 5, .bend = 2, .bend_swizzle = 0xAE},  // battle_river_noheight
    {.hash = 0x9A3034F3, .bed = 7, .sampler = 2, .still = 3, .result = 5, .bend = 2, .bend_swizzle = 0xAE},
    {.hash = 0x9E65F0F9, .bed = 8, .sampler = 3, .still = 1, .still_swizzle = 0x59, .result = 3, .second = 2, .bend = 1, .bend_swizzle = 0x30},  // simple battle water
    {.hash = 0xDB6A9874, .bed = 7, .sampler = 2, .still = 1, .still_swizzle = 0x8, .result = 1, .first = 1, .second = 3, .bend = 0, .bend_swizzle = 0x80},  // simple campaign water
    {.hash = 0x43B1D3D4, .bed = 5, .sampler = 2, .still = 2, .still_swizzle = 0xAE, .result = 4, .bend = 1, .bend_swizzle = 0x0},  // test river
    {.hash = 0x4DD54114, .bed = 8, .sampler = 4, .still = 2, .still_swizzle = 0xAE, .result = 4, .bend = 1, .bend_swizzle = 0x0},
    {.hash = 0x68AF37B1, .bed = 10, .sampler = 4, .still = 3, .still_swizzle = 0x59, .result = 5, .bend = 1, .bend_swizzle = 0xAE},  // magic water
    {.hash = 0x71F70E3F, .bed = 7, .sampler = 2, .still = 3, .still_swizzle = 0x59, .result = 5, .bend = 1, .bend_swizzle = 0xAE},
    {.hash = 0xE3CA2AAE, .bed = 6, .sampler = 4, .still = 3, .spare = 7, .form = Form::RIVER, .result = 3, .bend = 7},  // fx_waterplane (traced)
    {.hash = 0x598DB0CE, .bed = 3, .sampler = 2, .still = 3, .spare = 7, .form = Form::RIVER, .result = 3, .bend = 7},
    {.hash = 0x88AC7B3D, .bed = 8, .sampler = 3, .still = 5, .spare = 6, .form = Form::RIVER, .result = 5, .bend = 5, .bend_swizzle = 0xAE, .bed_height = true},  // river
    {.hash = 0x2076D289, .bed = 18, .sampler = 5, .still = 8, .form = Form::AROUND, .result = 13, .bend = 1},  // battle_water (traced)
    {.hash = 0x281B184D, .bed = 15, .sampler = 3, .still = 8, .form = Form::AROUND, .result = 13, .bend = 1},
    {.hash = 0x7F46A5A9, .bed = 20, .sampler = 7, .still = 9, .form = Form::AROUND, .result = 10, .bend = 1},  // battle_water_polluted
    {.hash = 0x429AFE64, .bed = 17, .sampler = 5, .still = 9, .form = Form::AROUND, .result = 10, .bend = 1},
    {.hash = 0xDFA2AEA2, .bed = 18, .sampler = 5, .still = 8, .still_swizzle = 0xAE, .form = Form::AROUND, .result = 9, .bend = 4},  // battle_river (traced)
    {.hash = 0x9A4DFB07, .bed = 15, .sampler = 3, .still = 8, .still_swizzle = 0xAE, .form = Form::AROUND, .result = 9, .bend = 4},
    {.hash = 0x182ADF39, .bed = 4, .sampler = 3, .still = 2, .form = Form::STILL},  // fx_ocean, the lowest water setting
    {.hash = 0x928CB5E0, .bed = 5, .sampler = 4, .still = 4, .form = Form::STILL},  // fx_waterplane, the lowest water setting
}};

// The shader with `read` as above; empty: not as expected.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code, const BedRead& read) {
  namespace dxbc = twattila::dxbc;
  constexpr uint32_t SCREEN_SIZE = 37, VIEWPORT_DIMENSIONS = 39;  // the camera's, at b0
  constexpr uint32_t TEMP = 0x00100006, INPUT = 0x00101006, CONSTANT = 0x00208006, MASK = 0x00100002, NEGATED = 0x80000000, NEGATE = 0x41;
  constexpr uint32_t LITERAL = 0x00004001, LITERALS = 0x00004002, ONE_120TH = 0x3C088888;
  constexpr uint32_t HALF = 0x3F000000, ONE = 0x3F800000, MINUS_ONE = 0xBF800000, TWO = 0x40000000, MINUS_TWO = 0xC0000000;
  const auto instruction = [](uint32_t opcode, std::initializer_list<uint32_t> operands) {
    std::vector<uint32_t> words = {opcode | (static_cast<uint32_t>(operands.size() + 1) << 24)};
    words.insert(words.end(), operands);
    return words;
  };
  // Two components of a register that hold x and y.
  struct Lanes {
    uint32_t first;
    uint32_t second;
    [[nodiscard]] constexpr uint32_t Mask() const { return MASK | (((1u << first) | (1u << second)) << 4); }
    // As the operand of an instruction that writes them: their own two, and another register's `x` and the one behind it.
    [[nodiscard]] constexpr uint32_t Own() const { return TEMP | (((first * 0x55) + ((second - first) << (2 * second))) << 4); }
    [[nodiscard]] constexpr uint32_t Pair(uint32_t x) const { return ((x * 0x55) + (1u << (2 * second))) << 4; }
  };
  const Lanes result = {.first = read.first, .second = read.second};
  const uint32_t mask = result.Mask();
  const uint32_t own = result.Own();
  const uint32_t bend = TEMP | (read.bend_swizzle << 4);

  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  const auto only = [&](const std::vector<uint32_t>& expected) {
    std::optional<size_t> found;
    for (size_t at = 2; at < tokens.size();) {
      const size_t length = dxbc::Length(tokens, at);
      if (length == 0) return std::optional<size_t>{};
      if (length == expected.size() && std::equal(expected.begin(), expected.end(), tokens.begin() + static_cast<ptrdiff_t>(at))) {
        if (found) return std::optional<size_t>{};
        found = at;
      }
      at += length;
    }
    return found;
  };
  // In place of the `replaced` tokens at `at`. Returns where they end.
  const auto put = [&](size_t at, size_t replaced, std::initializer_list<std::vector<uint32_t>> instructions) {
    tokens.erase(tokens.begin() + static_cast<ptrdiff_t>(at), tokens.begin() + static_cast<ptrdiff_t>(at + replaced));
    for (const auto& words : instructions) {
      tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(at), words.begin(), words.end());
      at += words.size();
    }
    return at;
  };

  if (read.form == Form::AROUND) {
    constexpr uint32_t XYZ = MASK | (0x7 << 4), OWN_XYZ = TEMP | (0x24 << 4), ALL_X = CONSTANT, ALL_Z = CONSTANT | (0xAA << 4);
    const auto offsets = instruction(dxbc::OP_MUL, {XYZ, read.result, TEMP, read.bend, LITERALS, 0x3B449BA6, 0xBAC49BA6, 0x3AC49BA6, 0});
    const auto at = only(offsets);
    if (!at) return {};
    put(*at + offsets.size(), 0,
        {instruction(dxbc::OP_MUL, {XYZ, read.result, OWN_XYZ, read.result, ALL_X, 0, VIEWPORT_DIMENSIONS}),
         instruction(dxbc::OP_MUL, {XYZ, read.result, OWN_XYZ, read.result, ALL_Z, 0, SCREEN_SIZE})});
  } else if (read.form != Form::STILL) {
    const bool river = read.form == Form::RIVER;
    const auto bent = (river ? instruction(dxbc::OP_MAD, {mask, read.result, bend, read.bend, LITERALS, ONE_120TH, ONE_120TH, 0, 0, own, read.result})
                             : instruction(dxbc::OP_MAD, {mask, read.result, INPUT | result.Pair(0), 0, CONSTANT | result.Pair(2), 0, SCREEN_SIZE, bend, read.bend}));
    const auto at = only(bent);
    if (!at) return {};
    put(*at, bent.size(),
        {instruction(dxbc::OP_MAD, {mask, read.result, bend, read.bend, CONSTANT | result.Pair(0), 0, VIEWPORT_DIMENSIONS, INPUT | result.Pair(0), 0}),
         instruction(dxbc::OP_ADD, {mask, read.result, own, read.result, NEGATED | CONSTANT | result.Pair(0), NEGATE, 0, VIEWPORT_DIMENSIONS}),
         instruction(dxbc::OP_MIN, {mask, read.result, own, read.result, LITERAL, MINUS_TWO}),
         instruction(dxbc::OP_ADD, {mask, read.result, own, read.result, CONSTANT | result.Pair(0), 0, VIEWPORT_DIMENSIONS}),
         instruction(dxbc::OP_MAX, {mask, read.result, own, read.result, LITERAL, ONE}),
         instruction(dxbc::OP_MUL, {mask, read.result, own, read.result, CONSTANT | result.Pair(2), 0, SCREEN_SIZE})});
    if (river) {
      // The bend's own two components: its swizzle's first two, .xy or .zw.
      const uint32_t bend_mask = MASK | ((0x3u << (read.bend_swizzle & 3)) << 4);
      put(*at, 0, {instruction(dxbc::OP_MUL, {bend_mask, read.bend, TEMP | (0xE4 << 4), read.bend, LITERAL, ONE_120TH})});
    }
  }
  if (read.bed_height) {
    constexpr uint32_t XY = 0x00100032, XYXX = 0x00100046, UV = 5, PLACE = 6;
    const auto place = instruction(dxbc::OP_MAD, {XY, PLACE, XYXX, UV, LITERALS, TWO, MINUS_TWO, 0, 0, LITERALS, MINUS_ONE, ONE, 0, 0});
    const auto at = only(place);
    if (!at) return {};
    tokens[*at + 4] = PLACE;
    put(*at, 0,
        {instruction(dxbc::OP_MUL, {XY, PLACE, XYXX, UV, 0x00208046, 0, SCREEN_SIZE}),
         instruction(dxbc::OP_MUL, {XY, PLACE, XYXX, PLACE, 0x00208AE6, 0, VIEWPORT_DIMENSIONS})});
  }
  // `mul still, v0.xy, g_screen_size.zw`: the uv that no wave has bent.
  const Lanes still = {.first = read.still_swizzle & 3, .second = (read.still_swizzle >> 2) & 3};
  if (!only(instruction(dxbc::OP_MUL, {still.Mask(), read.still, INPUT | still.Pair(0), 0, CONSTANT | still.Pair(2), 0, SCREEN_SIZE}))) return {};
  bool held = false;
  for (size_t at = 2, length = 0; at < tokens.size(); at += length) {
    length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (opcode != dxbc::OP_SAMPLE && opcode != dxbc::OP_SAMPLE_L) continue;
    // Destination, place, texture, sampler: two tokens each.
    const size_t operands = dxbc::internal::FirstOperand(tokens, at);
    const uint32_t written = (tokens[operands] >> 4) & 0xF;
    // A river's bent read stands behind this one with the same place: this one takes the bed's w alone.
    const bool river = read.form == Form::RIVER;
    if (tokens[operands + 2] != (TEMP | (read.still_swizzle << 4)) || tokens[operands + 3] != read.still || tokens[operands + 5] != read.bed
        || tokens[operands + 7] != read.sampler || (std::popcount(written) == 1) != river) {
      continue;
    }
    // Two components that the read itself overwrites; a river's: that the next instruction does.
    const uint32_t rest = written & (written - 1);
    const Lanes place = (river ? Lanes{.first = 0, .second = 1}
                               : Lanes{.first = static_cast<uint32_t>(std::countr_zero(written)), .second = static_cast<uint32_t>(std::countr_zero(rest))});
    const uint32_t temp = (river ? read.spare : tokens[operands + 1]);
    tokens[operands + 2] = TEMP | ((place.first | (place.second << 2) | (place.first * 0x50)) << 4);
    tokens[operands + 3] = temp;
    at = put(at, 0,
        {instruction(dxbc::OP_MUL, {place.Mask(), temp, CONSTANT | place.Pair(0), 0, VIEWPORT_DIMENSIONS, LITERAL, HALF}),
         instruction(dxbc::OP_ROUND_NI, {place.Mask(), temp, place.Own(), temp}),
         instruction(dxbc::OP_MAD, {place.Mask(), temp, place.Own(), temp, LITERAL, TWO, LITERAL, MINUS_ONE}),
         instruction(dxbc::OP_MIN, {place.Mask(), temp, place.Own(), temp, INPUT | place.Pair(0), 0}),
         instruction(dxbc::OP_MAX, {place.Mask(), temp, place.Own(), temp, LITERAL, ONE}),
         instruction(dxbc::OP_MUL, {place.Mask(), temp, place.Own(), temp, CONSTANT | place.Pair(2), 0, SCREEN_SIZE})});
    held = true;
  }
  if (!held) return {};
  // 598DB0CE declares the camera's constants up to g_screen_size only.
  for (size_t at = 2; at < tokens.size(); at += dxbc::Length(tokens, at)) {
    if ((tokens[at] & 0x7FF) == dxbc::OP_DCL_CONSTANT_BUFFER && tokens[at + 2] == 0) {
      tokens[at + 3] = std::max(tokens[at + 3], VIEWPORT_DIMENSIONS + 1);
    }
  }
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

// What the add-on's other water rows make of a battle water below 100% (addon.cpp): their copy is bound at the same draw, and this one
// takes its place. Empty: not as expected.
static std::vector<uint8_t> (*battle_water_rows)(std::span<const uint8_t> code, uint32_t hash) = nullptr;

struct Copy {
  std::vector<uint8_t> code;  // the game's as created, after every other patch
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11PixelShader> shader;  // null with a device: refused
};
static std::shared_mutex mutex;
static std::unordered_map<uint32_t, Copy> copies;  // by the game's hash, under mutex

inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t, const reshade::api::pipeline_subobject* subobjects) {
  for (const auto& identity : info->shader_details) {
    if (std::ranges::find(READS, identity.shader_hash, &BedRead::hash) == READS.end()) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[identity.subobject_index].data);
    if (desc == nullptr || desc->code == nullptr) continue;
    const auto* bytes = static_cast<const uint8_t*>(desc->code);
    const std::unique_lock lock(mutex);
    copies[identity.shader_hash] = {.code = std::vector<uint8_t>(bytes, bytes + desc->code_size)};
  }
}

// After water_effects' OnWaterDraw at the same draws: a battle water's constants are bound, and the game's shader is back last.
constexpr auto OnDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  native->RSGetViewports(&viewport_count, &viewport);
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  ComPtr<ID3D11Resource> target;
  if (target_view) target_view->GetResource(target.GetAddressOf());
  ComPtr<ID3D11Texture2D> target_texture;
  if (viewport_count != 1 || !target || FAILED(target.As(&target_texture))) return {};
  D3D11_TEXTURE2D_DESC target_desc = {};
  target_texture->GetDesc(&target_desc);
  const bool below_100 = viewport.Width + 0.5f < static_cast<float>(target_desc.Width) || viewport.Height + 0.5f < static_cast<float>(target_desc.Height);
  if (!below_100) return {};

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11PixelShader> ours;
  {
    const std::unique_lock lock(mutex);
    const auto entry = copies.find(command.matched_shader_hash);
    if (entry == copies.end()) return {};
    auto& [hash, copy] = *entry;
    if (copy.device != device) {
      copy.device = device;
      copy.shader.Reset();
      const auto& read = *std::ranges::find(READS, hash, &BedRead::hash);
      std::vector<uint8_t> code = Patch(copy.code, read);
      if (!code.empty() && read.form == Form::AROUND) code = battle_water_rows(code, hash);
      const bool made = !code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, copy.shader.GetAddressOf()));
      // Which one the game binds for the bed stands in no recording.
      ComPtr<ID3D11SamplerState> sampler;
      native->PSGetSamplers(read.sampler, 1, sampler.GetAddressOf());
      D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP};
      if (sampler) sampler->GetDesc(&sampler_desc);
      renodx::utils::log::i(std::format("[Warhammer III] Water below 100%: shader {:08X} {} The bed's sampler: filter 0x{:X}, address {} {} (1 wrap, 2 mirror, 3 clamp, 4 border, 5 mirror once).", hash,
                                        made ? "reads the bed as at 100%." : "not as expected, stays the game's.", static_cast<uint32_t>(sampler_desc.Filter), static_cast<uint32_t>(sampler_desc.AddressU),
                                        static_cast<uint32_t>(sampler_desc.AddressV)));
    }
    ours = copy.shader;
  }
  if (!ours) return {};
  // The reference PSGetShader gives is the finalize callback's to release.
  ID3D11PixelShader* bound = nullptr;
  native->PSGetShader(&bound, nullptr, nullptr);
  native->PSSetShader(ours.Get(), nullptr, 0);
  return {
      .post_data = bound,
      .finalize_callback = [](Context& post, const void* data) {
        auto* before = static_cast<ID3D11PixelShader*>(const_cast<void*>(data));
        reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native())->PSSetShader(before, nullptr, 0);
        if (before != nullptr) {
          before->Release();
        }
      },
  };
};

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(mutex);
  for (auto& [hash, copy] : copies) {
    if (copy.device.Get() == reinterpret_cast<ID3D11Device*>(device->get_native())) {
      copy = {.code = std::move(copy.code)};
    }
  }
}

inline void Install() {
  renodx::utils::pipeline::RegisterOnInitCallback(OnInitPipeline);
  for (const auto& read : READS) {
    renodx::utils::command_action::Register(OnDraw, {.shader_hash = read.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  renodx::utils::command_action::Unregister(OnDraw);
  renodx::utils::pipeline::UnregisterOnInitCallback(OnInitPipeline);
}

}  // namespace twwarhammer3::water_bend
