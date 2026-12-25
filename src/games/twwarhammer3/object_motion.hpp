/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Object motion the game leaves out. Every G-buffer draw can write its own motion into rt3 (R16G16_FLOAT) and set bit 4 of the flag byte
// in rt2.a, and then the fullscreen fill (ps D409F9B5) keeps it; a draw that doesn't gets the camera's motion only. These families move
// but take that path: capture flags, wind planes, tentacles, baked animation (their vertex shaders read time_in_sec and write a zero
// previous position), glowing, dissolving and iridescent weapons on moving rows (their vertex shader has the rows, their pixel shader
// doesn't use them), and unit banners (vs C0ED2883 with ps 1405BFB4, 2E4FECBA while marked, BFCCBB2A while fading: placed by
// rows and bones, no output for last frame's place; their instance record holds last frame's rows and pose, as every skinned unit's does).
// The draw itself writes it: the game's pixel shader with the game's own velocity lines added (dxbc.hpp AddVelocityTarget), and where
// needed the game's vertex shader with its position again as it was last frame (dxbc.hpp AddPreviousPosition; every other output keeps the
// game's bits). [NV: Donut gbuffer_vs.hlsl:101-114, gbuffer_ps.hlsl:86]
// And three whose own motion is wrong: a push behind the bones (a wave, a liquid's, a shake) that the game's previous position leaves out, so
// the whole push counts as movement, on a standing figure too. The same copy of the vertex shader gives it its push of last frame.
// The liquid in Isabella von Carstein's chalice has both gaps: no velocity in its pixel shaders, its wave left out of its last position.
// And all of the game's own motion, its velocity pixel shaders' and its fill's (the camera's, ps D409F9B5), is mirrored where the surface was
// behind last frame's camera: the same shaders with a test on last frame's w, 0 there (dxbc.hpp AddLastCameraTest) [NV: Donut
// motion_vectors.hlsli:31, motion_vectors_ps.hlsl:60; DLSS guide 3.6.1.1].
// Lava is drawn after the fill, into the depth the upscaler gets: it had the motion of the ground or the unit behind it. It is drawn once more
// where it is the front surface, for its own (OnLateSurface).
// With an upscaler the leaves are cut the same every frame, not by the noise the game means for its own TAA (LEAF_PIXEL_SHADERS).
//
// Not here: 63D8D532, DB3589E3, 033108E7, 3689A926, 22B5CCC7 (pushes too, but no model of the game's data uses them), A46C0E71
// (scrolling props), 310E6079, 8C6AE72B (sea elemental effects, pushed too: their pixel shaders write no velocity, no material names them),
// 51FAA6CA (waves by time, no last rows in its stream), all drawn in no trace; particles. Open, drawn and moving with nothing in
// their bytes for where they were: the capture flags' own rows (vs 444F1190: its rows in v6-8, no last rows; only its wave gets a last
// position above) and vs 03298FD5, which shares the unit banners' pixel shader 1405BFB4 (rows in its vertex stream, no last ones): it
// stays the game's.
// Log Details reads the flags' instance data for a few draws (OnInstanceLog), so a run can say what a fix may rest on.
#ifndef SRC_GAMES_TWWARHAMMER3_OBJECT_MOTION_HPP_
#define SRC_GAMES_TWWARHAMMER3_OBJECT_MOTION_HPP_

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <shared_mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../twattila/dxbc.hpp"
#include "../twattila/frame_history.hpp"
#include "../twattila/frame_trace.hpp"
#include "./velocity_pixel_shaders.hpp"

