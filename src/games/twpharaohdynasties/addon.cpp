/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#include <include/reshade_api_resource.hpp>
#define ImTextureID ImU64

#define RENODX_MODS_SWAPCHAIN_VERSION 2
#define DEBUG_LEVEL_0

#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../twattila/ao_pass.hpp"
#include "../twattila/contact_shadows_off.hpp"
#include "../twattila/d3d11_alone.hpp"
#include "../twattila/draw_dispatch.hpp"
#include "../twattila/light_bounce.hpp"
#include "../twattila/light_count.hpp"
#include "../twattila/device_loss.hpp"
#include "../twattila/lighting_settings.hpp"
#include "../twattila/rt_capture_imposter_gs.h"
#include "../twattila/rt_scene.hpp"
#include "../twattila/ao_readers.hpp"
#include "../twattila/anti_aliasing.hpp"
#include "../twattila/ao_filter.hpp"
#include "../twattila/engine_tests.hpp"
#include "../twattila/feature_settings.hpp"
#include "../twattila/graphics_page.hpp"
#include "../twattila/credits.hpp"
#include "../twattila/old_addon_files.hpp"
#include "../twattila/screen_space_shadows.hpp"
#include "../twattila/sky_clean.hpp"
#include "../twattila/particle_layer.hpp"
#include "../twattila/pass_timing.hpp"
#include "../twattila/smoke_map.hpp"
#include "../twattila/sun_replace_maps.hpp"
#include "../twattila/test_hooks.hpp"
#include "../twattila/ui_limit.hpp"
#include "../twattila/view_share.hpp"
#include "../twattila/water_effects.hpp"
#include "../twattila/water_reflections.hpp"
#include "./more_tests.h"
#include "../twrome2/engine_tweaks.hpp"
#include "./dead_units.hpp"
#include "./trace_reads.hpp"
#include "./shadow_map.hpp"
#include "../twwarhammer2/line_sweep_ao.hpp"
#include "../twwarhammer2/modded_auto_exposure.hpp"
#include "../twattila/psycho35_settings.hpp"
#include "../twattila/reshade_addons.hpp"
#include "../twtroy/menu_grey.hpp"
#include "../twtroy/rt_particle_lights_gs.h"
#include "./rt_cut_outs.hpp"
#include "./rt_outside_view_branch_uv_gs.h"
#include "./rt_outside_view_card_gs.h"
#include "./rt_outside_view_leaf_gs.h"
#include "./rt_outside_view_unit_uv_gs.h"
#include "./rt_outside_view_world_gs.h"
#include "../twwarhammer2/rt_outside_view_world_uv_gs.h"
#include "../twtroy/rt_outside_view_colour_world_uv_gs.h"
#include "./fog_strength.hpp"
#include "./vfx_brightness.hpp"
#include "./rt_particle_quads_gs.h"
#include "./shared.h"

constexpr char BUILD_DATE[] = __DATE__;
constexpr char BUILD_TIME[] = __TIME__;

namespace {

ShaderInjectData shader_injection;
float current_settings_mode = 0.f;


bool IsExtendedMode() {
  return shader_injection.hdr == 1.f;
}

bool IsPsychoMode() {
  return shader_injection.hdr == 2.f;
}

bool IsHDRMode() {
  return shader_injection.hdr >= 1.f;
}

bool IsPsychoV31Mode() {
  return shader_injection.hdr == 3.f;
}

// Output SDR: Peak, Paper White and UI are the display's white (shared.h OutputShaderInjection).
bool IsHdrOutput() {
  return shader_injection.swap_chain_encoding != 2.f;
}

bool IsPsychoV35Mode() {
  return shader_injection.hdr == 4.f;
}

// Hue Clip Emulation's default (test/tw_psychov35's hue report: closest to the game's SDR picture; part 5, the ACES fit).
constexpr float HUE_CLIP_DEFAULT = 80.f;

// PsychoV35's defaults that follow the game's response (shared.h): its ACES fit's shadows and its colour.
const std::vector<std::pair<std::string, float>> V35_GAME_RESPONSE = {
    {"v35_contrast", PHARAOH_V35_CONTRAST},
    {"v35_shadows", PHARAOH_V35_SHADOWS},
    {"v35_saturation", PHARAOH_V35_SATURATION},
    {"v35_highlight_contrast", PHARAOH_V35_HIGHLIGHT_CONTRAST},
};

bool IsModdedAutoExposureEnabled() {
  return shader_injection.auto_exposure_highlight_protection == 1.f && IsHDRMode();
}

float auto_exposure_meter_fix = 1.f;  // Exposure Meter Fix: 1 autoexposure00_meter_fix in BAF987B3's place

void ApplyResetPreset() {
  // Reset only controls that are currently active in this addon.
  // Peak / Paper White / UI brightness, Settings Mode, and output settings
  // are intentionally preserved.
  renodx::utils::settings::UpdateSettings({
      {"tonemapper", 1.f},
      {"gamma_correction", 1.f},
      {"video_autohdr", 0.f},
      {"video_dithering", 1.f},

      // PsychoV30
      {"exposure", 1.f},
      {"highlights", 1.f},
      {"shadows", 1.f},
      {"contrast", 1.f},
      {"purity_scale", 1.f},
      {"cone_response_exponent", 1.f},
      {"hue_shift", 1.f},
      // {"current_adaptive_state_bt709", 0.18f},
      // {"current_background_state_bt709", 0.18f},

      // HDR Extended / user grading
      {"exposure_tpm", 1.f},
      {"highlights_tpm", 1.f},
      {"shadows_tpm", 1.f},
      {"contrast_tpm", 1.f},
      {"saturation_tpm", 1.f},
      {"highlight_expansion", 1.f},

      // Active extra controls
      {"bloom", 1.f},
      {"lensflare", 1.f},
      {"godrays", 1.f},
      {"vignette", 1.f},
      {"dof", 1.f},
      {"fog_strength", 1.f},
      {"sky_smooth", 0.f},
      {"sky_smooth_strength", 1.f},
      {"distortion", 1.f},
      {"chromaticaberration", 1.f},
      {"sharpening", 0.f},
      {"some_indicators", 1.f},
      {"v31_exposure", 1.f},
      {"v31_highlights", 1.f},
      {"v31_shadows", 1.f},
      {"v31_contrast", 1.f},
      {"v31_highlight_contrast", 1.f},
      {"v31_shadow_contrast", 1.f},
      {"v31_flare", 0.f},
      {"v31_saturation", 1.f},
      {"v31_dechroma", 0.f},
      {"v31_highlight_saturation", 1.f},
      {"v31_roll_off", 1.f},
      {"v31_gamut_compression", 1.f},
      {"v31_gamut_compression_mode", 1.f},
      {"v31_highlight_hue_shift", 0.06f},
      {"v31_highlight_saturation_shift", 0.f},

      // Active experimental controls
      {"auto_exposure_highlight_protection", 0.f},
      {"auto_exposure_highlight_headroom_stops", 2.f},
      {"auto_exposure_meter_fix", 1.f},
      {"vfx_fire_brightness", 1.f},
      {"vfx_base_brightness", 1.f},
      {"sky_deband", 0.f},
      {"sdr_dither", 1.f},
      {"filmgrain", 1.f},
  });
  renodx::utils::settings::UpdateSettings(twattila::psycho35::Defaults(HUE_CLIP_DEFAULT));
  renodx::utils::settings::UpdateSettings(V35_GAME_RESPONSE);
}

// SDR: the game's own tonemapper and look, every other control at its default; video AutoHDR is already off in Reset.
void ApplySdrPreset() {
  ApplyResetPreset();
  renodx::utils::settings::UpdateSettings({{"tonemapper", 0.f}});
}

// ATN 2026-11-12: every recommended preset in PsychoV35 (its sliders at their defaults), Video AutoHDR 0.20; what else Reset
// writes stays at it.
void ApplyRecommended(float fire_brightness, float particle_brightness) {
  ApplyResetPreset();
  renodx::utils::settings::UpdateSettings({
      {"tonemapper", 4.f},
      {"video_autohdr", 0.2f},
      {"hue_shift", 2.f},
      {"vfx_fire_brightness", fire_brightness},
      {"vfx_base_brightness", particle_brightness},
  });
}

// Frame copy for sharpening / CA ///////////////////////////////////////////////////////
// The game copies the frame into an 8-bit texture (dropped in HDR -> black scene).
// Instead: copy the bound RT into our own texture, bind it at t0 for that draw only.
namespace frame_copy {

struct Data {
  reshade::api::device* device = nullptr;
  reshade::api::resource texture = {0u};
  reshade::api::resource_view srv = {0u};
  reshade::api::resource_desc desc = {};
};

Data data;
std::shared_mutex mutex;
thread_local ID3D11ShaderResourceView* game_srv = nullptr;
thread_local bool swapped = false;

// Caller holds the mutex.
void Destroy() {
  if (data.device != nullptr) {
    if (data.srv.handle != 0u) data.device->destroy_resource_view(data.srv);
    if (data.texture.handle != 0u) data.device->destroy_resource(data.texture);
  }
  data = {};
}

// Copies the frame into our texture ((re)created to match it). Returns its SRV.
reshade::api::resource_view CopyFrame(reshade::api::command_list* cmd_list, reshade::api::resource frame) {
  auto* device = cmd_list->get_device();
  const auto frame_desc = device->get_resource_desc(frame);
  if (frame_desc.type != reshade::api::resource_type::texture_2d || frame_desc.texture.samples != 1) return {0u};

  const std::unique_lock lock(mutex);
  if (data.device != device
      || data.desc.texture.width != frame_desc.texture.width
      || data.desc.texture.height != frame_desc.texture.height
      || data.desc.texture.depth_or_layers != frame_desc.texture.depth_or_layers
      || data.desc.texture.levels != frame_desc.texture.levels
      || data.desc.texture.format != frame_desc.texture.format) {
    Destroy();
    data.device = device;
    data.desc = reshade::api::resource_desc(
        frame_desc.texture.width,
        frame_desc.texture.height,
        frame_desc.texture.depth_or_layers,
        frame_desc.texture.levels,
        frame_desc.texture.format,
        1,
        reshade::api::memory_heap::gpu_only,
        reshade::api::resource_usage::shader_resource | reshade::api::resource_usage::copy_dest);
    if (!device->create_resource(data.desc, nullptr, reshade::api::resource_usage::shader_resource, &data.texture)) {
      renodx::utils::log::e("[Total War] Sharpening and Chromatic Aberration: the frame's copy could not be created, the game's draws.");
      data.texture = {0u};
      return {0u};
    }
    const reshade::api::resource_view_desc view_desc(reshade::api::format_to_default_typed(frame_desc.texture.format));
    if (!device->create_resource_view(data.texture, reshade::api::resource_usage::shader_resource, view_desc, &data.srv)) {
      renodx::utils::log::e("[Total War] Sharpening and Chromatic Aberration: the frame copy's view could not be created, the game's draws.");
      data.srv = {0u};
      return {0u};
    }
  }
  if (data.srv.handle == 0u) return {0u};

  cmd_list->copy_resource(frame, data.texture);
  return data.srv;
}

bool OnDraw(reshade::api::command_list* cmd_list) {
  swapped = false;
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return true;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());

  // The frame as bound right now (back buffer, or RenoDX's 16-bit clone of it).
  ID3D11RenderTargetView* rtv = nullptr;
  context->OMGetRenderTargets(1, &rtv, nullptr);
  if (rtv == nullptr) return true;
  ID3D11Resource* frame = nullptr;
  rtv->GetResource(&frame);
  rtv->Release();
  if (frame == nullptr) return true;

  const auto srv = CopyFrame(cmd_list, {reinterpret_cast<uintptr_t>(frame)});
  frame->Release();
  if (srv.handle == 0u) return true;

  // Swap t0 to our copy for this draw.
  context->PSGetShaderResources(0, 1, &game_srv);
  auto* copy_srv = reinterpret_cast<ID3D11ShaderResourceView*>(srv.handle);
  context->PSSetShaderResources(0, 1, &copy_srv);
  swapped = true;
  return true;
}

// Puts the game's t0 back.
void OnDrawn(reshade::api::command_list* cmd_list) {
  if (!swapped) return;
  swapped = false;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  context->PSSetShaderResources(0, 1, &game_srv);
  if (game_srv != nullptr) {
    game_srv->Release();
    game_srv = nullptr;
  }
}

// nullptr: the addon's end (DetachAddon).
void OnDestroyDevice(reshade::api::device* device) {
  const std::unique_lock lock(mutex);
  if (device == nullptr || data.device == device) Destroy();
}

}  // namespace frame_copy

// The tone mapper's constants (t00 976C1C74's b1: brightness, burn, adaptation, average luminance, the crossfade; 32 bytes in
// 23 of 23 traces), for the shaders after it that make its display value again (display_mask.hlsli, b11).
namespace tone_mapping_constants {

constexpr UINT GAME_SLOT = 1;
constexpr UINT SLOT = 11;  // free in the six
constexpr uint32_t SIZE = 32;
constexpr std::array<uint32_t, 6> READERS = {0x769869A4, 0xDC7D89CD, 0x60683951, 0x504E6093, 0x65E7201C, 0x961DAF27};

struct Data {
  std::shared_mutex mutex;
  reshade::api::device* device = nullptr;
  reshade::api::resource buffer = {0u};
  bool logged_size = false;
  bool logged_copy = false;
};

Data data;
thread_local ID3D11Buffer* game_buffer = nullptr;

// Caller holds the mutex.
void Destroy() {
  if (data.buffer.handle != 0u) data.device->destroy_resource(data.buffer);
  data.buffer = {0u};
  data.device = nullptr;
}

// t00's draw: its constants into our buffer.
void Keep(reshade::api::command_list* cmd_list) {
  auto* device = cmd_list->get_device();
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  ID3D11Buffer* source = nullptr;
  reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native())->PSGetConstantBuffers(GAME_SLOT, 1, &source);
  if (source == nullptr) return;
  {
    const std::unique_lock lock(data.mutex);
    if (data.device != device) {
      Destroy();
      data.device = device;
      // Until the first copy: the traced burn.
      std::array<float, 8> traced = {1.f, 0.2f, 1.f, 0.5f};
      const reshade::api::subresource_data initial = {.data = traced.data(), .row_pitch = SIZE, .slice_pitch = SIZE};
      if (!device->create_resource(
              reshade::api::resource_desc(SIZE, reshade::api::memory_heap::gpu_only,
                                          reshade::api::resource_usage::constant_buffer | reshade::api::resource_usage::copy_dest),
              &initial, reshade::api::resource_usage::constant_buffer, &data.buffer)) {
        data.buffer = {0u};
        renodx::utils::log::e("[Total War] God rays and glow: no copy of the tone mapper's constants (their mask reads burn 0).");
      }
    }
    D3D11_BUFFER_DESC desc = {};
    source->GetDesc(&desc);
    if (desc.ByteWidth != SIZE) {
      if (!data.logged_size) {
        data.logged_size = true;
        renodx::utils::log::e("[Total War] God rays and glow: the tone mapper's constants are ", desc.ByteWidth, " bytes, not 32: not copied.");
      }
    } else if (data.buffer.handle != 0u) {
      cmd_list->copy_resource({reinterpret_cast<uintptr_t>(source)}, data.buffer);
      if (!data.logged_copy) {
        data.logged_copy = true;
        renodx::utils::log::i("[Total War] God rays and glow: the tone mapper's constants kept.");
      }
    }
  }
  source->Release();
}

// A reader's draw: ours at b11 for it, what was there back after it.
void Bind(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  const std::shared_lock lock(data.mutex);
  auto* buffer = reinterpret_cast<ID3D11Buffer*>(data.device == cmd_list->get_device() ? data.buffer.handle : 0u);
  context->PSGetConstantBuffers(SLOT, 1, &game_buffer);
  context->PSSetConstantBuffers(SLOT, 1, &buffer);
}

void Restore(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native())->PSSetConstantBuffers(SLOT, 1, &game_buffer);
  if (game_buffer != nullptr) game_buffer->Release();
  game_buffer = nullptr;
}

void OnDestroyDevice(reshade::api::device* device) {
  const std::unique_lock lock(data.mutex);
  if (data.device == device) Destroy();
}

}  // namespace tone_mapping_constants

#define FrameCopyShader(value)              \
  {                                         \
      value,                                \
      {                                     \
          .crc32 = value,                   \
          .code = __##value,                \
          .on_draw = &frame_copy::OnDraw,   \
          .on_drawn = &frame_copy::OnDrawn, \
      },                                    \
  }

// Moves the bound render targets to their 16-bit clones (hot swap): what is drawn there and read by the next passes keeps its light.
bool ActivateRenderTargetClones(reshade::api::command_list* cmd_list) {
  const auto rtvs = renodx::utils::swapchain::GetRenderTargets(cmd_list);
  bool changed = false;
  for (const auto& rtv : rtvs) {
    changed = renodx::mods::swapchain::ActivateCloneHotSwap(cmd_list->get_device(), rtv) || changed;
  }
  if (changed) {
    renodx::mods::swapchain::FlushDescriptors(cmd_list);
    renodx::mods::swapchain::RewriteRenderTargets(cmd_list, rtvs.size(), rtvs.data(), {0});
  }
  return true;
}

#define UpgradeRTVReplaceShader(value)                                                                \
  {                                                                                                   \
      value,                                                                                          \
      {                                                                                               \
          .crc32 = value,                                                                             \
          .code = __##value,                                                                          \
          .on_draw = &ActivateRenderTargetClones,                                                     \
          .on_drawn = [](auto* cmd_list) {                                                            \
            twattila::screen_space_shadows::OnTonemapDrawn(cmd_list);                                 \
            twattila::anti_aliasing::OnTonemapDrawn(cmd_list);                                        \
            twattila::rt_scene::OnTonemapDrawn(cmd_list); },                                          \
      },                                                                                              \
  }

// The fog's in-scattering (battlefog inscattering_transmittance, shadows_hardware_gather_5_0; the only fog light shader in the
// data run's battle, siege and SSAO-off traces, a quarter of the render) marches the sun's shadow maps (the atlas t2, the kept
// baked map t0): Fog Shadows' (OnFogShadowsDraw). Then the same pass at the other shadow settings (in no trace): fetch4, pcf
// and software; baked shadows only and none; gather 4.1. Against the game's bytes: test/tw_pharaoh part 11.
constexpr std::array<uint32_t, 4> FOG_SHADERS = {0x598C59F3, 0x3041D79C, 0x14F6BAC1, 0xE2BCC579};
// Fog & Sky Smoothing: the legacy fog (dx11_battlefog main, dx11_legacybattlefog main_ms; in no trace), the only fog passes that read
// the sky cube (shaders/legacyfog00 / 01, OnSkySmoothDraw).
constexpr std::array<uint32_t, 2> SKY_SMOOTH_SHADERS = {0xD9F9A6C9, 0x51EC7FE0};

renodx::mods::shader::CustomShaders custom_shaders;
renodx::utils::settings::Settings settings;

// GT-VBAO this frame: its setting, not under the rays' AO or the paths' (as Attila's rt_ambient_alone): the rays' AO stands
// in place of the game's in the sun's t_ssao (rt_ambient_combine's in-place path), and under the paths the game's SSAO is
// left out (BuildRuntimeData), as when the page turned GT-VBAO off with them.
bool bitmask_ao = false;