namespace twwarhammer3::object_motion {

// Lists: tools b5_lists.py, from the dump's bytes and shader families: read time_in_sec, not prev_time_in_sec, o1.xyz = 0, one ret.
// Vertex shaders that move by time, previous position zero.
constexpr std::array<uint32_t, 51> TIME_VS = {
    0x01B68DA4, 0x081589C0, 0x0A953B85, 0x108C5B42, 0x11B89E41, 0x1C2B44CB, 0x1C3500F0, 0x219075F3, 0x233A0281,
    0x287289CA, 0x28E3B705, 0x2F5EF5F6, 0x31FBADEA, 0x32BABBF9, 0x345D2032, 0x3544E0AB, 0x4245BDA2, 0x444F1190,
    0x4686D715, 0x48919A45, 0x49B47E14, 0x4C3AE8E5, 0x5454018D, 0x5BD30610, 0x606279B7, 0x7128C228, 0x715EB9B6,
    0x72CDA7A1, 0x7D09C93F, 0x912E2CC2, 0x931CB000, 0xAA3A246F, 0xB374DBE3, 0xB3C3528D, 0xB436F5A9, 0xBE5B1745,
    0xC0708722, 0xC0F92487, 0xC6627B3B, 0xC880AAFD, 0xD29F3ED5, 0xD6F8031E, 0xD7D6FF73, 0xE2D5FAE0, 0xE32F524D,
    0xE3C30D87, 0xE8144D38, 0xE97BFE5D, 0xEF76ABCC, 0xF8A50513, 0xFBD91940,
};

// Vertex shaders whose rows give a real previous position, in families with the game's own velocity PS.
constexpr std::array<uint32_t, 2> MOVING_VS = {
    0x2C45437C, 0x8EE34EC5,
};

// Vertex shaders with a push the game's previous position leaves out: the body of the High Elf sea elemental, the liquid of the Cauldron of
// Blood, the skulls of the Khorne ram; and their pixel shaders, which stay the game's: they write the velocity and the flag themselves.
constexpr std::array<uint32_t, 3> PUSHED_VS = {
    0x0EB3AF84, 0xBC3F3209, 0x42E93502,
};
constexpr std::array<uint32_t, 6> PUSHED_PS = {
    0x1B631922, 0x44E54CD9, 0x598B8E9C, 0x936B919E, 0xB57231CD, 0xCA603297,
};

// The liquid in Isabella von Carstein's chalice, on a character's moving rows: last frame's rows are in its vertex stream.
constexpr uint32_t CHALICE_VS = 0x006F8ED8;

// The unit banners, vertex and pixel shader both ours or neither: last frame's place goes from one to the other in a register of its own
// (dxbc.hpp LAST_PLACE_REGISTER), this frame's in v1. The game's names of the three: gbuffer, gbuffer_highlight (a marked unit),
// gbuffer_alpha_dither (a fading one). Its fourth, F368A426, is for MSAA: no upscaler runs with it.
constexpr uint32_t BANNER_VS = 0xC0ED2883;
constexpr std::array<uint32_t, 3> BANNER_PS = {0x1405BFB4, 0x2E4FECBA, 0xBFCCBB2A};

// Pixel shaders of those families with no velocity, `camera` at b0, the flag byte from literals; a marked (outlined) weapon's or prop's
// (7612C28E, A9F842D5, AE052520, C8C4A924, CCB437C0, FD3D7A89, with vs 8EE34EC5) compute it.
constexpr std::array<uint32_t, 94> GAP_PS = {
    0x0303BB6B, 0x039AE4C1, 0x042CCA6F, 0x062AC0DC, 0x068D34EB, 0x07936934, 0x08DA2D7B, 0x09B6A2F6, 0x0A3B8E6F,
    0x0BE7D0E2, 0x11E89FA7, 0x11FDCFFB, 0x1405BFB4, 0x19BE7FB4, 0x1B314D66, 0x1BA772E0, 0x1CA7B40C, 0x1D169293,
    0x1D8EDC36, 0x206D59E7, 0x2E4FECBA, 0x38337236, 0x3AC36B3B, 0x3B83A698, 0x3DE8DB53, 0x45EAD336, 0x46D18DFA,
    0x478CEF63, 0x4DED19ED, 0x5018CEC5, 0x53007DD7, 0x571D1C82, 0x5B231357, 0x5BB1738B, 0x5CB4B1C2, 0x5CEE8A04,
    0x6598516C, 0x68289A85, 0x6A5EEE23, 0x6F976263, 0x726296FB, 0x7612C28E, 0x7C0470C0, 0x80ECFFB5, 0x83716A64,
    0x91342F9F, 0x92263B2B, 0x9408D7B4, 0x989BED69, 0x99E7D053, 0x9D12EC29, 0xA134F111, 0xA5DC848E, 0xA646C789,
    0xA7CE2AFD, 0xA9F842D5, 0xAA193E6B, 0xAA7B03E2, 0xAC08B6C4, 0xAE052520, 0xB0553821, 0xB93E5F40, 0xBA8D1BBC,
    0xBFCCBB2A, 0xC314AC65, 0xC8C4A924, 0xC8DCA87A, 0xC8E424B4, 0xC998A3A2, 0xCC585855, 0xCCB437C0, 0xCD57DDEA,
    0xD0E465B6, 0xD1C33293, 0xD280A8EE, 0xD9BECACC, 0xDD7C5040, 0xDEABDB08, 0xDEBB617F, 0xDEF3510A, 0xDEFAC68C,
    0xE0A7FA3C, 0xE453EF19, 0xE5FFBEC1, 0xE7A95378, 0xE9C887F1, 0xEC600E7E, 0xF06F5009, 0xF17F3DF1, 0xF1ED86DF,
    0xF367EAB1, 0xF6C71666, 0xFBAE4D18, 0xFD3D7A89,
};

constexpr uint32_t MOTION_FILL_PS = 0xD409F9B5;

// The leaves' pixel shaders, the only ones of the game that read g_taa_is_enabled: under the game's TAA their edges are cut by another noise
// every frame, which an upscaler takes for detail that moves (dxbc.hpp SteadyCutOut). 33AE3C62, the G-buffer's, is a velocity shader too.
constexpr std::array<uint32_t, 4> LEAF_PIXEL_SHADERS = {0x33AE3C62, 0x2C1183C7, 0xD25194AE, 0x1D67A22B};
// What the game draws into its depth after the fill, by pixel shader (their vertex shaders draw other things too): lava, four kinds (the
// campaign map's river and the broken crust: in no trace). The sky dome too, too far for the difference to show.
constexpr std::array<uint32_t, 4> LATE_SURFACE_PS = {0x3769E51A, 0xFBDB9706, 0x37209652, 0xA8366561};
// OnInstanceLog's capture flags, by their pixel shader, the frames read and the draws read in a frame.
constexpr uint32_t FLAG_PS = 0x989BED69;
constexpr uint32_t INSTANCE_LOG_FRAMES = 6;
constexpr uint32_t INSTANCE_LOG_DRAWS = 4;
constexpr uint32_t INSTANCE_LOG_INSTANCES = 4;

using Microsoft::WRL::ComPtr;

// Our patched shader of a game's, made at its first draw. A moving VS and a pushed VS's PS have no code: they stay the game's.
struct Patched {
  std::vector<uint8_t> code;
  ComPtr<ID3D11DeviceChild> shader;
  bool banner = false;
  twattila::dxbc::PastPlacement placement = twattila::dxbc::PastPlacement::NONE;  // a vertex shader's: where last frame's rows are
  bool refused = false;
};

inline std::shared_mutex mutex;
inline std::unordered_map<uint64_t, Patched> vertex_shaders;
inline std::unordered_map<uint64_t, Patched> pixel_shaders;
// A game's pixel shader with our edits, made while the game loads; a null one: the game's own.
struct EditedPixelShader {
  ComPtr<ID3D11PixelShader> with_motion;     // Object Motion Vectors on: the test on last frame's w, and a leaf's steady cut
  ComPtr<ID3D11PixelShader> without_motion;  // off: a leaf's steady cut alone
};
// The game's velocity shaders, its fill and its leaves, by the game's own.
inline std::unordered_map<uint64_t, EditedPixelShader> edited_shaders;
inline bool (*upscaling)() = nullptr;
inline bool (*active)() = nullptr;  // upscaling, and Object Motion Vectors on
inline bool (*water_active)() = nullptr;
inline bool (*log_details)() = nullptr;
// OnInstanceLog: the frames read so far (the early return's test), and on the immediate context alone the last read draw's time and its
// frame's draws.
struct InstanceLog {
  std::atomic_uint32_t frames = 0;
  uint64_t tick = 0;
  uint32_t draws = 0;
};
inline InstanceLog instance_log;
inline std::atomic_bool fill_logged = false;
inline std::atomic_bool fill_refused = false;
inline std::atomic_bool test_logged = false;
inline std::atomic_bool leaf_logged = false;

struct Swapped {
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11PixelShader> edited;
  ComPtr<ID3D11RenderTargetView> fill_target;
  ComPtr<ID3D11DepthStencilView> fill_depth;
  ComPtr<ID3D11ShaderResourceView> fill_copy;
};
inline thread_local Swapped swapped;
// Lava's second draw, on the immediate context alone.
struct LateSurface {
  // The frame's fill: its target and its depth, let go at the present.
  ComPtr<ID3D11RenderTargetView> motion;
  ComPtr<ID3D11Resource> depth;
  // Made at its first draw on `device` (compared alone).
  ID3D11Device* device = nullptr;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11DepthStencilState> depth_equal;
  bool refused = false;
};
inline LateSurface late_surface;
inline std::span<const uint8_t> late_surface_code;  // motion_late_surface.ps_5_0.hlsl
inline std::atomic_bool late_surface_logged = false;
inline ComPtr<ID3D11Resource> depth_texture;
inline ComPtr<ID3D11ShaderResourceView> depth_view;

inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  if (info->device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& identity : info->shader_details) {
    const auto listed = [&](const auto& list) { return std::ranges::find(list, identity.shader_hash) != list.end(); };
    const bool own_motion = listed(VELOCITY_PIXEL_SHADERS) || identity.shader_hash == MOTION_FILL_PS;
    const bool leaf = listed(LEAF_PIXEL_SHADERS);
    if (own_motion || leaf) {
      // Made here, while the game loads: no draw waits for it.
      const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[identity.subobject_index].data);
      std::span<const uint8_t> code = {static_cast<const uint8_t*>(desc->code), desc->code_size};
      const auto make = [&](std::span<const uint8_t> edited, const char* missing) {
        ComPtr<ID3D11PixelShader> created;
        if (edited.empty() || FAILED(reinterpret_cast<ID3D11Device*>(info->device->get_native())->CreatePixelShader(edited.data(), edited.size(), nullptr, created.GetAddressOf()))) {
          renodx::utils::log::w(std::format("[Warhammer III] Object motion: ps {:08X} has no {} (it stays the game's).", identity.shader_hash, missing));
        }
        return created;
      };
      EditedPixelShader edited;
      std::vector<uint8_t> steady;
      if (leaf) {
        steady = twattila::dxbc::SteadyCutOut(code);
        edited.without_motion = make(steady, "steady cut-out");
        edited.with_motion = edited.without_motion;
        if (edited.without_motion) code = steady;
      }
      if (own_motion) {
        if (const auto tested = make(twattila::dxbc::AddLastCameraTest(code), "test on last frame's camera"); tested) edited.with_motion = tested;
      }
      if (edited.with_motion) {
        const std::unique_lock lock(mutex);
        edited_shaders.insert_or_assign(info->pipeline.handle, std::move(edited));
      }
    }
    const bool record = listed(PUSHED_VS) || identity.shader_hash == BANNER_VS;
    const bool stream = identity.shader_hash == CHALICE_VS;
    const bool past = listed(TIME_VS) || record || stream;
    const bool moving = listed(MOVING_VS);
    const bool gap = listed(GAP_PS);
    const bool velocity = listed(PUSHED_PS);
    if (!past && !moving && !gap && !velocity) continue;
    Patched entry = {.banner = identity.shader_hash == BANNER_VS || listed(BANNER_PS)};
    if (record) {
      entry.placement = twattila::dxbc::PastPlacement::INSTANCE_RECORD;
    } else if (stream) {
      entry.placement = twattila::dxbc::PastPlacement::INSTANCE_STREAM;
    }
    if (past || gap) {
      for (uint32_t subobject = 0; subobject < subobject_count; ++subobject) {
        const auto type = subobjects[subobject].type;
        if (type != reshade::api::pipeline_subobject_type::vertex_shader && type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
        const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[subobject].data);
        if (desc == nullptr || desc->code == nullptr) continue;
        const auto* bytes = static_cast<const uint8_t*>(desc->code);
        entry.code.assign(bytes, bytes + desc->code_size);
      }
      if (entry.code.empty()) continue;
    }
    const std::unique_lock lock(mutex);
    auto& shaders = (gap || velocity ? pixel_shaders : vertex_shaders);
    shaders.insert_or_assign(info->pipeline.handle, std::move(entry));
  }
}