void BuildRuntimeData() {
  custom_shaders = {
      FrameCopyShader(0x6F09FC39), //chromatic aberration (reads our 16-bit frame copy)
      FrameCopyShader(0x19045C91), //sharpening (reads our 16-bit frame copy)
      UpgradeRTVReplaceShader(0x976C1C74), //t00
      UpgradeRTVReplaceShader(0x769869A4), //t01
      UpgradeRTVReplaceShader(0xDC7D89CD), //t02
      UpgradeRTVReplaceShader(0x60683951), //t03
      UpgradeRTVReplaceShader(0x504E6093), //t04
      UpgradeRTVReplaceShader(0xBB00FA18), //t05-t08: depth of field on
      UpgradeRTVReplaceShader(0x436A0FBA),
      UpgradeRTVReplaceShader(0xDBB55D7B),
      UpgradeRTVReplaceShader(0xAD62FB1E),
      UpgradeRTVReplaceShader(0x7137A4E2), //photo01-04: photo mode
      UpgradeRTVReplaceShader(0x63E7B6D1),
      UpgradeRTVReplaceShader(0x9F49A50F),
      UpgradeRTVReplaceShader(0xBD868B0A),
      UpgradeRTVReplaceShader(0xA6756C1F), //FXAA
      __ALL_CUSTOM_SHADERS,
  };
  // The grey picture behind an open menu (fade fs_grey, the game's code): the finished frame goes through a 10-bit picture and back.
  custom_shaders[0x8CA9434B] = {
      .crc32 = 0x8CA9434B,
      .on_inject = [](auto*) { return false; },
      .on_draw = &ActivateRenderTargetClones,
      .on_drawn = &twtroy::menu_grey::OnDrawn,
  };
  // The god rays' and the glow's mask (display_mask.hlsli): the tone mapper's constants kept at its draw, bound at theirs.
  custom_shaders.at(0x976C1C74).on_draw = [replace = custom_shaders.at(0x976C1C74).on_draw](auto* cmd_list) {
    tone_mapping_constants::Keep(cmd_list);
    return replace(cmd_list);
  };
  for (const uint32_t hash : tone_mapping_constants::READERS) {
    auto& reader = custom_shaders.at(hash);
    reader.on_draw = [on_draw = reader.on_draw](auto* cmd_list) {
      if (on_draw && !on_draw(cmd_list)) return false;
      tone_mapping_constants::Bind(cmd_list);
      return true;
    };
    reader.on_drawn = [on_drawn = reader.on_drawn](auto* cmd_list) {
      tone_mapping_constants::Restore(cmd_list);
      if (on_drawn) {
        on_drawn(cmd_list);
      }
    };
  }
  // The fog's in-scattering stays the game's: our copy is bound only for Fog Shadows' draws (OnFogShadowsDraw).
  for (const uint32_t hash : FOG_SHADERS) custom_shaders.erase(hash);
  // The legacy fog: ours only with Fog & Sky Smoothing on (OnSkySmoothDraw).
  for (const uint32_t hash : SKY_SMOOTH_SHADERS) custom_shaders.erase(hash);
  // So does the water's reflection apply: ours only where the rays left from the water or below 100%
  // (twattila/water_reflections.hpp OnWaterApplyDraw).
  custom_shaders.erase(0xDE4F92CD);
  // Ambient Occlusion: Visibility Bitmask in place of the AO's horizontal blur: the addon's own shader
  // (ao_bitmask_blur, twwarhammer2/line_sweep_ao.hpp) with the blur's bindings; the blur's replacement stays the game's
  // code (Game's costs what it did). The collect always runs: where no blur runs (Warhammer II at some settings), the
  // game's AO stays, never an unwritten one. While ours stands in for the game's AO (the rays' AO or Path-Traced
  // Ambient) the blur's output is cleared open instead (twattila/ao_readers.hpp ClearInsteadOfLineSweepBlur): in-game
  // SSAO 1 and 2 no longer multiply into the paths, as SSAO 2's chain below.
  custom_shaders[0x6CF96BAF].on_draw = [](auto* cmd_list) {
    if (twattila::ao_readers::ClearInsteadOfLineSweepBlur(cmd_list)) return false;
    if (!bitmask_ao) return true;
    return !tw::line_sweep_ao::DispatchInstead(cmd_list, __ao_bitmask_blur, &shader_injection, sizeof(shader_injection),
                                               false, __ao_upsample_blur, shader_injection.ssao_resolution != 0.f);
  };
  // The game's SSAO 2 (the HBAO at in-game SSAO 3) has no reader in the data run's 5 traces but the sun draws' t12 (phase 2's
  // census by handle) and the building pools (AO_READERS, trace_12). So while ours stands in for it (the rays' AO, which the
  // sun draws and the pools read, or Path-Traced Ambient) the chain doesn't run, the generate's target cleared to open in its
  // place (twattila/ao_readers.hpp, Troy's way). Otherwise: the game's draws.
  custom_shaders[0xB320992B] = {.crc32 = 0xB320992B, .on_inject = [](auto*) { return false; }, .on_draw = [](auto*) { return !twattila::ao_skip::GameSsaoOut(); }};
  custom_shaders[0xD42C3523].on_draw = [](auto* cmd_list) { return !twattila::ao_readers::ClearInsteadOfGenerate(cmd_list); };
  custom_shaders[0x7F637259].on_draw = [](auto*) { return !twattila::ao_skip::GameSsaoOut(); };
  custom_shaders[0xBFD285BD].on_draw = [](auto*) { return !twattila::ao_skip::GameSsaoOut(); };
  // The luma statistics: ours (Modded Auto Exposure, HDR only: its row is greyed out in SDR; the fix caps only in HDR)
  // or autoexposure00_meter_fix in its place only with a row on; off, the game's own bytes (R-642). No `.code`: mods::shader
  // builds no replacement of its own, so without a shader from LumaStatsPipeline the game's bytes run.
  static constexpr auto luma_stats_code = [] {
    return tw::modded_auto_exposure::LumaStatsCode(shader_injection.auto_exposure_highlight_protection > 0.f && IsHDRMode(),
                                                   auto_exposure_meter_fix > 0.500137f, __0xBAF987B3, __autoexposure00_meter_fix);
  };
  custom_shaders[0xBAF987B3].code = {};
  custom_shaders[0xBAF987B3].on_replace = [](auto*) { return !luma_stats_code().empty(); };
  custom_shaders[0xBAF987B3].get_replacement_pipeline = [](auto* cmd_list) {
    return tw::modded_auto_exposure::LumaStatsPipeline(cmd_list, luma_stats_code(), __autoexposure00_meter_fix);
  };

  // Settings ////////////////////////////////////////////////////////////////////////////////////////////////////////////////
  // PsychoV31 sliders: 0 - max, 1 = its own.
  auto v31_slider = [](const std::string& key, float* binding, const std::string& label, const std::string& tooltip,
                       float max = 2.f, float default_value = 1.f) {
    return new renodx::utils::settings::Setting{
        .key = key,
        .binding = binding,
        .default_value = default_value,
        .label = label,
        .section = "PsychoV31",
        .tooltip = tooltip,
        .max = max,
        .format = "%.2f",
        .is_enabled = IsPsychoV31Mode,
        .is_visible = IsPsychoV31Mode,
    };
  };

  settings = {
    new renodx::utils::settings::Setting{
        .key = "SettingsMode",
        .binding = &current_settings_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .can_reset = false,
        .label = "Settings Mode",
        .labels = {"HDR & Effects", "Graphics 1 of 2", "Graphics 2 of 2"},
        .is_global = true,
    },
    twattila::graphics_page::Note(twattila::graphics_page::FULL_DOWNLOAD_NOTE, "General", twattila::graphics_page::WARNING_TINT,
                                  [] { return !twattila::dlaa_bridge::HelperInstalled(); }),
    // Gamma Correction //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BULLET,
    //     .label = "Correct Windows' washed out gamma decode.",
    //     .section = "Gamma Correction",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "gamma_correction",
    //     .binding = &shader_injection.gamma_correction,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "Enable Correction",
    //     .section = "Gamma Correction",
    //     .tooltip = "Emulate Gamma 2.2 EOTF.\n(Attached to Scene Paper White.)",
    // },
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "(Google Slides) Further Explanation & Test",
    //     .section = "Gamma Correction",
    //     .group = "button-line-1",
    //     .on_change = []() {
    //       renodx::utils::platform::LaunchURL("https://docs.google.com/presentation/d/e/2PACX-1vSXeLHlbm6repcS7fels1-SXYGRmzziRrnuJ8nDO8J5rsWV3dT1-nVyCKp0Tj_stwx-9qlCI-N6rYIT/pub?start=false&loop=false&slide=id.g3e007eafba8_0_0");
    //     },
    // },
    // Peak //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "peak_test",
    //     .binding = &shader_injection.peak_test,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 0.f,
    //     .label = "Calibration",
    //     .section = "Peak",
    //     .tooltip = "3 rectangles within a large one.\n\n- Left: Not Visible.\n- Middle: Barely Visible.\n- Right: Easily Visible.\n\n(Ofc, you can always set lower to personal pref.)",
    // },
    
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "Use these in-game settings: Gamma 22 and Brightness 10.",
        .section = "General",
        .tint = 0xFFD23C,
    },
    new renodx::utils::settings::Setting{
        .key = "peak_white_nits",
        .binding = &shader_injection.peak_white_nits,
        .default_value = 400.f,
        .can_reset = false,
        .label = "Peak",
        .section = "General",
        .tooltip = "Maximum brightness output in nits.",
        .min = 100.f,
        .max = 10000.f,
        .is_enabled = IsHdrOutput,
        // .is_enabled = IsHDRMode,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    // new renodx::utils::settings::Setting{
    //     .key = "whiteclip",
    //     .binding = &shader_injection.whiteclip,
    //     .default_value = 1.f,
    //     .label = "Clip",
    //     .section = "Peak",
    //     .tooltip = "Raise to increase clipping in highlights.",
    //     .min = 0.1f,
    //     .max = 2.f,
    //     .format = "%.2f",
    // },
    // Paper White //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "diffuse_white_nits",
        .binding = &shader_injection.diffuse_white_nits,
        .default_value = 203.f,
        .label = "Paper White",
        .section = "General",
        .tooltip = "Brightness of the scene/game.",
        .min = 1.f,
        .max = 500.f,
        .is_enabled = IsHdrOutput,
        // .is_enabled = IsHDRMode,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "graphics_white_nits",
        .binding = &shader_injection.graphics_white_nits,
        .default_value = 203.f,
        .label = "UI",
        .section = "General",
        .tooltip = "Brightness of UI and HUD in nits.",
        .min = 1.f,
        .max = 500.f,
        .is_enabled = IsHdrOutput,
        // .is_enabled = IsHDRMode,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "tonemapper",
        .binding = &shader_injection.hdr,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Rendering Mode",
        .section = "General",
        .tooltip = "SDR uses original SDR tonemapper.\nExtended unclips and extends the native ACES tonemapper.\n"
                   "HDR (PsychoV30) enables the HDR pipeline and uses PsychoV30 as tonemapper.\n"
                   "HDR (PsychoV31): PsychoV31 as tonemapper, more grading sliders.\n"
                   "HDR (PsychoV35): Musa's PsychoV35 as tonemapper, with Hue Clip Emulation (the Recommended presets).",
        .labels = {"SDR", "HDR (Extended)", "HDR (PsychoV30)", "HDR (PsychoV31)", "HDR (PsychoV35)"},
    },
    new renodx::utils::settings::Setting{
        .key = "gamma_correction",
        .binding = &shader_injection.gamma_correction,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Gamma Correction",
        .section = "General",
        .tooltip = "The game's gamma 2.0 picture as a gamma 2.2 display shows it (deeper shadows), in every Rendering Mode.\n"
                   "Off: gamma 2.0; Rendering Mode SDR keeps the in-game Gamma.",
        .labels = {"Off (In-game Gamma value)", "On (Gamma 2.2)"},
    },

    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::TEXT,
    //     .label =
    //         "IMPORTANT: Disable Chromatic Aberration in the game's graphics settings.\n"
    //         "Both effects can make the game scene render black.",
    //     .section = "Important",
    // },
    
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Reset",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "Resets active image controls to their defaults.\n"
                   "Peak, Paper White, UI brightness, Settings Mode, and output settings are preserved.",
        .on_change = []() {
          ApplyResetPreset();
          // The size particles are drawn at is a graphics choice: SDR and preset Off, which run ApplyResetPreset, leave it.
          renodx::utils::settings::UpdateSettings({{"VfxHalfResolution", 0.f}, {"VfxFullResolutionEdges", 1.f}, {"VfxParticleSmoothing", 0.f}});
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended (no VFX boost)",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "HDR (PsychoV35) and Video AutoHDR 0.20, the rest at its default.\nPeak, Paper White, UI brightness, Settings Mode and output settings are kept.",
        .on_change = []() {
          ApplyRecommended(1.f, 1.f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended (VFX boost for 1000nits)",
        .section = "Presets",
        .group = "preset-line-2",
        .tooltip = "As Recommended, with brighter fire and effects for ~1000 nit displays.\nPeak, Paper White, UI brightness, Settings Mode and output settings are kept.",
        .on_change = []() {
          ApplyRecommended(4.f, 2.4f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended (VFX boost for 2500nits)",
        .section = "Presets",
        .group = "preset-line-2",
        .tooltip = "As Recommended, with brighter fire and effects for ~2500 nit displays.\nPeak, Paper White, UI brightness, Settings Mode and output settings are kept.",
        .on_change = []() {
          ApplyRecommended(6.f, 4.5f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "SDR (monitors without HDR)",
        .section = "Presets",
        .group = "preset-line-3",
        .tooltip = "For SDR monitors: Rendering Mode SDR (the game's own picture) and Output SDR (restart the game if it\n"
                   "was HDR), no video AutoHDR. The game's and the UI's white are your monitor's own white.",
        .tint = 0xFFC107,
        .on_change = []() {
          ApplySdrPreset();
          renodx::utils::settings::UpdateSettings({{"SwapChainEncoding", 2.f}});
        },
    },
    // Extra //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "uvdistort",
    //     .binding = &shader_injection.uvdistort,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "Lens Distortion",
    //     .section = "Extra",
    //     .tooltip = "Toggle lens distortion on color.",
    // },

    // new renodx::utils::settings::Setting{
    //     .key = "filmgrain",
    //     .binding = &shader_injection.filmgrain,
    //     .default_value = 1.f,
    //     .label = "Film Grain",
    //     .section = "Extra",
    //     .tooltip = "Multiplier on film grain effect.",
    //     .min = 0.f,
    //     .max = 1.f,
    //     .format = "%.2f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "lut",
    //     .binding = &shader_injection.lut,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "LUT (Debug)",
    //     .section = "Extra",
    //     .tooltip = "Toggle color grading via LUT.",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "ui",
    //     .binding = &shader_injection.ui,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "UI (Debug)",
    //     .section = "Extra",
    //     .tooltip = "Toggle UI elements, enough for screenshot in pause menu.",
    // },

    // FPS Limit //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "fps_limit",
    //     .binding = &renodx::utils::swapchain::fps_limit,
    //     .default_value = 0.f,
    //     .can_reset = true,
    //     .label = "Value",
    //     .section = "FPS Limit",
    //     .min = 0.f,
    //     .max = 240.f,
    // },
      new renodx::utils::settings::Setting{
        .key = "exposure",
        .binding = &shader_injection.exposure,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Exposure",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    new renodx::utils::settings::Setting{
        .key = "highlights",
        .binding = &shader_injection.highlights,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Highlights",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    new renodx::utils::settings::Setting{
        .key = "shadows",
        .binding = &shader_injection.shadows,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Shadows",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    new renodx::utils::settings::Setting{
        .key = "contrast",
        .binding = &shader_injection.contrast,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Contrast",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    // new renodx::utils::settings::Setting{
    //     .key = "flare",
    //     .binding = &shader_injection.flare,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 0.0f,
    //     .label = "Flare",
    //     .section = "Psycho V30",
    //     .min = 0.00f,
    //     .max = 2.00f,
    //     .format = "%.2f",
    //     .is_enabled = IsPsychoMode,
    //     .is_visible = IsPsychoMode,
    // },
    new renodx::utils::settings::Setting{
        .key = "purity_scale",
        .binding = &shader_injection.saturation,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Saturation / Purity",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    new renodx::utils::settings::Setting{
        .key = "cone_response_exponent",
        .binding = &shader_injection.cone_response_exponent,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Cone Response Exponent",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    new renodx::utils::settings::Setting{
        .key = "hue_shift",
        .binding = &shader_injection.hue_shift,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Highlight Hue Shift",
        .section = "Psycho V30",
        .tooltip = "Hue shift of bright highlights, like SDR: fire and explosions turn orange/yellow instead of pink/red.\n0 = none, 1 = PsychoV30's default, 2 = full.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsPsychoMode,
        .is_visible = IsPsychoMode,
    },
    // ONLY FOR DEBUG. ADD AGAIN IF MID GREY IS WRONG
    // new renodx::utils::settings::Setting{
    //     .key = "current_adaptive_state_bt709",
    //     .binding = &shader_injection.current_adaptive_state_bt709,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 0.18f,
    //     .label = "current_adaptive_state_bt709",
    //     .section = "Psycho V30",
    //     .min = 0.00f,
    //     .max = 1.00f,
    //     .format = "%.2f",
    //     .is_enabled = IsPsychoMode,
    //     .is_visible = IsPsychoMode,
    // },

    // new renodx::utils::settings::Setting{
    //     .key = "current_background_state_bt709",
    //     .binding = &shader_injection.current_background_state_bt709,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 0.18f,
    //     .label = "current_background_state_bt709",
    //     .section = "Psycho V30",
    //     .min = 0.00f,
    //     .max = 1.00f,
    //     .format = "%.2f",
    //     .is_enabled = IsPsychoMode,
    //     .is_visible = IsPsychoMode,
    // },


    //TPM:
    new renodx::utils::settings::Setting{
        .key = "highlight_expansion",
        .binding = &shader_injection.highlight_expansion,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Highlight Expansion",
        .section = "User Grading",
        .tooltip = "On: from about two thirds of SDR white up, highlights open up into HDR.\n"
                   "Off: only what the game clips goes brighter.\n"
                   "Everything darker is the game's SDR picture.",
        .labels = {"Off (Unclipped SDR)", "On"},
        .is_enabled = IsExtendedMode,
        .is_visible = IsExtendedMode,
    },

    new renodx::utils::settings::Setting{
        .key = "exposure_tpm",
        .binding = &shader_injection.exposure_tpm,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Exposure",
        .section = "User Grading",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsExtendedMode,
        .is_visible = IsExtendedMode,
    },
    new renodx::utils::settings::Setting{
        .key = "highlights_tpm",
        .binding = &shader_injection.highlights_tpm,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.00f,
        .label = "Highlights",
        .section = "User Grading",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsExtendedMode,
        .is_visible = IsExtendedMode,
    },
    new renodx::utils::settings::Setting{
        .key = "shadows_tpm",
        .binding = &shader_injection.shadows_tpm,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Shadows",
        .section = "User Grading",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsExtendedMode,
        .is_visible = IsExtendedMode,
    },
    new renodx::utils::settings::Setting{
        .key = "contrast_tpm",
        .binding = &shader_injection.contrast_tpm,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Contrast",
        .section = "User Grading",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsExtendedMode,
        .is_visible = IsExtendedMode,
    },
    new renodx::utils::settings::Setting{
        .key = "saturation_tpm",
        .binding = &shader_injection.saturation_tpm,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Saturation / Purity",
        .section = "User Grading",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsExtendedMode,
        .is_visible = IsExtendedMode,
    },


    ///EXTRA-----////

    // PsychoV31 ///////////////////////////////////////////////////////////////////////////////////
    v31_slider("v31_exposure", &shader_injection.v31_exposure, "Exposure", ""),
    v31_slider("v31_highlights", &shader_injection.v31_highlights, "Highlights", ""),
    v31_slider("v31_shadows", &shader_injection.v31_shadows, "Shadows", ""),
    v31_slider("v31_contrast", &shader_injection.v31_contrast, "Contrast", "1 = PsychoV31's own."),
    v31_slider("v31_highlight_contrast", &shader_injection.v31_highlight_contrast, "Highlight Contrast",
               "Contrast above mid gray. 1 = PsychoV31's own."),
    v31_slider("v31_shadow_contrast", &shader_injection.v31_shadow_contrast, "Shadow Contrast",
               "Contrast below mid gray. 1 = PsychoV31's own."),
    new renodx::utils::settings::Setting{
        .key = "v31_flare",
        .binding = &shader_injection.v31_flare,
        .default_value = 0.f,
        .label = "Flare",
        .section = "PsychoV31",
        .tooltip = "Deepens the darkest shadows. 0 = off.",
        .max = 1.f,
        .format = "%.2f",
        .is_enabled = IsPsychoV31Mode,
        .parse = [](float value) { return std::pow(value, 5.f); },
        .is_visible = IsPsychoV31Mode,
    },
    v31_slider("v31_saturation", &shader_injection.v31_saturation, "Saturation / Purity", "1 = PsychoV31's own."),
    v31_slider("v31_dechroma", &shader_injection.v31_dechroma, "Dechroma",
               "Very bright colors fade toward white, as if overexposed. 0 = off.", 1.f, 0.f),
    v31_slider("v31_roll_off", &shader_injection.v31_roll_off, "Highlight Roll-off",
               "How soon highlights start to compress toward Peak. 0 = latest, 1 = default, 2 = soonest."),
    v31_slider("v31_gamut_compression", &shader_injection.v31_gamut_compression, "Gamut Compression",
               "Pulls colors your display can't show back inside its color space.\n"
               "0 = off (the display clips them), 1 = full (default).",
               1.f),
    new renodx::utils::settings::Setting{
        .key = "v31_gamut_compression_mode",
        .binding = &shader_injection.v31_gamut_compression_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Gamut Compression Mode",
        .section = "PsychoV31",
        .tooltip = "The color space colors are fitted into.\n"
                   "BT.2020: the whole HDR signal (default).\n"
                   "Display P3: what most HDR monitors and TVs show. BT.709: SDR colors.",
        .labels = {"BT.709", "BT.2020", "Display P3"},
        .is_enabled = IsPsychoV31Mode,
        // PsychoV31's modes: 0 BT.709, 1 BT.2020, 3 Display P3.
        .parse = [](float value) { return (value == 2.f ? 3.f : value); },
        .is_visible = IsPsychoV31Mode,
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "Fire too pink, too orange or too pale? Change the settings below.",
        .section = "PsychoV31",
        .is_visible = IsPsychoV31Mode,
    },
    v31_slider("v31_highlight_saturation", &shader_injection.v31_highlight_saturation, "Highlight Saturation",
               "Saturation of bright colors. 0 = less, 1 = PsychoV31's own, 2 = more."),
    v31_slider("v31_highlight_hue_shift", &shader_injection.v31_highlight_hue_shift, "Highlight Hue Shift",
               "Bright colors take the SDR image's hues: fire more orange / yellow, less pink.\n"
               "0 = off, 1 = SDR hues. Default 0.06.",
               1.f, 0.06f),
    v31_slider("v31_highlight_saturation_shift", &shader_injection.v31_highlight_saturation_shift,
               "Highlight Saturation Shift",
               "Gives bright colors the saturation of the SDR image (fire cores less pale and pink).\n"
               "0 = off (default), 1 = SDR's.",
               1.f, 0.f),

    new renodx::utils::settings::Setting{
        .key = "bloom",
        .binding = &shader_injection.bloom,
        .default_value = 1.0f,
        .label = "Bloom",
        .section = "Extra",
        .tooltip = "Bloom multiplier.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
    },
      new renodx::utils::settings::Setting{
        .key = "lensflare",
        .binding = &shader_injection.lensflare,
        .default_value = 1.00f,
        .label = "Lensflare",
        .section = "Extra",
        .tooltip = "Lensflare multiplier.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "godrays",
        .binding = &shader_injection.godrays,
        .default_value = 1.f,
        .label = "Godrays",
        .section = "Extra",
        .tooltip = "Multiplier on godrays.  Needs in-game Godrays setting on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "vignette",
        .binding = &shader_injection.vignette,
        .default_value = 1.f,
        .label = "Vignette",
        .section = "Extra",
        .tooltip = "Multiplier on vignette mask. Needs in-game setting on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "dof",
        .binding = &shader_injection.dof,
        .default_value = 1.f,
        .label = "Depth of Field",
        .section = "Extra",
        .tooltip = "Multiplier on depth of field blur. Needs in-game Depth of Field on. Photo mode has its own control.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "fog_strength",
        .binding = &shader_injection.fog_strength,
        .default_value = 1.f,
        .label = "Fog Strength",
        .section = "Extra",
        .tooltip = "How thick the game's fog and haze are. 0 = none, 1 = the game's, 2 = double.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "sky_smooth_strength",
        .binding = &shader_injection.sky_smooth_strength,
        .default_value = 1.f,
        .label = "Fog & Sky Smoothing Strength",
        .section = "Extra",
        .tooltip = "How wide Fog & Sky Smoothing below reaches. 1 = default.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        .is_enabled = [] { return shader_injection.sky_smooth != 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "sky_smooth",
        .binding = &shader_injection.sky_smooth,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Fog & Sky Smoothing (Experimental)",
        .section = "Extra",
        .tooltip = "Removes the vertical lines and blocks the game's low-resolution sky leaves in thick fog\n"
                   "(the older fog some maps use). Higher: smoother, a little heavier.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    new renodx::utils::settings::Setting{
        .key = "distortion",
        .binding = &shader_injection.uvdistort,
        .default_value = 1.f,
        .label = "Distortion",
        .section = "Extra",
        .tooltip = "Multiplier on distortion. Needs haze to be on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "chromaticaberration",
        .binding = &shader_injection.chromaticaberration,
        .default_value = 1.f,
        .label = "Chromatic aberration",
        .section = "Extra",
        .tooltip = "Multiplier on Chromatic aberration. Needs in-game setting on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "sharpening",
        .binding = &shader_injection.sharpening,
        .default_value = 0.f,
        .label = "Sharpening",
        .section = "Extra",
        .tooltip = "RenoDX's own sharpening (the game has none). 0 = off, 1 = light.",
        .min = 0.f,
        .max = 4.f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "some_indicators",
        .binding = &shader_injection.someindicators,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Unit/Building Indicator Brightness",
        .section = "Extra",
        .tooltip = "Brightness of selected highlight indicators.",
        .min = 0.0f,
        .max = 2.0f,
        .format = "%.1f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "video_autohdr",
        .binding = &shader_injection.video_autohdr,
        .default_value = 0.f,
        .label = "Video AutoHDR",
        .section = "Extra",
        .tooltip = "Makes the bright parts of the game's (SDR) videos brighter: only what is above mid gray,\n"
                   "the brightest the most. 0 = off, 1 = video white reaches Peak.\n"
                   "High values can show banding (see Video Dithering).",
        .min = 0.f,
        .max = 1.f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "video_dithering",
        .binding = &shader_injection.video_dithering,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Video Dithering",
        .section = "Extra",
        .tooltip = "Fine noise that hides banding in the brightened videos.\n"
                   "Only with Video AutoHDR above 0.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return IsHDRMode() && shader_injection.video_autohdr > 0.f; },
    },
    // Exposure Meter Fix (on, as Troy's; Warhammer's, R-646): the luma statistics with a barrier after their groupshared
    // set (autoexposure00_meter_fix), so the metered sum is the true one, the same every run; off: the game's own bytes.
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_meter_fix",
        .binding = &auto_exposure_meter_fix,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Exposure Meter Fix",
        .section = "Extra",
        .tooltip = "Fixes the game's light meter on NVIDIA GPUs: the same view gets the same exposure every time.\n"
                   "Battles only: the campaign map doesn't use the meter.",
        .labels = {"Off", "On"},
    },
    // EXTRA EXPERIMENTAL//////////
    // Auto Exposure //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_protection",
        .binding = &shader_injection.auto_exposure_highlight_protection,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.0f,
        .label = "Modded Auto Exposure",
        .section = "Extra (Experimental)",
        .tooltip = "The sun, fires and sparks darken the rest of the picture less; they stay as bright themselves.\n"
                   "Battles only: the campaign map doesn't use the meter.",
        .labels = {"Off (Stock)", "On (Protected)"},
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_headroom_stops",
        .binding = &shader_injection.auto_exposure_highlight_headroom_stops,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 2.0f,
        .label = "Modded Auto Exposure: Sensitivity",
        .section = "Extra (Experimental)",
        .tooltip = "Maximum metered highlight above the frame average, in stops. Lower values protect exposure more strongly. Higher values are closer to stock.",
        .min = 0.6f,
        .max = 4.0f,
        .format = "%.1f",
        .is_enabled = IsModdedAutoExposureEnabled,
    },
    new renodx::utils::settings::Setting{
        .key = "vfx_fire_brightness",
        .binding = &shader_injection.vfxfirebrightness,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Fire Brightness",
        .section = "Extra (Experimental)",
        .tooltip = "Brightness of torches, fires and burning buildings and of the light they cast. 1: the game's.",
        .min = 1.0f,
        .max = 30.0f,
        .format = "%.1f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "vfx_base_brightness",
        .binding = &shader_injection.vfxbasebrightness,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness",
        .section = "Extra (Experimental)",
        .tooltip = "Brightness of every particle effect: smoke, dust, sand storms, fire, sparks. 1: the game's.\n"
                   "About 2.4 at 1000 nits, 4.5 at 2500 nits.",
        .min = 1.0f,
        .max = 20.0f,
        .format = "%.1f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "sky_deband",
        .binding = &shader_injection.sky_deband,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Sky Debanding",
        .section = "Extra (Experimental)",
        .tooltip = "Removes blocks and color steps from the battle sky.\n"
                   "Higher levels remove more, but soften faint clouds.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    new renodx::utils::settings::Setting{
        .key = "sdr_dither",
        .binding = &shader_injection.sdr_dither,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "SDR Dithering",
        .section = "Extra (Experimental)",
        .tooltip = "Hides the last color steps in skies and walls with a very fine, still grain.\n"
                   "Only for SDR output on an 8-bit display.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return shader_injection.sdr_display_8_bit != 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "VfxHalfResolution",
        .binding = &twattila::particle_layer::half_resolution_row,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Particle Resolution",
        .section = "Extra (Experimental)",
        .tooltip = "Smoke, fire and dust drawn at half or a quarter of the render's size.\n"
                   "Much faster in big fires and smoke, softer particles.",
        .labels = {"Full", "Half", "Quarter"},
    },
    new renodx::utils::settings::Setting{
        .key = "VfxFullResolutionEdges",
        .binding = &twattila::particle_layer::edges_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Full-Resolution Particle Edges",
        .section = "Extra (Experimental)",
        .tooltip = "Smoke, fire and dust stay sharp against the outlines of units, trees and walls:\n"
                   "drawn at full size there. Small cost.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return twattila::particle_layer::half_resolution_row != 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "VfxParticleSmoothing",
        .binding = &twattila::particle_layer::smoothing_row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Smooth Half-Size Particles",
        .section = "Extra (Experimental)",
        .tooltip = "Half-size smoke, fire and dust keep clean edges against units and flicker less.\n"
                   "Small cost.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return twattila::particle_layer::half_resolution_row != 0.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "filmgrain",
        .binding = &shader_injection.filmgrain,
        .default_value = 1.f,
        .label = "Filmgrain",
        .section = "Extra (Experimental)",
        .tooltip = "Multiplier on the game's film grain. The game draws it only after its High or Ultra preset.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
    },
    // VFX //////////////////////////////////////////////////////////////////////////////////////
   
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_blood_splash_brightness",
    //     .binding = &shader_injection.vfxbloodsplash,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: Blood splash",
    //     .section = "VFX (Requires Shadow at least on medium)",
    //     .tooltip = "Bloodsplash brightness. Recommmendation is max 10.",
    //     .min = 1.0f,
    //     .max = 30.0f,
    //     .format = "%.0f",
    //     .is_visible = IsAdvancedSettings,
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_fog_brightness",
    //     .binding = &shader_injection.vfxfogbrightness,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: Storms (Sand/Fog)",
    //     .section = "VFX (Requires Shadow at least on medium)",
    //     .tooltip = "Brightness of the fog color applied to particles. Recommmendation is max 1.",
    //     .min = 0.1f,
    //     .max = 4.0f,
    //     .format = "%.1f",
    //     .is_visible = IsAdvancedSettings,
    // },
    //   new renodx::utils::settings::Setting{
    //     .key = "vfxsnow",
    //     .binding = &shader_injection.vfxsnow,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: Snowflakes",
    //     .section = "VFX (Requires Shadow at least on medium)",
    //     .tooltip = "Brightness of snow. Recommmendation is max 5.",
    //     .min = 0.1f,
    //     .max = 20.0f,
    //     .format = "%.1f",
    //     .is_visible = IsAdvancedSettings,
    // },
    //     new renodx::utils::settings::Setting{
    //     .key = "vfxrain",
    //     .binding = &shader_injection.vfxrain,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: rain",
    //     .section = "VFX (Requires Shadow at least on medium)",
    //     .tooltip = "Brightness of rain. Recommmendation is max 5.",
    //     .min = 0.1f,
    //     .max = 20.0f,
    //     .format = "%.1f",
    //     .is_visible = IsAdvancedSettings,
    // },
    /////////////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_normal_strength",
    //     .binding = &shader_injection.vfxnormalstrength,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Normal Strength",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Particle normal-map strength; 0 is flat.",
    //     .min = 0.0f,
    //     .max = 2.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_shadow_strength",
    //     .binding = &shader_injection.vfxshadowstrength,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Shadow Strength",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Received particle shadows; 0 disables them.",
    //     .min = 0.0f,
    //     .max = 2.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_lighting_strength",
    //     .binding = &shader_injection.vfxlightingstrength,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Lighting Strength",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Blends between unlit and stock-lit particles.",
    //     .min = 0.0f,
    //     .max = 2.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_specular_brightness",
    //     .binding = &shader_injection.vfxspecularbrightness,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Specular Brightness",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Direct sun specular highlight.",
    //     .min = 0.0f,
    //     .max = 4.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_reflection_brightness",
    //     .binding = &shader_injection.vfxreflectionbrightness,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Reflection Brightness",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Environment-cubemap reflection.",
    //     .min = 0.0f,
    //     .max = 4.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_soft_particle_strength",
    //     .binding = &shader_injection.vfxsoftparticlestrength,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Soft Particle Strength",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Depth-intersection fading; 0 disables it.",
    //     .min = 0.0f,
    //     .max = 1.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_opacity",
    //     .binding = &shader_injection.vfxopacity,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Opacity",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Opacity.",
    //     .min = 0.0f,
    //     .max = 1.0f,
    //     .format = "%.1f",
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_overall_brightness",
    //     .binding = &shader_injection.vfxoverallbrightness,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Overall VFX Brightness",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Overall VFX Brightness.",
    //     .min = 0.0f,
    //     .max = 10.0f,
    //     .format = "%.1f",
    // },
    //     new renodx::utils::settings::Setting{
    //     .key = "vfxweather",
    //     .binding = &shader_injection.vfxweather,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: Blood Splash & desert storm & Fog",
    //     .section = "Extra (Experimental)",
    //     .tooltip = "Brightness of blood splashes and the camera-following fog used by snowstorms and sandstorms. Recommmendation is max 0.5 in storm/fog.",
    //     .min = 0.01f,
    //     .max = 20.0f,
    //     .format = "%.2f",
    //     .is_visible = IsAdvancedSettings,
    // },

    // new renodx::utils::settings::Setting{
    //     .key = "vfx_fog_amount",
    //     .binding = &shader_injection.vfxfogamount,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "Fog Amount",
    //     .section = "VFX (Requires Shadow & Partial Max Quality)",
    //     .tooltip = "Amount of atmospheric fog applied to particles.",
    //     .min = 0.0f,
    //     .max = 2.0f,
    //     .format = "%.1f",
    // },
    //     new renodx::utils::settings::Setting{
    //     .key = "vfxdebugmode",
    //     .binding = &shader_injection.vfxdebugmode,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.f,
    //     .label = "Some highlight indicators Brightness",
    //     .section = "Game specific settings",
    //     .tooltip = "Some highligh indicators. For nights so you don't blind yourself",
    //     .min = 0.0f,
    //     .max = 2.0f,
    //     .format = "%.0f",
    // },
    //     new renodx::utils::settings::Setting{
    //     .key = "vfxdebugslice",
    //     .binding = &shader_injection.vfxdebugslice,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 0.0f,
    //     .label = "Some highlight indicators Brightness",
    //     .section = "Game specific settings",
    //     .tooltip = "Some highligh indicators. For nights so you don't blind yourself",
    //     .min = 0.0f,
    //     .max = 511.0f,
    //     .format = "%.0f",
    // }
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "HDR Defaults",
    //     .group = "preset-line-1",
    //     .tooltip = "Resets all image tuning to HDR defaults while preserving Peak, Paper White, UI brightness, Settings Mode, and output encoding.",
    //     .on_change = []() {
    //       ApplyHDRPreset(1.f, 1.00f, 1.f, 0.f, 2.f, 1.f, 1.f, 1.f);
    //     },
    // },
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "Recommended: All Conditions",
    //     .group = "preset-line-1",
    //     .tooltip = "Balanced recommendation intended to work across all weather and lighting conditions. Display calibration is preserved.",
    //     .on_change = []() {
    //       ApplyHDRPreset(1.f, 1.03f, 0.f, 1.f, 4.f, 2.5f, 0.5f, 3.f);
    //     },
    // },
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "Recommended: Day/Dry/Rain",
    //     .group = "preset-line-2",
    //     .tooltip = "Recommendation for daytime scenes and dry weather. Display calibration is preserved.",
    //     .on_change = []() {
    //       ApplyHDRPreset(1.f, 1.03f, 0.f, 1.f, 4.f, 5.f, 2.f, 5.f);
    //     },
    // },
    // new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "Recommended: Night/Snow/Fog",
    //     .group = "preset-line-2",
    //     .tooltip = "Recommendation for fog, snow, and nighttime scenes. Display calibration is preserved.",
    //     .on_change = []() {
    //       ApplyHDRPreset(1.f, 1.03f, 0.f, 1.f, 3.f, 2.f, 0.5f, 2.f);
    //     },
    // },
  };
  auto v35_rows = twattila::psycho35::Rows(&shader_injection, IsPsychoV35Mode, HUE_CLIP_DEFAULT);
  for (auto* row : v35_rows) {
    for (const auto& [key, value] : V35_GAME_RESPONSE) {
      if (row->key == key) {
        row->default_value = value;
      }
    }
  }
  twattila::psycho35::InsertBefore(&settings, "PsychoV31", v35_rows);
}

// Graphics (Experimental): engine values x the sliders (their tweaks are filled in ConfigureAddon).
tw::engine_tweaks::Option unit_detail[5];  // very small, small, medium, large, very large units
tw::engine_tweaks::Option dead_units;  // dead_units.hpp
tw::engine_tweaks::Option unit_animation;
tw::engine_tweaks::Option unit_variety;
tw::engine_tweaks::Option footstep_effects;
tw::engine_tweaks::Option model_detail;
tw::engine_tweaks::Option grass_distance;
tw::engine_tweaks::Option small_objects;
tw::engine_tweaks::Option terrain_detail;
tw::engine_tweaks::Option building_detail;
tw::engine_tweaks::Option campaign_detail;
tw::engine_tweaks::Option reflection_quality;
tw::engine_tweaks::Option contact_shadow_quality;
// Shadow Map Size (shadow_map.hpp): the highest Shadows settings' shadow map, an index into SHADOW_MAP_SIZES.
float shadow_map_size = 0.f;
constexpr std::array<uint32_t, 4> SHADOW_MAP_SIZES = {0, 8192, 12288, 16384};  // 0: the game's (6144)
float shadow_cascades_row = 0.f;  // Three Shadow Cascades Under Rays (shadow_map.hpp), with the rays' sun shadows
// Whether the rays shadowed the sun (rt_scene::RaysShadowTheSun): this session's answer, until there is one the last
// session's. Where they can't run (no helper, no ray tracing, the game's MSAA), these cascades would be all the sun
// shadows there are.
bool rays_shadow_the_sun = false;
// Every engine option above, then the tests' (Graphics 2 of 2: more_tests.h, twattila/engine_tests.hpp).
std::vector<tw::engine_tweaks::Option*> graphics_options;
std::vector<twattila::engine_tests::EngineTest> engine_tests;
std::atomic<bool> at_start_done = false;
std::atomic<bool> at_start_stop = false;
HMODULE addon_module_handle = nullptr;
twattila::feature_settings::SssSliders sss_sliders;
twattila::feature_settings::AaSliders aa_sliders;
// Ray tracing's (twattila/rt_scene.hpp).
twattila::rt_scene::Sliders rt_sliders;
// The shadow pass's casters in the rays' scene (SCENE_SHADERS' cascade_keep entries): Shadow Casters Out of View (on, ATN
// 2026-11-22), and Hills Out of View for its terrain (Experimental, off: no game run has shown it yet).
float rays_units_out_of_view_row = 1.f;
float rays_hills_out_of_view_row = 0.f;
// Fire Shadows from Particle Lights (Experimental, off, not in the RT/PT preset): PARTICLE_LIGHTS' draws left alone while 0.
float particle_light_shadows_row = 0.f;
// Texture LOD Bias on All Textures (Experimental, off, as Warhammer III's): the game's wrapping trilinear samplers biased too
// (texture_lod_bias.hpp SetWrappingTrilinear). Which of Pharaoh's samplers filter without anisotropy is unread (their descs
// come at run time; Log Details' Texture LOD Bias line counts them).
float lod_bias_trilinear_row = 0.f;

// Smoke Shadows' particles (Experimental, off): vfx vs50_main_instancing 109B79CE draws each particle as an instance of a
// quad (6 indices), and of the pixel shaders it draws with only vfxextremeultra 3F1B86E1 (ps_main_high_quality) blends quads
// over the light buffer (ONE / INV_SRC_ALPHA); the others are distortion (2A315C27), meshes (ACE25F9D, CFB48C60) and the
// particles' lights (5AD46115). Every draw reads the same frame-wide sorted list; the vertex shader keeps only emitters whose
// m_draw_flags meet the draw's g_draw_flags (cb_vfx). rt_particle_quads makes a record of each instance's first triangle.
// Effects quality 0-2 draw vfxlowmedhigh00 E8524BB1 (ps_main, no shadow maps) in its place: the same input signature,
// EMITTER_CONSTANTS_PS (stride 80) and alpha (texture alpha at both cells, the sRGB decode with 0x3F72A76F, x COLOR.w,
// the alpha crush), its diffuse array t3 / s1 and constants t5 three view and two sampler slots below 3F1B86E1's t6 / s3 / t8
// (fxc -dumpbin of both; in no trace: ATN plays at 4). The other builds (shader model 4.1, the game's MSAA,
// baked shadows alone, none) differ in their slots only; MSAA's serve Smoke Shadows without rays.
// 109B79CE binds cb0 (camera) and cb1 (cb_vfx) only (fxc -dumpbin): its cb3 slot holds another draw's buffer, no emitter
// behaviours for smoke_map_list's weather test (the quad shader already drops unlit emitters and what stays around the camera).
constexpr std::array<twattila::rt_scene::SmokeVertexShader, 1> SMOKE_VERTEX_SHADERS = {{{.hash = 0x109B79CE, .quad_shader = __rt_particle_quads}}};
// Smoke Shadows without rays (twattila/smoke_map.hpp; Experimental, off): last frame's lit particles from the same stream,
// splatted into a map seen from the sun, dimming the sun draws' t49 (Bend's, the rays' or none).
twattila::smoke_map::Sliders smoke_map_sliders;
constexpr std::array<twattila::rt_scene::SmokePixelShader, 10> SMOKE_PIXEL_SHADERS = {{
    {.hash = 0x3F1B86E1},                                       // ps_main_high_quality
    {.hash = 0xC33E3C68},                                       // shader model 4.1
    {.hash = 0x740B2536},                                       // the game's MSAA
    {.hash = 0xC4CBFC2D},                                       // the game's MSAA, shader model 4.1
    {.hash = 0x9DB92B1E, .view_shift = 1, .sampler_shift = 1},  // baked shadows alone
    {.hash = 0x9D4E637C, .view_shift = 1, .sampler_shift = 1},  // baked shadows alone, the game's MSAA
    {.hash = 0xC5037D2E, .view_shift = 3, .sampler_shift = 2},  // no shadows
    {.hash = 0x2E620275, .view_shift = 3, .sampler_shift = 2},  // no shadows, the game's MSAA
    {.hash = 0xE8524BB1, .view_shift = 3, .sampler_shift = 2},  // ps_main
    {.hash = 0xD631B8D4, .view_shift = 3, .sampler_shift = 2},  // ps_main, shader model 4.1
}};
// Particle Resolution (twattila/particle_layer.hpp, Troy's Options): Pharaoh's lit particles are one instanced draw a frame (VS
// 109B79CE with 3F1B86E1 in all 23 traced frames with particles), blended over (one / inverse source alpha) into
// the display-size light buffer at the render size against the read-only depth; their soft edges read the depth at the
// screen position x the camera's g_render_target_dimensions (c31). The VS also draws their lights (5AD46115) and decals: the
// lit pixel shaders open the layer, Troy's ten by name (particle_vfx_main ps_main_high_quality with each shadow method, shader
// model 4.1, the game's MSAA; effects quality 0-2's ps_main). The light buffer's first reader after them: the luma statistics
// (hdr_tone_mapper cs50_compute_luma_stats BAF987B3, a dispatch: 10 of 23) or the ACES tone mapper 976C1C74 (13 of 23),
// nothing drawn into it in between; else the other tone mappers by name and the indicators (ps40_main_deferred 979C5DD9, Troy's
// 56D3757C: they stay over the particles). tools\tw\pharaoh\p2ph\p2ph_particle_order.txt (the runs' 24 traces).
constexpr std::array<uint32_t, 10> PARTICLE_LAYER_SHADERS = {
    0x3F1B86E1, 0x9DB92B1E, 0xC5037D2E, 0xC33E3C68,  // ps_main_high_quality: shadows, baked only, none, shader model 4.1
    0x740B2536, 0x9D4E637C, 0x2E620275, 0xC4CBFC2D,  // ps_main_high_quality_ms (the game's MSAA), the same four
    0xE8524BB1, 0xD631B8D4,                          // ps_main: shader model 5, 4.1
};
constexpr std::array<uint32_t, 7> PARTICLE_LAYER_READERS = {0x979C5DD9, 0x976C1C74, 0x3C41551E, 0x3348243E,
                                                            0xE6643826, 0x5237C183, 0xB2CE170B};
constexpr std::array<uint32_t, 1> PARTICLE_LAYER_DISPATCH_READERS = {0xBAF987B3};
// The fires (burning buildings) in the rays, behind their own row: the particle lights' draw (ps_main_deferred_dynamic_light
// 5AD46115 with 109B79CE: 60 indices an instance, 13-85 instances in the phase 2 captures) holds its lights in the particle
// list, not in instances: streamed from the vertex shader's outputs (Troy's rt_particle_lights: 109B79CE's output signature
// is F5CE48CC's), read by shaders/particlelight00.
constexpr twattila::rt_scene::LightInstances PARTICLE_LIGHTS = {.stream_shader = __rt_particle_lights, .enabled = &particle_light_shadows_row};

// Ray Reconstruction's guides again after the water (water_troy 833E7963 writes the G-buffer after the sun draws, and the
// sky dome draws after it, once a frame in every data-run trace: 9CF980D0 in battle, 0EB1D26A on the campaign map; 5AF21C6C, the battle sky
// with a flow map, is in no trace): from the first sun draw's channels.
constexpr auto OnSkyDomeGuides = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  twattila::anti_aliasing::RewriteSunGuides(native);
  return {};
};

// Sky Debanding: the battle sky's two materials (skydome, and skydome with a flow map at t1, which stays). The campaign's painted skies
// (0EB1D26A, 71531108 and its haze) stay the game's: the filter would take the paint's roughness.
constexpr std::array<twattila::sky_clean::SkyDraw, 2> SKY_DRAWS = {{
    {.shader_hash = 0x9CF980D0, .view_slot = 0, .sampler_slot = 0},
    {.shader_hash = 0x5AF21C6C, .view_slot = 0, .sampler_slot = 0},
}};

// The rays replace the per-frame shadow maps' sun shadow, always (one method: ATN 2026-11-16, no Multiply row; sun_test V54
// below: P1-P3 0 of 2,752,512 values, CONTROL P3c 1,486,680): the sun draws reading the per-frame atlas (g_tShadowBuffer_SM50 t3 through
// sShadowBuffer_SM50 s2, its only reads of s2; six others read the kept baked map alone; the rest read no map and sample another texture with s2) take every comparison there as lit (an ALWAYS sampler) where the rays' shadow is
// bound at t49, so their patched comparisons (screen_space_shadows.hpp Patch, each x the rays' visibility) give the rays'
// shadow alone. The kept baked map (t1 by s1: what the game baked for the map, from about 200 m) goes the same way (ATN #30) on the
// campaign map while the rays hold what it holds (baked_held: AttachAddon); the game's stay the atlas's other readers (water,
// rivers, particles, the fog without Fog Shadows). The game's sampler is bound again after the draw (finalize: the Light Bounce
// draws the sun draw itself and bypasses). Skip the Shadow Maps: rt_scene's Ray-Traced Shadows Only skips the atlas's draws (its learned map is Host::cascade_target's, so never the baked one). WARP on
// the game's bytes with the traces' constants: tools\tw\pharaoh\sun_test (P). The hook: twattila/sun_replace_maps.hpp.
constexpr std::array<twattila::sun_replace_maps::AtlasSunShader, 18> ATLAS_SUN_SHADERS = {{
    {.hash = 0xF883F5B2, .baked_sampler_slot = 1},
    {.hash = 0xFA856110, .baked_sampler_slot = 1},
    {.hash = 0x1549C88A, .baked_sampler_slot = 1},
    {.hash = 0xE238D4C7, .baked_sampler_slot = 1},
    {.hash = 0x24FD1318, .baked_sampler_slot = 1},
    {.hash = 0x6AFC2ACA, .baked_sampler_slot = 1},
    {.hash = 0xC701CDD0, .baked_sampler_slot = 1},
    {.hash = 0xE5A6A379, .baked_sampler_slot = 1},
    {.hash = 0x3323BDCC, .baked_sampler_slot = 1},
    {.hash = 0x47DDD6EE, .baked_sampler_slot = 1},
    {.hash = 0x955658C3, .baked_sampler_slot = 1},
    {.hash = 0xF4E19A48, .baked_sampler_slot = 1},
    // Baked shadows alone (a lower in-game Shadows; no atlas): their only comparisons are the baked map's, by s1.
    {.hash = 0x5FF8081D, .sampler_slot = 1},
    {.hash = 0x6C317272, .sampler_slot = 1},
    {.hash = 0x8213B16B, .sampler_slot = 1},
    {.hash = 0xC69A7EEB, .sampler_slot = 1},
    {.hash = 0x0F955270, .sampler_slot = 1},
    {.hash = 0x64FD79C8, .sampler_slot = 1},
}};
constexpr float RAYS_REPLACE_MAPS = 1.f;  // sun_replace_maps' row, always on
float rays_skip_cascades_row = 0.f;
// Rarer Objects in the Rays (on, AttachAddon): families drawn in no trace (SCENE_SHADERS' held_row).
float rays_untraced_casters_row = 1.f;
// Fog Shadows (FOG_SHADERS): in a draw where rt_scene's fog hook (InstallFogShadows, registered before this) bound this frame's
// rays at t43, our copy (shaders/battlefog00, 04, 05: no march through the shadow maps, the sun's light in the fog x the
// rays) draws in its place and the game's shader is bound again after it (finalize); otherwise the game's own bytes.
struct FogShadows {
  std::shared_mutex mutex;
  ID3D11Device* device = nullptr;  // ours' (compared only)
  std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, FOG_SHADERS.size()> ours;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> game_shader;  // bound again after the draw
  bool logged = false;
};
FogShadows fog_shadows;
// Its data: the FOG_SHADERS entry.
constexpr auto OnFogShadowsDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> rays;
  native->PSGetShaderResources(43, 1, rays.GetAddressOf());
  if (!rays) return {};
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& state = fog_shadows;
  const std::unique_lock lock(state.mutex);
  if (state.device != device.Get()) {
    state.device = device.Get();
    // E2BCC579 binds what 3041D79C does.
    const std::array<std::span<const uint8_t>, FOG_SHADERS.size()> codes = {__0x598C59F3, __0x3041D79C, __0x14F6BAC1, __0x3041D79C};
    for (size_t shader = 0; shader < codes.size(); ++shader) {
      if (FAILED(device->CreatePixelShader(codes[shader].data(), codes[shader].size(), nullptr, state.ours[shader].ReleaseAndGetAddressOf()))) {
        renodx::utils::log::e(std::format("[Total War] Fog Shadows: shader {:08X} could not be created, the game's draws.", FOG_SHADERS[shader]));
      }
    }
  }
  const size_t index = &command.template GetCallbackData<uint32_t>() - FOG_SHADERS.data();
  if (!state.ours[index]) return {};
  native->PSGetShader(state.game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  native->PSSetShader(state.ours[index].Get(), nullptr, 0);
  if (!std::exchange(state.logged, true)) {
    renodx::utils::log::i(std::format("[Total War] First run: Fog Shadows: the fog's in-scattering {:08X} drawn with the rays.", FOG_SHADERS[index]));
  }
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
    auto& drawn_state = fog_shadows;
    const std::unique_lock drawn_lock(drawn_state.mutex);
    if (drawn_native != nullptr) {
      drawn_native->PSSetShader(drawn_state.game_shader.Get(), nullptr, 0);
    }
    drawn_state.game_shader.Reset();
  }};
};

// The fog's in-scattering in its other passes (without the transmittance, the low spec, the new fog): the game's own under Fog
// Shadows, said once in the log.
constexpr std::array<uint32_t, 10> OTHER_FOG_SHADERS = {0xA405C54B, 0xFB05A88A, 0x0945ADC5, 0xE9734D45, 0x7E7BE619,
                                                        0xCC1B200A, 0xC42BE764, 0x2349AA2B, 0xB9671779, 0x906F52CF};
constexpr auto OnOtherFogDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  static std::atomic<bool> logged = false;
  if (rt_sliders.fog_shadows != 0.f && !logged.load(std::memory_order_relaxed) && !logged.exchange(true)) {
    renodx::utils::log::w("[Total War] Fog Shadows: at these in-game fog settings the fog keeps the game's own shadows.");
  }
  return {};
};