inline void OnDestroyPipeline(const renodx::utils::pipeline::PipelineInfo& info) {
  const std::unique_lock lock(mutex);
  vertex_shaders.erase(info.pipeline.handle);
  pixel_shaders.erase(info.pipeline.handle);
  edited_shaders.erase(info.pipeline.handle);
}

// Keys only: the swap happens where rt3 is the velocity (water's pass has colour there, and these shaders may run in other passes).
inline bool VelocityBound(ID3D11DeviceContext* native) {
  std::array<ID3D11RenderTargetView*, 4> targets = {};
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  bool velocity = false;
  if (targets[3] != nullptr) {
    D3D11_RENDER_TARGET_VIEW_DESC desc = {};
    targets[3]->GetDesc(&desc);
    velocity = desc.Format == DXGI_FORMAT_R16G16_FLOAT;
  }
  for (auto* target : targets) {
    if (target != nullptr) target->Release();
  }
  return velocity;
}

constexpr auto OnPixelDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!active()) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || !VelocityBound(native)) return {};
  ComPtr<ID3D11VertexShader> game_vertex;
  native->VSGetShader(game_vertex.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11PixelShader> game_pixel;
  native->PSGetShader(game_pixel.GetAddressOf(), nullptr, nullptr);
  const auto vertex_key = reinterpret_cast<uint64_t>(game_vertex.Get());
  const auto pixel_key = reinterpret_cast<uint64_t>(game_pixel.Get());
  ComPtr<ID3D11DeviceChild> vertex_child;
  ComPtr<ID3D11DeviceChild> pixel_child;
  bool needs_vertex = false;
  bool needs_pixel = false;
  bool ready = false;
  {
    const std::shared_lock lock(mutex);
    const auto vertex = vertex_shaders.find(vertex_key);
    const auto pixel = pixel_shaders.find(pixel_key);
    // A static vertex shader's previous position is 0: no motion to give.
    if (vertex == vertex_shaders.end() || pixel == pixel_shaders.end()) return {};
    if (vertex->second.refused || pixel->second.refused || vertex->second.banner != pixel->second.banner) return {};
    needs_vertex = !vertex->second.code.empty();
    needs_pixel = !pixel->second.code.empty();
    if (!needs_vertex && !needs_pixel) return {};
    vertex_child = vertex->second.shader;
    pixel_child = pixel->second.shader;
    ready = (!needs_pixel || pixel_child) && (!needs_vertex || vertex_child);
  }
  if (!ready) {
    const std::unique_lock lock(mutex);
    const auto vertex = vertex_shaders.find(vertex_key);
    const auto pixel = pixel_shaders.find(pixel_key);
    if (vertex == vertex_shaders.end() || pixel == pixel_shaders.end()) return {};
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (needs_pixel && !pixel->second.shader && !pixel->second.refused) {
      const std::vector<uint8_t> code = (pixel->second.banner ? twattila::dxbc::AddVelocityTarget(pixel->second.code, twattila::dxbc::LAST_PLACE_REGISTER, 1)
                                                              : twattila::dxbc::AddVelocityTarget(pixel->second.code));
      ComPtr<ID3D11PixelShader> created;
      if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, created.GetAddressOf()))) {
        pixel->second.refused = true;
        renodx::utils::log::w("[Warhammer III] Object motion: a pixel shader wasn't patched (it stays the game's).");
      } else {
        pixel->second.shader = created;
        renodx::utils::log::i(std::format("[Warhammer III] Object motion: ps {:08X} writes its motion.", command.matched_shader_hash));
      }
    }
    if (needs_vertex && !vertex->second.shader && !vertex->second.refused) {
      const std::vector<uint8_t> code = twattila::dxbc::AddPreviousPosition(vertex->second.code, vertex->second.placement);
      ComPtr<ID3D11VertexShader> created;
      if (code.empty() || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, created.GetAddressOf()))) {
        vertex->second.refused = true;
        renodx::utils::log::w("[Warhammer III] Object motion: a vertex shader wasn't patched (its draws stay the game's).");
      } else {
        vertex->second.shader = created;
        renodx::utils::log::i(std::format("[Warhammer III] Object motion: a vertex shader's previous position, with ps {:08X}.", command.matched_shader_hash));
      }
    }
    if (vertex->second.refused || pixel->second.refused) return {};
    vertex_child = vertex->second.shader;
    pixel_child = pixel->second.shader;
  }
  if (needs_pixel) {
    ComPtr<ID3D11PixelShader> our_pixel;
    pixel_child.As(&our_pixel);
    if (!our_pixel) return {};
    swapped.pixel = game_pixel;
    native->PSSetShader(our_pixel.Get(), nullptr, 0);
  }
  if (needs_vertex) {
    ComPtr<ID3D11VertexShader> our_vertex;
    vertex_child.As(&our_vertex);
    if (our_vertex) {
      swapped.vertex = game_vertex;
      native->VSSetShader(our_vertex.Get(), nullptr, 0);
    }
  }
  return {.post_callback = [](Context& post, const void*) {
    auto* post_native = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&post_native);
    if (post_native == nullptr) return;
    if (swapped.pixel) {
      post_native->PSSetShader(swapped.pixel.Get(), nullptr, 0);
      swapped.pixel.Reset();
    }
    if (swapped.vertex) {
      post_native->VSSetShader(swapped.vertex.Get(), nullptr, 0);
      swapped.vertex.Reset();
    }
  }};
};

// The game's own motion with the test on last frame's w, and the leaves' steady cut. In every pass: where rt3 isn't the velocity, nothing of
// the shader's changes but what it writes there already, and a leaf's cut is the same in all of them.
constexpr auto OnEditedShader = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const bool motion = active();
  if (!motion && !upscaling()) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  ComPtr<ID3D11PixelShader> game_pixel;
  native->PSGetShader(game_pixel.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11PixelShader> edited;
  bool leaf = false;
  {
    const std::shared_lock lock(mutex);
    const auto found = edited_shaders.find(reinterpret_cast<uint64_t>(game_pixel.Get()));
    if (found == edited_shaders.end()) return {};
    edited = (motion ? found->second.with_motion : found->second.without_motion);
    leaf = found->second.without_motion != nullptr;
  }
  if (!edited) return {};
  swapped.edited = game_pixel;
  native->PSSetShader(edited.Get(), nullptr, 0);
  if (leaf && !leaf_logged.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::i("[Warhammer III] First run: leaves cut the same every frame.");
  }
  if (motion && !test_logged.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::i("[Warhammer III] First run: the game's own motion, none behind last frame's camera.");
  }
  // Also when a later callback skips the draw.
  return {.finalize_callback = [](Context& post, const void*) {
    auto* post_native = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&post_native);
    if (post_native != nullptr) post_native->PSSetShader(swapped.edited.Get(), nullptr, 0);
    swapped.edited.Reset();
  }};
};