// Only our shader's device (nullptr: the addon's end, DetachAddon).
void OnDestroyFogShadowsDevice(reshade::api::device* device) {
  if (device != nullptr && device->get_api() != reshade::api::device_api::d3d11) return;
  auto& state = fog_shadows;
  const std::unique_lock lock(state.mutex);
  if (device != nullptr && state.device != reinterpret_cast<ID3D11Device*>(device->get_native())) return;
  for (auto& shader : state.ours) shader.Reset();
  state.device = nullptr;
}

// A slider on the game's own shaders: each patched as the game creates it (after the render scale's patch: its hash still the
// game's), each of its draws given the slider's constants, the draw's own buffer back after it.
struct PatchedShaders {
  std::shared_mutex mutex;
  const char* name = "";
  uint32_t slot = 0;  // the constants'
  // All 0: the game's own bits.
  std::array<float, 4> (*constants)() = nullptr;
  // By the game's hash: its patched code, made at its first pipeline and kept for the ones made from it.
  std::unordered_map<uint32_t, std::vector<uint8_t>> patched;
  // Empty: not patched. Nothing: none of these shaders.
  std::optional<std::vector<uint8_t>> (*patch)(uint32_t hash, std::span<const uint8_t> code) = nullptr;
  ID3D11Device* device = nullptr;  // the buffer's (compared only)
  Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
  std::array<float, 4> uploaded = {};
  Microsoft::WRL::ComPtr<ID3D11Buffer> game_buffer;
};

// `SHADERS`' (hash, kind) entry of `hash` through `PATCH`.
template <const auto& SHADERS, auto PATCH>
std::optional<std::vector<uint8_t>> PatchOwn(uint32_t hash, std::span<const uint8_t> code) {
  const auto shader = std::ranges::find_if(SHADERS, [hash](const auto& entry) { return entry.hash == hash; });
  if (shader == SHADERS.end()) return std::nullopt;
  return PATCH(code, shader->kind);
}