// The fill's camera motion at the depth with water in it: t1 is a copy made before water (traces: water writes the bound depth), so the
// water's pixels moved as the riverbed under them. The fill tests no depth or stencil, so the depth can leave the target for its draw.
// The copy itself stays as it is: reflections read it.
constexpr auto OnMotionFill = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!water_active() || fill_refused.load(std::memory_order_relaxed)) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;
  native->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
  if (!target || !depth) return {};
  ComPtr<ID3D11Resource> resource;
  depth->GetResource(resource.GetAddressOf());
  if (resource != depth_texture) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {
        .Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
    };
    depth_view.Reset();
    if (FAILED(device->CreateShaderResourceView(resource.Get(), &desc, depth_view.GetAddressOf()))) {
      fill_refused = true;
      renodx::utils::log::w("[Warhammer III] Object motion: the depth has no shader view: water's motion stays the game's.");
      return {};
    }
    depth_texture = resource;
  }
  native->PSGetShaderResources(1, 1, swapped.fill_copy.ReleaseAndGetAddressOf());
  swapped.fill_target = target;
  swapped.fill_depth = depth;
  native->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
  native->PSSetShaderResources(1, 1, depth_view.GetAddressOf());
  if (!fill_logged.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::i("[Warhammer III] First run: motion fill at the depth with water.");
  }
  return {.post_callback = [](Context& post, const void*) {
    auto* post_native = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&post_native);
    if (post_native == nullptr) return;
    ID3D11ShaderResourceView* no_view = nullptr;
    post_native->PSSetShaderResources(1, 1, &no_view);
    post_native->OMSetRenderTargets(1, swapped.fill_target.GetAddressOf(), swapped.fill_depth.Get());
    post_native->PSSetShaderResources(1, 1, swapped.fill_copy.GetAddressOf());
    swapped.fill_target.Reset();
    swapped.fill_depth.Reset();
    swapped.fill_copy.Reset();
  }};
};