// Fog Strength (fog_strength.hpp): the fog's last passes, every permutation.
PatchedShaders fog_strength_state = {
    .name = "Fog Strength",
    .slot = twpharaohdynasties::fog_strength::SLOT,
    .constants = [] -> std::array<float, 4> { return {shader_injection.fog_strength - 1.f, 0.f, 0.f, 0.f}; },
    .patch = &PatchOwn<twpharaohdynasties::fog_strength::SHADERS, twpharaohdynasties::fog_strength::Patch>,
};
// VFX Brightness and Fire Brightness (vfx_brightness.hpp): the lit particles and the point lights our own files don't replace.
PatchedShaders vfx_brightness_state = {
    .name = "VFX and Fire Brightness",
    .slot = twpharaohdynasties::vfx_brightness::SLOT,
    .constants = [] -> std::array<float, 4> {
      if (!IsHDRMode()) return {};
      return {shader_injection.vfxbasebrightness - 1.f, shader_injection.vfxfirebrightness - 1.f, 0.f, 0.f};
    },
    .patch = &PatchOwn<twpharaohdynasties::vfx_brightness::SHADERS, twpharaohdynasties::vfx_brightness::Patch>,
};
constexpr std::array<PatchedShaders*, 2> PATCHED_SHADERS = {&fog_strength_state, &vfx_brightness_state};

bool OnCreatePatchedPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                             const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    const uint32_t hash = twattila::view_share::OriginalHash(desc->code).value_or(renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    for (PatchedShaders* state : PATCHED_SHADERS) {
      const std::unique_lock lock(state->mutex);
      auto entry = state->patched.find(hash);
      if (entry == state->patched.end()) {
        auto patched = state->patch(hash, code);
        if (!patched.has_value()) continue;
        entry = state->patched.emplace(hash, std::move(*patched)).first;
        renodx::utils::log::i(std::format("[Total War] {}: shader {:08X} {}.", state->name, hash, (entry->second.empty() ? "not patched" : "patched")));
      }
      if (entry->second.empty()) break;
      twattila::view_share::Repatched(desc->code, entry->second.data(), hash);
      desc->code = entry->second.data();
      desc->code_size = entry->second.size();
      modified = true;
      break;
    }
  }
  return modified;
}

// Its data: the PATCHED_SHADERS entry.
constexpr auto OnPatchedDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& state = *command.template GetCallbackData<PatchedShaders*>();
  const std::unique_lock lock(state.mutex);
  const std::array<float, 4> constants = state.constants();
  if (state.device != device.Get()) {
    state.device = device.Get();
    state.buffer.Reset();
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = constants.data()};
    if (FAILED(device->CreateBuffer(&desc, &data, state.buffer.GetAddressOf()))) {
      renodx::utils::log::e(std::format("[Total War] {}: its buffer could not be created, the game's look stays.", state.name));
    }
    state.uploaded = constants;
  } else if (state.buffer != nullptr && state.uploaded != constants) {
    native->UpdateSubresource(state.buffer.Get(), 0, nullptr, constants.data(), 0, 0);
    state.uploaded = constants;
  }
  // Without our buffer the slot is empty for the draw (it reads 0), never another draw's.
  native->PSGetConstantBuffers(state.slot, 1, state.game_buffer.ReleaseAndGetAddressOf());
  native->PSSetConstantBuffers(state.slot, 1, state.buffer.GetAddressOf());
  // In finalize: a skipped draw runs it too, and Particle Resolution's (registered later) has drawn its edges again before it.
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
    auto& drawn_state = *drawn.template GetCallbackData<PatchedShaders*>();
    const std::unique_lock drawn_lock(drawn_state.mutex);
    if (drawn_native != nullptr) {
      drawn_native->PSSetConstantBuffers(drawn_state.slot, 1, drawn_state.game_buffer.GetAddressOf());
    }
    drawn_state.game_buffer.Reset();
  }};
};

// Their buffers' device (nullptr: the addon's end, DetachAddon).
void OnDestroyPatchedShadersDevice(reshade::api::device* device) {
  if (device != nullptr && device->get_api() != reshade::api::device_api::d3d11) return;
  for (PatchedShaders* state : PATCHED_SHADERS) {
    const std::unique_lock lock(state->mutex);
    if (device != nullptr && state->device != reinterpret_cast<ID3D11Device*>(device->get_native())) continue;
    state->buffer.Reset();
    state->game_buffer.Reset();
    state->device = nullptr;
  }
}

// Fog & Sky Smoothing (SKY_SMOOTH_SHADERS): with the row on, our copy of the legacy fog (its sky cube smoothed, Fog Strength
// from the same cb8) draws in place of the game's, which is bound again after it; off, the game's own bytes.
struct SkySmoothing {
  std::shared_mutex mutex;
  ID3D11Device* device = nullptr;  // ours' (compared only)
  std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, SKY_SMOOTH_SHADERS.size()> ours;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> game_shader;
};
SkySmoothing sky_smoothing;
constexpr auto OnSkySmoothDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (shader_injection.sky_smooth == 0.f || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  const size_t index = &command.template GetCallbackData<uint32_t>() - SKY_SMOOTH_SHADERS.data();
  const std::array<std::span<const uint8_t>, SKY_SMOOTH_SHADERS.size()> codes = {__0xD9F9A6C9, __0x51EC7FE0};
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& state = sky_smoothing;
  const std::unique_lock lock(state.mutex);
  if (state.device != device.Get()) {
    state.device = device.Get();
    for (size_t shader = 0; shader < codes.size(); ++shader) {
      if (FAILED(device->CreatePixelShader(codes[shader].data(), codes[shader].size(), nullptr, state.ours[shader].ReleaseAndGetAddressOf()))) {
        renodx::utils::log::e(std::format("[Total War] Fog & Sky Smoothing: shader {:08X} could not be created, the game's draws.", SKY_SMOOTH_SHADERS[shader]));
      }
    }
  }
  if (!state.ours[index]) return {};
  native->PSGetShader(state.game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  native->PSSetShader(state.ours[index].Get(), nullptr, 0);
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
    const std::unique_lock drawn_lock(sky_smoothing.mutex);
    if (drawn_native != nullptr) {
      drawn_native->PSSetShader(sky_smoothing.game_shader.Get(), nullptr, 0);
    }
    sky_smoothing.game_shader.Reset();
  }};
};

// Our shaders' device (nullptr: the addon's end, DetachAddon).
void OnDestroySkySmoothDevice(reshade::api::device* device) {
  if (device != nullptr && device->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(sky_smoothing.mutex);
  if (device != nullptr && sky_smoothing.device != reinterpret_cast<ID3D11Device*>(device->get_native())) return;
  for (auto& shader : sky_smoothing.ours) shader.Reset();
  sky_smoothing.game_shader.Reset();
  sky_smoothing.device = nullptr;
}

void SyncEarlyLoad() { twattila::engine_tests::SyncEarlyLoad(addon_module_handle, engine_tests); }
renodx::utils::settings::Setting* graphics_status = nullptr;
bool graphics_found = false;
bool dead_units_installed = false;


bool configured = false;
bool attached = false;
bool addon_registered = false;

}  // namespace

// Lifecycle /////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool) {
  auto peak = renodx::utils::swapchain::GetPeakNits(swapchain);
  if (!peak.has_value()) {
    peak = 1000.f;
  }

  // find and set
  for (auto& setting : settings) {
    if (setting->binding != &shader_injection.peak_white_nits) continue;
    setting->default_value = peak.value();
    setting->max = std::max(peak.value(), setting->max);
    setting->can_reset = true;
    break;
  }

  // settings[3]->default_value = renodx::utils::swapchain::ComputeReferenceWhite(peak.value());
}

// Ambient Occlusion Visibility Bitmask (twattila/ao_pass.hpp): the addon's own shader in place of the game's AO
// pass (whose replacement is the game's code only).
constexpr std::array<twattila::ao_pass::AmbientOcclusionDraw, 1> AO_DRAWS = {{
    {.shader_hash = 0xD42C3523, .bitmask = __ao_bitmask, .upsample = __ao_upsample},  // ssao01
}};

// DLAA / DLSS object motion (twattila/anti_aliasing.hpp, as Attila's): the game's shaders whose things move on
// their own and their motion versions (tools\tw\attila_motion\port_motion.py, GPU-checked by test_motion.py).
using twattila::anti_aliasing::MotionKind;
constexpr std::array<twattila::anti_aliasing::MotionShader, 38> MOTION_SHADERS = {{
    // The rigid_default family (walls, gates, props, arrows): 6A599241's vertex layout and position to the instruction.
    {.hash = 0x1ACBD907, .motion_shader = __motion_rigid_rigidambientmapground_6a59, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidambientmapground_6a59},
    {.hash = 0x07936F02, .motion_shader = __motion_unit_weighted_0793, .kind = MotionKind::UNIT},
    {.hash = 0x15389925, .motion_shader = __motion_unit_weighted_standard_4_feat_1538, .kind = MotionKind::UNIT},
    {.hash = 0x2A6B49A6, .motion_shader = __motion_grass_vfx_phar_grass_flame_ti_2a6b},
    // The campaign's palms and trees (rigidstandard vs40_main_campaign_trees): their sway at last frame's time.
    {.hash = 0x1C4B8681, .motion_shader = __motion_tree_rigidstandard_campaign_trees_1c4b},
    // Moved by the time and in no trace (12-22, the shader map): the pushed rigid objects, the four oceans (as Troy's), two flames.
    {.hash = 0x513D52B1, .motion_shader = __motion_rigid_vertexpush_513d, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_vertexpush_513d},
    {.hash = 0x1FEF98F9, .motion_shader = __motion_oldocean_ocean_1fef},
    {.hash = 0x5C5A5D8A, .motion_shader = __motion_ocean_deep_ocean2_5c5a, .kind = MotionKind::HISTORY, .history_textures = 0b1},
    {.hash = 0xE383E0D4, .motion_shader = __motion_ocean_shallow_ocean2_e383, .kind = MotionKind::HISTORY, .history_textures = 0b101},
    {.hash = 0xD23C2625, .motion_shader = __motion_ocean_coast_ocean2_d23c, .kind = MotionKind::HISTORY, .history_textures = 0b10101},
    {.hash = 0x2455E363, .motion_shader = __motion_grass_vfx_phar_fire_base_2455},
    {.hash = 0x80AFAC64, .motion_shader = __motion_grass_vfx_phar_house_flame_80af},
    // The standards on poles (phar_standard_dynamic, phar_banners_ and phar_cinematic_banners_standard_dynamic; in no trace):
    // their rows, time and wind last frame, as the flags.
    {.hash = 0x281A331A, .motion_shader = __motion_rigid_phar_standard_dynamic_281a, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_phar_standard_dynamic_281a},
    {.hash = 0x2C00FCA9, .motion_shader = __motion_rigid_phar_banners_standard_dynamic_2c00, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_phar_banners_standard_dynamic_2c00},
    {.hash = 0xAF88E0A3, .motion_shader = __motion_rigid_phar_cinematic_banners_af88, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_phar_cinematic_banners_af88},
    {.hash = 0x2C5A6427, .motion_shader = __motion_unit_weighted_standard_2_feat_2c5a, .kind = MotionKind::UNIT},
    // Cloth (phar_rigid_battle_cloth_wind) and flags (rigid_default_flag): their rows, time and wind last frame.
    {.hash = 0x2F2A0E7E, .motion_shader = __motion_rigid_cloth_wind_2f2a, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_cloth_wind_2f2a},
    {.hash = 0x3EF23291, .motion_shader = __motion_tree_troy_prefab_sky_cylinder_3ef2},
    {.hash = 0x475A8CDF, .motion_shader = __motion_unit_weighted_475a, .kind = MotionKind::UNIT},
    {.hash = 0x4A716936, .motion_shader = __motion_unit_weighted_4a71, .kind = MotionKind::UNIT},
    {.hash = 0x5CE17813, .motion_shader = __motion_unit_weighted_standard_2_feat_5ce1, .kind = MotionKind::UNIT},
    {.hash = 0x6061911B, .motion_shader = __motion_rigid_rigidtextureblend_6061, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidtextureblend_6061},
    {.hash = 0x621E86DD, .motion_shader = __motion_unit_weighted4_fur_alpha_621e, .kind = MotionKind::UNIT},
    {.hash = 0x6A599241, .motion_shader = __motion_rigid_rigidambientmapground_6a59, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidambientmapground_6a59},
    {.hash = 0x72BD9CFD, .motion_shader = __motion_unit_weighted_standard_4_feat_72bd, .kind = MotionKind::UNIT},
    // Banners (rigidtextureblend 2_bones): FF969484's skinning to the byte, only their UVs differ.
    {.hash = 0x76225B91, .motion_shader = __motion_unit_weighted_ff96, .kind = MotionKind::UNIT},
    {.hash = 0x88A29130, .motion_shader = __motion_sail_sailsymbol_88a2, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sailsymbol_88a2},
    {.hash = 0x8DE94E2F, .motion_shader = __motion_rigid_default_flag_8de9, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_default_flag_8de9},
    {.hash = 0x9BD142BD, .motion_shader = __motion_grass_vfx_phar_grass_flame_ti_9bd1},
    {.hash = 0xCB04CFA7, .motion_shader = __motion_rigid_rigidtextureblendwind_cb04, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidtextureblendwind_cb04},
    {.hash = 0xDB1EC9BA, .motion_shader = __motion_unit_weighted_standard_2_feat_db1e, .kind = MotionKind::UNIT},
    {.hash = 0xDD5D5694, .motion_shader = __motion_rope_rope_dd5d, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_rope_rope_dd5d},
    {.hash = 0xE7792B60, .motion_shader = __motion_tree_campaignvegetation_e779},
    {.hash = 0xED0BC391, .motion_shader = __motion_sail_sail_ed0b, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sail_ed0b},
    {.hash = 0xF704C8EC, .motion_shader = __motion_leaf_leaf_v3_f704},
    // The 8-bone models: translated with asm_to_hlsl.py --bits (in float registers fxc took the bone bytes for 0). WARP: test\tw_pharaoh.
    {.hash = 0xF81881EB, .motion_shader = __motion_unit_weightedcommon_f818, .kind = MotionKind::UNIT},
    {.hash = 0xF8FFE639, .motion_shader = __motion_unit_weighted_standard_2_feat_f8ff, .kind = MotionKind::UNIT},
    {.hash = 0xFF969484, .motion_shader = __motion_unit_weighted_ff96, .kind = MotionKind::UNIT},
}};

// Ray tracing's scene: 1ACBD907 (shaders__alphablend.xml and 87 other materials) draws the buildings, walls, clutter and the
// props blended into the terrain, and also the depth prefill again (6FDC1F3D, which binds a colour target: the 5BB18374 meshes, 498
// draws and 15.9 M indices in the six traces as 5BB18374's), the sea (water_troy 833E7963) and effects (vfx_spline_border 0051B762,
// ash 1B1F50CA). Only its G-buffer pixel shaders below are in the scene: the 26 the battle, siege and campaign traces drew
// (v58: the campaign's settlements and cliffs, D24616D0, 0.33 M triangles a frame, and 4 from the 2026-10-27 trace; tools\tw\pharaoh\v58\
// coverage.tsv), and the 18 other materials of the game's models that have a G-buffer (12-22, from the models in the packs; in no trace).
// Left out: skies and water. Cut out: CUT_OUT_MASKS; the others solid (no discard; a dither, t_dither.x; or a blend mask's test that can't
// fire: the three walls and terrain blends discard where 1 - mask.w x (1 - fade) or fade x mask.y is below 0, never for a
// texture's 0-1 values).
constexpr std::array<twattila::rt_scene::PixelMask, 44> BUILDING_MASKS = {{
    {.pixel_shader = 0x0119F5B9},  // rigid_default_alpha_test (t_diffuse.w, t1)
    {.pixel_shader = 0x0842DFD4},  // phar_rigid_battle_blendmask_3tex_walls_sett (t_mask_texture.w, can't fire)
    {.pixel_shader = 0x14C2986C},  // phar_rigid_battle_blendmask_4tex
    {.pixel_shader = 0x1ABDA979},  // phar_rigid_battle_blendmask_4tex_walls_uv2
    {.pixel_shader = 0x2296AAB0},  // rigid_building_emissive (all discarded where g_dynamic_light_scale <= 0.2; as Troy's D64BE263)
    {.pixel_shader = 0x23D56657},  // clutter_default
    {.pixel_shader = 0x246D4945},  // rigid_default_alpha_colorise (t_diffuse.w)
    {.pixel_shader = 0x2B2C6C82},  // rigid_default_colorize (t0 dither)
    {.pixel_shader = 0x2C625B86},  // phar_rigid_battle_blendmask_4tex_walls_sett
    {.pixel_shader = 0x3907635C},  // phar_rigid_battle_blendmask_3tex_statue
    {.pixel_shader = 0x48F4F02D},  // ice_test
    {.pixel_shader = 0x4E4C1961},  // rigid_emissive (t6 dither)
    {.pixel_shader = 0x509F97FB},  // phar_rigid_battle_blendmask_3tex_terrain
    {.pixel_shader = 0x538067F6},  // phar_rigid_battle_blendmask_3tex_walls (t_mask_texture.w, can't fire)
    {.pixel_shader = 0x59F0B843},  // phar_only_terrainblend
    {.pixel_shader = 0x5BB18374},  // phar_rigid_battle_blendmask_2tex_terrain (t_mask_texture.y, can't fire)
    {.pixel_shader = 0x5D8BE3B3},  // phar_rigid_battle_blendmask_1tex_color
    {.pixel_shader = 0x5F579E7F},  // rigid_default (t0 dither)
    {.pixel_shader = 0x730C5322},  // phar_rigid_battle_1tex (terrain blend)
    {.pixel_shader = 0x7758E0D6},  // rigid_building_default
    {.pixel_shader = 0x7B738C3C},  // rigid_building_terrain_blend (the vertex's COLOR.w, can't fire)
    {.pixel_shader = 0x80CDFC62},  // phar_rigid_battle_2blendmask_4tex_walls
    {.pixel_shader = 0x81DC17E9},  // phar_rigid_battle_blendmask_3tex_floor_sett
    {.pixel_shader = 0x85E52BED},  // phar_rigid_battle_blendmask_2tex
    {.pixel_shader = 0x8EFA45A0},  // phar_rigid_battle_blendmask_3tex_uv2_noise_sand
    {.pixel_shader = 0x97572547},  // phar_rigid_battle_blendmask_3tex
    {.pixel_shader = 0xA1FDD509},  // rigid_ethereal_standard (t_diffuse.w, t1)
    {.pixel_shader = 0xA5A850D3},  // phar_rigid_battle_blendmask_3tex_uv2
    {.pixel_shader = 0xA6C653E1},  // phar_rigid_building_default_colorise
    {.pixel_shader = 0xAC279A1B},  // phar_rigid_default_alpha (t_diffuse.w)
    {.pixel_shader = 0xB50D4F41},  // phar_rigid_default_alpha_colorize (t_diffuse.w)
    {.pixel_shader = 0xB70A6D8E},  // phar_rigid_battle_blendmask_2by2_walls_sett
    {.pixel_shader = 0xB87E0393},  // rigid_default_alpha (t_diffuse.w)
    {.pixel_shader = 0xBD9607C9},  // phar_rigid_battle_blendmask_3tex_terrain_uv2 (t_mask_texture.y, can't fire)
    {.pixel_shader = 0xC4349867},  // phar_rigid_battle_blendmask_2tex_walls
    {.pixel_shader = 0xC835A077},  // phar_rigid_building_default
    {.pixel_shader = 0xD24616D0},  // phar_rigid_campaign_blendmask_2tex_terrain (the campaign's settlements, cliffs)
    {.pixel_shader = 0xD3F10060},  // basic
    {.pixel_shader = 0xDA463103},  // phar_rigid_battle_1tex_ambient
    {.pixel_shader = 0xE25FD05C},  // phar_rigid_battle_blendmask_3tex_sand
    {.pixel_shader = 0xE613DD2C},  // phar_rigid_battle_2blendmask_4tex_walls_sett
    {.pixel_shader = 0xEA4AF236},  // phar_rigid_battle_blendmask_4tex_walls
    {.pixel_shader = 0xF69D906C},  // phar_rigid_battle_blendmask_2tex_uv2
    {.pixel_shader = 0xF7040CEE},  // phar_rigid_battle_1tex_sett
}};

// Light Bounce (twattila/light_bounce.hpp): directionallight.hlsl's sun light draws (standard and skin lighting
// models), with the camera at b1 and the G-buffer's channels 1-4 from their first slot.
// Ray tracing's scene (twattila/rt_scene.hpp; tools\tw\rt_port.py): the main view's terrain, rigid objects, tree
// branches and leaves, units, grass, far tree cards, cloth and flags, and their capture versions (world positions; leaves,
// grass and cards also UVs).
// The floating unit banners (rigidtextureblend, 2 bones) stay out: the game gives them no shadow. So do the far forest's
// blocks (rigidtreebillboard vs40_main_block FE92BA2D): cards facing the camera with no shadow-pass draw, the forest's
// shadow there the game's kept baked map.
// The sprite soldiers' G-buffer pixel shader (imposter ps40_main_gbuffer): their scene draws (SCENE_SHADERS' imposter rows).
constexpr std::array<twattila::rt_scene::PixelMask, 1> IMPOSTER_MASKS = {{{.pixel_shader = 0x03D4B559}}};
// The campaign's trees (rigidcampaigntrees vs40_main 16D14106) and their G-buffer E924C902: it discards where t0.w x a dissolve
// map falls below the distance fade, and again against the angle to the camera (Troy's 07295514 instruction for instruction,
// the fade at cb1 there cb0); the rays cut at t0.w alone (the helper's 0.5), as Troy's.
constexpr std::array<twattila::rt_scene::PixelMask, 1> CAMPAIGN_TREE_MASKS = {{{.pixel_shader = 0xE924C902, .slot = 0}}};
// The campaign's trees and plants (rigidcampaignvegetation vs40_main E7792B60): its one G-buffer, EB0089B4, discards below 0.5
// of its diffuse map's alpha (t2.w at (TEXCOORD0.w, TEXCOORD1.w)), Troy's 74B2E609's test; its MSAA G-buffer 191C5CCD stays
// out (no rays under the game's MSAA), and so does its z-prefill B39D02A5 (the same draw again).
constexpr std::array<twattila::rt_scene::PixelMask, 1> VEGETATION_MASKS = {{{.pixel_shader = 0xEB0089B4, .slot = 2}}};
constexpr std::array<twattila::rt_scene::SceneShader, 60> SCENE_SHADERS = {{
    {.hash = 0x377DE0D5, .capture_shader = __rt_capture_terrain_geom_new, .terrain = true},
    {.hash = 0xDCC840AF, .capture_shader = __rt_capture_terrain_custom_material, .terrain = true},
    {.hash = 0xFAB7BA95, .capture_shader = __rt_capture_terrain_custom, .terrain = true},
    // The campaign's ground meshes that take no height map (geometry_41_global, its pixel shader 1E864815), up to 43 draws a frame in
    // all 13 traces with it.
    {.hash = 0x026CBC61, .capture_shader = __rt_capture_terrain_global, .terrain = true},
    {.hash = 0x1ACBD907, .capture_shader = __rt_capture_rigid_default, .rows_shader = __motion_record_rigid_rigidambientmapground_6a59,
     .cut_out_shader = __rt_capture_rigid_default_cut_out, .clip_cut_outs = true, .pixel_masks = BUILDING_MASKS},
    {.hash = 0x6A599241, .capture_shader = __rt_capture_rigid_standard, .rows_shader = __motion_record_rigid_rigidambientmapground_6a59,
     .cut_out_shader = __rt_capture_rigid_standard_cut_out, .clip_cut_outs = true},
    // The campaign's palms and trees (rigidstandard vs40_main_campaign_trees): 6A599241's vertex shader and instance rows, then
    // an x / z sway of at most 0.12 m x g_wind_vegetation_multiplier (left out: still); B97AD7BC cuts out t0.w x the fade below 0.505.
    {.hash = 0x1C4B8681, .capture_shader = __rt_capture_rigid_standard_cut_out, .rows_shader = __motion_record_rigid_rigidambientmapground_6a59,
     .foliage = true, .still = true},
    {.hash = 0x6061911B, .capture_shader = __rt_capture_rigid_blend, .rows_shader = __motion_record_rigid_rigidtextureblend_6061},
    {.hash = 0xCB04CFA7, .capture_shader = __rt_capture_rigid_blend_wind, .rows_shader = __motion_record_rigid_rigidtextureblendwind_cb04},
    {.hash = 0x513D52B1, .capture_shader = __rt_capture_rigid_vertexpush},
    // Branches blend two sets of instance rows (v8-v10, v11-v13 by v6.xy): every frame as drawn, never placed.
    {.hash = 0x4A82B8C2, .capture_shader = __rt_capture_branch, .cut_out_shader = __rt_capture_branch_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    {.hash = 0xF704C8EC, .capture_shader = __rt_capture_leaf, .foliage = true},
    // Far trees' cards (rigidtreebillboard vs40_main): turned to the sun, their alpha at t3 (t0 dissolve, t1 dither).
    {.hash = 0x97C53219, .capture_shader = __rt_capture_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 3},
    // The campaign's far trees (campaigntreebillboards 0xCE5AA8D1, Troy's DF8EAF69 at 0.47 x: no shadow-pass draw, so only with Far
    // Tree Shadows): turned to the sun, their alpha 7CB58C1B's t0 (below 0.5 discarded). Its vertex shader reads the shroud at t0.
    {.hash = 0xCE5AA8D1, .capture_shader = __rt_capture_campaign_billboard, .dynamic = true, .foliage = true, .sun_facing = true, .sun_slot = 1, .far_tree = true},
    // The campaign's trees (rigidcampaigntrees vs40_main 16D14106; in no trace, level B): Troy's 07321725 line for line, its
    // capture (rigid, instanced, rows in POSITION1-3, no wind; the UV o3.xy of E924C902's t0 test). WARP: test\tw_pharaoh.
    {.hash = 0x16D14106, .capture_shader = __rt_capture_campaign_trees, .foliage = true, .pixel_masks = CAMPAIGN_TREE_MASKS},
    // The campaign's trees and plants in view (rigidcampaignvegetation vs40_main E7792B60; in no trace, level B), every frame as
    // drawn (their wind and their lean toward a high camera): Troy's 04C7C807 capture made again from Pharaoh's bytes (the same
    // code, the wind constants at other offsets). Out of view: their shadow pass 3368E9E7 below. WARP: test\tw_pharaoh.
    {.hash = 0xE7792B60, .capture_shader = __rt_capture_campaign_vegetation, .dynamic = true, .foliage = true, .pixel_masks = VEGETATION_MASKS},
    // Cloth (phar_rigid_battle_cloth_wind) and flags (rigid_default_flag): sheets moved by the time and the wind, every frame.
    // The cloth's 5277CF9F is cut out by its t0 (CUT_OUT_MASKS); its other G-buffer 97850C83 cuts by a mask's red channel: solid.
    {.hash = 0x2F2A0E7E, .capture_shader = __rt_capture_cloth_wind, .dynamic = true, .thin = true,
     .cut_out_shader = __rt_capture_cloth_wind_cut_out, .clip_cut_outs = true},
    {.hash = 0x8DE94E2F, .capture_shader = __rt_capture_flag, .dynamic = true, .thin = true},
    // The dynamic standards (phar_standard_dynamic 281A331A; in no trace, level B): as the flags, their cloth cut out by B34D7EDD's t2.
    // Their twins 2C00FCA9 and AF88E0A3 stay out: the game gives them no shadow draw. Card test: test\tw_pharaoh.
    {.hash = 0x281A331A, .capture_shader = __rt_capture_standard_dynamic, .dynamic = true, .thin = true,
     .cut_out_shader = __rt_capture_standard_dynamic_cut_out, .clip_cut_outs = true},
    // The campaign's mountains (phar_rigid_campaign_blendmask_3tex_terrain 58733DB8, pixel shaders BB549180 and the snow's
    // 800F8905; 10 draws a frame at most in the traces): each stands on the height map under it, so every frame as drawn.
    {.hash = 0x58733DB8, .capture_shader = __rt_capture_campaign_mountain, .dynamic = true},
    // Sails (sail vs40_main) and ropes (rope vs40_main): moved by the CPU, captured every frame as Attila's sails (their world
    // positions from the game's code, make_wind_motion_vs.py :world; WARP: motion_warp, warp_tests\pharaoh\par_p\run_sail_rope).
    // In no trace (level B): the sail symbols (88A29130, a decal on the sail) stay out.
    {.hash = 0xED0BC391, .capture_shader = __rt_capture_sail, .dynamic = true, .thin = true},
    {.hash = 0xDD5D5694, .capture_shader = __rt_capture_rope, .dynamic = true, .thin = true},
    // The placed ropes (rope vs40_main_rigid 655AB38D; in no trace, level B): instance rows, then turned toward the camera in view
    // space and projected; captured as Attila's 3926A823 (make_wind_motion_vs.py :world_view: that view-space point back to the
    // world through inv_view), solid, every frame as drawn, under Rarer Objects in the Rays. WARP: test\tw_pharaoh.
    {.hash = 0x655AB38D, .capture_shader = __rt_capture_rope_rigid, .dynamic = true, .held_row = &rays_untraced_casters_row},
    {.hash = 0xFF969484, .capture_shader = __rt_capture_unit, .cut_out_shader = __rt_capture_unit_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    {.hash = 0x4A716936, .capture_shader = __rt_capture_unit_4_bones, .cut_out_shader = __rt_capture_unit_4_bones_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    {.hash = 0x475A8CDF, .capture_shader = __rt_capture_unit_dismember, .cut_out_shader = __rt_capture_unit_dismember_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    {.hash = 0x07936F02, .capture_shader = __rt_capture_unit_4_bones_dismember, .cut_out_shader = __rt_capture_unit_4_bones_dismember_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    // The fur-clad units (weighted4_fur_alpha vs40_main_4_bones_fur 621E86DD: the 4-bone skinning plus the fur's sway; in no
    // trace, level B), as Troy's EE95696C: solid, as the other units. WARP: test\tw_pharaoh.
    {.hash = 0x621E86DD, .capture_shader = __rt_capture_unit_4_bones_fur, .cut_out_shader = __rt_capture_unit_4_bones_fur_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    // The feathered helmets, horse armour and chariots (weighted_standard_2 / _4_feather_helmets, weighted_standard_2_feather, whole and
    // dismembered; in no trace, level B): the game's skinning, their cards cut out as their G-buffers clip (CUT_OUT_MASKS). Card
    // test: test\tw_pharaoh.
    {.hash = 0x2C5A6427, .capture_shader = __rt_capture_unit_feather_helmets, .dynamic = true,
     .cut_out_shader = __rt_capture_unit_feather_helmets_cut_out, .clip_cut_outs = true},
    {.hash = 0x5CE17813, .capture_shader = __rt_capture_unit_feather_helmets_dismember, .dynamic = true,
     .cut_out_shader = __rt_capture_unit_feather_helmets_dismember_cut_out, .clip_cut_outs = true},
    {.hash = 0x72BD9CFD, .capture_shader = __rt_capture_unit_feather_helmets_4_bones, .dynamic = true,
     .cut_out_shader = __rt_capture_unit_feather_helmets_4_bones_cut_out, .clip_cut_outs = true},
    {.hash = 0x15389925, .capture_shader = __rt_capture_unit_feather_helmets_4_bones_dismember, .dynamic = true,
     .cut_out_shader = __rt_capture_unit_feather_helmets_4_bones_dismember_cut_out, .clip_cut_outs = true},
    {.hash = 0xDB1EC9BA, .capture_shader = __rt_capture_unit_feather, .dynamic = true,
     .cut_out_shader = __rt_capture_unit_feather_cut_out, .clip_cut_outs = true},
    {.hash = 0xF8FFE639, .capture_shader = __rt_capture_unit_feather_dismember, .dynamic = true,
     .cut_out_shader = __rt_capture_unit_feather_dismember_cut_out, .clip_cut_outs = true},
    // The 8-bone models (weightedcommon vs40_main_8_bones F81881EB: 8 bone indices packed two to a uint; in no trace, level B):
    // solid, as the other units. WARP: test\tw_pharaoh.
    {.hash = 0xF81881EB, .capture_shader = __rt_capture_unit_8_bones, .cut_out_shader = __rt_capture_unit_8_bones_cut_out, .clip_cut_outs = true,
     .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true},
    {.hash = 0xE710D4E7, .capture_shader = __rt_capture_grass_e710, .dynamic = true, .foliage = true, .grass = true},
    // The shadow pass's casters (pass 6 of tools\tw\pharaoh\phase2.md, into the 2 x 2 atlas): what is out of the main view still casts
    // there (rt_outside_view.gs_5_0.hlsl: the game's own draws, world positions from their vertex shaders' outputs). Every frame as drawn;
    // solid but for their alpha-tested materials (props and campaign trees: DC5FE525 with PS 985F8494), leaves and far cards cut out by their
    // shadow pixel shaders' masks (6CA31B12 t0, 31718466 t2). No sprite soldiers: none drawn in any trace.
    // The cut-out ones carry [OURS OP-234: no opacity micromaps for now: they are streamed out through a geometry shader; NVIDIA bakes them for
    // moving meshes too (dxvk-remix rtx_opacity_micromap_manager.cpp:1106: only sprite sheets and scrolling textures are left out)].
    {.hash = 0x67E28AF9, .terrain = true, .dynamic = true, .cascade_keep = __rt_outside_view_world, .cascade_farthest = true},
    // The campaign's ground in the shadow pass (in 12 to 13 of 13 traces), Troy's 0D70D820, 38232691 and 86308DEA: the tiles write the world
    // at TEXCOORD0; the tiles with a mesh of their own (FAB7BA95's formula to the letter) and the meshes without a height map (026CBC61's)
    // write SV_Position alone, so their main pass's capture version runs in their place.
    {.hash = 0x0B28E4BC, .terrain = true, .dynamic = true, .cascade_keep = __rt_outside_view_world, .cascade_farthest = true},
    {.hash = 0xBDC503B1, .capture_shader = __rt_capture_terrain_custom, .terrain = true, .dynamic = true, .cascade_keep = __rt_outside_view_world, .cascade_world = true, .cascade_farthest = true},
    {.hash = 0x35D229C0, .capture_shader = __rt_capture_terrain_global, .terrain = true, .dynamic = true, .cascade_keep = __rt_outside_view_world, .cascade_world = true, .cascade_farthest = true},
    {.hash = 0xDC5FE525, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_world_uv},
    // The campaign's mountains and the dynamic standards (their outputs DC5FE525's).
    {.hash = 0x5DC7A874, .dynamic = true, .cascade_keep = __rt_outside_view_world},
    {.hash = 0x85086BAE, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_world_uv},
    {.hash = 0xBC8DA38B, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    // weighted vs40_shadow_4_bones: the campaign's characters (its outputs BC8DA38B's).
    {.hash = 0xABD5FCB0, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x731EF7DD, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x039A9620, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    // The feathered units' shadow draws (its outputs BC8DA38B's); their limit 0.5, as their main pass's.
    {.hash = 0x6EBC9C88, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0xA418E122, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x89730241, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x7C4E83E6, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x8607E8D6, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x3AEBF04A, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_unit_uv},
    {.hash = 0x5AFB107C, .clip_cut_outs = true, .cut_out_row = &twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row, .dynamic = true, .cascade_keep = __rt_outside_view_branch_uv},
    {.hash = 0xA709F459, .dynamic = true, .foliage = true, .cascade_keep = __rt_outside_view_leaf},
    {.hash = 0xEB2A56A1, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 2, .cascade_keep = __rt_outside_view_card},
    // The campaign's trees and plants in the shadow pass (rigidcampaignvegetation vs40_shadow; ATN's 2026-11-14 campaign trace
    // ATN_UP_181940: 1 of 24): Warhammer II's 7D979F60 with its wind constants elsewhere (the same outputs and writes; shadow PS
    // C7350ED5 = its 5906CF6E): TEXCOORD0 the world, TEXCOORD1 the UV of the t0 test (alpha below 0.5). WARP on its own bytes:
    // tools\tw\warp_tests\outside_view_pharaoh_veg.
    {.hash = 0x3368E9E7, .dynamic = true, .foliage = true, .cascade_keep = __rt_outside_view_world_uv},
    // The campaign's palms and trees again (1C4B8681, its main pass's row above): the shadow pass draws them with the same vertex and pixel
    // shader, so this second row is for its draws alone (the first asks for a colour target, this one for the shadow atlas). TEXCOORD0 the
    // world with the sway, TEXCOORD1 the UV of B97AD7BC's t0. In 4 of 14 campaign traces, up to 90 trees a cascade. WARP: test\tw_pharaoh.
    {.hash = 0x1C4B8681, .dynamic = true, .foliage = true, .cascade_keep = __rt_outside_view_world_uv},
    // The campaign's trees in the shadow pass (rigidcampaigntrees vs40_shadow 81696642; in no trace, level B): Troy's 5192C0BA
    // line for line, COLOR0 first, then TEXCOORD0 the world, TEXCOORD1 the UV of E924C902's t0 test: Troy's RT_WORLD_UV + RT_COLOUR.
    {.hash = 0x81696642, .dynamic = true, .foliage = true, .cascade_keep = __rt_outside_view_colour_world_uv},
    // The sprite soldiers (imposter vs40_main_gs: points its gs_main turns into cards; in no trace, level B): streamed out through
    // twattila/rt_capture_imposter_gs in place of gs_main (SceneShader::capture_geometry_shader), the card turned to the sun; only
    // the G-buffer draw (ps40_main_gbuffer 03D4B559: its t0's alpha the cut-out, from 0.376), as Sprite Soldier Shadows
    // (Experimental, off). WARP against the game's bytes: test/tw_rays_captures (370A7440 + 27A16995).
    {.hash = 0x370A7440, .dynamic = true, .foliage = true, .sun_facing = true, .capture_geometry_shader = __rt_capture_imposter_gs, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT, .pixel_masks = IMPOSTER_MASKS},
}};

// The screen-space shadows' Light Through Banners: the siege's cloth (phar_rigid_battle_cloth_wind, PS 5277CF9F and 97850C83)
// and flags (rigid_default_flag, PS 369C9E2E), as in the rays; both VS write SV_Position at o0. The banners (76225B91) stay
// out as there: the game draws them unlit (material 10) and gives them no shadow.
constexpr std::array<twattila::screen_space_shadows::ThinShader, 2> THIN_SHADERS = {{{.hash = 0x2F2A0E7E}, {.hash = 0x8DE94E2F}}};

// The interface's shaders that get their 0..1 limit back (twattila/ui_limit.hpp).
constexpr std::array<uint32_t, 11> UI_LIMIT_SHADERS = {
    0x59B1CBCD,  // Winds of Magic globe
    0xDB307204,  // ring around a round button
    0xD0AD8EA7,  // sepia
    0x16CF2D09,  // greyscale
    0x1FC0E854,  // drop shadow
    0x65EE10EC,  // fading picture
    0x9BC5E054,  // one colour
    0xA2100C7D,  // fading picture, without its own alpha
    0xB8CA1D74,  // smoke overlay
    0xE21FD113,  // fading greyscale
    0xE54FD9C9,  // vertical colour spread
};

// Water Clarity and Water Caustics (twattila/water_effects.hpp): every water pixel shader of the dump (battle and campaign sea,
// lake and river, the water props; ps_5_0 and ps_4_1), each a material water (its colour from its own constants, no
// g_sea_bed_light_scatter). Their absorption is exp2(-depth x opacity), no log2(e): Clarity scales the mul that reads the
// opacity, cb4[3].w (sea, lake, props), cb5[3].w (the campaign's sea), cb3[45].w / cb2[45].w (the campaign's big river) or the
// river's COLOR2.w (v11.w). The caustics after the refraction's colour sample, off in the campaign (its world a twentieth of a
// battle's). WARP: tools\tw\warp_tests\pharaoh\water_v58 (neutral: the game's bits).
constexpr std::array<twattila::water_effects::WaterShader, 84> WATER_SHADERS = {{
    {.hash = 0x4CA0D9CC, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_high (traced), shadows
    {.hash = 0x833E7963, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_ultra (traced), shadows
    {.hash = 0x3CD44028, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {3, 45}, .component = 3}},  // campaign_big_river (traced), shadows
    {.hash = 0x9CDEAD46, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_ultra (traced), shadows
    {.hash = 0xEA3E9B00, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_high (traced), shadows
    {.hash = 0xC0BB9ECD, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_high, baked shadows
    {.hash = 0x90FCD47D, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_high, shadows
    {.hash = 0xDFCFDDDA, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_high, ps_4_1
    {.hash = 0xC55527DC, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_lake_high, no shadows
    {.hash = 0x234461B2, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_low, baked shadows
    {.hash = 0xD1702CFD, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_low, shadows
    {.hash = 0x978EAE9D, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_low, ps_4_1
    {.hash = 0x87C837D8, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_lake_low, no shadows
    {.hash = 0xFEB833DF, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_medium, baked shadows
    {.hash = 0xECF83F6B, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_medium, shadows
    {.hash = 0xE9FFBC55, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_lake_medium, ps_4_1
    {.hash = 0xEBBDB926, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_lake_medium, no shadows
    {.hash = 0xD08BF83F, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_high, baked shadows
    {.hash = 0x751065E4, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_high, ps_4_1
    {.hash = 0x06AA4824, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_high, no shadows
    {.hash = 0x28D418E2, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_low, baked shadows
    {.hash = 0x2AA4BAC8, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_low, shadows
    {.hash = 0x820579C1, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_low, ps_4_1
    {.hash = 0x112CDE4F, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_low, no shadows
    {.hash = 0x59EA33F4, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_medium, baked shadows
    {.hash = 0xB8D6EB67, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_medium, shadows
    {.hash = 0x27491210, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_medium, ps_4_1
    {.hash = 0x8E65BEFE, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 1, .index = {11, 0}, .component = 3}},  // battle_river_medium, no shadows
    {.hash = 0xA6DFC83D, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_high, baked shadows
    {.hash = 0xCF54FA00, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_high, shadows
    {.hash = 0xD17905E5, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_high, ps_4_1
    {.hash = 0xD21493DF, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_sea_high, no shadows
    {.hash = 0xD1A66D4F, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_low, baked shadows
    {.hash = 0x0542C2C1, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_low, shadows
    {.hash = 0x90DBDB4A, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_low, ps_4_1
    {.hash = 0x7EE4F042, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_sea_low, no shadows
    {.hash = 0x18ED5955, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_medium, baked shadows
    {.hash = 0x4ADA697D, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_medium, shadows
    {.hash = 0x73F12E9C, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_medium, ps_4_1
    {.hash = 0x0E377DF0, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_sea_medium, no shadows
    {.hash = 0x591DC261, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_ultra, baked shadows
    {.hash = 0x0F82AFC8, .world_input = 1, .refraction_slot = 7, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // battle_sea_ultra, ps_4_1
    {.hash = 0xB9977DF2, .world_input = 1, .refraction_slot = 4, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // battle_sea_ultra, no shadows
    {.hash = 0x1FA8BC8E, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {3, 45}, .component = 3}},  // campaign_big_river, baked shadows
    {.hash = 0xD3909EC5, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {3, 45}, .component = 3}},  // campaign_big_river, ps_4_1
    {.hash = 0xD5521C8E, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {2, 45}, .component = 3}},  // campaign_big_river, no shadows
    {.hash = 0x34E357C3, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 6, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_high, baked shadows
    {.hash = 0xD865AA3E, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_high, shadows
    {.hash = 0x192B07D0, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_high, ps_4_1
    {.hash = 0x305EC4CB, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 4, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // campaign_lake_high, no shadows
    {.hash = 0x0E930C0C, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 6, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_low, baked shadows
    {.hash = 0xC51A1203, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_low, shadows
    {.hash = 0xB4823E2F, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_low, ps_4_1
    {.hash = 0xE8D2D529, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 4, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // campaign_lake_low, no shadows
    {.hash = 0x4DCD1A00, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 6, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_medium, baked shadows
    {.hash = 0x52B3C97F, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_medium, shadows
    {.hash = 0x07FB971D, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_lake_medium, ps_4_1
    {.hash = 0x07DBF004, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 4, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // campaign_lake_medium, no shadows
    {.hash = 0xCF051012, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_high, baked shadows
    {.hash = 0x6DB6D751, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_high, shadows
    {.hash = 0x87BEF758, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_high, ps_4_1
    {.hash = 0xBF868CB7, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_sea_high, no shadows
    {.hash = 0x68C9F797, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_low, baked shadows
    {.hash = 0xD3E14854, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_low, shadows
    {.hash = 0x762EFE50, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_low, ps_4_1
    {.hash = 0xF64DBB81, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_sea_low, no shadows
    {.hash = 0xC0804990, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_medium, baked shadows
    {.hash = 0x3CD00F55, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_medium, shadows
    {.hash = 0x66E7C0C3, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_medium, ps_4_1
    {.hash = 0x18794243, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_sea_medium, no shadows
    {.hash = 0x88927D58, .world_input = 1, .refraction_slot = 5, .caustics = false, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_ultra, baked shadows
    {.hash = 0x9DC3974A, .world_input = 1, .refraction_slot = 6, .caustics = false, .normal_slot = 8, .material_water = true, .opacity = {.type = 8, .index = {5, 3}, .component = 3}},  // campaign_sea_ultra, ps_4_1
    {.hash = 0x61417411, .world_input = 1, .refraction_slot = 3, .caustics = false, .normal_slot = 5, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // campaign_sea_ultra, no shadows
    {.hash = 0x24927A16, .world_input = 1, .refraction_slot = 5, .normal_slot = 6, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_high, baked shadows
    {.hash = 0x1090D22F, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_high, ps_4_1
    {.hash = 0xC93FE38F, .world_input = 1, .refraction_slot = 3, .normal_slot = 4, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // water_prop_high, no shadows
    {.hash = 0xE6F30447, .world_input = 1, .refraction_slot = 5, .normal_slot = 6, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_low, baked shadows
    {.hash = 0x1B7C80C7, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_low, shadows
    {.hash = 0x33A766A2, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_low, ps_4_1
    {.hash = 0xC0195CC3, .world_input = 1, .refraction_slot = 3, .normal_slot = 4, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // water_prop_low, no shadows
    {.hash = 0x05189050, .world_input = 1, .refraction_slot = 5, .normal_slot = 6, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_med, baked shadows
    {.hash = 0x1F097D7C, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_med, shadows
    {.hash = 0x9476688A, .world_input = 1, .refraction_slot = 6, .normal_slot = 7, .material_water = true, .opacity = {.type = 8, .index = {4, 3}, .component = 3}},  // water_prop_med, ps_4_1
    {.hash = 0xF45F002E, .world_input = 1, .refraction_slot = 3, .normal_slot = 4, .material_water = true, .opacity = {.type = 8, .index = {3, 3}, .component = 3}},  // water_prop_med, no shadows
}};

// The game's passes that read render-size textures at the display's size (texture slots), below 100%. The glow bright
// pass (after DLSS, VS 31C49ED2's uv 0-1 over the display) also reads the campaign's clouds at t0 (t_shroud_clouds, the
// shroud's half-size buffer drawn by 5EB2FDE8; a 1024 x 1024 stand-in in battles, its read gated off there), so its t1
// says whether the share applies. The AO blurs (7F637259 / BFD285BD) are replaced (shaders/ssao_blur.hlsli): a region
// read scaled their taps with their uv. The building pools (phar_building_water_01 ps_main_deferred_opaque_gbuffer, in no trace)
// read t_ssao at the view's uv (SV_Position x c29.zw): WARP tools\tw\warp_tests\pharaoh\scale_v61.
// The overlays' readers, as Attila's (twattila/addon.cpp RENDER_SCALE_READS): the overlays are drawn by the main camera into
// display-sized targets, so below 100% into their render share; the ocean reads them at the uv its vertex shader projects,
// the sun (slm) and the campaign's planes through g_overlay_view_projection: no camera chain view_share finds. Their share
// only while the overlay is display-sized or a halving (else as at 100%). Census: tools/tw/round_notes/bugs_1117/bug4_census.py.
constexpr std::array<twattila::view_share::RegionRead, 52> RENDER_SCALE_READS = {{
    // The water refraction, a half-size pass drawn whole (its readers: view_share::REFRACTION_TEXTURES): bent reads end at its
    // edge as at 100%, not in the part the render scale leaves undrawn.
    {.shader_hash = 0xF5100D9F, .slots = 0b1, .whole = true},  // 4 channels
    {.shader_hash = 0x14429C99, .slots = 0b110, .whole = true},  // 3 channels
    {.shader_hash = 0x57E5140E, .slots = 0b111, .size_slot = 1},  // glow bright pass
    {.shader_hash = 0x03B9CEFE, .slots = uint64_t{1} << 12},     // building water, shadows (ps_4_1)
    {.shader_hash = 0x9D28319F, .slots = uint64_t{1} << 12},     // building water, shadows
    {.shader_hash = 0x40154AD7, .slots = uint64_t{1} << 9},      // building water
    {.shader_hash = 0xAC04E623, .slots = uint64_t{1} << 11},     // building water, baked shadows
    // ocean: the colour overlays.
    {.shader_hash = 0x522CD35E, .slots = 0b1100000000000},  // ocean ps40_main_high (gather_4_1)
    {.shader_hash = 0x529C9815, .slots = 0b1100000000000},  // ocean ps40_main_high (fetch4)
    {.shader_hash = 0x53D766F4, .slots = 0b1100000000},  // ocean ps40_main_high
    {.shader_hash = 0xC3A6469B, .slots = 0b11000000},  // ocean ps40_main_low (baked shadows)
    {.shader_hash = 0xDE763C21, .slots = 0b110000000000},  // ocean ps40_main_high (baked shadows)
    {.shader_hash = 0xFA3B674B, .slots = 0b11000000},  // ocean ps40_main_low (gather_4_1)
    // directionallight slm: the overlay.
    {.shader_hash = 0x24FD1318, .slots = 0b100000000000000000000},  // directionallight ps41_slm_interior_ms (fetch4)
    {.shader_hash = 0x40BE26E9, .slots = 0b100000000000000000},  // directionallight ps40_slm_highdef
    {.shader_hash = 0x4CA2F7BA, .slots = 0b100000000000000000},  // directionallight ps41_slm_interior_ms
    {.shader_hash = 0x5FF8081D, .slots = 0b10000000000000000000},  // directionallight ps40_slm_highdef (baked shadows)
    {.shader_hash = 0x6AFC2ACA, .slots = 0b100000000000000000000},  // directionallight ps41_slm_edges_ms (gather_4_1)
    {.shader_hash = 0x8213B16B, .slots = 0b10000000000000000000},  // directionallight ps41_slm_interior_ms (baked shadows)
    {.shader_hash = 0xA3EA9117, .slots = 0b100000000000000000},  // directionallight ps41_slm_edges_ms
    {.shader_hash = 0xC69A7EEB, .slots = 0b10000000000000000000},  // directionallight ps41_slm_edges_ms (baked shadows)
    {.shader_hash = 0xC701CDD0, .slots = 0b100000000000000000000},  // directionallight ps41_slm_interior_ms (gather_4_1)
    {.shader_hash = 0xE5A6A379, .slots = 0b100000000000000000000},  // directionallight ps41_slm_edges_ms (fetch4)
    {.shader_hash = 0xF883F5B2, .slots = 0b100000000000000000000},  // directionallight ps40_slm_highdef (fetch4)
    {.shader_hash = 0xFA856110, .slots = 0b100000000000000000000},  // directionallight ps40_slm_highdef (gather_4_1)
    // the campaign's sea, shroud plane and map quad: the overlay.
    {.shader_hash = 0x0D00CD39, .slots = 0b10000000000},  // shroud_plane troy_shroud_ps_ms2 (baked shadows)
    {.shader_hash = 0x18794243, .slots = 0b10000},  // water ps_campaign_sea_medium
    {.shader_hash = 0x1C948106, .slots = 0b10000000000},  // shroud_plane troy_shroud_ps_ms1 (baked shadows)
    {.shader_hash = 0x1FA8BC8E, .slots = 0b1000000},  // phar_campaign_big_river ps_campaign_big_river (baked shadows)
    {.shader_hash = 0x3CD00F55, .slots = 0b10000000},  // water ps_campaign_sea_medium (fetch4)
    {.shader_hash = 0x3CD44028, .slots = 0b10000000},  // phar_campaign_big_river ps_campaign_big_river (fetch4)
    {.shader_hash = 0x40084EFF, .slots = 0b10000000000},  // shroud_plane troy_shroud_ps_ms1 (gather_4_1)
    {.shader_hash = 0x61417411, .slots = 0b10000},  // water ps_campaign_sea_ultra
    {.shader_hash = 0x66E7C0C3, .slots = 0b10000000},  // water ps_campaign_sea_medium (gather_4_1)
    {.shader_hash = 0x68C9F797, .slots = 0b1000000},  // water ps_campaign_sea_low (baked shadows)
    {.shader_hash = 0x6DB6D751, .slots = 0b10000000},  // water ps_campaign_sea_high (fetch4)
    {.shader_hash = 0x7513D88C, .slots = 0b1000000},  // campaignmapquadonly fragment_shader
    {.shader_hash = 0x762EFE50, .slots = 0b10000000},  // water ps_campaign_sea_low (gather_4_1)
    {.shader_hash = 0x7D5F9C47, .slots = 0b10000000000},  // shroud_plane troy_shroud_ps_ms2 (gather_4_1)
    {.shader_hash = 0x87BEF758, .slots = 0b10000000},  // water ps_campaign_sea_high (gather_4_1)
    {.shader_hash = 0x88927D58, .slots = 0b1000000},  // water ps_campaign_sea_ultra (baked shadows)
    {.shader_hash = 0x89483668, .slots = 0b10000000000},  // shroud_plane troy_shroud_ps_ss (gather_4_1)
    {.shader_hash = 0x9CDEAD46, .slots = 0b10000000},  // water ps_campaign_sea_ultra (fetch4)
    {.shader_hash = 0x9DC3974A, .slots = 0b10000000},  // water ps_campaign_sea_ultra (gather_4_1)
    {.shader_hash = 0xA27DB334, .slots = 0b10000000000},  // shroud_plane troy_shroud_ps_ss (baked shadows)
    {.shader_hash = 0xBF868CB7, .slots = 0b10000},  // water ps_campaign_sea_high
    {.shader_hash = 0xC0804990, .slots = 0b1000000},  // water ps_campaign_sea_medium (baked shadows)
    {.shader_hash = 0xCF051012, .slots = 0b1000000},  // water ps_campaign_sea_high (baked shadows)
    {.shader_hash = 0xD3909EC5, .slots = 0b10000000},  // phar_campaign_big_river ps_campaign_big_river (gather_4_1)
    {.shader_hash = 0xD3E14854, .slots = 0b10000000},  // water ps_campaign_sea_low (fetch4)
    {.shader_hash = 0xD5521C8E, .slots = 0b10000},  // phar_campaign_big_river ps_campaign_big_river
    {.shader_hash = 0xF64DBB81, .slots = 0b10000},  // water ps_campaign_sea_low
}};
// The game's 3D sprites (sprite.hlsl vertex_3d_gamma: the unit markers) drawn at the display's size after the tone mapper
// against the scene's depth (battle f07e0, siege 3aa60) and, in the battle, its copy (ec5e0): both stretched below 100%.
constexpr std::array<uint32_t, 1> FULL_DEPTH_SHADERS = {0x45A3B2DF};

// `shadowless`: the builds the game draws with its Shadows Off read no shadow map, so the rays' and Bend's shadow go on their sun
// colour. Their skins once, as their shadowed twins (E238D4C7: the shadow scales the whole sum at the end), unlike Attila's (no lobe reads).
// Each also reads the sun's colour once for the game's screen-space bounce, the light of the surface that one hits: no shadow of this
// pixel's there, as in the twins (BOUNCE_FIRST the standard ones' first read, BOUNCE_LAST the skins' last).
constexpr std::array<uint32_t, 3> SHADOWLESS_STANDARD = {0x40BE26E9, 0x4CA2F7BA, 0xA3EA9117};
constexpr std::array<uint32_t, 3> SHADOWLESS_SKIN = {0x46B411BB, 0x4F5B587C, 0x7B122E81};
constexpr std::array<twattila::screen_space_shadows::SunRead, 5> BOUNCE_FIRST = {{{uint8_t{0}, 0.f}, {uint8_t{1}, 0.f}, {uint8_t{1}, 0.f}, {uint8_t{1}, 0.f}, {uint8_t{1}, 0.f}}};
constexpr std::array<twattila::screen_space_shadows::SunRead, 3> BOUNCE_LAST = {{{uint8_t{1}, 0.f}, {uint8_t{1}, 0.f}, {uint8_t{0}, 0.f}}};
constexpr std::array<twattila::light_bounce::SunDraw, 25> LIGHT_BOUNCE_DRAWS = {{
    {.shader_hash = 0xF883F5B2, .standard = true, .gbuffer_slot = 8, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 12},
    {.shader_hash = 0xFA856110, .standard = true, .gbuffer_slot = 8, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 12},
    {.shader_hash = 0x40BE26E9, .standard = true, .gbuffer_slot = 5, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 9, .shadowless = true},
    {.shader_hash = 0x5FF8081D, .standard = true, .gbuffer_slot = 7, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 11},
    {.shader_hash = 0xFFD99CCD, .standard = true, .gbuffer_slot = 5, .camera_slot = 1, .sun_direction = 4},
    {.shader_hash = 0x1549C88A, .gbuffer_slot = 8, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 12},
    {.shader_hash = 0xE238D4C7, .gbuffer_slot = 8, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 12},
    {.shader_hash = 0x46B411BB, .gbuffer_slot = 5, .camera_slot = 1, .sun_direction = 4, .ao_slot = 9, .shadowless = true},
    {.shader_hash = 0x6C317272, .gbuffer_slot = 7, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 11},
    // The game's MSAA (*_ms; its G-buffer multisampled, the camera as the others').
    {.shader_hash = 0x24FD1318, .standard = true, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 12},  // slm_interior
    {.shader_hash = 0x4CA2F7BA, .standard = true, .gbuffer_slot = 1, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 9, .shadowless = true},  // slm_interior
    {.shader_hash = 0x6AFC2ACA, .standard = true, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 12},  // slm_edges
    {.shader_hash = 0x8213B16B, .standard = true, .gbuffer_slot = 3, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 11},  // slm_interior
    {.shader_hash = 0xA3EA9117, .standard = true, .gbuffer_slot = 1, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 9, .shadowless = true},  // slm_edges
    {.shader_hash = 0xC69A7EEB, .standard = true, .gbuffer_slot = 3, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 11},  // slm_edges
    {.shader_hash = 0xC701CDD0, .standard = true, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 12},  // slm_interior
    {.shader_hash = 0xE5A6A379, .standard = true, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 4, .sun_direction = 4, .ao_slot = 12},  // slm_edges
    {.shader_hash = 0x0F955270, .gbuffer_slot = 3, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 11},  // skinlm_edges
    {.shader_hash = 0x3323BDCC, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 12},  // skinlm_edges
    {.shader_hash = 0x47DDD6EE, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 12},  // skinlm_edges
    {.shader_hash = 0x4F5B587C, .gbuffer_slot = 1, .camera_slot = 1, .sun_direction = 4, .ao_slot = 9, .shadowless = true},  // skinlm_edges
    {.shader_hash = 0x64FD79C8, .gbuffer_slot = 3, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 11},  // skinlm_interior
    {.shader_hash = 0x7B122E81, .gbuffer_slot = 1, .camera_slot = 1, .sun_direction = 4, .ao_slot = 9, .shadowless = true},  // skinlm_interior
    {.shader_hash = 0x955658C3, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 12},  // skinlm_interior
    {.shader_hash = 0xF4E19A48, .gbuffer_slot = 4, .camera_slot = 1, .lighting_slot = 3, .sun_direction = 4, .ao_slot = 12},  // skinlm_interior
}};
// The game's SSAO read beside the sun draws: the building pools (phar_building_water_01's four builds, their t_ssao from
// their bytes; drawn after the sun draws, trace_12 :2436 / :2492): under Ray-Traced AO the rays' AO, as the sun draws.
constexpr std::array<twattila::ao_readers::AoReader, 4> AO_READERS = {{
    {.shader_hash = 0x9D28319F, .ao_slot = 12},  // shadows
    {.shader_hash = 0x03B9CEFE, .ao_slot = 12},  // shadows (ps_4_1)
    {.shader_hash = 0x40154AD7, .ao_slot = 9},
    {.shader_hash = 0xAC04E623, .ao_slot = 11},  // baked shadows
}};

// The shadow map size and cascades, before the game builds its shadows.
void OnInitDevice(reshade::api::device* device) {
  // After the at-start tests' thread (one writer at a time), as at present.
  if (at_start_done.load()) {
    tw::engine_tweaks::Update(nullptr, graphics_options, nullptr, &graphics_found, graphics_status);
  }
  // No rays in the game's DirectX 12 mode: its own cascades.
  twpharaohdynasties::shadow_map::Install(
      SHADOW_MAP_SIZES[static_cast<size_t>(shadow_map_size)],
      shadow_cascades_row != 0.f && rays_shadow_the_sun && device->get_api() == reshade::api::device_api::d3d11
          && twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength).sun_shadows);
}

// What only the campaign map draws: its ground (rigidterrain's; both in all 14 of ATN's campaign traces, in no battle's)
// and its sea in each of its 16 pixel shaders (campaign_sea low to ultra, by the shadow setting: the water table's). Their
// frames take the map's world scale (frame_history::campaign_frames).
constexpr std::array<uint32_t, 17> CAMPAIGN_SHADERS = {
    0x1E864815, 0x9CDEAD46, 0xCF051012, 0x6DB6D751, 0x87BEF758, 0xBF868CB7, 0x68C9F797, 0xD3E14854, 0x762EFE50, 0xF64DBB81,
    0xC0804990, 0x3CD00F55, 0x66E7C0C3, 0x18794243, 0x88927D58, 0x9DC3974A, 0x61417411,
};
constexpr auto OnCampaignDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  twattila::frame_history::campaign_frames.store(2, std::memory_order_relaxed);
  return {};
};

void OnPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain, const reshade::api::rect*,
               const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  if (auto& campaign_frames = twattila::frame_history::campaign_frames; campaign_frames.load(std::memory_order_relaxed) != 0) {
    campaign_frames.fetch_sub(1, std::memory_order_relaxed);
  }
  // FSR's view-space unit (Shared::metres_per_unit), as Attila's: a campaign unit is 1 / campaign_metre metres.
  twattila::dlaa_bridge::bridge.metres_per_unit = 1.f / twattila::rt_scene::RangeScale();
  // Before any setting is read this frame (as Attila's): DLSS never starts on another vendor's GPU, a saved DLSS or a
  // preset's is XeSS on Intel's, else FSR.
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native()));
  if (aa_sliders.method == 5.f && !twattila::dlaa_bridge::OnNvidia()) {
    renodx::utils::settings::UpdateSettings({{"AntiAliasing", (twattila::dlaa_bridge::gpu_vendor == 0x8086 ? 7.f : 6.f)}});
  }
  twattila::rt_scene::Settings rt_settings = twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength);
  // The rays' AO in place of the game's in the sun draws' t_ssao, never on top of it (ATN 2026-11-16): every sun draw with an AO
  // slot reads its red alone (the dump), which the combine replaces by the traced visibility, its other channels kept.
  rt_settings.ambient_alone = true;
  bitmask_ao = shader_injection.ssao_mode >= 1.f && !rt_settings.ambient_occlusion && !rt_settings.path_ambient;
  // The HBAO setting's Visibility Bitmask (ssao01): its Depth Levels (twattila/ao_pass.hpp; no Temporal Smoothing).
  twattila::ao_pass::Update(bitmask_ao, false, (shader_injection.ssao_resolution != 0.f) ? 2.f : 1.f,
                            false);
  shader_injection.units_per_metre = twattila::rt_scene::RangeScale();
  twattila::light_bounce::Update(swapchain, twattila::lighting_settings::LightBounceSliders(shader_injection));
  twattila::particle_layer::Update(swapchain);
  // As Warhammer III's rows (the rays replace the game's shadow maps, so behind the camera only these casters shadow).
  rt_settings.casters_out_of_view = rt_settings.sun_shadows && rays_units_out_of_view_row != 0.f;
  rt_settings.terrain_outside_view = rays_hills_out_of_view_row != 0.f;
  // Skip the Shadow Maps: Ray-Traced Shadows Only's skip of the atlas's casters (SettingsOf: with the rays' sun shadows alone).
  rt_settings.shadows_only = rt_settings.sun_shadows && rays_skip_cascades_row != 0.f;
  // Fog Shadows alone light no surface: no Ray Reconstruction for them (as Warhammer III's).
  rt_settings.cheap_fog_alone = true;
  twattila::texture_lod_bias::SetWrappingTrilinear(lod_bias_trilinear_row != 0.f);
  // Smoke Shadows without rays (as Attila's): off under the rays' sun shadows (their own Smoke Shadows, the map's too at Low).
  auto smoke_map_settings = smoke_map_sliders;
  smoke_map_settings.strength = twattila::rt_scene::SmokeMapStrength(&rt_settings, smoke_map_settings.strength);
  twattila::smoke_map::Update(smoke_map_settings);
  // The game's reflections fall on the water alone (its apply DE4F92CD): twattila/water_reflections.hpp's gate.
  twattila::water_reflections::GateSettings(&rt_settings);
  // Ray-traced shadows replace the screen-space ones (the Shadows method, as Attila's).
  auto sss_settings = twattila::feature_settings::SssSettings(sss_sliders);
  // Theirs once they shadow the sun: where the rays can not run, these stay.
  sss_settings.enabled = sss_settings.enabled && !(rt_settings.sun_shadows && rays_shadow_the_sun);
  twattila::screen_space_shadows::Update(swapchain, sss_settings);
  // GT-VBAO's Temporal Smoothing (its noise moving each frame) and Denoiser (twattila/ao_filter.hpp).
  static uint32_t ao_frame = 0;
  shader_injection.ssao_frame =
      (bitmask_ao && shader_injection.ssao_temporal != 0.f) ? static_cast<float>(++ao_frame % 64) : 0.f;
  twattila::ao_filter::Update(swapchain, {.temporal = bitmask_ao && shader_injection.ssao_temporal != 0.f,
                                          .edge_fix = shader_injection.ssao_edge_fix != 0.f,
                                          .denoise = bitmask_ao && shader_injection.ssao_denoise != 0.f});
  twattila::rt_scene::Update(rt_settings);
  if (const auto answer = twattila::rt_scene::RaysShadowTheSun(); answer.value_or(rays_shadow_the_sun) != rays_shadow_the_sun) {
    rays_shadow_the_sun = *answer;
    reshade::set_config_value(nullptr, "renodx", "RaysShadowTheSun", rays_shadow_the_sun);
  }
  auto aa_settings = twattila::feature_settings::AaSettings(aa_sliders);
  aa_settings.sdr_output = shader_injection.swap_chain_encoding == 2.f;
  aa_settings.camera_cut = true;  // the AO, reflection and Light Bounce histories start again on a camera cut under every method
  aa_settings.glow_guide = true;  // the unit banners (flags 2 + 8, aa_rr_guides.cs)
  twattila::rt_scene::Configure(rt_settings, &aa_settings);
  twattila::anti_aliasing::Update(swapchain, aa_settings);
  const bool rays_can_run = swapchain->get_device()->get_api() == reshade::api::device_api::d3d11;
  twpharaohdynasties::shadow_map::Set(SHADOW_MAP_SIZES[static_cast<size_t>(shadow_map_size)],
                                      shadow_cascades_row != 0.f && rays_shadow_the_sun && rays_can_run && rt_settings.sun_shadows);
  twattila::light_count::OnPresent(rt_sliders.debug_log != 0.f);
  // After the at-start tests' thread (one writer at a time).
  if (!at_start_done.load()) return;
  tw::engine_tweaks::Update(nullptr, graphics_options, nullptr, &graphics_found, graphics_status);
  twpharaohdynasties::dead_units::Update(dead_units.scale, &dead_units_installed, graphics_status);
}

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX - Total War: PHARAOH DYNASTIES by ATN";

namespace {

// Graphics 1 of 2's (twattila/graphics_page.hpp): what is true here. The rays' sun shadows replace the per-frame shadow maps
// (always: no Rays Replace Shadow Maps row), ray-traced AO in place of the game's SSAO; point lights, the fog, the smoke and
// the water's reflections hooked.
constexpr twattila::graphics_page::Texts PAGE_TEXTS = {
    .aa_labels = twattila::graphics_page::ATTILA_TEXTS.aa_labels,
    .aa_tooltip = twattila::graphics_page::ATTILA_TEXTS.aa_tooltip,
    .reset_tooltip = "Everything on this page but Anti-Aliasing and Upscaling back to the game's: its ambient occlusion\n"
                     "and shadows. The rest at its default.",
    .no_rays_tooltip = "Bend Screen-Space Shadows (Length 480), GT-VBAO and GT-VBGI at their Recommended settings.\n"
                       "The rest of this page at its default.",
    .rays_tooltip = "Ray-traced shadows and water reflections, path-traced ambient occlusion and Global Illumination at my\n"
                    "settings. The rest of this page at its default. Needs an upscaler (Anti-Aliasing above).\n"
                    "On NVIDIA also turns DLSS Ray Reconstruction on. Elsewhere Experimental, slower: its own denoisers.",
    .shadow_tooltip = "Game's Shadow Maps: the original. Bend Screen-Space Shadows: those plus fine contact shadows from\n"
                      "what is on screen (Bend Studio's; soldiers, weapons, grass).\n"
                      "DXR: DirectX Raytracing, the sun's shadow from rays in place of the game's shadow maps and of Bend's.\n"
                      "Needs an upscaler.",
    .ao_tooltip = "Soft shadows in corners and where objects meet the ground. Keep in-game SSAO on for all of these.\n"
                  "Game's SSAO: everything counts as solid, so soldiers and trees get dark halos.\n"
                  "GT-VBAO (Ground Truth AO with a visibility bitmask): objects have a thickness, so light gets behind\n"
                  "thin ones.\n"
                  "RTAO: from rays through the scene, in place of the game's. Needs an upscaler.\n"
                  "ReSTIR GI: Global Illumination's paths bring the sky's light in place of the game's ambient;\n"
                  "turns it on below. Needs an upscaler.",
    .ao_paths_label = "Path-Traced (ReSTIR GI, Experimental)",
    .specular_occlusion_label = "Ray-Traced Specular Occlusion (Experimental)",
    .water_caustics_label = "Water Caustics (Experimental)",
    .water_reflections_label = "Water Reflections (Experimental)",
    .water_reflections_tooltip = "Rivers and the sea reflect what the rays find, also off screen. Needs in-game Screen Space\n"
                                 "Reflections on. Off: the game's reflections.",
    .fog_shadows_label = "Fog Shadows (Experimental)",
    .fog_shadows_tooltip = "Light shafts from rays in place of the game's own in the fog: it loses the sun's glow in the shadow of\n"
                           "buildings, trees and hills, measured over the first 400 m. Some fog stays as the game draws it.",
    .light_glow_label = "Torch and Fire Light in Fog (Experimental)",
    .light_glow_tooltip = "Torches and fires light the fog around them, with their shafts and shadows in it. Needs Fog Shadows. 0: off.",
    .effects_at_output_tooltip = "While the upscaler renders below 100%, ambient occlusion, Light Bounce and shadow softness keep\n"
                                 "their 100% detail. Looks better, can cost some performance.",
    .reflections_tooltip = "Reflections on water. Need in-game Screen Space Reflections on.\n"
                           "Game's SSR: the original. DXR: from rays, also what is off screen or hidden (turn Water Reflections\n"
                           "on below). Needs an upscaler.",
    .untraced_casters_tooltip = "The fixed ropes of ships, tents and buildings also cast ray-traced shadows.\n"
                                "Off: under ray-traced shadows they cast none.",
};

void ConfigureAddon() {
  if (configured) return;

  // Construct the non-trivial containers here rather than during DLL loading.
  BuildRuntimeData();

  // Shaders cb
  renodx::mods::shader::expected_constant_buffer_space = 50;
  renodx::mods::shader::expected_constant_buffer_index = 13;

  // Swapchain cb
  renodx::mods::swapchain::expected_constant_buffer_index = 13;
  renodx::mods::swapchain::expected_constant_buffer_space = 50;

  // Swapchain upgrade settings
  renodx::mods::swapchain::use_resource_cloning = true;
  renodx::mods::swapchain::force_borderless = false;
  renodx::mods::swapchain::prevent_full_screen = true;
  twattila::d3d11_alone::Configure(&custom_shaders);

  // Proxy Shaders
  renodx::mods::swapchain::swap_chain_proxy_shaders = {
      {
          reshade::api::device_api::d3d11,
          {
              .vertex_shader = __swap_chain_proxy_vertex_shader_dx11,
              .pixel_shader = __swap_chain_proxy_pixel_shader_dx11,
          },
      },
  };

    // Resource Upgrades
  // R8G8B8A8: the frame behind the tone mapper. R10G10B10A2: the grey picture behind an open menu (8CA9434B), until it is back
  // in the frame (twtroy/menu_grey.hpp); the glow's and the normals' are of the same kind, but none of their shaders switches them.
  for (const auto format : {reshade::api::format::r8g8b8a8_unorm, reshade::api::format::r10g10b10a2_unorm,
                            reshade::api::format::r10g10b10a2_typeless}) {
    renodx::mods::swapchain::resource_upgrade_infos.push_back({
        .old_format = format,
        .new_format = reshade::api::format::r16g16b16a16_float,
        .ignore_size = false,
        .use_resource_view_cloning = true,
        .use_resource_view_hot_swap = true,
        .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
        .usage_include = reshade::api::resource_usage::render_target,
    });
  }

          // Resource Upgrades
    // #if RENODX_MODS_SWAPCHAIN_VERSION == 2
    //   renodx::mods::swapchain::resource_upgrade_infos.push_back({
    // #else
    //   renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
    // #endif
    //       .old_format = reshade::api::format::r8g8b8a8_unorm,
    //       .new_format = reshade::api::format::r16g16b16a16_float,
    //       .ignore_size = false,
    //       .shader_hash = 0x6F09FC39,
    //       // .use_resource_view_cloning = true,
    //       .use_resource_view_hot_swap = true,
    //       .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
    //       .usage_include = reshade::api::resource_usage::copy_source
    //   });


      

    // #if RENODX_MODS_SWAPCHAIN_VERSION == 2
    //   renodx::mods::swapchain::resource_upgrade_infos.push_back({
    // #else
    //   renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
    // #endif
    //       .old_format = reshade::api::format::r8g8b8a8_unorm,
    //       .new_format = reshade::api::format::r16g16b16a16_float,
    //       .ignore_size = false,
    //       .use_resource_view_cloning = true,
    //       .use_resource_view_hot_swap = true,
    //       .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
    //       .usage_include = reshade::api::resource_usage::copy_dest,
    //   });

    // #if RENODX_MODS_SWAPCHAIN_VERSION == 2
    //   renodx::mods::swapchain::resource_upgrade_infos.push_back({
    // #else
    //   renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
    // #endif
    //       .old_format = reshade::api::format::r8g8b8a8_unorm,
    //       .new_format = reshade::api::format::r16g16b16a16_float,
    //       .ignore_size = false,
    //       .use_resource_view_cloning = true,
    //       .use_resource_view_hot_swap = true,
    //       .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
    //       .usage_include = reshade::api::resource_usage::shader_resource,
    //   });
  // Appended Settings (Graphics (Experimental))
  unit_detail[0].tweaks = {{.name = "VERY_SMALL_IMPOSTER_DISTANCE"}};
  unit_detail[1].tweaks = {{.name = "SMALL_IMPOSTER_DISTANCE"}};
  unit_detail[2].tweaks = {{.name = "MEDIUM_IMPOSTER_DISTANCE"}};
  unit_detail[3].tweaks = {{.name = "LARGE_IMPOSTER_DISTANCE"}};
  unit_detail[4].tweaks = {{.name = "VERY_LARGE_IMPOSTER_DISTANCE"}};
  unit_animation.tweaks = {
      {.name = "VERY_SMALL_SHARED_POSE_DISTANCE"},
      {.name = "SMALL_SHARED_POSE_DISTANCE"},
      {.name = "MEDIUM_SHARED_POSE_DISTANCE"},
      {.name = "LARGE_SHARED_POSE_DISTANCE"},
      {.name = "VERY_LARGE_SHARED_POSE_DISTANCE"},
      {.name = "VERY_SMALL_FACIAL_ANIMATION_DISTANCE"},
      {.name = "SMALL_FACIAL_ANIMATION_DISTANCE"},
      {.name = "MEDIUM_FACIAL_ANIMATION_DISTANCE"},
      {.name = "LARGE_FACIAL_ANIMATION_DISTANCE"},
      {.name = "VERY_LARGE_FACIAL_ANIMATION_DISTANCE"},
      {.name = "VERY_SMALL_HANDS_ANIMATION_DISTANCE"},
      {.name = "SMALL_HANDS_ANIMATION_DISTANCE"},
      {.name = "MEDIUM_HANDS_ANIMATION_DISTANCE"},
      {.name = "LARGE_HANDS_ANIMATION_DISTANCE"},
      {.name = "VERY_LARGE_HANDS_ANIMATION_DISTANCE"},
  };
  unit_variety.tweaks = {
      {.name = "VERY_SMALL_NO_VARIANT_DISTANCE"},
      {.name = "SMALL_NO_VARIANT_DISTANCE"},
      {.name = "MEDIUM_NO_VARIANT_DISTANCE"},
      {.name = "LARGE_NO_VARIANT_DISTANCE"},
      {.name = "VERY_LARGE_NO_VARIANT_DISTANCE"},
  };
  footstep_effects.tweaks = {
      {.name = "VERY_SMALL_FOOTSTEP_VFX_DISTANCE"},
      {.name = "SMALL_FOOTSTEP_VFX_DISTANCE"},
      {.name = "MEDIUM_FOOTSTEP_VFX_DISTANCE"},
      {.name = "LARGE_FOOTSTEP_VFX_DISTANCE"},
      {.name = "VERY_LARGE_FOOTSTEP_VFX_DISTANCE"},
  };
  model_detail.tweaks = {
      {.name = "distance_lod_scaler", .inverse = true},
  };
  grass_distance.tweaks = {
      {.name = "grass_visible_range"},
      {.name = "grass_fade_start"},
  };
  small_objects.tweaks = {
      {.name = "cull_small_screenspace_objects_default_factor"},
      {.name = "cull_small_screenspace_vegetation_factor"},
      {.name = "terrain_blended_objects_cull_distance_nomask"},
      {.name = "terrain_blended_objects_cull_distance_mask_low"},
  };
  building_detail.tweaks = {
      // Battle buildings' LOD distances (100, 200, 300, 600 m), copied into a building model's LODs when it loads.
      {.name = "battle_building_lod0_distance"},
      {.name = "battle_building_lod1_distance"},
      {.name = "battle_building_lod2_distance"},
      {.name = "battle_building_lod3_distance"},
  };
  campaign_detail.tweaks = {
      // The campaign map's trees (30-120 m), plants (60 m, when their models load) and rigid trees (100 m).
      {.name = "campaign_tree_lod0_distance"},
      {.name = "campaign_tree_lod1_distance"},
      {.name = "campaign_tree_lod2_distance"},
      {.name = "campaign_tree_lod3_distance"},
      {.name = "campaign_grass_lod0_distance"},
      {.name = "campaign_grass_lod1_distance"},
      {.name = "campaign_grass_lod2_distance"},
      {.name = "campaign_grass_lod3_distance"},
      {.name = "campaign_grass_lod4_distance"},
      {.name = "rigid_campaign_tree_lod"},
  };
  terrain_detail.tweaks = {
      {.name = "terrain_distance_scale_low"},
      {.name = "terrain_distance_scale_medium"},
      {.name = "terrain_distance_scale_high"},
      {.name = "terrain_distance_scale_ultra"},
      {.name = "terrain_far_shader_distance"},
  };
  reflection_quality.tweaks = {
      {.name = "screen_space_environment_occlusion_step_count", .integer = true},
  };
  contact_shadow_quality.tweaks = {
      {.name = "screen_space_shadows_step_count", .integer = true},
  };
  // Graphics 2 of 2's tests: Attila's that this game has, as it has them (without the values it lacks, its own game values
  // in the tooltips), then More Tests (more_tests.h).
  engine_tests = twattila::engine_tests::Only(twattila::engine_tests::Attila(), more_tests::ATTILA_TESTS);
  for (auto& test : engine_tests) {
    std::erase_if(test.option.tweaks, [](const tw::engine_tweaks::Tweak& tweak) {
      return std::ranges::find(more_tests::MISSING_VALUES, tweak.name) != more_tests::MISSING_VALUES.end();
    });
    if (const auto tooltip = std::ranges::find(more_tests::TOOLTIPS, test.key, &std::pair<std::string, std::string>::first); tooltip != more_tests::TOOLTIPS.end()) {
      test.tooltip = tooltip->second;
    }
  }
  {
    auto more = more_tests::MoreTests();
    engine_tests.insert(engine_tests.end(), more.begin(), more.end());
  }
  graphics_options = {&unit_detail[0], &unit_detail[1], &unit_detail[2], &unit_detail[3], &unit_detail[4], &unit_animation, &unit_variety, &footstep_effects, &model_detail, &grass_distance, &small_objects, &terrain_detail, &building_detail, &campaign_detail, &reflection_quality, &contact_shadow_quality};
  for (auto& test : engine_tests) graphics_options.push_back(&test.option);
  graphics_status = new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::TEXT,
      .label = "Engine values: not searched yet",
      .section = "Graphics (Experimental)",
  };
  // Graphics presets (ATN): MAX (every graphics setting at its maximum) and Reset (all graphics settings and tests at their
  // defaults, as Attila's; not the ambient occlusion or the Light Bounce).
  std::vector<std::pair<std::string, float>> graphics_defaults = {
      {"GraphicsShadowMapSize", 0.f},
      {"GraphicsUnitDetailVerySmall", 1.f},
      {"GraphicsUnitDetailSmall", 1.f},
      {"GraphicsUnitDetailMedium", 1.f},
      {"GraphicsUnitDetailLarge", 1.f},
      {"GraphicsUnitDetailVeryLarge", 1.f},
      {"GraphicsDeadUnits", 1.f},
      {"GraphicsUnitAnimation", 1.f},
      {"GraphicsUnitVariety", 1.f},
      {"GraphicsFootstepEffects", 1.f},
      {"GraphicsModelDetail", 1.f},
      {"GraphicsGrassDistance", 1.f},
      {"GraphicsSmallObjects", 1.f},
      {"GraphicsTerrainDetail", 1.f},
      {"GraphicsBuildingDetail", 1.f},
      {"GraphicsCampaignDetail", 1.f},
      {"GraphicsReflectionQuality", 1.f},
      {"GraphicsContactShadowQuality", 1.f},
  };
  for (const auto& test : engine_tests) {
    // Its option's start: the game's (1x, Game's or -1).
    graphics_defaults.emplace_back(test.key, test.option.scale);
  }
  const std::vector<std::pair<std::string, float>> graphics_max = {
      {"GraphicsShadowMapSize", 3.f},
      {"GraphicsUnitDetailVerySmall", 8.f},
      {"GraphicsUnitDetailSmall", 8.f},
      {"GraphicsUnitDetailMedium", 8.f},
      {"GraphicsUnitDetailLarge", 8.f},
      {"GraphicsUnitDetailVeryLarge", 8.f},
      {"GraphicsDeadUnits", 1.f},
      {"GraphicsUnitAnimation", 4.f},
      {"GraphicsUnitVariety", 4.f},
      {"GraphicsFootstepEffects", 4.f},
      {"GraphicsModelDetail", 8.f},
      {"GraphicsGrassDistance", 8.f},
      {"GraphicsSmallObjects", 8.f},
      {"GraphicsTerrainDetail", 4.f},
      {"GraphicsBuildingDetail", 8.f},
      {"GraphicsCampaignDetail", 4.f},
      {"GraphicsReflectionQuality", 4.f},
      {"GraphicsContactShadowQuality", 4.f},
  };
  // A preset: every graphics setting and test at its default but `changes`.
  const auto preset = [&graphics_defaults](const std::vector<std::pair<std::string, float>>& changes) {
    auto values = graphics_defaults;
    for (const auto& [key, value] : changes) {
      std::ranges::find(values, key, &std::pair<std::string, float>::first)->second = value;
    }
    return values;
  };
  // Attila's two (ATN's settings with the Unit Sizes mod's 4x / 8x units, and with the game's), as this game has the rows:
  // Unit Animation also holds the faces and hands, Campaign Detail the plants; no campaign props here.
  const auto with_units = [&preset](float unit_detail, float dead_units, float animation, float buildings) {
    return preset({
        {"GraphicsUnitDetailVerySmall", unit_detail},
        {"GraphicsUnitDetailSmall", unit_detail},
        {"GraphicsUnitDetailMedium", unit_detail},
        {"GraphicsUnitDetailLarge", unit_detail},
        {"GraphicsUnitDetailVeryLarge", unit_detail},
        {"GraphicsDeadUnits", dead_units},
        {"GraphicsUnitAnimation", animation},
        {"GraphicsBuildingDetail", buildings},
        {"GraphicsUnitVariety", 3.f},
        {"GraphicsFootstepEffects", 3.f},
        {"GraphicsCampaignDetail", 4.f},
        {"GraphicsShadowMapSize", 1.f},
    });
  };
  // ATN's own settings: every graphics setting at its default but these.
  const auto graphics_atn = preset({
      {"GraphicsUnitDetailVerySmall", 1.2f},
      {"GraphicsUnitDetailSmall", 1.2f},
      {"GraphicsUnitDetailMedium", 1.2f},
      {"GraphicsUnitDetailLarge", 1.2f},
      {"GraphicsUnitDetailVeryLarge", 1.2f},
      {"GraphicsDeadUnits", 0.15f},
      {"GraphicsUnitAnimation", 2.f},
      {"GraphicsUnitVariety", 2.f},
      {"GraphicsFootstepEffects", 2.f},
      {"GraphicsModelDetail", 3.f},
      {"GraphicsGrassDistance", 1.25f},
      {"GraphicsSmallObjects", 4.f},
      {"GraphicsTerrainDetail", 4.f},
      {"GraphicsBuildingDetail", 6.f},
      {"GraphicsCampaignDetail", 4.f},
      {"GraphicsContactShadowQuality", 4.f},
      {"GraphicsShadowMapSize", 1.f},
  });
  settings.insert(settings.end(), {
      tw::engine_tweaks::Note(),
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With my 4x / 8x unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 0.69x, Dead Unit Detail 0.50x, Unit Animation 1.50x, Unit Variety and Footstep Effects\n"
                     "3x, Building Detail 3x, Campaign Detail 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [values = with_units(0.69f, 0.5f, 1.5f, 3.f)]() { renodx::utils::settings::UpdateSettings(values); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With vanilla unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 1.20x, Dead Unit Detail 0.85x, Unit Animation, Unit Variety and Footstep Effects 3x,\n"
                     "Building Detail 4x, Campaign Detail 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [values = with_units(1.2f, 0.85f, 3.f, 4.f)]() { renodx::utils::settings::UpdateSettings(values); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Reset",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Every graphics setting and test back to its default.",
          .on_change = [graphics_defaults]() { renodx::utils::settings::UpdateSettings(graphics_defaults); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "MAX",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Every graphics setting at its maximum. Heavy.",
          .on_change = [graphics_max]() { renodx::utils::settings::UpdateSettings(graphics_max); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "What I would use:",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 1.20x, Dead Unit Detail 0.15x, Unit Animation, Unit Variety and Footstep Effects 2x,\n"
                     "Model Detail 3x, Grass 1.25x, Small Objects and Terrain Detail 4x, Building Detail 6x, Campaign\n"
                     "Detail 4x, Contact Shadow Quality 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [graphics_atn]() { renodx::utils::settings::UpdateSettings(graphics_atn); },
      },
      tw::engine_tweaks::Slider(&unit_detail[0], "GraphicsUnitDetailVerySmall", "Unit Detail (Very Small Units)",
                                "How far very small units stay 3D before turning into flat sprites.\n"
                                "Higher: heavier for the CPU and GPU.",
                                8.f, 0.1f),
      tw::engine_tweaks::Slider(&unit_detail[1], "GraphicsUnitDetailSmall", "Unit Detail (Small Units)",
                                "How far small units stay 3D before turning into flat sprites.\n"
                                "Higher: heavier for the CPU and GPU.",
                                8.f, 0.1f),
      tw::engine_tweaks::Slider(&unit_detail[2], "GraphicsUnitDetailMedium", "Unit Detail (Medium Units)",
                                "How far medium units stay 3D before turning into flat sprites.\n"
                                "Higher: heavier for the CPU and GPU.",
                                8.f, 0.1f),
      tw::engine_tweaks::Slider(&unit_detail[3], "GraphicsUnitDetailLarge", "Unit Detail (Large Units)",
                                "How far large units stay 3D before turning into flat sprites.\n"
                                "Higher: heavier for the CPU and GPU.",
                                8.f, 0.1f),
      tw::engine_tweaks::Slider(&unit_detail[4], "GraphicsUnitDetailVeryLarge", "Unit Detail (Very Large Units)",
                                "How far very large units stay 3D before turning into flat sprites.\n"
                                "Higher: heavier for the CPU and GPU.",
                                8.f, 0.1f),
      tw::engine_tweaks::Slider(&dead_units, "GraphicsDeadUnits", "Dead Unit Detail Distance",
                                "Where dead soldiers turn into flat sprites, x the living ones' distance.\n"
                                "Lower: cheaper battles with many dead.",
                                1.f, 0.01f),
      tw::engine_tweaks::Slider(&unit_animation, "GraphicsUnitAnimation", "Unit Animation Distance",
                                "How far soldiers move on their own, with faces and hands (beyond it they copy their\n"
                                "neighbours' moves). Higher: heavier for the CPU.",
                                4.f, 0.1f),
      tw::engine_tweaks::Slider(&unit_variety, "GraphicsUnitVariety", "Unit Variety Distance",
                                "How far soldiers keep their own heads and gear (beyond it they look alike).\n"
                                "Higher: heavier.",
                                4.f, 0.1f),
      tw::engine_tweaks::Slider(&footstep_effects, "GraphicsFootstepEffects", "Footstep Effects Distance",
                                "How far soldiers' footsteps kick up dust. Higher: heavier.", 4.f, 0.1f),
      tw::engine_tweaks::Slider(&model_detail, "GraphicsModelDetail", "Model Detail Distance",
                                "Units, buildings and other models keep their detailed versions farther away.", 8.f),
      tw::engine_tweaks::Slider(&grass_distance, "GraphicsGrassDistance", "Grass Distance",
                                "Grass reaches farther.", 8.f),
      tw::engine_tweaks::Slider(&small_objects, "GraphicsSmallObjects", "Small Object Distance",
                                "Small objects, plants and rocks stay visible farther away.", 8.f),
      tw::engine_tweaks::Slider(&terrain_detail, "GraphicsTerrainDetail", "Terrain Detail Distance",
                                "Detailed terrain reaches farther.", 4.f),
      tw::engine_tweaks::Slider(&building_detail, "GraphicsBuildingDetail", "Building Detail Distance",
                                "Battle: buildings keep their detailed versions farther away. From the next battle.",
                                8.f),
      tw::engine_tweaks::Slider(&campaign_detail, "GraphicsCampaignDetail", "Campaign Detail Distance",
                                "Campaign map: trees and plants keep their detail farther away.\n"
                                "Plants: from the next campaign load.",
                                4.f),
      tw::engine_tweaks::Slider(&reflection_quality, "GraphicsReflectionQuality", "Reflection Quality",
                                "More steps for screen-space reflections: fewer gaps. Heavier.", 4.f),
      tw::engine_tweaks::Slider(&contact_shadow_quality, "GraphicsContactShadowQuality", "Contact Shadow Quality",
                                "More steps for the game's small screen-space shadows. Heavier.\n"
                                "Only with Game's Shadow Maps: Bend's and ray-traced shadows replace them.", 4.f),
      new renodx::utils::settings::Setting{
          .key = "GraphicsShadowMapSize",
          .binding = &shadow_map_size,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Shadow Map Size",
          .section = "Graphics (Experimental)",
          .tooltip = "Sharper sun shadows that flicker less, at the two highest Shadows settings (game: 6144 and 8192).\n"
                     "More video memory (16384: 1 GB or more). Applies after a restart or after changing the game's Shadows option.",
          .labels = {"Game's", "8192", "12288", "16384"},
      },
      // Taken into the rays' Shadows rows by graphics_page (as Attila's Two Shadow Cascades; Pharaoh's Medium has three).
      new renodx::utils::settings::Setting{
          .key = "RayTracedShadowCascades",
          .binding = &shadow_cascades_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Three Shadow Cascades Under Rays (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "With ray-traced shadows: the game prepares 3 shadow cascades, as at Shadows Medium, instead of 4,\n"
                     "and its shadows end nearer. The rays shadow instead; less CPU time with many objects.\n"
                     "On, off and the rays' shadows off apply after a restart or after changing the game's Shadows option.",
          .labels = {"Off", "On"},
      },
      graphics_status,
      // Two empty lines between this section and the ambient occlusion (ATN).
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "",
          .section = "Graphics (Experimental)",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "",
          .section = "Graphics (Experimental)",
      },
  });

  // Appended Settings (Graphics 2 of 2's tests)
  settings.push_back(new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::TEXT,
      .label = "Tests: each changes the game's own values (1x / Game's: unchanged). Many apply from the next\n"
               "battle or after a restart; some may do nothing or crash. More Tests: every other graphics\n"
               "value the game reads (unsure ones).",
      .section = engine_tests.empty() ? std::string("More Tests") : engine_tests.front().section,
      .tint = 0xFFD23C,
  });
  twattila::engine_tests::Append(&settings, &engine_tests, SyncEarlyLoad);

  // Appended Settings (Ambient Occlusion, Global Illumination, Screen-Space Shadows, Anti-Aliasing)
  twattila::lighting_settings::Append(&settings, &shader_injection);
  twattila::feature_settings::AppendSss(&settings, &sss_sliders);
  twattila::feature_settings::AppendAa(&settings, &aa_sliders, true, true);
  // The water's reflection apply reads the ray-traced reflections (twattila/water_reflections.hpp): their rows, the water's too.
  twattila::rt_scene::AppendSettings(&settings, &rt_sliders, &aa_sliders, true, true);
  twattila::rt_scene::internal::water_pass = true;
  settings.push_back(twattila::pass_timing::Button(twattila::feature_settings::AA_SECTION));

  // Appended Settings (HDR10)
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "SwapChainEncoding",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 3.f,
        .label = "Output",
        .section = "Output (Restart Required)",
        .tooltip = "Auto: HDR10 with Windows HDR on, else SDR. Default.\n"
                   "HDR10: 10-bit. scRGB: 16-bit, 10-bit while Frame Generation is on. SDR: displays without HDR (all fixes\n"
                   "and options stay).",
        .labels = {"HDR10", "scRGB", "SDR", "Auto"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    const int value = static_cast<int>(setting->GetValue());
    twattila::output_encoding::Configure({
        .shader_encoding = &shader_injection.swap_chain_encoding,
        .setting = value,
        .first_start_without_hdr = &ApplySdrPreset,
        .recommended_preset = &ApplyResetPreset,
        .sdr_dither = &shader_injection.sdr_display_8_bit,
        .preset_off_rows = {{"auto_exposure_meter_fix", 0.f}, {"sdr_dither", 0.f}},
    });
    settings.push_back(setting);
  }

  // Appended Settings (About)
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::Methods({.gtvbao = true, .gtvbgi = true, .auto_thickness = true, .bend = true, .smaa = true,
                                               .cmaa2 = true, .detours = true, .sky_clean = true, .dithering = true}),
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::HELPER,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = std::string("Build Date: ") + BUILD_DATE + " - " + BUILD_TIME,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "ATN's Ko-fi",
          .section = "About",
          .group = "line_1",
          .tint = 0xFF5A16,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://ko-fi.com/atnthegreat"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "NexusMods",
          .section = "About",
          .group = "line_1",
          .tint = 0x2196F3,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://www.nexusmods.com/totalwarpharaoh/mods/19"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "GitHub (Downloads)",
          .section = "About",
          .group = "line_1",
          .tint = 0x6E7681,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://github.com/arshiatn/renodx/releases"); },
      },
  });

  // Section titles and Settings Mode's pages as Attila's (twattila/feature_settings.hpp).
  renodx::utils::settings::default_section_tint = twattila::feature_settings::BASE_TINT;
  std::vector<std::string> engine_sections = {twattila::feature_settings::GRAPHICS_SECTION};
  for (const auto& test : engine_tests) {
    if (std::ranges::find(engine_sections, test.section) == engine_sections.end()) engine_sections.push_back(test.section);
  }
  twattila::feature_settings::SetTints({}, engine_sections);

  // Graphics 1 of 2's layout (as Warhammer III's), ATN's RT/PT preset as the defaults of what the methods leave, then
  // Settings Mode's pages. Only what this game hooks.
  twattila::graphics_page::SetRaysPresetDefaults(&settings);
  // Fog Shadows and the torches' light in it start off too (Experimental: no game run has shown them here yet); RT/PT turns them
  // on, as ATN's list does. Bend's Light Through Banners and Coloured Shadows (v55: the cloth and flags, InstallThin) also start
  // off, Experimental, before the page reads its defaults (the presets write them). Sprite Soldier Shadows too
  // (Experimental); RT/PT turns it on, as Attila's (rays_preset_as_attila).
  for (auto* setting : settings) {
    if (setting->key == "RayTracedFogShadows" || setting->key == "RayTracedLightGlow" || setting->key == "RayTracedSpriteShadows") {
      setting->default_value = 0.f;
    } else if (setting->key == "ScreenSpaceShadowsBannerLight") {
      setting->default_value = 0.f;
      setting->label = "Light Through Banners (Experimental)";
      setting->tooltip = "How much sun comes through the shadows cloth and flags cast: they are thin. 0: off.";
    } else if (setting->key == "ScreenSpaceShadowsColoured") {
      setting->default_value = 0.f;
      setting->label = "Coloured Shadows (Experimental)";
      setting->tooltip = "The sun through cloth and flags takes their colour.";
    } else if (setting->key == "RayTracedSmokeShadows") {
      // Experimental, off (v57: no game run has shown the particles' records yet); RT/PT turns it on, as Attila's (rays_preset_as_attila).
      setting->default_value = 0.f;
    }
  }
  // Water Reflections (Experimental, off, v56) and the reflection rows the water alone takes: twattila/water_reflections.hpp.
  twattila::water_reflections::SetRows(&settings, &rt_sliders);
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterClarity",
      .binding = &twattila::water_effects::water_clarity,
      .default_value = 1.f,
      .label = "Water Clarity (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "How far you see into water. 1: the game's; higher: clearer water.",
      .min = 0.25f,
      .max = 16.f,
      .format = "%.2f",
  });
  // Off (v58: no game run has shown the caustics yet); RT/PT turns them on, as ATN's list does.
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterCaustics",
      .binding = &twattila::water_effects::water_caustics,
      .default_value = 0.f,
      .label = "Water Caustics (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Rippling light on the bed under battle water and rivers. 0: off.",
      .max = 2.f,
      .format = "%.2f",
  });
  // Torch and Fire Shadows from rays (Warhammer III's row): after the preset's defaults, so it starts off (Experimental: no game
  // run has shown the light draws read yet).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedPointLightShadows",
      .binding = &rt_sliders.local_lights,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Torch and Fire Shadows (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Torches and fires cast their shadows from rays too.\n"
                 "With Path-Traced Global Illumination they also light what the screen never saw.",
      .labels = {"Off", "On"},
  });
  // The fires' particle lights in those rays (PARTICLE_LIGHTS): a row of their own, off and not in the RT/PT preset, so Torch
  // and Fire Shadows stays as it was while it is off.
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedParticleLightShadows",
      .binding = &particle_light_shadows_row,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Fire Shadows from Particle Lights (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Burning buildings and other fires cast their shadows from rays too.",
      .labels = {"Off", "On"},
  });
  twattila::graphics_page::Apply(&settings, {.aa = &aa_sliders, .sss = &sss_sliders, .rt = &rt_sliders, .ssao_mode = &shader_injection.ssao_mode,
                                             .light_bounce_strength = &shader_injection.light_bounce_strength,
                                             .smoke_strength = &smoke_map_sliders.strength,
                                             .smoke_quality = &smoke_map_sliders.quality,
                                             .lod_bias_trilinear = &lod_bias_trilinear_row,
                                             // Shadow Casters Out of View: on (ATN 2026-11-22), in the defaults and RT/PT.
                                             .rays_units_out_of_view = &rays_units_out_of_view_row,
                                             .rays_skip_cascades = &rays_skip_cascades_row,
                                             .rays_untraced_casters = &rays_untraced_casters_row,
                                             // Smooth Banner Shadows: the thin sheets (cloth 2F2A0E7E, flags 8DE94E2F) don't
                                             // shade themselves (RT_SHEETS_UNSELFED). No Light Through All Banners: those
                                             // sheets are always thin here, and the unit banners (76225B91) cast nothing.
                                             .rays_sheets_unselfed = &rt_sliders.sheets_unselfed,
                                             .rays_hills_out_of_view = &rays_hills_out_of_view_row,
                                             .hills_keep_far_shadows = true,
                                             .lights_in_bounce = &rt_sliders.lights_in_bounce, .light_ratio = &rt_sliders.light_ratio,
                                             .texts = &PAGE_TEXTS,
                                             .has_foliage_light = true,
                                             .foliage_light_tested = false,
                                             .smoke_map_tested = false,
                                             .smoke_shadows_tested = false,
                                             .sprites_tested = false,
                                             .rays_preset_as_attila = true,
                                             .lights_own_row = true,
                                             // Fog Shadows / Specular Occlusion defaulted to 1 here before f41f04fd0.
                                             .fog_shadows_defaulted_on = true});
  twattila::feature_settings::AssignPages(&settings, &current_settings_mode, engine_sections, twattila::graphics_page::Sections());

  configured = true;
}

bool AttachAddon() {
  if (attached) return true;
  twattila::pass_timing::Install("pharaoh");

  // Failed native-hook removal can retain this DLL across host unload/reload: its detach restored the game's code.
  graphics_found = false;
  dead_units_installed = false;

  ConfigureAddon();

  twattila::device_loss::Install();
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::present>(OnPresent);
  twattila::test_hooks::Install(&settings, true);
  reshade::register_event<reshade::addon_event::destroy_device>(frame_copy::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(tone_mapping_constants::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_filter::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_pass::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  // Water Clarity and Caustics: every row a material water (the patched copy swapped in at the draw).
  twattila::water_effects::water_shaders = WATER_SHADERS;
  renodx::utils::pipeline::RegisterOnInitCallback(twattila::water_effects::OnInitMaterialWater);
  for (const uint32_t shader_hash : CAMPAIGN_SHADERS) {
    renodx::utils::command_action::Register(
        OnCampaignDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const auto& water : WATER_SHADERS) {
    renodx::utils::command_action::Register(
        twattila::water_effects::OnWaterDraw, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }

  // Rarer Objects in the Rays: on (its row's start value), as the rays always replace the game's shadow maps here.
  for (auto* setting : settings) {
    if (setting->key == "RayTracedUntracedCasters") {
      setting->label = "Rarer Objects in the Rays";
    }
  }

  // Rows saved at an old default, cleared once: Smoke Shadows and Sprite Soldier Shadows were saved hidden at RT/PT's 1
  // (SetRaysPresetDefaults) until they showed, Experimental and off. Rays Replace Shadow Maps was saved at its old
  // Experimental 0; the row is gone since (the rays always replace) and nothing reads the key. Sky Debanding was saved at
  // its old Medium (default, Reset and every Recommended); now off in every preset, as Attila's. Shadow Casters Out of View
  // was saved at its old 0 (on since 545b99ced, ATN 31). Filmgrain (1 is the game's), Exposure Meter Fix and Rarer
  // Objects in the Rays were saved at their old 0.
  twattila::graphics_page::ClearSavedRows(1, {"RayTracedSmokeShadows"});
  twattila::graphics_page::ClearSavedRows(2, {"RayTracedSpriteShadows"});
  twattila::graphics_page::ClearSavedRows(3, {"RayTracedReplaceShadowMaps"});
  twattila::graphics_page::ClearSavedRows(4, {"sky_deband"});
  twattila::graphics_page::ClearSavedRows(5, {"RayTracedUnitsOutOfView"});
  twattila::graphics_page::ClearSavedRows(6, {"filmgrain", "auto_exposure_meter_fix", "RayTracedUntracedCasters"});
  // Rarer Objects in the Rays again: the page's three presets still wrote 0 (its default came after the page took them).
  twattila::graphics_page::ClearSavedRows(7, {"RayTracedUntracedCasters"});

  reshade::get_config_value(nullptr, "renodx", "RaysShadowTheSun", rays_shadow_the_sun);
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, nullptr);
  twattila::reshade_addons::TurnOffOnce();

  // The at-start tests: written as the game sets its own values (twattila/engine_tests.hpp).
  SyncEarlyLoad();
  twattila::engine_tests::StartAtStart(nullptr, &engine_tests, &at_start_done, &at_start_stop);

  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &shader_injection);

  // Ray-Traced Water Reflections (twattila/water_reflections.hpp): traced at heights_part1 E3C49D93 (its depth at t1) with last
  // frame's light, else at backward_ssr 9A55B7F2 (its inputs from t1); where they left from the water, the height pyramid and
  // the chain after it left out too (0B78827B, 55298A11, F49D4738) and our apply DE4F92CD drawn.
  twattila::water_reflections::Install(&custom_shaders,
                                       {.heights_part1 = 0xE3C49D93, .backward_ssr = 0x9A55B7F2, .inputs_slot = 1, .chain = {0x0B78827B, 0x55298A11, 0xF49D4738}, .apply = 0xDE4F92CD,
                                        .apply_code = __0xDE4F92CD},
                                       &rt_sliders);
  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &shader_injection);
  twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH);
  // The Debug View's Screen-Space AO: before every other sun draw hook (they replace the AO the draw reads). No AO pass hook
  // keeps it here (ssao01 binds no camera).
  twattila::rt_scene::InstallSunDebugAmbient(LIGHT_BOUNCE_DRAWS, &rt_sliders);
  // Before the Light Bounce's (its callback draws the sun draw again).
  // Ray tracing's sun draw hooks first: the screen-space shadows read its trace. The ambient cube starts at
  // lighting_VS_PS float 24 (c6-c11: +x, -x, +y, -y, +z, -z; WARP on all 25 sun shaders, tools\tw\pharaoh\sun_test), the
  // sun colour at float 12 (c3; x 0x389FB405 in rt_sun: twpharaohdynasties/rt_sun.cs_5_0.hlsl), the paths' sun light.
  twattila::rt_scene::InstallSunDraws(LIGHT_BOUNCE_DRAWS, 24, 12);
  // Coloured Shadows (Bend's and the rays' filter at t50) on the sun's colour: lighting_VS_PS c3 (sun_colour; c1 is
  // sun_direction), in all 25 sun shaders' RDEF.
  twattila::screen_space_shadows::sun_colour_register = 3;
  twattila::screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS);
  twattila::screen_space_shadows::SetForwardSunReads(SHADOWLESS_STANDARD, BOUNCE_FIRST);
  twattila::screen_space_shadows::SetForwardSunReads(SHADOWLESS_SKIN, BOUNCE_LAST);
  // Light Through Foliage: the G-buffer's channel 3 alpha byte, bit 128: leaves (5FC6C4AF), far tree cards (3DE66666) and
  // the far forest's blocks (6622ADC5) write 128, grass (12A15935) 160, no other drawn G-buffer shader sets it; the bit the
  // sun shader's own contact march lets half the sun through.
  twattila::screen_space_shadows::foliage_material_bit = 128;
  // Light Through Banners: the cloth and flags, the G-buffer's colour linear (an sRGB texture).
  twattila::screen_space_shadows::InstallThin(THIN_SHADERS, 1.f);
  // The game's contact shadows off where ours shadow: after the screen-space shadows' (they bind ours at t49), before the Light
  // Bounce's (it draws the sun draw itself with the constants bound then).
  twattila::contact_shadows_off::Install(LIGHT_BOUNCE_DRAWS);
  // The rays replace the atlas's sun shadow: also after the screen-space shadows' and before the Light Bounce's. Skip the
  // Shadow Maps through Ray-Traced Shadows Only (rt_settings.shadows_only, OnPresent).
  // The baked far map too (s1 sBakedShadowBuffer: in all 12 sun draws only its 10 comparisons of t1; ATN #30, "ours
  // replaces the game's"), by Troy's rule: on the campaign map, while the far trees' cards and the casters and hills out of view are in
  // the rays (a battle keeps it: no trace shows what the game draws into it).
  // The two highest in-game Shadows (6144 and 8192, or any Shadow Map Size: it changes these two alone) have the same squares, the last
  // split 40 units; the setting below them (4096) has 30, and Three Shadow Cascades Under Rays leaves the last square out. Unlike at
  // Troy's highest the last square ends before the baked map does (87 to 96 units from the camera at the nearest, the map counts to 150):
  // farther out a hill outside the picture can miss its shadow, on at most 1.3 % of the far ground with 14 unit hills everywhere (14 traces).
  twattila::sun_replace_maps::baked_held = [] { return twattila::rt_scene::CampaignFarShadowsHeld(6144, 16384); };
  twattila::sun_replace_maps::Install(ATLAS_SUN_SHADERS, &RAYS_REPLACE_MAPS);
  twattila::rt_scene::InstallShadowsOnly();
  // The frame trace (the data run): renodx_trace_now next to the exe traces the next frame, and FrameTrace's frame also
  // at 100% (twattila/frame_trace.hpp). The sun light draws' (standard and skin) and the tone mapper's constants once
  // each: b0-b5 up to 1 KB (camera b1 with camera_near_far at c25, shadowmap_PS b2's splits and baked map,
  // lighting_VS_PS b4's sun and ambient cube, directional_light_PS b5; the tone mapper's camera b0 and tone_mapping b1).
  // The 3D sprites' depth stretched below 100%, the scene's depth's copy too (FULL_DEPTH_SHADERS). The game maps many uvs to
  // its viewport itself (uv x (c29.zw x c31.xy): the fog's shadow ranges 99164788 and sun scan DB53BDDC, the shroud, the sun
  // shaders' SSEO, the SSR ray cast; tools\tw\pharaoh\v58\census_pharaoh.txt): view_share leaves them.
  twattila::view_share::SetViewportChains(true);
  // The campaign's shroud decals (campaignshrouddecals 61C823A0, 8852FBD3, AABB5EBA, 5078A6E0) build their NDC from SV_Position x
  // inv_rt_size (their buffer's c13): ATN_UP_181940 at 33% 1 / 1920, 1 / 1080 (their half-size target) at a 640 x 360 viewport,
  // so the NDC spanned a third of the view: patched as the camera's target size (WARP tools\tw\warp_tests\pharaoh\decal_v64).
  twattila::view_share::SetTargetSizes(std::array<const char*, 1>{"inv_rt_size"});
  twattila::anti_aliasing::Install(LIGHT_BOUNCE_DRAWS, {.shaders = MOTION_SHADERS,
                                                        .wind_pixel_shader = __motion_wind,
                                                        .unit_pixel_shader = __motion_unit,
                                                        .capture_pixel_shader = __motion_capture,
                                                        .rigid_compute_shader = __motion_rigid},
                                   RENDER_SCALE_READS, {}, FULL_DEPTH_SHADERS, twattila::view_share::REFRACTION_TEXTURES,
                                   {
                                       // Also the point light's and the AO's (g_viewport_offset_scale, g_Resolution: their
                                       // 100% values below 100%, assumed until a trace lists them), the particles' PS
                                       // vfxextremeultra 3F1B86E1, the shroud decals' 61C823A0 (inv_rt_size c13: render or
                                       // display size) and the campaign terrain's 1E864815. The hdr_to_screen draws t01-t08
                                       // and photo01-04: whether the game's film grain draws (b5 hdr_to_screen_PS c9.z,
                                       // grain_tex_offset_enabled: a branch no trace showed, its texture bound in all 24).
                                       .value_hashes = {0xF883F5B2, 0xE238D4C7, 0x976C1C74, 0xE318CE77, 0xD42C3523, 0x3F1B86E1, 0x61C823A0,
                                                        0x1E864815, 0x769869A4, 0xDC7D89CD, 0x60683951, 0x504E6093, 0xBB00FA18,
                                                        0x436A0FBA, 0xDBB55D7B, 0xAD62FB1E, 0x7137A4E2, 0x63E7B6D1, 0x9F49A50F,
                                                        0xBD868B0A},
                                       .value_slots = 6,
                                       .value_floats = 256,
                                       .on_demand = true,
                                       .at_100 = true,
                                       // The open facts (v56): the water reflection apply's blend (DE4F92CD) and the particles'
                                       // (3F1B86E1, effects quality 0-2's E8524BB1); the particle VS 109B79CE's buffers (t1,
                                       // t2, t4, t6) and its draws' indices and instances apart (smoke's layout).
                                       .blend_hashes = {0xDE4F92CD, 0x3F1B86E1, 0xE8524BB1},
                                       .vertex_input_hashes = {0x109B79CE},
                                       .instances_apart = true,
                                       .draw_reads = twpharaohdynasties::trace_reads::Read,
                                   },
                                   true);
  twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &shader_injection,
                                      sizeof(shader_injection), __fg_hdr10);
  // Before the Light Bounce: it draws the sun draws itself (no callback after it runs).
  twattila::ao_filter::Install(LIGHT_BOUNCE_DRAWS);
  // The ambient occlusion pass: the Visibility Bitmask in its place (the rays' AO goes in at the sun draws).
  twattila::ao_pass::Install(AO_DRAWS, &shader_injection, sizeof(shader_injection));
  // The TW games' view; the shadow pass's casters through world positions (its vertex shaders' view-projection at cb0[9-12], not
  // Warhammer III's cb0[10-13]), from the sun's per-frame atlas only (R32, 2 x 2 cascades; not the kept baked map, R16 4096 x 4096).
  twattila::rt_scene::Host rt_host = twattila::rt_scene::TW_HOST;
  rt_host.cascade_world = true;
  rt_host.cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) {
    return desc.ArraySize == 1 && desc.Width == desc.Height && desc.Format == DXGI_FORMAT_R32_TYPELESS;
  };
  // The point light PS's diffuse scale (E318CE77's literal 0x389FB405, Warhammer III's).
  rt_host.local_light_scale = 7.615242e-05f;
  // The water's reflections (OnBackwardSsr): its guides again from the sun draw's G-buffer channels, the water drawn into them
  // since (TW_HOST's RewriteGuides reads PS slots 0-2, stale at backward_ssr's dispatch), and its R16G16B16A16F light copied.
  rt_host.rewrite_guides = twattila::anti_aliasing::RewriteSunGuides;
  rt_host.light_copy = __rt_light_copy;
  // The campaign map's scale: the game's own. Its ambient occlusion takes every length at a tenth there (radii 1 and 3.4,
  // distance 10; a battle's 9.96, 33.9 and 99.6; all 14 of ATN's campaign traces). The 48 objects that have a campaign and a
  // battle model of one shape agree (median 0.096 units a metre as placed; pyramids and walls 0.013 to 0.022, rocks and
  // cliffs 0.06 to 0.19: the map has no one scale).
  rt_host.campaign_metre = 0.1f;
  // Its people and animals are drawn far larger than its houses: the program's own scale for them is 0.66 of life size.
  rt_host.campaign_figure_metre = 0.66f;
  rt_host.campaign_sea_level = false;
  // No ambient occlusion pass: ssao01 D42C3523 binds only its own constants (ssao2_PS at b0, the linear depth at t0), no
  // camera, so the trace and the rays' AO stay at the sun draws (their t_ssao at ao_slot).
  twattila::rt_scene::Install(SCENE_SHADERS, {}, rt_host);
  reshade::get_config_value(nullptr, "renodx", "RayTracedCutOutsTest", twpharaohdynasties::rt_cut_outs::soldiers_and_branches_row);
  twattila::rt_scene::InstallCutOutMasks(twpharaohdynasties::rt_cut_outs::CUT_OUT_MASKS);
  // The point lights (siege trace: one instanced draw, VS E19549A1 with PS E318CE77, after the sun draw F883F5B2; fire02 reads
  // the rays' bits). Log Details' light count also counts the particle lights (5AD46115). The game's other 7 builds of it
  // (names.tsv: smooth / linear falloff, slm / skinlm, with and without the point shadow map; level B, in no trace) the same,
  // pointlight01-07: the shadowed 4 take the rays' shadow in place of the map's for each light the rays trace at the pixel
  // and keep the map for the rest (rt_local_lights.hlsli RtLocalLightTraced). WARP on the game's bytes with nothing bound:
  // 0 values apart (tw2_ ps_compare).
  twattila::rt_scene::InstallPointLights(std::array<uint32_t, 8>{0xE318CE77, 0xE6468FBB, 0xF8E063A1, 0x30261389, 0x0FDBE2A7, 0xE6AC22D7, 0x4D9F5B28, 0x663B02B9});
  // The fires: their particle lights' draws, the lights streamed (PARTICLE_LIGHTS, behind its own row); particlelight00 reads
  // the bits.
  twattila::rt_scene::InstallPointLights(std::array<uint32_t, 1>{0x5AD46115}, twattila::rt_scene::internal::NO_LIGHT_CONSTANTS, &PARTICLE_LIGHTS);
  // Their falloff 1 - saturate(d / r) unsquared: pointlight02, 03, 06, 07 (names.tsv pointlightlinearfalloff*) and the fires
  // (particlelight00: used once).
  twattila::rt_scene::InstallLinearFalloff(std::array<uint32_t, 5>{0xF8E063A1, 0x30261389, 0x4D9F5B28, 0x663B02B9, 0x5AD46115});
  twattila::rt_scene::InstallSmokeShadows(SMOKE_VERTEX_SHADERS, SMOKE_PIXEL_SHADERS);
  twattila::light_count::Install(0xE318CE77, 0x5AD46115);
  // Fog Shadows: rt_scene's fog hook binds the rays, then ours swaps the fog's shader where they are bound (registration order).
  twattila::rt_scene::InstallFogShadows(FOG_SHADERS);
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyFogShadowsDevice);
  for (const uint32_t& hash : FOG_SHADERS) {
    renodx::utils::command_action::Register(
        OnFogShadowsDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &hash);
  }
  for (const uint32_t hash : OTHER_FOG_SHADERS) {
    renodx::utils::command_action::Register(
        OnOtherFogDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  // Fog Strength, VFX and Fire Brightness: after the render scale's create callback (view_share), so their patches go on top
  // of that one; before Particle Resolution's (their finalize after its).
  renodx::utils::pipeline::RegisterOnCreateCallback(OnCreatePatchedPipeline);
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyPatchedShadersDevice);
  twattila::ui_limit::Install(UI_LIMIT_SHADERS);
  for (const auto& shader : twpharaohdynasties::fog_strength::SHADERS) {
    renodx::utils::command_action::Register(
        OnPatchedDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &PATCHED_SHADERS[0]);
  }
  for (const auto& shader : twpharaohdynasties::vfx_brightness::SHADERS) {
    renodx::utils::command_action::Register(
        OnPatchedDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &PATCHED_SHADERS[1]);
  }
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroySkySmoothDevice);
  for (const uint32_t& hash : SKY_SMOOTH_SHADERS) {
    renodx::utils::command_action::Register(
        OnSkySmoothDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &hash);
  }
  twattila::light_bounce::Install(LIGHT_BOUNCE_DRAWS);
  twattila::ao_readers::Install(AO_READERS);
  twattila::screen_space_shadows::SetExtraOcclusion(&twattila::rt_scene::Occlusion);
  twattila::screen_space_shadows::SetSmokeOcclusion(&twattila::smoke_map::Occlusion);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  for (const uint32_t sky_dome : {0x9CF980D0u, 0x5AF21C6Cu, 0x0EB1D26Au}) {
    renodx::utils::command_action::Register(
        OnSkyDomeGuides, {.shader_hash = sky_dome, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  twattila::sky_clean::Install({.draws = SKY_DRAWS, .level = &shader_injection.sky_deband, .rounds = 2,
                                .sums_code = __sky_clean_sums, .filter_code = __sky_clean});
  // Last on the particle draws: the smoke's capture and the fires' lights see the game's targets and camera; the camera's
  // target size at c31 (as Troy's).
  twattila::particle_layer::Install(PARTICLE_LAYER_SHADERS, PARTICLE_LAYER_READERS,
                                   {.dispatch_readers = PARTICLE_LAYER_DISPATCH_READERS, .render_target_dimensions = 31});
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::particle_layer::OnDestroyDevice);

  reshade::register_event<reshade::addon_event::destroy_device>(tw::line_sweep_ao::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(tw::modded_auto_exposure::OnDestroyDevice);
  twattila::device_loss::InstallLast();

  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;

  twattila::device_loss::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(tw::modded_auto_exposure::OnDestroyDevice);
  tw::modded_auto_exposure::OnDestroyDevice(nullptr);
  reshade::unregister_event<reshade::addon_event::destroy_device>(tw::line_sweep_ao::OnDestroyDevice);
  tw::line_sweep_ao::internal::ReleaseObjects();
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::unregister_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  twattila::test_hooks::Uninstall();
  twattila::pass_timing::Uninstall();
  tw::engine_tweaks::Uninstall(graphics_options);
  twpharaohdynasties::dead_units::Uninstall();
  twpharaohdynasties::shadow_map::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(frame_copy::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(tone_mapping_constants::OnDestroyDevice);
  {
    const std::unique_lock lock(tone_mapping_constants::data.mutex);
    tone_mapping_constants::Destroy();
  }
  frame_copy::OnDestroyDevice(nullptr);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_filter::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_pass::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  renodx::utils::command_action::Unregister(twattila::water_effects::OnWaterDraw);
  renodx::utils::command_action::Unregister(OnCampaignDraw);
  renodx::utils::pipeline::UnregisterOnInitCallback(twattila::water_effects::OnInitMaterialWater);
  twattila::engine_tests::StopAtStart(&at_start_stop);
  twattila::anti_aliasing::Uninstall();
  twattila::frame_generation::Uninstall();
  twattila::screen_space_shadows::Uninstall();
  twattila::contact_shadows_off::Uninstall();
  twattila::sun_replace_maps::Uninstall();
  twattila::sky_clean::Uninstall();
  twattila::light_bounce::Uninstall();
  twattila::ao_readers::Uninstall();
  twattila::rt_scene::Uninstall();
  renodx::utils::command_action::Unregister(OnFogShadowsDraw);
  renodx::utils::command_action::Unregister(OnOtherFogDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyFogShadowsDevice);
  OnDestroyFogShadowsDevice(nullptr);
  renodx::utils::pipeline::UnregisterOnCreateCallback(OnCreatePatchedPipeline);
  twattila::ui_limit::Uninstall();
  renodx::utils::command_action::Unregister(OnPatchedDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyPatchedShadersDevice);
  OnDestroyPatchedShadersDevice(nullptr);
  renodx::utils::command_action::Unregister(OnSkySmoothDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroySkySmoothDevice);
  OnDestroySkySmoothDevice(nullptr);
  twattila::light_count::Uninstall();
  renodx::utils::command_action::Unregister(OnSkyDomeGuides);
  twattila::water_reflections::Uninstall();
  twattila::screen_space_shadows::SetExtraOcclusion(nullptr);
  twattila::screen_space_shadows::SetSmokeOcclusion(nullptr);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  twattila::smoke_map::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::particle_layer::OnDestroyDevice);
  twattila::particle_layer::Uninstall();
  twattila::ao_filter::Uninstall();
  twattila::ao_pass::Uninstall();

  twattila::draw_dispatch::Use(DLL_PROCESS_DETACH);
  renodx::mods::shader::Use(DLL_PROCESS_DETACH, custom_shaders, &shader_injection);

  renodx::mods::swapchain::Use(DLL_PROCESS_DETACH, &shader_injection);

  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings, nullptr);

  attached = false;
}

}  // namespace

extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon_module, HMODULE) {
  addon_module_handle = addon_module;
  if (!addon_registered) {
    if (!twattila::old_addon_files::Register(addon_module, L"renodx-twpharaohdynasties")) return false;
    addon_registered = true;
  }

  if (twattila::old_addon_files::StandAside(addon_module, L"renodx-twpharaohdynasties", &settings)) return true;
  return AttachAddon();
}

extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon_module, HMODULE) {
  DetachAddon();
  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings);  // StandAside's page (DetachAddon takes the add-on's own)
  twattila::dlaa_bridge::Shutdown();
  if (addon_registered) {
    reshade::unregister_addon(addon_module);
    addon_registered = false;
  }
}

BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      addon_module_handle = h_module;
      // Not FALSE when it fails: ReShade next to renodx-tw-dlaa64.exe loads this addon there too, and after a FALSE the CRT's
      // thread_local cleanup faults in the loader (ntdll c0000005, a Windows crash report each start). AddonInit fails instead.
      addon_registered = reshade::register_addon(h_module);
      break;

    case DLL_PROCESS_DETACH:
      // ReShade calls AddonUninit before an explicit unload. During process
      // termination, avoid calling into ReShade or RenoDX under the loader lock.
      if (lpv_reserved == nullptr && addon_registered) {
        reshade::unregister_addon(h_module);
        addon_registered = false;
      }
      break;
  }

  return TRUE;
}