// The fill's target and depth, for what is drawn after it. Before OnMotionFill, which takes the depth out of the targets.
constexpr auto OnFillTarget = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!active()) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;
  native->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
  late_surface.motion.Reset();
  if (!target || !depth) return {};
  late_surface.motion = target;
  depth->GetResource(late_surface.depth.ReleaseAndGetAddressOf());
  return {};
};

// Lava, after its draw: the same draw again into the fill's target, at equal depth, so where it is the front surface [NV: Donut gbuffer_ps.hlsl:86
// writes the motion where the surface is drawn]. The game's vertex shader, camera, viewport and rasterizer state: the same depth to the bit.
constexpr auto OnLateSurface = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!active()) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !late_surface.motion || late_surface.refused) return {};
  ComPtr<ID3D11DepthStencilView> depth;
  native->OMGetRenderTargets(0, nullptr, depth.GetAddressOf());
  if (!depth) return {};
  ComPtr<ID3D11Resource> resource;
  depth->GetResource(resource.GetAddressOf());
  if (resource != late_surface.depth) return {};
  // The callback is made for every command type; only direct draws are registered.
  if constexpr (requires { command.arguments.first_instance; }) {
    return {.post_callback = [](Context& post, const void*) {
      auto* context = reinterpret_cast<ID3D11DeviceContext*>(post.cmd_list->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&context);
      if (context == nullptr) return;
      ComPtr<ID3D11Device> device;
      context->GetDevice(device.GetAddressOf());
      if (late_surface.device != device.Get()) {
        constexpr D3D11_DEPTH_STENCIL_DESC EQUAL = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
        if (FAILED(device->CreatePixelShader(late_surface_code.data(), late_surface_code.size(), nullptr, late_surface.pixel_shader.ReleaseAndGetAddressOf()))
            || FAILED(device->CreateDepthStencilState(&EQUAL, late_surface.depth_equal.ReleaseAndGetAddressOf()))) {
          late_surface.refused = true;
          renodx::utils::log::w("[Warhammer III] Object motion: lava's second draw could not be made: it keeps the motion of what is behind it.");
          return;
        }
        late_surface.device = device.Get();
      }
      std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
      ComPtr<ID3D11DepthStencilView> game_depth;
      context->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.front().GetAddressOf(), game_depth.GetAddressOf());
      ComPtr<ID3D11DepthStencilState> game_depth_state;
      UINT stencil_reference = 0;
      context->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &stencil_reference);
      ComPtr<ID3D11BlendState> game_blend;
      std::array<float, 4> blend_factor = {};
      UINT sample_mask = 0;
      context->OMGetBlendState(game_blend.GetAddressOf(), blend_factor.data(), &sample_mask);
      ComPtr<ID3D11PixelShader> game_pixel;
      context->PSGetShader(game_pixel.GetAddressOf(), nullptr, nullptr);

      context->OMSetRenderTargets(1, late_surface.motion.GetAddressOf(), game_depth.Get());
      context->OMSetDepthStencilState(late_surface.depth_equal.Get(), 0);
      context->OMSetBlendState(nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
      context->PSSetShader(late_surface.pixel_shader.Get(), nullptr, 0);
      twattila::frame_history::DrawAgain(context, post.arguments);

      context->PSSetShader(game_pixel.Get(), nullptr, 0);
      context->OMSetBlendState(game_blend.Get(), blend_factor.data(), sample_mask);
      context->OMSetDepthStencilState(game_depth_state.Get(), stencil_reference);
      context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.front().GetAddressOf(), game_depth.Get());
      if (!late_surface_logged.exchange(true, std::memory_order_relaxed)) {
        renodx::utils::log::i("[Warhammer III] First run: lava drawn again for its own motion.");
      }
    }};
  } else {
    return {};
  }
};

// Every present: no draw of the next frame may write into this one's motion.
inline void OnPresent() {
  late_surface.motion.Reset();
  late_surface.depth.Reset();
}

// Log Details: a few capture flags' instance data, as floats, read back (a wait each; INSTANCE_LOG_FRAMES frames of INSTANCE_LOG_DRAWS
// draws a session): each instance's 120 bytes of vb1 (rows in the first 48, v9 to v14 after them): do instances keep their order and place
// in the buffer from frame to frame, and which value names a flag?
constexpr auto OnInstanceLog = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  InstanceLog& log = instance_log;
  if (log.frames.load(std::memory_order_relaxed) > INSTANCE_LOG_FRAMES || !log_details()) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !VelocityBound(native)) return {};
  // A frame's draws come within a few milliseconds; the next frame's later.
  const uint64_t tick = GetTickCount64();
  if (tick > log.tick + 4) {
    log.draws = 0;
    if (log.frames.fetch_add(1, std::memory_order_relaxed) >= INSTANCE_LOG_FRAMES) return {};
  }
  log.tick = tick;
  if (log.draws++ >= INSTANCE_LOG_DRAWS) return {};
  // The callback is made for every command type; only direct draws are registered.
  UINT draw_instances = 1;
  UINT first_instance = 0;
  if constexpr (requires { command.arguments.instance_count; }) {
    draw_instances = std::max(command.arguments.instance_count, 1u);
    first_instance = command.arguments.first_instance;
  }
  const UINT instances = std::min(draw_instances, INSTANCE_LOG_INSTANCES);
  ComPtr<ID3D11Buffer> buffer;
  UINT stride = 0;
  UINT offset = 0;
  native->IAGetVertexBuffers(1, 1, buffer.GetAddressOf(), &stride, &offset);
  offset += first_instance * stride;
  if (!buffer || stride < 16 || stride > 256) return {};
  const auto values = twattila::frame_trace::ReadBuffer<float>(native, buffer.Get(), offset, instances * stride / 4);
  std::string text;
  for (size_t index = 0; index < values.size(); ++index) {
    if (index % (stride / 4) == 0) text += std::format(" | instance {}:", index / (stride / 4));
    text += std::format(" {:.4g}", values[index]);
  }
  renodx::utils::log::i(std::format("[Warhammer III] Object motion: capture flag (ps 989BED69) instance data at {} ms, frame {} draw {}, buffer {:016X} from byte {}, {} of {} instances, {} bytes each{}",
                                    tick % 1000000, log.frames.load(std::memory_order_relaxed), log.draws, reinterpret_cast<uint64_t>(buffer.Get()), offset, instances,
                                    draw_instances, stride, (values.empty() ? ": not read." : text)));
  return {};
};

inline void Install(bool (*is_upscaling)(), bool (*is_active)(), bool (*is_water_active)(), bool (*is_log_details)(), std::span<const uint8_t> late_surface_shader) {
  late_surface_code = late_surface_shader;
  upscaling = is_upscaling;
  active = is_active;
  water_active = is_water_active;
  log_details = is_log_details;
  renodx::utils::command_action::Register(OnInstanceLog, {.shader_hash = FLAG_PS, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  renodx::utils::pipeline::RegisterOnInitCallback(OnInitPipeline);
  renodx::utils::pipeline::RegisterOnDestroyCallback(OnDestroyPipeline);
  const auto register_draws = [](const auto& hashes) {
    for (const uint32_t& hash : hashes) {
      renodx::utils::command_action::Register(OnPixelDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
    }
  };
  register_draws(GAP_PS);
  register_draws(PUSHED_PS);
  renodx::utils::command_action::Register(OnFillTarget, {.shader_hash = MOTION_FILL_PS, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  for (const uint32_t& hash : LATE_SURFACE_PS) {
    renodx::utils::command_action::Register(OnLateSurface, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  renodx::utils::command_action::Register(OnMotionFill, {.shader_hash = MOTION_FILL_PS, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  // After OnPixelDraw: it finds a pushed shader's draw by the game's pixel shader.
  for (const uint32_t& hash : VELOCITY_PIXEL_SHADERS) {
    renodx::utils::command_action::Register(OnEditedShader, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t& hash : LEAF_PIXEL_SHADERS) {
    if (std::ranges::find(VELOCITY_PIXEL_SHADERS, hash) != VELOCITY_PIXEL_SHADERS.end()) continue;
    renodx::utils::command_action::Register(OnEditedShader, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  renodx::utils::command_action::Register(OnEditedShader, {.shader_hash = MOTION_FILL_PS, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
}

// Addon detach: the callbacks live in storage shared by the addons, which outlives this module.
inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnInitCallback(OnInitPipeline);
  renodx::utils::pipeline::UnregisterOnDestroyCallback(OnDestroyPipeline);
  renodx::utils::command_action::Unregister(OnPixelDraw);
  renodx::utils::command_action::Unregister(OnInstanceLog);
  renodx::utils::command_action::Unregister(OnFillTarget);
  renodx::utils::command_action::Unregister(OnLateSurface);
  renodx::utils::command_action::Unregister(OnMotionFill);
  renodx::utils::command_action::Unregister(OnEditedShader);
}

inline void OnDestroyDevice(reshade::api::device* device) {
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(mutex);
  for (auto* shaders : {&vertex_shaders, &pixel_shaders}) {
    for (auto& [handle, entry] : *shaders) entry.shader.Reset();
  }
  // Made while the game loads, never again at a draw: another device's end (the lost one's after a GPU reset) leaves them.
  std::erase_if(edited_shaders, [native](const auto& entry) {
    ComPtr<ID3D11Device> owner;
    entry.second.with_motion->GetDevice(owner.GetAddressOf());
    return owner.Get() == native;
  });
  depth_view.Reset();
  depth_texture.Reset();
  late_surface = {};
  swapped = {};
}

}  // namespace twwarhammer3::object_motion

#endif  // SRC_GAMES_TWWARHAMMER3_OBJECT_MOTION_HPP_
