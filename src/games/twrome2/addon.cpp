/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define ImTextureID ImU64

#define RENODX_MODS_SWAPCHAIN_VERSION 2
#define DEBUG_LEVEL_0
// The guides and the Light Bounce's prepare read the skin out of the game's stencil (twattila/material_id.hpp).
#define RENODX_TW_SKIN_STENCIL

#include <array>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <format>
#include <initializer_list>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../twattila/draw_dispatch.hpp"
#include "../twattila/graphics_hooks.hpp"
#include "../twwarhammer2/rt_outside_view_world_kept_gs.h"
#include "../twattila/ao_at_sun.hpp"
#include "../twattila/ao_pass.hpp"
#include "../twattila/light_bounce.hpp"
// Fewer Driver Waits (the constant buffer ring): compiled here, its row Attila's only.
#include "../twattila/buffer_pool.hpp"
#include "../twattila/device_loss.hpp"
#include "../twattila/lighting_settings.hpp"
#include "../twattila/old_addon_files.hpp"
#include "../twattila/rt_scene.hpp"
#include "../twattila/anti_aliasing.hpp"
#include "../twattila/engine_tests.hpp"
#include "../twattila/feature_settings.hpp"
#include "../twattila/graphics_page.hpp"
#include "../twattila/engine_code.hpp"
#include "../twattila/credits.hpp"
#include "../twattila/pass_timing.hpp"
#include "../twattila/screen_space_shadows.hpp"
#include "../twattila/shadow_pass.hpp"
#include "../twattila/smoke_map.hpp"
#include "../twattila/ssr_hiz.hpp"
#include "../twattila/sun_replace_maps.hpp"
#include "../twattila/test_hooks.hpp"
#include "../twattila/ui_limit.hpp"
#include "../twattila/water_effects.hpp"
#include "./more_tests.h"
#include "./engine_tweaks.hpp"
#include "./shadow_cascades.hpp"
#include "../twattila/psycho35_settings.hpp"
#include "../twattila/reshade_addons.hpp"
#include "./rt_particle_quads_085DDEDD_gs.h"
#include "./rt_particle_quads_18FE5E2B_gs.h"
#include "./rt_particle_quads_B5D63E8A_gs.h"
#include "./shared.h"
#include "../twattila/frame_gamma.hlsli"

constexpr char BUILD_DATE[] = __DATE__;
constexpr char BUILD_TIME[] = __TIME__;

namespace {

ShaderInjectData shader_injection;
float current_settings_mode = 0.f;


bool IsHDRMode() {
  return shader_injection.hdr >= 1.f;
}

bool IsPsychoV30Mode() {
  return shader_injection.hdr == 1.f;
}

bool IsPsychoV31Mode() {
  return shader_injection.hdr == 2.f;
}

bool IsPsychoV35Mode() {
  return shader_injection.hdr == 3.f;
}

// Output HDR10 or scRGB (not SDR), as Attila's.
bool IsHdrOutput() {
  return shader_injection.swap_chain_encoding != 2.f;
}

// Hue Clip Emulation's default (test/tw_psychov35's hue report: closest to the game's SDR picture; part 5, a luminance curve then the clip).
constexpr float HUE_CLIP_DEFAULT = 80.f;

// PsychoV35's defaults that follow the game's response (shared.h ROME2_V35_*, test/tw_rome2_thrones_v35): its colour.
const std::vector<std::pair<std::string, float>> V35_GAME_RESPONSE = {
    {"v35_contrast", ROME2_V35_CONTRAST},
    {"v35_shadows", ROME2_V35_SHADOWS},
    {"v35_saturation", ROME2_V35_SATURATION},
    {"v35_highlight_contrast", ROME2_V35_HIGHLIGHT_CONTRAST},
};

// Modded Auto Exposure: Sensitivity's default, in stops above the frame average (Attila's).
constexpr float AUTO_EXPOSURE_HEADROOM_DEFAULT = 4.f;

bool IsModdedAutoExposureEnabled() {
  return shader_injection.auto_exposure_highlight_protection == 1.f;
}

// rendering_mode: PsychoV35 (3) in all of them (ATN 2026-11-12: Recommended in V35; Reset too, as there is no Extended
// mode), every mode's sliders at their defaults.
void ApplyHDRPreset(
    float rendering_mode,
    float video_autohdr,
    float exposure,
    float highlights,
    float shadows,
    float contrast,
    float purity_scale,
    float cone_response_exponent,
    float bloom,
    float lensflare,
    float godrays,
    float vignette,
    float distortion,
    float filmgrain,
    float some_indicators,
    float auto_exposure_highlight_protection,
    float auto_exposure_highlight_headroom_stops,
    float vfx_fire_brightness,
    float vfx_blood_splash_brightness,
    float vfx_fog_brightness,
    float vfx_snow,
    float vfx_rain,
    float hue_shift) {
  renodx::utils::settings::UpdateSettings({
      {"tonemapper", rendering_mode},
      {"gamma_correction", 1.f},
      {"video_autohdr", video_autohdr},
      {"video_dithering", 1.f},
      {"sky_deband", 0.f},
      {"sky_smooth", 0.f},
      {"sky_smooth_strength", 1.f},
      {"fog_strength", 1.f},
      {"exposure", exposure},
      {"highlights", highlights},
      {"shadows", shadows},
      {"contrast", contrast},
      {"purity_scale", purity_scale},
      {"cone_response_exponent", cone_response_exponent},
      {"hue_shift", hue_shift},
      {"bloom", bloom},
      {"lensflare", lensflare},
      {"godrays", godrays},
      {"vignette", vignette},
      {"distortion", distortion},
      {"dof", 1.f},
      {"filmgrain", filmgrain},
      {"some_indicators", some_indicators},
      {"auto_exposure_highlight_protection", auto_exposure_highlight_protection},
      {"auto_exposure_highlight_headroom_stops", auto_exposure_highlight_headroom_stops},
      {"vfx_fire_brightness", vfx_fire_brightness},
      {"vfx_blood_splash_brightness", vfx_blood_splash_brightness},
      {"vfx_fog_brightness", vfx_fog_brightness},
      {"vfxsnow", vfx_snow},
      {"vfxrain", vfx_rain},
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
      {"v31_highlight_hue_shift", 0.05f},
      {"v31_highlight_saturation_shift", 0.f},
  });
  renodx::utils::settings::UpdateSettings(twattila::psycho35::Defaults(HUE_CLIP_DEFAULT));
  renodx::utils::settings::UpdateSettings(V35_GAME_RESPONSE);
}

// Reset's values in a rendering mode: PsychoV35 for the Reset button, SDR for the SDR preset.
void ApplyResetPreset(float rendering_mode) {
  ApplyHDRPreset(
      rendering_mode, 0.f,  // rendering mode, video AutoHDR
      1.0f,  // exposure
      1.0f,  // highlights
      1.0f,  // shadows
      1.0f,  // contrast
      1.0f,  // purity_scale
      1.0f,  // cone_response_exponent
      1.0f,  // bloom
      1.0f,  // lensflare
      1.0f,  // godrays
      1.0f,  // vignette
      1.0f,  // distortion
      1.0f,  // filmgrain
      1.0f,  // some_indicators
      0.0f,  // auto_exposure_highlight_protection
      AUTO_EXPOSURE_HEADROOM_DEFAULT,  // auto_exposure_highlight_headroom_stops
      1.0f,  // vfx_fire_brightness
      1.0f,  // vfx_blood_splash_brightness
      1.0f,  // vfx_fog_brightness
      1.0f,  // vfxsnow
      1.0f,  // vfxrain
      1.0f   // hue_shift
  );
}

// Recommended (ATN 2026-11-12: every recommended preset in PsychoV35): Reset in PsychoV35, Video AutoHDR 0.20 (WH1's). Also
// Output Auto's preset when it turns HDR on (output_encoding's recommended_preset).
void ApplyRecommendedPreset() {
  ApplyResetPreset(3.f);
  renodx::utils::settings::UpdateSettings({{"video_autohdr", 0.2f}});
}

// SDR monitors (as Attila's): Reset's controls in Rendering Mode SDR (the game's own picture), no video AutoHDR (the button
// also sets Output SDR). Also a player's first start on a display without HDR (output_encoding's first_start_without_hdr).
void ApplySdrPreset() {
  ApplyResetPreset(0.f);
}

#define UpgradeRTVReplaceShader(value)                                                              \
  {                                                                                                   \
      value,                                                                                          \
      {                                                                                               \
          .crc32 = value,                                                                             \
          .code = __##value,                                                                          \
          .on_draw = [](auto* cmd_list) {                                                             \
            auto rtvs = renodx::utils::swapchain::GetRenderTargets(cmd_list);                         \
            bool changed = false;                                                                     \
            for (auto rtv : rtvs) {                                                                   \
              changed |= renodx::mods::swapchain::ActivateCloneHotSwap(cmd_list->get_device(), rtv);  \
            }                                                                                         \
            if (changed) {                                                                            \
              renodx::mods::swapchain::FlushDescriptors(cmd_list);                                    \
              renodx::mods::swapchain::RewriteRenderTargets(cmd_list, rtvs.size(), rtvs.data(), {0}); \
            }                                                                                         \
            return true; },                                                                           \
          .on_drawn = [](auto* cmd_list) {                                                            \
            twattila::screen_space_shadows::OnTonemapDrawn(cmd_list);                                 \
            twattila::anti_aliasing::OnTonemapDrawn(cmd_list);                                        \
            twattila::rt_scene::OnTonemapDrawn(cmd_list); },                                          \
      },                                                                                              \
  }

// The game's point lights, each drawn for skin and for everything else: 26 builds without the game's cube shadow maps (EB8E5349 and
// 7CB7BB8A, smooth falloff at high detail, are the two ATN's runs draw: 802 and 784 draws; the other live builds in no trace,
// level B: low detail, linear falloff, shader model 4.1 and 3.0), then the 16 live builds that read them, in the order of their
// plain twins: 3B5C9DAF and D2F190A8 are the torches with shadows of his night battle (all 12 of its traces, up to 16 lights, in 4
// of them the only lights). The MSAA ones stay out (no rays under the game's MSAA). Ours (shaders/pointlight00-25: the game's code
// x the light's traced visibility) draw only where the rays are bound (OnLightShadowsDraw), so without the rays the game's own;
// WARP tools/tw/rome2/lights_r3 on each against the game's bytes. A build with the map is its plain twin's code x the map's share
// (on stone and cloth it fades out over 15 m from the camera): the rays replace the map, so the plain twin's shader of ours
// draws it, Attila's form (rt_scene.hpp OnPointShadowLightDraw: the map lit). A light the rays do not trace keeps its map: a draw
// here is one light, so the game's own bytes draw it (OnLightShadowsDraw).
constexpr size_t PLAIN_POINT_LIGHT_SHADERS = 26;
constexpr std::array<uint32_t, 42> POINT_LIGHT_SHADERS = {
    0xEB8E5349, 0x7CB7BB8A, 0x04DC39EE, 0x9D4260BA, 0xE021B167, 0xE5D3E58F, 0x977F794E, 0xB8658A9B, 0x35C55373,
    0xE6CBBA92, 0x7D38EDEC, 0x1C5F3E24, 0xBFB1B8BE, 0xEEA0895B, 0x7668C232, 0x25EAE821, 0xAED219EE, 0xED9F7ABE,
    0x9BDD40BF, 0xBE13FD5C, 0x4B8CE904, 0xFE570665, 0x357EA6B1, 0xCB257BE6, 0x8B834C92, 0xEF102757,
    // With the game's cube shadow maps, shader model 5.0 then 4.1: the first 16 above.
    0x3B5C9DAF, 0xD2F190A8, 0x181DCDDB, 0x25D96F2C, 0xC8332A13, 0x671F42FE, 0xCA4C1400, 0xE1347EAA,
    0x36219ED9, 0xF0AE6F31, 0x97D492EB, 0x73F60F3A, 0x3AFBD6B3, 0x96ECB891, 0x6B9FF2A5, 0x76C5CD16};
// Of them the 20 linear-falloff builds (names.tsv pointlightlinearfalloff*: 1 - saturate(d / r) unsquared;
// rt_scene::InstallLinearFalloff).
constexpr std::array<uint32_t, 20> LINEAR_FALLOFF_LIGHT_SHADERS = {0xE021B167, 0xE5D3E58F, 0x977F794E, 0xB8658A9B, 0xBFB1B8BE, 0xEEA0895B, 0x7668C232,
                                                                   0x25EAE821, 0x357EA6B1, 0xCB257BE6, 0x8B834C92, 0xEF102757, 0xC8332A13, 0x671F42FE,
                                                                   0xCA4C1400, 0xE1347EAA, 0x3AFBD6B3, 0x96ECB891, 0x6B9FF2A5, 0x76C5CD16};
constexpr std::array<std::span<const uint8_t>, POINT_LIGHT_SHADERS.size()> RAY_TRACED_LIGHT_SHADERS = {
    __0xEB8E5349, __0x7CB7BB8A, __0x04DC39EE, __0x9D4260BA, __0xE021B167, __0xE5D3E58F, __0x977F794E, __0xB8658A9B, __0x35C55373,
    __0xE6CBBA92, __0x7D38EDEC, __0x1C5F3E24, __0xBFB1B8BE, __0xEEA0895B, __0x7668C232, __0x25EAE821, __0xAED219EE, __0xED9F7ABE,
    __0x9BDD40BF, __0xBE13FD5C, __0x4B8CE904, __0xFE570665, __0x357EA6B1, __0xCB257BE6, __0x8B834C92, __0xEF102757,
    __0xEB8E5349, __0x7CB7BB8A, __0x04DC39EE, __0x9D4260BA, __0xE021B167, __0xE5D3E58F, __0x977F794E, __0xB8658A9B,
    __0x35C55373, __0xE6CBBA92, __0x7D38EDEC, __0x1C5F3E24, __0xBFB1B8BE, __0xEEA0895B, __0x7668C232, __0x25EAE821};

// Smoke Shadows' particles (Experimental, off): each smoke effect has its own generated vertex and pixel shader (drawn only
// together) and draws each particle as an instance of a quad (6 indices). In ATN's runs (proof level A):
// impact_hit_generic_heavy 7DF7491E / 18FE5E2B (shaders/smokefromarrow00), fire_smoke_loop and campaign_fire_smoke_loop
// AF6C187A / 085DDEDD, destruction_spawnmesh_heavy B6F63295 / B5D63E8A (explosionsmoke00); one rt_particle_quads build a
// pair, with its pixel shader's alpha (WARP tools/tw/rome2/smoke_r3). Every other shader model and quality of the three
// (live in data_rome2.pack, in no trace: level B, on WARP): the same slots and alpha, they differ only in the fog's distance
// clamp and in registers (fxc /dumpbin): impact_hit 31C72F52 / 7115DE09 (ps30_main_high_quality 4.1 / 3.0) and 7E4C1E86 /
// 957E6AB7 / 88F69BA2 (ps30_main 5.0 / 4.1 / 3.0), campaign_fire_smoke_loop 8803D82E / BEDE8BDC (4.1 / 3.0), destruction
// 803E1461 / CC3CB1B7 (ps30_main 3.0 / 4.1) and 449320EB / 414C76BF (high quality 3.0 / 4.1). fire_smoke_loop's own builds
// (754C32FA, 1B14BAB1, E7DE2900, 4B3E94AE, 8B60D8A8; in no trace) draw with AF6C187A too but weigh only type 0 by
// TEXCOORD2's w: they need a quad shader of their own (one a pixel shader: shared rt_core). Fire (explosion_heavy), the
// units' dust (terrain_impact, entity_terrain), trails and torches stay out.
constexpr std::array<twattila::rt_scene::SmokeVertexShader, 3> SMOKE_VERTEX_SHADERS = {{
    {.hash = 0x7DF7491E, .quad_shader = __rt_particle_quads_18FE5E2B},
    {.hash = 0xAF6C187A, .quad_shader = __rt_particle_quads_085DDEDD},
    {.hash = 0xB6F63295, .quad_shader = __rt_particle_quads_B5D63E8A},
}};
constexpr std::array<twattila::rt_scene::SmokePixelShader, 14> SMOKE_PIXEL_SHADERS = {{
    {.hash = 0x18FE5E2B}, {.hash = 0x31C72F52}, {.hash = 0x7115DE09}, {.hash = 0x7E4C1E86}, {.hash = 0x957E6AB7}, {.hash = 0x88F69BA2},
    {.hash = 0x085DDEDD}, {.hash = 0x8803D82E}, {.hash = 0xBEDE8BDC},
    {.hash = 0xB5D63E8A}, {.hash = 0x803E1461}, {.hash = 0xCC3CB1B7}, {.hash = 0x449320EB}, {.hash = 0x414C76BF},
}};

// Ray tracing's (twattila/rt_scene.hpp).
twattila::rt_scene::Sliders rt_sliders;

// Torch and Fire Shadows: in a light draw where rt_scene's light hook (InstallPointLights, registered before this) bound this
// frame's lit bits at t42, ours draws in the game's place and the game's is bound again after it (finalize).
struct LightShadows {
  std::shared_mutex mutex;
  ID3D11Device* device = nullptr;  // ours' (compared only)
  std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, POINT_LIGHT_SHADERS.size()> ours;  // RAY_TRACED_LIGHT_SHADERS'
  Microsoft::WRL::ComPtr<ID3D11PixelShader> game_shader;          // bound again after the draw
  bool logged = false;
  bool failed = false;  // this device made none of `ours`: not tried again
};
LightShadows light_shadows;
constexpr auto OnLightShadowsDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  // Every light draw comes here (42 in A2's trace_24): without the rays or their torch row, on one atomic.
  if (!twattila::rt_scene::internal::active.load(std::memory_order_relaxed) || rt_sliders.local_lights == 0.f) return {};
  if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  const auto light = std::ranges::find(POINT_LIGHT_SHADERS, command.matched_shader_hash);
  if (light == POINT_LIGHT_SHADERS.end()) return {};
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> lit_bits;
  native->PSGetShaderResources(42, 1, lit_bits.GetAddressOf());
  if (!lit_bits) return {};
  if (light >= POINT_LIGHT_SHADERS.begin() + PLAIN_POINT_LIGHT_SHADERS && !twattila::rt_scene::DrawnLightTraced()) return {};
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& state = light_shadows;
  const std::unique_lock lock(state.mutex);
  if (state.device != device.Get()) {
    state.device = device.Get();
    state.failed = false;
    for (size_t index = 0; index < state.ours.size() && !state.failed; ++index) {
      const HRESULT result = device->CreatePixelShader(RAY_TRACED_LIGHT_SHADERS[index].data(), RAY_TRACED_LIGHT_SHADERS[index].size(), nullptr,
                                                       state.ours[index].ReleaseAndGetAddressOf());
      if (FAILED(result)) {
        state.failed = true;
        renodx::utils::log::e(std::format("[Total War] Torch and Fire Shadows: a light shader could not be made (0x{:08X}); off.",
                                          static_cast<uint32_t>(result)));
      }
    }
  }
  if (state.failed) return {};
  native->PSGetShader(state.game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  native->PSSetShader(state.ours[light - POINT_LIGHT_SHADERS.begin()].Get(), nullptr, 0);
  if (!std::exchange(state.logged, true)) {
    renodx::utils::log::i("[Total War] First run: Torch and Fire Shadows: a light drawn with the rays.");
  }
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
    auto& drawn_state = light_shadows;
    const std::unique_lock drawn_lock(drawn_state.mutex);
    if (drawn_native != nullptr) {
      drawn_native->PSSetShader(drawn_state.game_shader.Get(), nullptr, 0);
    }
    drawn_state.game_shader.Reset();
  }};
};

// Only our shaders' device (nullptr: the addon's end, DetachAddon).
void OnDestroyLightShadowsDevice(reshade::api::device* device) {
  if (device != nullptr && device->get_api() != reshade::api::device_api::d3d11) return;
  auto& state = light_shadows;
  const std::unique_lock lock(state.mutex);
  if (device != nullptr && state.device != reinterpret_cast<ID3D11Device*>(device->get_native())) return;
  for (auto& shader : state.ours) shader.Reset();
  state.device = nullptr;
}

// Ray-Traced Water Reflections (Experimental: the Reflections method Ray-Traced, off by default). The water is drawn forward
// after its reflections 7C9C8ECF (helpers screen_space_reflections_ps, below the render size: the scene copy t0, the depth
// before the water t1, the water's height map t2 / s2, b0 its camera and heights) and has no G-buffer of its own. Before
// 7C9C8ECF, rt_water_surface puts the water where 7C9C8ECF finds it (each render pixel's view ray against the height map)
// into a copy of the depth and writes the water's guides there; rt_scene's Reflections trace from that copy (the positions
// again; rt_host's rewrite_guides has nothing left to do) and ours (shaders/waterreflection00) returns the rays' reflection
// where they are bound and left from the water (b10). This frame's water, as the game's own reflections take it.
struct WaterRays {
  std::shared_mutex mutex;
  ID3D11Device* device = nullptr;  // the objects' (compared only)
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> surface;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> depth;  // R32, the game's depth's size
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> depth_uav;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depth_view;
  bool logged = false;

  void Release() {
    surface.Reset();
    constants.Reset();
    depth_view.Reset();
    depth_uav.Reset();
    depth.Reset();
    device = nullptr;
  }
};
WaterRays water_rays;

// Before 7C9C8ECF. True: the rays left from the water this frame (ours draws them: no march).
bool TraceWaterReflections(reshade::api::command_list* cmd_list) {
  auto& rays = twattila::rt_scene::internal::runtime;
  float water_roughness = 0.f;
  {
    const std::unique_lock lock(rays.mutex);
    if (!rays.settings.reflections || !rays.settings.water_reflections) return false;
    water_roughness = rays.settings.water_soft ? twattila::rt_scene::WATER_SOFT_ROUGHNESS : 0.f;
  }
  if (!twattila::rt_scene::internal::active.load(std::memory_order_relaxed) || !twattila::anti_aliasing::GuidesWritten()
      || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) {
    return false;
  }
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
  const auto [width, height] = twattila::anti_aliasing::RenderSize();
  std::array<ID3D11ShaderResourceView*, 2> inputs = {};  // the depth before the water, the height map
  native->PSGetShaderResources(1, static_cast<UINT>(inputs.size()), inputs.data());
  Microsoft::WRL::ComPtr<ID3D11SamplerState> height_sampler;
  native->PSGetSamplers(2, 1, height_sampler.GetAddressOf());
  Microsoft::WRL::ComPtr<ID3D11Buffer> params;
  native->PSGetConstantBuffers(0, 1, params.GetAddressOf());
  D3D11_TEXTURE2D_DESC depth_desc = {};
  if (Microsoft::WRL::ComPtr<ID3D11Resource> resource; inputs[0] != nullptr) {
    inputs[0]->GetResource(resource.GetAddressOf());
    if (Microsoft::WRL::ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource.As(&texture))) texture->GetDesc(&depth_desc);
  }
  const auto release = [](auto* object) {
    if (object != nullptr) object->Release();
  };
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> surface_depth;
  auto& state = water_rays;
  if (inputs[1] != nullptr && height_sampler && params && depth_desc.SampleDesc.Count == 1 && width != 0 && height != 0
      && width <= depth_desc.Width && height <= depth_desc.Height) {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const std::unique_lock lock(state.mutex);
    D3D11_TEXTURE2D_DESC kept_desc = {};
    if (state.depth) state.depth->GetDesc(&kept_desc);
    if (state.device != device.Get() || kept_desc.Width != depth_desc.Width || kept_desc.Height != depth_desc.Height) {
      state.Release();
      const D3D11_TEXTURE2D_DESC desc = {.Width = depth_desc.Width, .Height = depth_desc.Height, .MipLevels = 1, .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R32_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
      D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
      view_desc.Texture2D.MipLevels = 1;
      const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (SUCCEEDED(device->CreateComputeShader(__rt_water_surface.data(), __rt_water_surface.size(), nullptr, state.surface.GetAddressOf()))
          && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, state.constants.GetAddressOf()))
          && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, state.depth.GetAddressOf()))
          && SUCCEEDED(device->CreateUnorderedAccessView(state.depth.Get(), &uav_desc, state.depth_uav.GetAddressOf()))
          && SUCCEEDED(device->CreateShaderResourceView(state.depth.Get(), &view_desc, state.depth_view.GetAddressOf()))) {
        state.device = device.Get();
      }
    }
    if (state.device == device.Get()) {
      const std::array<uint32_t, 4> constants = {width, height, std::bit_cast<uint32_t>(water_roughness), 0u};
      native->UpdateSubresource(state.constants.Get(), 0, nullptr, constants.data(), 0, 0);
      // The compute bindings it changes put back (the game's next dispatch may count on them).
      Microsoft::WRL::ComPtr<ID3D11ComputeShader> game_shader;
      std::array<ID3D11ShaderResourceView*, 2> game_views = {};
      std::array<ID3D11UnorderedAccessView*, 5> game_uavs = {};
      std::array<ID3D11Buffer*, 2> game_constants = {};
      std::array<ID3D11SamplerState*, 1> game_sampler = {};
      native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
      native->CSGetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
      native->CSGetUnorderedAccessViews(0, static_cast<UINT>(game_uavs.size()), game_uavs.data());
      native->CSGetConstantBuffers(0, static_cast<UINT>(game_constants.size()), game_constants.data());
      native->CSGetSamplers(0, 1, game_sampler.data());
      const auto& bridge = twattila::dlaa_bridge::bridge;
      const std::array<ID3D11UnorderedAccessView*, 5> uavs = {state.depth_uav.Get(), bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(),
                                                              bridge.normals.uav.Get(), bridge.roughness.uav.Get()};
      const std::array<ID3D11Buffer*, 2> constant_buffers = {params.Get(), state.constants.Get()};
      constexpr std::array<UINT, 5> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
      native->CSSetShader(state.surface.Get(), nullptr, 0);
      native->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
      native->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), KEEP_COUNTS.data());
      native->CSSetConstantBuffers(0, static_cast<UINT>(constant_buffers.size()), constant_buffers.data());
      native->CSSetSamplers(0, 1, height_sampler.GetAddressOf());
      native->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
      native->CSSetShader(game_shader.Get(), nullptr, 0);
      native->CSSetUnorderedAccessViews(0, static_cast<UINT>(game_uavs.size()), game_uavs.data(), KEEP_COUNTS.data());
      native->CSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
      native->CSSetConstantBuffers(0, static_cast<UINT>(game_constants.size()), game_constants.data());
      native->CSSetSamplers(0, 1, game_sampler.data());
      std::ranges::for_each(game_views, release);
      std::ranges::for_each(game_uavs, release);
      std::ranges::for_each(game_constants, release);
      std::ranges::for_each(game_sampler, release);
      surface_depth = state.depth_view;
    }
  }
  std::ranges::for_each(inputs, release);
  if (!surface_depth) return false;
  const bool reflected = twattila::rt_scene::BindReflections(cmd_list, false, true, surface_depth.Get());
  bool water_traced = false;
  {
    const std::unique_lock lock(rays.mutex);
    water_traced = rays.water_traced;
  }
  if (!(reflected && water_traced)) return false;
  const std::unique_lock lock(state.mutex);
  if (!std::exchange(state.logged, true)) {
    renodx::utils::log::i("[Total War] First run: Ray-Traced Water Reflections: the water's surface from its height map, 7C9C8ECF drawn with the rays.");
  }
  return true;
}

// Only our objects' device (nullptr: the addon's end, DetachAddon).
void OnDestroyWaterRaysDevice(reshade::api::device* device) {
  if (device != nullptr && device->get_api() != reshade::api::device_api::d3d11) return;
  auto& state = water_rays;
  const std::unique_lock lock(state.mutex);
  if (device != nullptr && state.device != reinterpret_cast<ID3D11Device*>(device->get_native())) return;
  state.Release();
}

renodx::mods::shader::CustomShaders custom_shaders;
renodx::utils::settings::Settings settings;

void BuildRuntimeData() {
  custom_shaders = {
      UpgradeRTVReplaceShader(0xEE1DA45C),
      UpgradeRTVReplaceShader(0xA674585B),  // dof00 (DOF High): 16-bit target
      UpgradeRTVReplaceShader(0x850AEE44),
      UpgradeRTVReplaceShader(0x56DE55F3),
      UpgradeRTVReplaceShader(0x9BA371A3),
      UpgradeRTVReplaceShader(0x2C229891),
      UpgradeRTVReplaceShader(0xCB9D771B),
      UpgradeRTVReplaceShader(0x129A6955),
      UpgradeRTVReplaceShader(0x47B6D580),
      UpgradeRTVReplaceShader(0x200D77F2),
      UpgradeRTVReplaceShader(0x32F67EF7),  // t09 constant tone mapper with bloom
      UpgradeRTVReplaceShader(0x682B15ED),  // t10 constant tone mapper
      UpgradeRTVReplaceShader(0x70E194B5),  // t11-t14 hdr_to_screen, low post-processing quality
      UpgradeRTVReplaceShader(0xB39E2228),
      UpgradeRTVReplaceShader(0x3281E5FF),
      UpgradeRTVReplaceShader(0x9A5D3C0B),
      UpgradeRTVReplaceShader(0x25BD6591),  // dof03 (dof00 without distortion): 16-bit target
      UpgradeRTVReplaceShader(0xE0885F7F),  // dof04 / dof05 pixel shader DOF blurs
      UpgradeRTVReplaceShader(0x30F36F29),
      __ALL_CUSTOM_SHADERS,
  };
  // Torch and Fire Shadows' light shaders stay the game's: ours only where the rays are bound (OnLightShadowsDraw).
  for (const uint32_t hash : POINT_LIGHT_SHADERS) {
    custom_shaders.erase(hash);
  }
  // The depth of field passes (16-bit targets, between the tone mapper EE1DA45C and hdr_to_screen) are neither of the two: the
  // upscaler's place, anti-aliasing and the screen-space shadows' frame end go by those two alone.
  for (const uint32_t depth_of_field : {0xA674585Bu, 0x25BD6591u, 0xE0885F7Fu, 0x30F36F29u}) {
    custom_shaders[depth_of_field].on_drawn = nullptr;
  }
  // The tone mappers' target is RGBA16F too (ConfigureAddon's second upgrade), as hdr_to_screen's: the format no longer tells the
  // two apart. The anti-aliasing hears of the tone mapper's draw only while the upscaler has its place before it; its place after
  // the tone mapper, the debug views and the screen-space shadows' frame end stay at hdr_to_screen.
  for (const uint32_t tone_mapper : {0xEE1DA45Cu, 0x32F67EF7u, 0x682B15EDu}) {
    custom_shaders[tone_mapper].on_drawn = [](auto* cmd_list) {
      if (twattila::anti_aliasing::internal::before_tone_map.load(std::memory_order_relaxed)) {
        twattila::anti_aliasing::OnTonemapDrawn(cmd_list);
      }
    };
  }
  // The water's reflections (waterreflection00): the rays' where they left from the water (TraceWaterReflections), else the
  // hierarchical march's pyramid from its depth (t1).
  custom_shaders[0x7C9C8ECF].on_draw = [](auto* cmd_list) { return twattila::ssr_hiz::OnReflectionDraw(cmd_list, 1, !TraceWaterReflections(cmd_list)); };
  custom_shaders[0x7C9C8ECF].on_drawn = [](auto* cmd_list) {
    twattila::ssr_hiz::OnReflectionDrawn(cmd_list);
    twattila::rt_scene::BindReflections(cmd_list, false, false);
  };
  // Lens flares 00-03 and the vignette, drawn on the output after hdr_to_screen and its anti-aliasing (A2 trace_06
  // l.3315-3319): part of frame generation's HUD-less image, as Attila's.
  for (const uint32_t hash : {0xAFC2E867u, 0x68E9A1CEu, 0x69F4AEFCu, 0xB7758434u, 0x3968DBAEu}) {
    custom_shaders[hash].on_drawn = twattila::anti_aliasing::OnOutputEffectDrawn;
  }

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
    // Page 1's first line, the full-download note after it (Attila's order).
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "Use these in-game settings: Gamma 22 and Brightness 10.",
        .section = "General",
        .tint = 0xFFD23C,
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
        .key = "peak_white_nits",
        .binding = &shader_injection.peak_white_nits,
        .default_value = 400.f,
        .can_reset = false,
        .label = "Peak",
        .section = "General",
        .tooltip = "Maximum brightness output in nits.",
        .min = 100.f,
        .max = 10000.f,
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
        // .is_enabled = IsHDRMode,
        // .format = "%.2f",
        // .parse = [](float value) { return value / 80.f; },
    },
    new renodx::utils::settings::Setting{
        .key = "tonemapper",
        .binding = &shader_injection.hdr,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 3.f,
        .label = "Rendering Mode",
        .section = "General",
        .tooltip = "SDR: the game's SDR.\n"
                   "HDR (PsychoV30): the HDR pipeline with PsychoV30.\n"
                   "HDR (PsychoV31): the HDR pipeline with PsychoV31, more grading sliders.\n"
                   "HDR (PsychoV35): the HDR pipeline with Musa's PsychoV35 and Hue Clip Emulation (default; the Recommended presets).\n"
                   "In-game Brightness has no effect in the HDR modes: use Exposure and Paper White.",
        .labels = {"SDR", "HDR (PsychoV30)", "HDR (PsychoV31)", "HDR (PsychoV35)"},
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
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "HDR (PsychoV35) and Video AutoHDR 0.20, the rest at its default.\n"
                   "Peak, Paper White, UI brightness, Settings Mode and output encoding are kept.",
        .on_change = []() { ApplyRecommendedPreset(); },
    },
      new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "My settings for 2500nits peak",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "Settings, I would use with a 2500nits screen.\n"
                   "Peak, Paper White, UI brightness, Settings Mode and output encoding are kept.",
        .on_change = []() {
          ApplyHDRPreset(
              3.f, 0.2f,  // rendering mode, video AutoHDR
              1.0f,  // exposure
              1.0f,  // highlights
              1.0f,  // shadows
              1.0f,  // contrast
              1.0f,  // purity_scale
              1.0f,  // cone_response_exponent
              1.0f,  // bloom
              1.0f,  // lenslare
              1.0f,  // godrays
              1.0f,  // vignette
              1.0f,  // distortion
              0.0f,  // filmgrain
              1.0f,  // some_indicators
              1.0f,  // auto_exposure_highlight_protection
              1.3288f,  // auto_exposure_highlight_headroom_stops (0.4 decades before: the same look)
              6.0f,  // vfx_fire_brightness
              6.0f,  // vfx_blood_splash_brightness
              0.7f,  // vfx_fog_brightness
              1.5f,  // vfxsnow
              1.5f,  // vfxrain
              2.0f   // hue_shift
          );
        },
    },
        new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "My settings for 1000nits peak",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "Settings, I would use with a 1000nits screen.\n"
                   "Peak, Paper White, UI brightness, Settings Mode and output encoding are kept.",
        .on_change = []() {
          ApplyHDRPreset(
              3.f, 0.2f,  // rendering mode, video AutoHDR
              1.0f,  // exposure
              1.0f,  // highlights
              1.0f,  // shadows
              1.0f,  // contrast
              1.0f,  // purity_scale
              1.0f,  // cone_response_exponent
              1.0f,  // bloom
              1.0f, //lensflare
              1.0f,  // godrays
              1.0f,  // vignette
              1.0f,  // distortion
              0.0f,  // filmgrain
              1.0f,  // some_indicators
              1.0f,  // auto_exposure_highlight_protection
              1.3288f,  // auto_exposure_highlight_headroom_stops (0.4 decades before: the same look)
              2.5f,  // vfx_fire_brightness
              3.0f,  // vfx_blood_splash_brightness
              0.7f,  // vfx_fog_brightness
              1.3f,  // vfxsnow
              1.3f,  // vfxrain
              2.0f   // hue_shift
          );
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Reset",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "Resets all image tuning and VFX sliders to their default HDR values.\n"
                   "Peak, Paper White, UI brightness, Settings Mode and output encoding are kept.",
        // No Extended mode here: PsychoV35 (ATN).
        .on_change = []() { ApplyResetPreset(3.f); },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "SDR (monitors without HDR)",
        .section = "Presets",
        .group = "preset-line-2",
        .tooltip = "For SDR monitors: Rendering Mode SDR (the game's own picture) and Output SDR (restart the game if it was\n"
                   "HDR), no video AutoHDR. The game's and the UI's white are your monitor's own white.",
        .tint = 0xFFC107,
        .on_change = []() {
          ApplySdrPreset();
          renodx::utils::settings::UpdateSettings({{"SwapChainEncoding", 2.f}});
        },
    },
    // Extra //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "dof",
    //     .binding = &shader_injection.dof,
    //     .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
    //     .default_value = 1.f,
    //     .label = "Depth of Field",
    //     .section = "Extra",
    //     .tooltip = "Toggle depth of field effect.",
    // },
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
        .default_value = 1.0f,
        .label = "Exposure",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "highlights",
        .binding = &shader_injection.highlights,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Highlights",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "shadows",
        .binding = &shader_injection.shadows,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Shadows",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "contrast",
        .binding = &shader_injection.contrast,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Contrast",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "purity_scale",
        .binding = &shader_injection.saturation,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Saturation / Purity",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "cone_response_exponent",
        .binding = &shader_injection.cone_response_exponent,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Cone Response Exponent",
        .section = "Psycho V30",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },
    new renodx::utils::settings::Setting{
        .key = "hue_shift",
        .binding = &shader_injection.hue_shift,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "Highlight Hue Shift",
        .section = "Psycho V30",
        .tooltip = "Hue shift of bright highlights, like SDR: fire and explosions turn orange/yellow instead of pink/red.\n0 = none, 1 = PsychoV30's default, 2 = full.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },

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
               "0 = off, 1 = SDR hues. Default 0.05.",
               1.f, 0.05f),
    v31_slider("v31_highlight_saturation_shift", &shader_injection.v31_highlight_saturation_shift,
               "Highlight Saturation Shift",
               "Gives bright colors the saturation of the SDR image (fire cores less pale and pink).\n"
               "0 = off (default), 1 = SDR's.",
               1.f, 0.f),

    ///EXTRA-----////

    new renodx::utils::settings::Setting{
        .key = "bloom",
        .binding = &shader_injection.bloom,
        .default_value = 1.f,
        .label = "Bloom",
        .section = "Extra",
        .tooltip = "Bloom multiplier.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "lensflare",
        .binding = &shader_injection.lensflare,
        .default_value = 1.f,
        .label = "Lensflare",
        .section = "Extra",
        .tooltip = "Multiplier on lens flares.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "godrays",
        .binding = &shader_injection.godrays,
        .default_value = 1.f,
        .label = "Godrays",
        .section = "Extra",
        .tooltip = "Multiplier on godrays.  Needs in-game Sun Rays setting on.",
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
        .tooltip = "Multiplier on depth of field blur. Needs in-game Depth of Field on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "distortion",
        .binding = &shader_injection.uvdistort,
        .default_value = 1.f,
        .label = "Distortion",
        .section = "Extra",
        .tooltip = "Multiplier on Distortion. Needs in-game setting on.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
    },
    new renodx::utils::settings::Setting{
        .key = "filmgrain",
        .binding = &shader_injection.filmgrain,
        .default_value = 1.f,
        .label = "Filmgrain",
        .section = "Extra",
        .tooltip = "Multiplier on filmgrain. Needs in-game setting on.",
        .min = 0.f,
        .max = 2.f,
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
        .tooltip = "Brightness of selected highlight indicators, particularly useful at night.",
        .min = 0.1f,
        .max = 2.0f,
        .format = "%.1f",
        .is_enabled = IsHDRMode,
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
        .is_enabled = [] { return IsHDRMode() && IsHdrOutput(); },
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
        .is_enabled = [] { return IsHDRMode() && IsHdrOutput() && shader_injection.video_autohdr > 0.f; },
    },
    


    // Auto Exposure //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_protection",
        .binding = &shader_injection.auto_exposure_highlight_protection,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.0f,
        .label = "Modded Auto Exposure",
        .section = "Extra (Experimental)",
        .tooltip = "Reduces the exposure influence of isolated highlights such as the sun, fire, and sparks without reducing their rendered brightness. Off is stock.",
        .labels = {"Off (Stock)", "On (Protected)"},
    },
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_highlight_headroom_stops",
        .binding = &shader_injection.auto_exposure_highlight_headroom_stops,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = AUTO_EXPOSURE_HEADROOM_DEFAULT,
        .label = "Modded Auto Exposure: Sensitivity",
        .section = "Extra (Experimental)",
        .tooltip = "Maximum metered highlight above the frame average, in stops. Lower values protect exposure more strongly. Higher values are closer to stock.",
        .min = 1.0f,
        .max = 8.0f,
        .format = "%.1f",
        .is_enabled = IsModdedAutoExposureEnabled,
    },
    new renodx::utils::settings::Setting{
        .key = "sky_smooth_strength",
        .binding = &shader_injection.sky_smooth_strength,
        .default_value = 1.f,
        .label = "Fog & Sky Smoothing Strength",
        .section = "Extra (Experimental)",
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
        .label = "Fog & Sky Smoothing",
        .section = "Extra (Experimental)",
        .tooltip = "Removes the vertical lines and blocks the game's low-resolution sky leaves in thick fog.\n"
                   "Higher: smoother, a little heavier.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    new renodx::utils::settings::Setting{
        .key = "sky_deband",
        .binding = &shader_injection.sky_deband,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Sky Debanding",
        .section = "Extra (Experimental)",
        .tooltip = "Smooths the sky's banding and adds fine dither.\n"
                   "Higher: removes wider bands, softens sky details more.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    // VFX //////////////////////////////////////////////////////////////////////////////////////
    new renodx::utils::settings::Setting{
        .key = "vfx_fire_brightness",
        .binding = &shader_injection.vfxfirebrightness,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: fire/smoke/unit's dust",
        .section = "VFX",
        .tooltip = "Fire, embers, sparks, smoke and the units' dust. At most 10 recommended, with Modded Auto Exposure on.",
        .min = 1.0f,
        .max = 30.0f,
        .format = "%.1f",
    },
    new renodx::utils::settings::Setting{
        .key = "vfx_blood_splash_brightness",
        .binding = &shader_injection.vfxbloodsplash,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: Blood splash",
        .section = "VFX",
        .tooltip = "Brightness of blood splashes. At most 10 recommended.",
        .min = 1.0f,
        .max = 30.0f,
        .format = "%.0f",
    },
    new renodx::utils::settings::Setting{
        .key = "vfx_fog_brightness",
        .binding = &shader_injection.vfxfogbrightness,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: Storms (Sand/Fog)",
        .section = "VFX",
        .tooltip = "Brightness of the fog colour on particles (sand and fog storms). At most 1 recommended.",
        .min = 0.1f,
        .max = 4.0f,
        .format = "%.1f",
    },
      new renodx::utils::settings::Setting{
        .key = "vfxsnow",
        .binding = &shader_injection.vfxsnow,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: Snowflakes",
        .section = "VFX",
        .tooltip = "Brightness of snowflakes. At most 5 recommended.",
        .min = 0.1f,
        .max = 20.0f,
        .format = "%.1f",
    },
        new renodx::utils::settings::Setting{
        .key = "vfxrain",
        .binding = &shader_injection.vfxrain,
        .value_type = renodx::utils::settings::SettingValueType::FLOAT,
        .default_value = 1.0f,
        .label = "VFX Brightness: rain",
        .section = "VFX",
        .tooltip = "Brightness of rain. At most 5 recommended.",
        .min = 0.1f,
        .max = 20.0f,
        .format = "%.1f",
    },
    /////////////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_base_brightness",
    //     .binding = &shader_injection.vfxbasebrightness,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: Flame, Dust, Clouds & Smoke",
    //     .section = "Extra (Experimental)",
    //     .tooltip = "Brightness of smoke, clouds, dust, and flame. This does not boost the inner fire color.",
    //     .min = 1.0f,
    //     .max = 30.0f,
    //     .format = "%.1f",
    //     .is_visible = IsAdvancedSettings,
    // },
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

// Graphics (Experimental): the sliders, through the LOD pick hook (model detail), Attila's unit hook
// (twattila/graphics_hooks.hpp) and engine tweaks (filled in ConfigureAddon).
std::array<tw::engine_tweaks::Option, 4> unit_detail;  // foot soldiers, cavalry, elephants, artillery
tw::engine_tweaks::Option unit_animation;
tw::engine_tweaks::Option unit_variety;
tw::engine_tweaks::Option footstep_effects;
tw::engine_tweaks::Option dead_units;
tw::engine_tweaks::Option model_detail;
tw::engine_tweaks::Option terrain_detail;
tw::engine_tweaks::Option building_detail;
// Campaign Tree Detail (Attila's): the engine's rigid_campaign_tree_lod alone (Rome II's tree hook isn't in graphics_hooks).
tw::engine_tweaks::Option campaign_trees;
// Small Soldiers as Sprites (Attila's): the unit hook's ImposterDistance cap (Rome II's hook the same function).
float small_soldiers_as_sprites = 0.f;
float sprite_size = 20.f;  // pixels on screen
// Shadow Map Size: the game's shadowmap_extreme_quality (8192 at the highest Shadows setting).
tw::engine_tweaks::Option shadow_map = {.scale = 0.f};
// Two Shadow Cascades Under Rays (Experimental, off; Attila's row): Rome II's shadow quality switch (shadow_cascades.hpp).
float shadow_cascades_row = 0.f;
// Whether the rays shadowed the sun (rt_scene::RaysShadowTheSun): this session's answer, until there is one the last
// session's. Where they can't run (no helper, no ray tracing, the game's MSAA), two cascades would be all the sun
// shadows there are.
bool rays_shadow_the_sun = false;
uint8_t* shadow_cascades_code = nullptr;  // null: not found, or its values another mod's
bool shadow_cascades_searched = false;
bool two_shadow_cascades_written = false;

// 3-5's cascade counts and tiers as 1-2's where `two`, else the game's; written only when that changes, the code found the
// first time `two` is.
void SetShadowCascades(bool two) {
  if (two == two_shadow_cascades_written) return;
  if (!shadow_cascades_searched) {
    shadow_cascades_searched = true;
    if (HMODULE module = GetModuleHandleW(L"empire.retail.dll"); module != nullptr) {
      shadow_cascades_code = twrome2::shadow_cascades::Find(tw::engine_tweaks::ModuleSections(module).code);
    }
    renodx::utils::log::i("[Total War] Graphics: shadow cascades ",
                          shadow_cascades_code != nullptr ? "found" : "not found, or changed by another mod");
  }
  if (shadow_cascades_code == nullptr) return;
  DWORD protection;
  if (VirtualProtect(shadow_cascades_code, twrome2::shadow_cascades::CODE_SIZE, PAGE_EXECUTE_READWRITE, &protection) == FALSE) {
    renodx::utils::log::w(std::format("[Total War] Graphics: shadow cascades: the game's code could not be made writable (error {}); not applied.",
                                      GetLastError()));
    shadow_cascades_code = nullptr;  // not tried again
    return;
  }
  twrome2::shadow_cascades::Write(shadow_cascades_code, two);
  VirtualProtect(shadow_cascades_code, twrome2::shadow_cascades::CODE_SIZE, protection, &protection);
  FlushInstructionCache(GetCurrentProcess(), shadow_cascades_code, twrome2::shadow_cascades::CODE_SIZE);
  two_shadow_cascades_written = two;
}
// Every engine option above, then the tests' (Graphics 2 of 2: more_tests.h, twattila/engine_tests.hpp).
std::vector<tw::engine_tweaks::Option*> graphics_options;
std::vector<twattila::engine_tests::EngineTest> engine_tests;
std::atomic<bool> at_start_done = false;
std::atomic<bool> at_start_stop = false;
HMODULE addon_module_handle = nullptr;
twattila::feature_settings::SssSliders sss_sliders;
// Smoke Shadows without rays (Experimental, off; twattila/smoke_map.hpp): the particles Smoke Shadows' quad shaders stream.
twattila::smoke_map::Sliders smoke_map_sliders;
twattila::feature_settings::AaSliders aa_sliders = {.dlss_input = 0.f};
// Skip the Shadow Maps (Experimental, off): Ray-Traced Shadows Only with the rays' sun shadows (rt_scene InstallShadowsOnly).
float rays_skip_cascades_row = 0.f;
float shadow_pass_row = 0.f;  // Skip the Game's Shadow Map Work (twattila/shadow_pass.hpp: Rome II's one-argument Render)
// Faster Game CPU Code (twattila/engine_code.hpp, Game::ROME2): Attila's three routines on this game's build (the soldier
// draw's rounding at its own stack slots, float to half and fmod the same bytes; test/tw_engine_code with this game's DLL:
// every register and the x87 state the game's). Experimental, off until a game run.
float engine_code_row = 0.f;
// Texture LOD Bias on All Textures (Experimental, graphics_page.hpp; Warhammer III's and Attila's row): the game's wrapping
// trilinear samplers biased too (twattila/texture_lod_bias.hpp SetWrappingTrilinear).
float lod_bias_trilinear_row = 0.f;

void SyncEarlyLoad() { twattila::engine_tests::SyncEarlyLoad(addon_module_handle, engine_tests); }
renodx::utils::settings::Setting* graphics_status = nullptr;
bool graphics_found = false;
bool graphics_sliders_found = false;  // OnInitDevice's
bool graphics_hooks_installed = false;


// Ambient Occlusion Visibility Bitmask (twattila/ao_pass.hpp): the addon's own shader in place of the game's AO
// pass (whose replacement is the game's code only).
constexpr std::array<twattila::ao_pass::AmbientOcclusionDraw, 1> AO_DRAWS = {{
    {.shader_hash = 0x1ED22F9C, .bitmask = __ao_bitmask01, .upsample = __ao_upsample01, .resolve = __ao_resolve01,
     .denoise = __ao_denoise01, .blurs = {0x41894C1F, 0x7DDD84A3}},  // ssao01, its blurs (the shared round's census)
}};
// The same shaders at the sun draws in the frames without that pass (twattila/ao_at_sun.hpp: the in-game SSAO off,
// every graphics preset's but the top one).
constexpr std::array<uint32_t, 1> GAME_AO_PASSES = {0x1ED22F9C};
constexpr twattila::ao_pass::AmbientOcclusionDraw AO_AT_SUN_DRAW = {
    .bitmask = __ao_at_sun_bitmask, .upsample = __ao_at_sun_upsample, .resolve = __ao_at_sun_resolve,
    .denoise = __ao_at_sun_denoise, .frame_offset = offsetof(ShaderInjectData, ssao_frame)};

// Its camera constants at their places in Attila's camera_VS_PS (frame_history::AttilaCamera) for the
// screen-space shadows and the AO filter (destination, source, bytes).
constexpr std::array<twattila::frame_history::CameraRun, 6> CAMERA_LAYOUT = {{
    {.destination = 0, .source = 0, .bytes = 12},
    {.destination = 16, .source = 16, .bytes = 192},
    {.destination = 272, .source = 272, .bytes = 64},
    {.destination = 336, .source = 208, .bytes = 64},
    {.destination = 400, .source = 336, .bytes = 52},
    {.destination = 464, .source = 400, .bytes = 16},
}};

// DLAA / DLSS object motion (twattila/anti_aliasing.hpp, as Attila's): the game's shaders whose things move on
// their own and their motion versions (tools\tw\attila_motion\port_motion.py, GPU-checked by test_motion.py).
using twattila::anti_aliasing::MotionKind;
constexpr std::array<twattila::anti_aliasing::MotionShader, 39> MOTION_SHADERS = {{
    {.hash = 0xD4D9A7CE, .motion_shader = __motion_grass00},
    {.hash = 0x239E12B0, .motion_shader = __motion_grass01},
    {.hash = 0x69FCD0B3, .motion_shader = __motion_grass_sm41},
    {.hash = 0xD0587AC7, .motion_shader = __motion_grass_plant_sm3},
    {.hash = 0x2D15A993, .motion_shader = __motion_grass_plant_sm5},
    {.hash = 0x5AB72F3F, .motion_shader = __motion_grass_lq},
    {.hash = 0x41FE62A8, .motion_shader = __motion_leaf_sm3_a},
    {.hash = 0x0DEC7CAB, .motion_shader = __motion_leaf_sm41_a},
    {.hash = 0xC36E2C1C, .motion_shader = __motion_leaf_sm5_a},
    {.hash = 0x929D693E, .motion_shader = __motion_leaf_lq},
    {.hash = 0x3333EFDC, .motion_shader = __motion_branch_sm3_a},
    {.hash = 0xEFCA94BC, .motion_shader = __motion_branch_sm41_b},
    {.hash = 0x7932D95F, .motion_shader = __motion_branch_lq},
    {.hash = 0xA30C5E0B, .motion_shader = __motion_unit_sm3_b, .kind = MotionKind::UNIT},
    {.hash = 0x0F1FBD46, .motion_shader = __motion_unit_4_bones_sm3_a, .kind = MotionKind::UNIT},
    {.hash = 0x1675B565, .motion_shader = __motion_unit_dismember_sm3, .kind = MotionKind::UNIT},
    {.hash = 0x9E564D81, .motion_shader = __motion_unit_4_bones_dismember_sm3, .kind = MotionKind::UNIT},
    {.hash = 0xA3550981, .motion_shader = __motion_unit_sm41_b, .kind = MotionKind::UNIT},
    {.hash = 0x1CD702E3, .motion_shader = __motion_unit_4_bones_sm41_a, .kind = MotionKind::UNIT},
    {.hash = 0x63DB20CA, .motion_shader = __motion_unit_dismember_sm41, .kind = MotionKind::UNIT},
    {.hash = 0xF2990459, .motion_shader = __motion_unit_4_bones_dismember_sm41, .kind = MotionKind::UNIT},
    {.hash = 0x59431BB2, .motion_shader = __motion_rigid_sm3_a, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_sm3_a},
    {.hash = 0x658FEA51, .motion_shader = __motion_rigid_sm3_b, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_sm3_b},
    {.hash = 0xF343950E, .motion_shader = __motion_rigid_sm41_b, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_sm41_b},
    {.hash = 0x3E086AFB, .motion_shader = __motion_rigid_lq, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_lq},
    {.hash = 0x54FB9355, .motion_shader = __motion_rigid_blend_sm3_a, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_blend_sm3_a},
    {.hash = 0xEBB7BFED, .motion_shader = __motion_rigid_blend_sm3_b, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_blend_sm3_b},
    {.hash = 0x95A90798, .motion_shader = __motion_rigid_blend_wind_sm3_a, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_blend_wind_sm3_a},
    {.hash = 0xB08CD963, .motion_shader = __motion_rigid_blend_wind_sm3_b, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_blend_wind_sm3_b},
    {.hash = 0x5E27F261, .motion_shader = __motion_oldocean_a},
    {.hash = 0xF5D2B072, .motion_shader = __motion_oldocean_b},
    {.hash = 0x997A7119, .motion_shader = __motion_cloth_sm3_b, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_cloth_sm3_b},
    {.hash = 0x438E2D53, .motion_shader = __motion_sail_sm3_a, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sm3_a},
    {.hash = 0x2C98F649, .motion_shader = __motion_sail_symbol_sm3_a, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_symbol_sm3_a},
    {.hash = 0x4F90C2B5, .motion_shader = __motion_rope_sm3_a, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_rope_sm3_a},
    {.hash = 0x305E3F04, .motion_shader = __motion_ocean_deep_a, .kind = MotionKind::HISTORY, .history_textures = 0b10},
    {.hash = 0xC9C8E179, .motion_shader = __motion_ocean_shallow_sm3_b, .kind = MotionKind::HISTORY, .history_textures = 0b1010},
    {.hash = 0x39FAADBB, .motion_shader = __motion_ocean_shallow_sm4_a, .kind = MotionKind::HISTORY, .history_textures = 0b1010},
    {.hash = 0x00C16C03, .motion_shader = __motion_ocean_coast_a, .kind = MotionKind::HISTORY, .history_textures = 0b101010},
}};

// Light Bounce (twattila/light_bounce.hpp): directionallight.hlsl ps30 slm / slm_reflection (standard) and
// skinlm, every shadow method, with the camera at b0 and the G-buffer at t0-t3.
// Ray tracing's scene (twattila/rt_scene.hpp; tools\tw\rt_scene_map.py): the main view's terrain (old and custom
// geom, shader models 3 and 4.1), rigid objects, tree branches and leaves and units (Rome II's own:
// data_rome2.pack's builds), and their capture versions (world positions; leaves also UVs).
// Light Through All Banners (Experimental, off): the unit banners as thin cloth. Their models (data.pack's 4
// ui/3dui/models/default/army_banner_flag_*) are the only ones of Rome II's 14337 with rigid material 29, and the traces'
// rigidtextureblendwind draws (95A90798, its low-quality twin B08CD963) have exactly their index counts (3456 / 3672 /
// 4212): tools/tw/rome2/par_r2_rmv2_census.txt. rigidtextureblend (54FB9355 / EBB7BFED, material 30) also draws ships'
// damage parts: solid. In the main view the traces draw the banners only as 3D UI after the tone mapper (no capture);
// the game's shadow pass draws the campaign's flags and the battle banners' poles, and the rays take them there
// (SCENE_SHADERS' cascade_keep).
float rays_banner_light_row = 0.f;
// Rarer Objects in the Rays (Experimental): the scene's families drawn in no trace (level B: SCENE_SHADERS' held_row).
float rays_untraced_casters_row = 1.f;
// The rays' cut-outs (rt_scene::InstallCutOuts, as Attila's): the unit pixel shaders that clip at their diffuse's alpha
// (sample t0 at TEXCOORD1, discard below 128 / 255; names.tsv, the bytes): the weighted* families' ps30_gbuffer* and
// ps30_alpha_overlay* entries (data_rome2.pack's, its overrides of data.pack left out); 18 drawn with a unit VS in ATN's 71
// traces (level A: DDDFEBA6, 4AD298CF, 1B291719, 42990BB4, 4AB12059, 437EE18A, 5EDD098A, 6B283703, FA1FD9E1, EBD4C46F and
// the overlays 398DB3E5, A68033F9, 51507813, 4DD4A158, 0281025B, 18709598, C655E116, BDB29482), the rest level B. Not the
// no_clip, forward or shadow entries, nor the blood ones that discard on the dismember interpolant alone. The one loaded
// unlit build, 7AD5D079 (the eight weighted* ps30_gbuffer_unlit), clips the same way (the every-shader census with the
// packs' load order; as Attila's 8D6387CF). Sorted.
constexpr std::array<uint32_t, 89> UNIT_CUT_OUT_PIXEL_SHADERS = {
    0x0281025B, 0x02A3994E, 0x04F869A3, 0x091753D0, 0x0DEBDB7D, 0x0F7E0B2E, 0x12E8E94F, 0x17854E59, 0x180AF747,
    0x18709598, 0x1B291719, 0x270D904C, 0x33A1DD55, 0x398DB3E5, 0x3B5D3EAF, 0x3E2EE49A, 0x3E3DBD68, 0x3E9E9FBC,
    0x4020E395, 0x403D808E, 0x42990BB4, 0x42E89941, 0x437EE18A, 0x44C4367E, 0x4AB12059, 0x4AD298CF, 0x4D4E56B5,
    0x4DD4A158, 0x4E652F91, 0x5046469E, 0x51507813, 0x558B58F1, 0x59856C46, 0x5BBEF3AB, 0x5CFA3542, 0x5EDD098A,
    0x603B9400, 0x64985D6A, 0x67ECD81E, 0x6B283703, 0x6B7594DF, 0x6D4AC63A, 0x7005B6CC, 0x7457B4C3, 0x76097222,
    0x776478FB, 0x77F78501, 0x7AD5D079, 0x7EA78E56, 0x7EAD699A, 0x80ED4000, 0x86F12918, 0x8B331B02, 0x8B4F799B,
    0x91C9675E, 0x92130074, 0x92DD9320, 0x9A0CEE09, 0xA631FE35, 0xA63CAB60, 0xA68033F9, 0xAE52A97A, 0xAFA7FE9C,
    0xAFCF3D01, 0xB168B30A, 0xB3455395, 0xB472B3AD, 0xB67F9CC8, 0xB682C0D6, 0xBD2B4EAA, 0xBDB29482, 0xC457FAB8,
    0xC4AE865C, 0xC655E116, 0xC6AC4399, 0xC745B3D0, 0xCB1560CE, 0xDCAFC814, 0xDDDFEBA6, 0xDE8841DF, 0xE2041D57,
    0xE6B857F9, 0xEBD4C46F, 0xEC8A8869, 0xF138735D, 0xF94DFB49, 0xF99FFC44, 0xFA1FD9E1, 0xFED3F26F};
// The rigid objects' G-buffer pixel shaders that alpha-test their diffuse map (rigid* ps30_gbuffer_alpha_test* and
// ps30_gbuffer_shroud*, the low-quality ones too: t0's alpha at TEXCOORD1 below 0.35, as 17CAF4B6's). Each notes its texture as
// the shadow pass's draw does, so fences, nets and tents have their holes in the rays with the game's shadows off too
// (test/tw_rome2_thrones_masks_blood). Sorted.
constexpr std::array<uint32_t, 55> RIGID_CUT_OUT_PIXEL_SHADERS = {
    0x016F9835, 0x05161731, 0x052741AE, 0x0D90CE8D, 0x11536276, 0x13736174, 0x16B712A2, 0x1B8E5FE7, 0x200E9608, 0x23710994,
    0x29624061, 0x2979AC5E, 0x2FDE8C6E, 0x4E30DB17, 0x5028E9AC, 0x50CB9C34, 0x51ADC419, 0x552C4C98, 0x567C2F60, 0x58302E54,
    0x5DF16770, 0x68D9D10A, 0x6DF7E926, 0x6E148F4D, 0x6F806CC5, 0x703FC027, 0x706D3090, 0x7302C7FD, 0x7D4FBD5B, 0x7E359166,
    0x8425AE64, 0x8E39950A, 0x96483833, 0x99D3062C, 0xA289C840, 0xA33A6AA0, 0xA6E54AF1, 0xAC016832, 0xACEBADBE, 0xB02DCABC,
    0xB203A609, 0xBD92EE26, 0xBF4EF757, 0xCAFB68D5, 0xCB994DF4, 0xD1EB8D38, 0xD46CF57B, 0xDB16C9D4, 0xDB41BC11, 0xE373FE62,
    0xE8173F71, 0xEDD82C46, 0xFC8A6650, 0xFD2484BD, 0xFEAA5BBB,
};

// The units' and rigid objects' cut-out captures (cut_out_shader): the plain capture with the UV (RT_CAPTURE_UV, o2.xy =
// TEXCOORD1). The units' at the helper's 0.5: the game's 128 / 255 cuts the same 8-bit alphas (the 88 before 7AD5D079,
// WARP: test/tw_rays_captures L; 7AD5D079 the same 0.501961 cut). The rigid rows', leaves', grass' and far trees' at their alpha_cutoff, the game's own alpha
// test, 0.35 (leaves A7EAEBD9, grass BAAE081B, far trees C5AED7B7; rigidcommon ps30_shadow_alpha_test 17CAF4B6: the same 8-bit alphas; at 0.5, 38 apart). The plain captures' programs are
// unchanged (fxc disassembly, 12 of 12).
constexpr std::array<twattila::rt_scene::SceneShader, 47> SCENE_SHADERS = {{
    {.hash = 0x83AB3AFC, .capture_shader = __rt_capture_terrain_old_sm41_a, .terrain = true},
    // The terrain with the game's Tessellation on (rigidterrain vs50_geom B1C7E29F, HS BE9FC167, DS 93979D65: 3-control-point
    // patches; in no trace, level B): 83AB3AFC's world position (the same instructions and input signature), the patches without
    // the domain shader's Phong smoothing (the corners its own). WARP against the game's bytes: test/tw_rays_captures (T).
    {.hash = 0xB1C7E29F, .capture_shader = __rt_capture_terrain_old_sm41_a, .terrain = true, .patch_triangles = true,
     .held_row = &rays_untraced_casters_row},
    {.hash = 0x2898B8F6, .capture_shader = __rt_capture_terrain_old_sm3_a, .terrain = true},
    {.hash = 0xD8475AB1, .capture_shader = __rt_capture_terrain_custom_material_sm3_b, .terrain = true},
    {.hash = 0x5B7D7DF3, .capture_shader = __rt_capture_terrain_custom_material_sm41_b, .terrain = true},
    {.hash = 0x50FD2645, .capture_shader = __rt_capture_terrain_custom_sm41_b, .terrain = true},
    {.hash = 0x1E4E269B, .capture_shader = __rt_capture_terrain_custom_sm3_a, .terrain = true},
    {.hash = 0x41FE62A8, .capture_shader = __rt_capture_leaf_sm3_a, .foliage = true, .alpha_cutoff = 0.35f},
    {.hash = 0x0DEC7CAB, .capture_shader = __rt_capture_leaf_sm41_a, .foliage = true, .alpha_cutoff = 0.35f},
    {.hash = 0xC36E2C1C, .capture_shader = __rt_capture_leaf_sm5_a, .foliage = true, .alpha_cutoff = 0.35f},
    {.hash = 0x929D693E, .capture_shader = __rt_capture_leaf_lq, .foliage = true, .alpha_cutoff = 0.35f},
    {.hash = 0x3333EFDC, .capture_shader = __rt_capture_branch_sm3_a},
    {.hash = 0xEFCA94BC, .capture_shader = __rt_capture_branch_sm41_b},
    {.hash = 0x7932D95F, .capture_shader = __rt_capture_branch_lq},
    {.hash = 0xA30C5E0B, .capture_shader = __rt_capture_unit_sm3_b, .cut_out_shader = __rt_capture_unit_cut_out_sm3_b, .dynamic = true},
    {.hash = 0x0F1FBD46, .capture_shader = __rt_capture_unit_4_bones_sm3_a, .cut_out_shader = __rt_capture_unit_4_bones_cut_out_sm3_a, .dynamic = true},
    {.hash = 0x1675B565, .capture_shader = __rt_capture_unit_dismember_sm3, .cut_out_shader = __rt_capture_unit_dismember_cut_out_sm3, .dynamic = true},
    {.hash = 0x9E564D81, .capture_shader = __rt_capture_unit_4_bones_dismember_sm3, .cut_out_shader = __rt_capture_unit_4_bones_dismember_cut_out_sm3, .dynamic = true},
    {.hash = 0xA3550981, .capture_shader = __rt_capture_unit_sm41_b, .cut_out_shader = __rt_capture_unit_cut_out_sm41_b, .dynamic = true},
    {.hash = 0x1CD702E3, .capture_shader = __rt_capture_unit_4_bones_sm41_a, .cut_out_shader = __rt_capture_unit_4_bones_cut_out_sm41_a, .dynamic = true},
    {.hash = 0x63DB20CA, .capture_shader = __rt_capture_unit_dismember_sm41, .cut_out_shader = __rt_capture_unit_dismember_cut_out_sm41, .dynamic = true},
    {.hash = 0xF2990459, .capture_shader = __rt_capture_unit_4_bones_dismember_sm41, .cut_out_shader = __rt_capture_unit_4_bones_dismember_cut_out_sm41, .dynamic = true},
    {.hash = 0x59431BB2, .capture_shader = __rt_capture_rigid_sm3_a, .rows_shader = __motion_record_rigid_sm3_a,
     .cut_out_shader = __rt_capture_rigid_cut_out_sm3_a, .alpha_cutoff = 0.35f},
    {.hash = 0x658FEA51, .capture_shader = __rt_capture_rigid_sm3_b, .rows_shader = __motion_record_rigid_sm3_b,
     .cut_out_shader = __rt_capture_rigid_cut_out_sm3_b, .alpha_cutoff = 0.35f},
    {.hash = 0xF343950E, .capture_shader = __rt_capture_rigid_sm41_b, .rows_shader = __motion_record_rigid_sm41_b,
     .cut_out_shader = __rt_capture_rigid_cut_out_sm41_b, .alpha_cutoff = 0.35f},
    // Rigid objects with the game's Tessellation on (rigidcommon vs30_displacement E51A2D2A, HS E2BF92FC, DS A13A267D: 3-control-point
    // patches; in no trace, level B): F343950E's placement and world position (the same instructions and input signature), the
    // patches without the domain shader's displacement, which fades out 5 to 20 m from the camera. WARP: test/tw_rays_captures (T).
    {.hash = 0xE51A2D2A, .capture_shader = __rt_capture_rigid_sm41_b, .rows_shader = __motion_record_rigid_sm41_b, .patch_triangles = true,
     .held_row = &rays_untraced_casters_row},
    {.hash = 0x3E086AFB, .capture_shader = __rt_capture_rigid_lq, .rows_shader = __motion_record_rigid_lq,
     .cut_out_shader = __rt_capture_rigid_cut_out_lq, .alpha_cutoff = 0.35f},
    {.hash = 0x54FB9355, .capture_shader = __rt_capture_rigid_blend_sm3_a, .rows_shader = __motion_record_rigid_blend_sm3_a},
    // The banners the game shadows but draws after the tone mapper (ATN's traces: the campaign's army flags, 14 draws
    // in 8; the poles in battle, 52 in 5): from its shadow pass alone, every triangle kept, as Warhammer II's 7DF335FF.
    // One vertex shader for the main and the shadow pass (vs30_main = vs30_shadow; no low quality build of the shadow
    // pass), TEXCOORD0 the world. [OURS] every_draw: their instances' rows come from a dynamic buffer outside a draw's
    // key, and a banner dropped as "the same draw" would be missing in the acceleration structure. A banner in several
    // cascades is there as often, at the same place: with Light Through All Banners each copy takes its share of the sun
    // (rt_sun.hlsli SunRay: 0.35 a copy; two copies 0.12). RTXDI's scene holds each thing once. [OURS OP-213] whole cloth:
    // the flags' shadow pixel shader 3ACDFE9B cuts the torn lower edge by up to eight masks, each with a rectangle of
    // its own (3 to 12 % of the cloth); a row holds one mask. The poles' shader also draws ships' damage parts in the
    // main view: the row above. Test: test/tw_rome2_banners.
    {.hash = 0x54FB9355, .dynamic = true, .cascade_keep = __rt_outside_view_world_kept, .every_draw = true},
    {.hash = 0x95A90798, .dynamic = true, .thin_row = &rays_banner_light_row,
     .cascade_keep = __rt_outside_view_world_kept, .every_draw = true},
    {.hash = 0xEBB7BFED, .capture_shader = __rt_capture_rigid_blend_sm3_b, .rows_shader = __motion_record_rigid_blend_sm3_b},
    {.hash = 0xB08CD963, .capture_shader = __rt_capture_rigid_blend_wind_sm3_b, .rows_shader = __motion_record_rigid_blend_wind_sm3_b, .thin_row = &rays_banner_light_row},
    {.hash = 0xD4D9A7CE, .capture_shader = __rt_capture_grass_d4d9, .dynamic = true, .foliage = true, .grass = true, .alpha_cutoff = 0.35f},
    {.hash = 0x239E12B0, .capture_shader = __rt_capture_grass_239e, .dynamic = true, .foliage = true, .grass = true, .alpha_cutoff = 0.35f},
    {.hash = 0x69FCD0B3, .capture_shader = __rt_capture_grass_69fc, .dynamic = true, .foliage = true, .grass = true, .alpha_cutoff = 0.35f},
    {.hash = 0xD0587AC7, .capture_shader = __rt_capture_grass_d058, .dynamic = true, .foliage = true, .grass = true, .alpha_cutoff = 0.35f},
    {.hash = 0x2D15A993, .capture_shader = __rt_capture_grass_2d15, .dynamic = true, .foliage = true, .grass = true, .alpha_cutoff = 0.35f},
    {.hash = 0x5AB72F3F, .capture_shader = __rt_capture_grass_5ab7, .dynamic = true, .foliage = true, .grass = true, .alpha_cutoff = 0.35f},
    // Cloth (banners, tents) and sails: thin, captured every frame (the CPU moves them), as Attila's 772B26FF / D11B5EC7 (the
    // same shaders; in none of ATN's traces; their captures WARP-checked against Rome II's bytes, warp_tests/par_r2/run_rope.sh).
    // The sail symbol 2C98F649 (Attila's B2CCA764: no capture there either) lies on its sail.
    {.hash = 0x997A7119, .capture_shader = __rt_capture_cloth_sm3, .dynamic = true, .thin = true},
    {.hash = 0x438E2D53, .capture_shader = __rt_capture_sail_sm3, .dynamic = true, .thin = true},
    // Ropes (Rome II's own, 4F90C2B5: 56 of ATN's 72 traces, 12 draws of 12 indices from a dynamic buffer; the game casts them
    // into its sun map, 5082AD7D): solid, captured every frame (make_wind_motion_vs.py :world; WARP: run_rope.sh).
    {.hash = 0x4F90C2B5, .capture_shader = __rt_capture_rope_sm3, .dynamic = true},
    // Far Tree Shadows (Experimental): the far trees' cards (rigidtreebillboard D2EC24BD, drawn in 45 of ATN's 72 traces with
    // ps C5AED7B7; its MSAA twin 2C1F0C31 with B2B1A4F3 in A2; lq 60DAA886 in none) turned to the sun as Attila's, each
    // showing the tree from there; cut out by the diffuse's alpha at t1 (C5AED7B7: discard below 0.35).
    {.hash = 0xD2EC24BD, .capture_shader = __rt_capture_billboard, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .alpha_cutoff = 0.35f, .mask_slot = 1},
    {.hash = 0x2C1F0C31, .capture_shader = __rt_capture_billboard, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .alpha_cutoff = 0.35f, .mask_slot = 1},
    {.hash = 0x60DAA886, .capture_shader = __rt_capture_billboard, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .alpha_cutoff = 0.35f, .mask_slot = 1},
    // Sprite Soldier Shadows (Experimental): the far soldiers' cards (imposter A5EA617C, 36 of ATN's 72 traces with ps DC7A9187;
    // its MSAA twin 40551D07 with 7CA69EC3 in A2) turned to the sun as Attila's 1B9E7692's, cut out by the diffuse's alpha at t0.
    {.hash = 0xA5EA617C, .capture_shader = __rt_capture_imposter, .dynamic = true, .foliage = true, .sun_facing = true, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT},
    {.hash = 0x40551D07, .capture_shader = __rt_capture_imposter, .dynamic = true, .foliage = true, .sun_facing = true, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT},
    // The campaign's trees (rigidcampaigntrees AAFE8EAB, Attila's 4657DA8A code; 11 of ATN's 72 traces, C1, ps AD356CEB: its
    // diffuse's alpha at t0): placed, no wind.
    {.hash = 0xAAFE8EAB, .capture_shader = __rt_capture_campaign_tree, .rows_shader = __rt_rows_campaign_tree, .foliage = true, .still = true},
}};

// What only the campaign map draws (each in all 12 of ATN's campaign traces C1_06 / 08-18 and in none of the 21 battle traces
// A1 and C1_01 / 02): its borders (campaignborder vs30_border 98BED65B), the shroud's plane (shroud_plane vs30_shroud_main
// 8CE6B7F1) and its sea (waterplane vs30_main_campaign D96751C9). Their frames take the campaign map's world scale
// (frame_history::campaign_frames: the object motion's placement cells, rt_positions' sea), as Attila's.
constexpr std::array<uint32_t, 3> CAMPAIGN_SHADERS = {0x98BED65B, 0x8CE6B7F1, 0xD96751C9};
std::atomic_bool campaign_logged = false;
constexpr auto OnCampaignDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  if (twattila::frame_history::campaign_frames.exchange(2, std::memory_order_relaxed) == 0 && !campaign_logged.exchange(true)) {
    renodx::utils::log::i("[Total War] First run: the campaign map drawn, its frames at the campaign's world scale.");
  }
  return {};
};

// The screen-space shadows' Light Through Banners: cloth and sails (as the rays), the unit banners with Light Through All
// Banners (rays_banner_light_row's).
constexpr std::array<twattila::screen_space_shadows::ThinShader, 4> THIN_SHADERS = {{
    {.hash = 0x997A7119},
    {.hash = 0x438E2D53},
    {.hash = 0x95A90798, .row = &rays_banner_light_row},
    {.hash = 0xB08CD963, .row = &rays_banner_light_row},
}};

// Light Through Foliage (Experimental): leaves and grass (SCENE_SHADERS), and what is drawn after them. In all 56 of ATN's
// traces with foliage they come in one block, nothing else between (tools/tw/rome2/par_r2_foliage_order.py): without MSAA
// their depth pass (zprefill) after the terrain and its blended rocks, then the first rigid object; with the game's MSAA
// (A2_185833's 27-36: the rigid objects drawn first) their G-buffer draws, then the rope or the far trees' cards.
constexpr std::array<uint32_t, 10> FOLIAGE_VERTEX_SHADERS = {0x41FE62A8, 0x0DEC7CAB, 0xC36E2C1C, 0x929D693E, 0xD4D9A7CE,
                                                             0x239E12B0, 0x69FCD0B3, 0xD0587AC7, 0x2D15A993, 0x5AB72F3F};
constexpr std::array<uint32_t, 14> AFTER_FOLIAGE_VERTEX_SHADERS = {0x59431BB2, 0x658FEA51, 0xF343950E, 0x3E086AFB, 0x54FB9355,
                                                                   0xEBB7BFED, 0x95A90798, 0xB08CD963, 0xD2EC24BD, 0x2C1F0C31,
                                                                   0x60DAA886, 0xA5EA617C, 0x40551D07, 0x4F90C2B5};

// The upscaler before the tone mapper (anti_aliasing.hpp Settings::before_tone_map), as Attila's (twattila/addon.cpp
// SCENE_READERS): the passes that read the lit scene, the frame's first one first (71 frame traces). t00 reads its points from a
// 1x1 texture that 60373D72 wrote last frame; t09 and t10, which ship and are in no trace, from their constants (b1). All three
// as {log10 black, black, log10 white, white} (exposure.cs_5_0.hlsl).
// Not here: D1672A46, the constant tone mappers' bright pass (bloom03): it reads the lit scene for portraits alone, behind the
// tone mapper. The depth of field (A674585B, 25BD6591, their blurs) and the god rays (FA742BD3 and its two blurs) are drawn
// behind the tone mapper, from its output and the depth: with the upscaler before it, at the display's size.
constexpr std::array<twattila::anti_aliasing::SceneReader, 4> SCENE_READERS = {{
    {.shader_hash = 0xAD818F92, .scene_slot = 0},  // luma / bloom downsample
    {.shader_hash = 0xEE1DA45C, .scene_slot = 1, .tone_mapper = true, .points_slot = 0},         // t00
    {.shader_hash = 0x32F67EF7, .scene_slot = 0, .tone_mapper = true, .constant_points = true},  // t09
    {.shader_hash = 0x682B15ED, .scene_slot = 0, .tone_mapper = true, .constant_points = true},  // t10
}};
constexpr std::array<uint32_t, 1> SCENE_POINTS_SHADERS = {0x60373D72};
// What the engine can draw into the lit scene between the first reader above and the tone mapper: its 3D UI materials and the unit
// indicators. The selection ring 8466C20C is drawn there in 27 of the 71 traces: from the next frame on the upscaler runs at the
// tone mapper, with the ring in the scene (anti_aliasing.hpp OnLateSceneDraw).
constexpr std::array<uint32_t, 10> SCENE_LATE_DRAWS = {0x8466C20C, 0x6C744732, 0x30C1FF16, 0x04DCC8C4, 0x082B927B,
                                                       0x151B66CB, 0x8B2DA6D2, 0x92574657, 0xBE32C366, 0xA7CDABD6};

// The game's passes that read render-size textures at the display's size (texture slots), below 100%, and the
// half-size passes drawn whole (their readers: view_share::WHOLE_TEXTURES).
// The overlays' readers, as Attila's (twattila/addon.cpp RENDER_SCALE_READS): the overlays are drawn by the main camera into
// display-sized targets, so below 100% into their render share; the ocean reads them at the uv its vertex shader projects,
// the sun (slm) and the campaign's planes through g_overlay_view_projection: no camera chain view_share finds. Their share
// only while the overlay is display-sized or a halving (else as at 100%). Census: tools/tw/round_notes/bugs_1117/bug4_census.py.
constexpr std::array<twattila::view_share::RegionRead, 98> RENDER_SCALE_READS = {{
    {.shader_hash = 0xAD818F92, .slots = 0b1},                  // luma / bloom downsample
    {.shader_hash = 0x41894C1F, .slots = 0b11, .whole = true},  // AO blur_x
    {.shader_hash = 0x7DDD84A3, .slots = 0b10, .whole = true},  // AO blur_y
    {.shader_hash = 0x2A3297C6, .slots = 0b11, .whole = true},  // water refraction (3 channels)
    {.shader_hash = 0x024D3FCB, .slots = 0b1, .whole = true},   // water refraction (4 channels)
    // ocean: the colour overlays.
    {.shader_hash = 0x1528B328, .slots = 0b1010000000},  // ocean ps30_main_medium (fetch4)
    {.shader_hash = 0x18919C68, .slots = 0b10001000},  // ocean ps30_main_high (gather_4_1)
    {.shader_hash = 0x1E832D03, .slots = 0b101000000000},  // ocean ps30_main_high (software)
    {.shader_hash = 0x24E2AC2F, .slots = 0b11000000},  // ocean ps30_main_low (gather_4_1)
    {.shader_hash = 0x2A7DA7A9, .slots = 0b10001000},  // ocean ps30_main_high
    {.shader_hash = 0x35D3ACA8, .slots = 0b10001000},  // ocean ps30_main_ultra (gather_5_0)
    {.shader_hash = 0x3E664EA4, .slots = 0b101000000000},  // ocean ps30_main_high (fetch4)
    {.shader_hash = 0x3FFD0874, .slots = 0b101000000000},  // ocean ps30_main_high (pcf)
    {.shader_hash = 0x45D8E780, .slots = 0b1010000000},  // ocean ps30_main_ultra
    {.shader_hash = 0x4A9C6781, .slots = 0b100001000},  // ocean ps30_main_high (software)
    {.shader_hash = 0x54061602, .slots = 0b100001000},  // ocean ps30_main_ultra (pcf)
    {.shader_hash = 0x5751935A, .slots = 0b10001000},  // ocean ps30_main_medium (gather_4_1)
    {.shader_hash = 0x65304FA7, .slots = 0b10001000},  // ocean ps30_main_ultra
    {.shader_hash = 0x6D6677C9, .slots = 0b100001000},  // ocean ps30_main_high (fetch4)
    {.shader_hash = 0x7E4DBC55, .slots = 0b11000000},  // ocean ps30_main_low (gather_5_0)
    {.shader_hash = 0x809D7997, .slots = 0b1010000000},  // ocean ps30_main_high (gather_5_0)
    {.shader_hash = 0x881D8CD8, .slots = 0b11000000},  // ocean ps30_main_low (fetch4)
    {.shader_hash = 0x90C61F32, .slots = 0b101000000000},  // ocean ps30_main_ultra (pcf)
    {.shader_hash = 0xAA00264D, .slots = 0b101000000000},  // ocean ps30_main_ultra (fetch4)
    {.shader_hash = 0xB1046E18, .slots = 0b100001000},  // ocean ps30_main_ultra (software)
    {.shader_hash = 0xB4BAD934, .slots = 0b1010000000},  // ocean ps30_main_ultra (gather_5_0)
    {.shader_hash = 0xB7ACFDC4, .slots = 0b10001000},  // ocean ps30_main_high (gather_5_0)
    {.shader_hash = 0xCD908195, .slots = 0b1010000000},  // ocean ps30_main_medium (gather_5_0)
    {.shader_hash = 0xCE562051, .slots = 0b10001000},  // ocean ps30_main_medium (gather_5_0)
    {.shader_hash = 0xD2751155, .slots = 0b100001000},  // ocean ps30_main_high (pcf)
    {.shader_hash = 0xD627B33B, .slots = 0b1010000000},  // ocean ps30_main_ultra (gather_4_1)
    {.shader_hash = 0xDCB59029, .slots = 0b100001000},  // ocean ps30_main_ultra (fetch4)
    {.shader_hash = 0xDEE97EE1, .slots = 0b10001000},  // ocean ps30_main_ultra (gather_4_1)
    {.shader_hash = 0xE0C6CB72, .slots = 0b101000000000},  // ocean ps30_main_ultra (software)
    {.shader_hash = 0xE9780AFA, .slots = 0b10001000},  // ocean ps30_main_low (gather_5_0)
    {.shader_hash = 0xEC785ED4, .slots = 0b10001000},  // ocean ps30_main_low (gather_4_1)
    {.shader_hash = 0xF0625437, .slots = 0b10001000},  // ocean ps30_main_medium (fetch4)
    {.shader_hash = 0xF5A1526C, .slots = 0b1010000000},  // ocean ps30_main_high (gather_4_1)
    {.shader_hash = 0xF6D2D15B, .slots = 0b10001000},  // ocean ps30_main_low (fetch4)
    {.shader_hash = 0xF6E919BF, .slots = 0b1010000000},  // ocean ps30_main_medium (gather_4_1)
    // directionallight slm: the overlay.
    {.shader_hash = 0x006F587A, .slots = 0b1000},  // directionallight ps41_slm_highdef_ms (gather_5_0)
    {.shader_hash = 0x0AF04E16, .slots = 0b10000000},  // directionallight ps30_slm_highdef (gather_4_1)
    {.shader_hash = 0x0F2D401C, .slots = 0b10000000},  // directionallight ps30_slm_lowdef (software)
    {.shader_hash = 0x340CBE9D, .slots = 0b10000000},  // directionallight ps30_slm_highdef (gather_5_0)
    {.shader_hash = 0x362108F9, .slots = 0b1000},  // directionallight ps41_slm_highdef_ms (gather_4_1)
    {.shader_hash = 0x3DF56E1E, .slots = 0b1000000},  // directionallight ps30_slm_highdef (gather_5_0)
    {.shader_hash = 0x426E32B9, .slots = 0b10000000},  // directionallight ps30_slm_highdef (pcf)
    {.shader_hash = 0x4C4B1D0F, .slots = 0b1000000000},  // directionallight ps30_slm_highdef (fetch4)
    {.shader_hash = 0x4CA464D1, .slots = 0b1000000000},  // directionallight ps30_slm_highdef (software)
    {.shader_hash = 0x5167CB92, .slots = 0b1000},  // directionallight ps41_slm_highdef_ms
    {.shader_hash = 0x57E876C4, .slots = 0b10000000},  // directionallight ps30_slm_lowdef (gather_4_1)
    {.shader_hash = 0x5EA76F88, .slots = 0b1000000},  // directionallight ps30_slm_highdef (gather_4_1)
    {.shader_hash = 0x6605BBA7, .slots = 0b1000000},  // directionallight ps30_slm_lowdef (gather_5_0)
    {.shader_hash = 0x6B22774C, .slots = 0b1000000000},  // directionallight ps30_slm_highdef (pcf)
    {.shader_hash = 0x6B9FD3CD, .slots = 0b1000},  // directionallight ps41_slm_lowdef_ms
    {.shader_hash = 0x6FC5ECEA, .slots = 0b10000000},  // directionallight ps30_slm_lowdef (gather_5_0)
    {.shader_hash = 0x7358C058, .slots = 0b1000},  // directionallight ps41_slm_lowdef_ms (gather_5_0)
    {.shader_hash = 0x75650CEB, .slots = 0b10000},  // directionallight ps41_slm_lowdef_ms (fetch4)
    {.shader_hash = 0x7A216579, .slots = 0b10000000},  // directionallight ps30_slm_lowdef
    {.shader_hash = 0x7B50CFB1, .slots = 0b10000},  // directionallight ps41_slm_lowdef_ms (software)
    {.shader_hash = 0x802A199A, .slots = 0b1000000000},  // directionallight ps30_slm_lowdef (pcf)
    {.shader_hash = 0x81058A1E, .slots = 0b1000000000},  // directionallight ps30_slm_lowdef (fetch4)
    {.shader_hash = 0x82924134, .slots = 0b1000000},  // directionallight ps30_slm_lowdef (gather_4_1)
    {.shader_hash = 0x84F99EA7, .slots = 0b10000},  // directionallight ps41_slm_highdef_ms (software)
    {.shader_hash = 0x958EF5CE, .slots = 0b10000},  // directionallight ps41_slm_highdef_ms (pcf)
    {.shader_hash = 0x99DEEE40, .slots = 0b1000},  // directionallight ps41_slm_lowdef_ms (gather_4_1)
    {.shader_hash = 0x9DECD766, .slots = 0b10000000},  // directionallight ps30_slm_highdef
    {.shader_hash = 0xA250EBA2, .slots = 0b10000},  // directionallight ps41_slm_lowdef_ms (pcf)
    {.shader_hash = 0xB1322071, .slots = 0b10000000},  // directionallight ps30_slm_highdef (fetch4)
    {.shader_hash = 0xBA46D003, .slots = 0b1000000000},  // directionallight ps30_slm_lowdef (software)
    {.shader_hash = 0xC4DDDAC6, .slots = 0b10000000},  // directionallight ps30_slm_highdef (software)
    {.shader_hash = 0xD0B83CA3, .slots = 0b10000000},  // directionallight ps30_slm_lowdef (pcf)
    {.shader_hash = 0xD7F1931F, .slots = 0b10000000},  // directionallight ps30_slm_lowdef (fetch4)
    {.shader_hash = 0xFA91A41F, .slots = 0b10000},  // directionallight ps41_slm_highdef_ms (fetch4)
    // the campaign's sea, shroud plane and map quad: the overlay.
    {.shader_hash = 0x1077B1F5, .slots = 0b1000000000},  // waterplane ps30_campaign_high (gather_4_1)
    {.shader_hash = 0x10DD05B1, .slots = 0b10000000000},  // waterplane ps30_campaign_medium (fetch4)
    {.shader_hash = 0x18A21EB6, .slots = 0b1000},  // sm_3_lq_waterplane ps30lq_campaign (fetch4)
    {.shader_hash = 0x1EBC2BF5, .slots = 0b100000000000},  // waterplane ps30_campaign_high (fetch4)
    {.shader_hash = 0x2962631F, .slots = 0b100000000},  // waterplane ps30_campaign_medium (gather_4_1)
    {.shader_hash = 0x2BDB22D7, .slots = 0b100000000},  // waterplane ps30_campaign_medium
    {.shader_hash = 0x3DCC4AED, .slots = 0b1000000000},  // waterplane ps30_campaign_high (gather_5_0)
    {.shader_hash = 0x3E20C8CA, .slots = 0b100000000},  // waterplane ps30_campaign_high (software)
    {.shader_hash = 0x4AFF28FE, .slots = 0b1000},  // waterplane ps30lq_campaign (gather_4_1)
    {.shader_hash = 0x57AB4436, .slots = 0b100000000},  // waterplane ps30_campaign_high (pcf)
    {.shader_hash = 0x734401B0, .slots = 0b10000000},  // waterplane ps30_campaign_high
    {.shader_hash = 0x83A30387, .slots = 0b1000000000},  // waterplane ps30_campaign_high
    {.shader_hash = 0x95D83F67, .slots = 0b100000000000},  // waterplane ps30_campaign_high (software)
    {.shader_hash = 0x9640B8EF, .slots = 0b100000000},  // waterplane ps30_campaign_high (fetch4)
    {.shader_hash = 0x983C3F6C, .slots = 0b10000000000},  // waterplane ps30_campaign_medium (software)
    {.shader_hash = 0x9BE628D8, .slots = 0b100000000000},  // waterplane ps30_campaign_high (pcf)
    {.shader_hash = 0xB0F4EE0E, .slots = 0b10000000000},  // waterplane ps30_campaign_medium (pcf)
    {.shader_hash = 0xB6E14CD7, .slots = 0b100000000},  // waterplane ps30_campaign_medium (gather_5_0)
    {.shader_hash = 0xB7B0E27B, .slots = 0b1000},  // waterplane ps30lq_campaign (gather_5_0)
    {.shader_hash = 0xCDADD14C, .slots = 0b10000000},  // waterplane ps30_campaign_high (gather_4_1)
    {.shader_hash = 0xCEEE245C, .slots = 0b1000000},  // waterplane ps30_campaign_low (gather_5_0)
    {.shader_hash = 0xD0E0E987, .slots = 0b1000000},  // waterplane ps30_campaign_low (fetch4)
    {.shader_hash = 0xEC6218F6, .slots = 0b10000000},  // waterplane ps30_campaign_high (gather_5_0)
    {.shader_hash = 0xF366DA89, .slots = 0b1000000},  // waterplane ps30_campaign_low (gather_4_1)
}};

// The interface's shaders that get their 0..1 limit back (twattila/ui_limit.hpp). A7CDABD6 maps its own tones and is
// drawn behind the tone mapper, as its kin.
constexpr std::array<uint32_t, 17> UI_LIMIT_SHADERS = {
    0xEFD9F9E4,  // ring around a round button
    0xA8F26E25,  // sepia
    0xA7CDABD6,  // 3D interface, see-through part
    0x1BE6CE76,  // greyscale in fog
    0x23AAB89F,  // greyscale, no gamma
    0x68E279DD,  // greyscale behind a mask
    0x71683FE1,  // greyscale in fog
    0x7983F733,  // routing flag in fog
    0x839CBDDC,  // routing flag in fog
    0xB45E54AF,  // one colour
    0xBCAEF8F1,  // routing flag
    0xC425613B,  // drop shadow
    0xD49F674A,  // fading picture, without its own alpha
    0xD7ACD1E3,  // greyscale
    0xE4114268,  // fading greyscale
    0xF583ACE5,  // vertical colour spread
    0xFD9CD1F0,  // fading picture
};

// Water Clarity and Caustics (twattila/water_effects.hpp): every live battle water and river PS that uses lighting_VS_PS's
// g_sea_bed_light_scatter (c10, as Attila's; their RDEF): the three drawn in ATN's runs (A1, C1, A2) and, in no trace (level
// B), the other shader models, shadow forms and Water Qualities (waterplane's world position at TEXCOORD3 = v3, rigidriver's
// at TEXCOORD0 = v1, s_terrain_refraction at t1, lighting_VS_PS at b2 with shadows, b1 without). The other water PS (the
// campaign's sea, lake and rivers, the battle sea) never read it. Caustics' patch: WARP tools/tw/rome2/water_r2 on each
// (the game's bytes and the render scale's patch first: t51 unbound bit-identical, t51 = k the refraction x (1 + k)).
constexpr std::array<twattila::water_effects::WaterShader, 17> WATER_SHADERS = {{
    {.hash = 0x58DC6E12, .lighting_slot = 2, .world_input = 3, .refraction_slot = 1},  // battle plane, Water Quality Ultra
    {.hash = 0xB0A1E151, .lighting_slot = 1, .world_input = 3, .refraction_slot = 1},  // battle plane, High
    {.hash = 0x3ECFEAF5, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // battle river
    {.hash = 0xBB6C2E17, .lighting_slot = 2, .world_input = 3, .refraction_slot = 1},  // plane Ultra, shader model 4.1
    {.hash = 0x06B5BB38, .lighting_slot = 2, .world_input = 3, .refraction_slot = 1},  // plane Ultra, 3.0 fetch4
    {.hash = 0x4D90F8A9, .lighting_slot = 2, .world_input = 3, .refraction_slot = 1},  // plane Ultra, 3.0 pcf
    {.hash = 0xCF39F205, .lighting_slot = 2, .world_input = 3, .refraction_slot = 1},  // plane Ultra, 3.0 software
    {.hash = 0x06DE957F, .lighting_slot = 1, .world_input = 3, .refraction_slot = 1},  // plane Low / Medium
    {.hash = 0xCB209741, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 4.1 gather
    {.hash = 0x02FFA958, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 4.1 software
    {.hash = 0x302DB6C3, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 4.1 fetch4
    {.hash = 0xC505972E, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 4.1 pcf
    {.hash = 0x176FFE86, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 3.0 fetch4
    {.hash = 0x23B7EAC3, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 3.0 pcf
    {.hash = 0xBB7158F7, .lighting_slot = 2, .world_input = 1, .refraction_slot = 1},  // river, 3.0 software
    {.hash = 0x324CBBD2, .lighting_slot = 1, .world_input = 1, .refraction_slot = 1},  // river without shadows, 4.1
    {.hash = 0x33C21B87, .lighting_slot = 1, .world_input = 1, .refraction_slot = 1},  // river without shadows, 3.0
}};
// The sun's per-frame atlas's readers besides the sun draws: the battle water Ultra and river and the campaign's sea (A1, C1,
// A2), and in no trace (B) their other shader models with a comparison the shared forward patch finds (water_r2: t49 unbound
// bit-identical, t49 = 1 equals every comparison failing) and the battle sea's (ocean high / ultra). Their shader model 3.0
// builds (fetch4 / pcf / software: 18 PS, water_r2's list) have no such comparison: under Skip the Shadow Maps they read the
// casterless atlas (lit) until the shared patch has a route for them.
constexpr std::array<uint32_t, 15> SHADOW_READER_SHADERS = {
    0x58DC6E12, 0x3ECFEAF5, 0x3DCC4AED,              // drawn
    0xBB6C2E17, 0xCB209741, 0x02FFA958, 0x302DB6C3, 0xC505972E,  // battle plane / river, 4.1
    0x1077B1F5, 0x2962631F, 0xB6E14CD7,              // campaign sea 4.1 high / medium, 5.0 medium
    0x809D7997, 0xB4BAD934, 0xD627B33B, 0xF5A1526C,  // battle sea, 5.0 / 4.1 high and ultra
};

// The rays replace the per-frame atlas's sun shadow (one method, as Warhammer II's / Troy's / Pharaoh's; ATN 2026-11-22:
// Replace by default; 2026-12-18: now, without waiting for the trace pass): the sun draws reading the atlas (g_tShadowBuffer_SM50 / g_tHardShadowBuffer_SM41 /
// sHardShadowBuffer; 8192 square R32) through s1 (slm) or s0 (skinlm), that sampler's only reads, read it as lit where the
// rays' shadow is bound at t49 (twattila/sun_replace_maps.hpp): the 5.0 builds compare by the sampler (gather4_c: an
// ALWAYS sampler); the 4.1 / 3.0 gather, fetch4 and software builds by hand (`lt depth, map`: an empty map), the
// hardware_pcf builds take the map's value as the light (a map of 1). The kept baked map (g_tBakedShadowBuffer /
// sBakedShadowBuffer_30, its own sampler) stays the game's, and so do the atlas's other readers (SHADOW_READER_SHADERS).
// Census: tools\tw\rome2\sun_test\scan_atlas_reads.py (atlas_reads.tsv); WARP: sun_rome2_test P. The game's MSAA builds
// (*_ms) never have the rays bound (MSAA keeps them off) and are listed for the day it doesn't.
constexpr float RAYS_REPLACE_MAPS = 1.f;  // sun_replace_maps' row, always on
using twattila::sun_replace_maps::AtlasRead;
constexpr std::array<twattila::sun_replace_maps::AtlasSunShader, 40> ATLAS_SUN_SHADERS = {{
    {.hash = 0x0AF04E16, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 9},  // hardware_gather_4_1_sm_4_1_ps30_slm_highdef
    {.hash = 0x340CBE9D, .sampler_slot = 1},  // hardware_gather_5_0_sm_5_0_ps30_slm_highdef
    {.hash = 0x4C4B1D0F, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 4},  // hardware_fetch4_sm_3_0_ps30_slm_highdef
    {.hash = 0x4CA464D1, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 4},  // software_sm_3_0_ps30_slm_highdef
    {.hash = 0x57E876C4, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 9},  // hardware_gather_4_1_sm_4_1_ps30_slm_lowdef
    {.hash = 0x6B22774C, .sampler_slot = 1, .read = AtlasRead::LIGHT, .texture_slot = 4},  // hardware_pcf_sm_3_0_ps30_slm_highdef
    {.hash = 0x6FC5ECEA, .sampler_slot = 1},  // hardware_gather_5_0_sm_5_0_ps30_slm_lowdef
    {.hash = 0x802A199A, .sampler_slot = 1, .read = AtlasRead::LIGHT, .texture_slot = 4},  // hardware_pcf_sm_3_0_ps30_slm_lowdef
    {.hash = 0x81058A1E, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 4},  // hardware_fetch4_sm_3_0_ps30_slm_lowdef
    {.hash = 0xBA46D003, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 4},  // software_sm_3_0_ps30_slm_lowdef
    {.hash = 0x091A8FCC, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 4},  // software_sm_3_0_ps30_skinlm_highdef
    {.hash = 0x1A0532C0, .sampler_slot = 0},  // hardware_gather_5_0_sm_5_0_ps30_skinlm_highdef
    {.hash = 0x1B6DC4CE, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 4},  // hardware_fetch4_sm_3_0_ps30_skinlm_highdef
    {.hash = 0x498A0B2F, .sampler_slot = 0, .read = AtlasRead::LIGHT, .texture_slot = 4},  // hardware_pcf_sm_3_0_ps30_skinlm_highdef
    {.hash = 0x55568999, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 4},  // hardware_fetch4_sm_3_0_ps30_skinlm_lowdef
    {.hash = 0x56DCF011, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 5},  // hardware_gather_4_1_sm_4_1_ps30_skinlm_lowdef
    {.hash = 0x62AC2F63, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 5},  // hardware_gather_4_1_sm_4_1_ps30_skinlm_highdef
    {.hash = 0x86DAA88A, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 4},  // software_sm_3_0_ps30_skinlm_lowdef
    {.hash = 0xFB3FC293, .sampler_slot = 0},  // hardware_gather_5_0_sm_5_0_ps30_skinlm_lowdef
    {.hash = 0xFC564308, .sampler_slot = 0, .read = AtlasRead::LIGHT, .texture_slot = 4},  // hardware_pcf_sm_3_0_ps30_skinlm_lowdef
    {.hash = 0x006F587A, .sampler_slot = 1},  // hardware_gather_5_0_sm_5_0_ps41_slm_highdef_ms
    {.hash = 0x362108F9, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 5},  // hardware_gather_4_1_sm_4_1_ps41_slm_highdef_ms
    {.hash = 0x7358C058, .sampler_slot = 1},  // hardware_gather_5_0_sm_5_0_ps41_slm_lowdef_ms
    {.hash = 0x75650CEB, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 0},  // hardware_fetch4_sm_4_1_ps41_slm_lowdef_ms
    {.hash = 0x7B50CFB1, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 0},  // software_sm_4_1_ps41_slm_lowdef_ms
    {.hash = 0x84F99EA7, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 0},  // software_sm_4_1_ps41_slm_highdef_ms
    {.hash = 0x958EF5CE, .sampler_slot = 1, .read = AtlasRead::LIGHT, .texture_slot = 0},  // hardware_pcf_sm_4_1_ps41_slm_highdef_ms
    {.hash = 0x99DEEE40, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 5},  // hardware_gather_4_1_sm_4_1_ps41_slm_lowdef_ms
    {.hash = 0xA250EBA2, .sampler_slot = 1, .read = AtlasRead::LIGHT, .texture_slot = 0},  // hardware_pcf_sm_4_1_ps41_slm_lowdef_ms
    {.hash = 0xFA91A41F, .sampler_slot = 1, .read = AtlasRead::DEPTH, .texture_slot = 0},  // hardware_fetch4_sm_4_1_ps41_slm_highdef_ms
    {.hash = 0x172ACDE3, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 0},  // software_sm_4_1_ps41_skinlm_lowdef_ms
    {.hash = 0x25DD62CD, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 0},  // hardware_fetch4_sm_4_1_ps41_skinlm_highdef_ms
    {.hash = 0x6CCDF7BA, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 0},  // hardware_fetch4_sm_4_1_ps41_skinlm_lowdef_ms
    {.hash = 0x89F739AF, .sampler_slot = 0, .read = AtlasRead::LIGHT, .texture_slot = 0},  // hardware_pcf_sm_4_1_ps41_skinlm_lowdef_ms
    {.hash = 0x8B0E5CAA, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 0},  // software_sm_4_1_ps41_skinlm_highdef_ms
    {.hash = 0x95C02182, .sampler_slot = 0, .read = AtlasRead::LIGHT, .texture_slot = 0},  // hardware_pcf_sm_4_1_ps41_skinlm_highdef_ms
    {.hash = 0xE3F77F6A, .sampler_slot = 0},  // hardware_gather_5_0_sm_5_0_ps41_skinlm_lowdef_ms
    {.hash = 0xF6383D19, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 1},  // hardware_gather_4_1_sm_4_1_ps41_skinlm_highdef_ms
    {.hash = 0xFADD954D, .sampler_slot = 0, .read = AtlasRead::DEPTH, .texture_slot = 1},  // hardware_gather_4_1_sm_4_1_ps41_skinlm_lowdef_ms
    {.hash = 0xFCD6C263, .sampler_slot = 0},  // hardware_gather_5_0_sm_5_0_ps41_skinlm_highdef_ms
}};

// The four shadowless foliage skins (6DD888D9, B2616A57, 6260ABCD, AFDB7895) read the sky sheen's cube at the reflection
// before the cube at the normal: their diffuse ambient is at the second read (screen_space_shadows::PatchAmbient).
// The game's shadows-off sun builds (dx11_sm_3_0 and sm_4_1 _ms without enable_shadows: 9DECD766, 7A216579, 6DD888D9,
// B2616A57, 5167CB92, 6B9FD3CD, 6260ABCD, AFDB7895; data.pack's own are overridden) have no shadow of their own: the
// rays' and screen-space shadows go on their sun colour as their shadowed twins take theirs (SunDraw::shadowless; the
// skins' translucency lobe twice).
// diffuse_rule 1: the skin model's 24 (skinlm), which light the G-buffer's colour as it is, no square (light_bounce.hlsli).
// ao_slot: the game's ambient occlusion (s_ssao) in the single-sample builds. With the in-game SSAO off (every preset but the top
// one) its pass is not drawn, and GT-VBAO (ao_at_sun.hpp) or the rays' AO (rt_scene OnSunDraw) goes in here. None:
// 2D77EEF9 and 820C7A2D, which read no AO, and the game's MSAA builds (no rays there).
using twattila::light_bounce::AMBIENT_SECOND_CUBE;
constexpr std::array<twattila::light_bounce::SunDraw, 50> LIGHT_BOUNCE_DRAWS = {{
    {.shader_hash = 0x0AF04E16, .standard = true, .sun_direction = 0, .ao_slot = 4, .overlay_slot = 7, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x2D77EEF9, .standard = true, .lighting_slot = 1, .sun_direction = 0},
    {.shader_hash = 0x340CBE9D, .standard = true, .sun_direction = 0, .ao_slot = 4, .overlay_slot = 7, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x4C4B1D0F, .standard = true, .sun_direction = 0, .ao_slot = 6, .overlay_slot = 9, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x4CA464D1, .standard = true, .sun_direction = 0, .ao_slot = 6, .overlay_slot = 9, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x57E876C4, .standard = true, .sun_direction = 0, .ao_slot = 4, .overlay_slot = 7, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x6B22774C, .standard = true, .sun_direction = 0, .ao_slot = 6, .overlay_slot = 9, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x6FC5ECEA, .standard = true, .sun_direction = 0, .ao_slot = 4, .overlay_slot = 7, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x7A216579, .standard = true, .lighting_slot = 1, .sun_direction = 0, .ao_slot = 4, .shadowless = true, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 3},
    {.shader_hash = 0x802A199A, .standard = true, .sun_direction = 0, .ao_slot = 6, .overlay_slot = 9, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x81058A1E, .standard = true, .sun_direction = 0, .ao_slot = 6, .overlay_slot = 9, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x820C7A2D, .standard = true, .lighting_slot = 1, .sun_direction = 0},
    {.shader_hash = 0x9DECD766, .standard = true, .lighting_slot = 1, .sun_direction = 0, .ao_slot = 4, .shadowless = true, .overlay_slot = 7, .overlay_sampler_slot = 8, .overlay_constants_slot = 3},
    {.shader_hash = 0xBA46D003, .standard = true, .sun_direction = 0, .ao_slot = 6, .overlay_slot = 9, .overlay_sampler_slot = 10, .overlay_constants_slot = 4},
    {.shader_hash = 0x091A8FCC, .sun_direction = 0, .ao_slot = 6, .diffuse_rule = 1.f},
    {.shader_hash = 0x1A0532C0, .sun_direction = 0, .ao_slot = 4, .diffuse_rule = 1.f},
    {.shader_hash = 0x1B6DC4CE, .sun_direction = 0, .ao_slot = 6, .diffuse_rule = 1.f},
    {.shader_hash = 0x498A0B2F, .sun_direction = 0, .ao_slot = 6, .diffuse_rule = 1.f},
    {.shader_hash = 0x55568999, .sun_direction = 0, .ao_slot = 6, .diffuse_rule = 1.f},
    {.shader_hash = 0x56DCF011, .sun_direction = 0, .ao_slot = 4, .diffuse_rule = 1.f},
    {.shader_hash = 0x62AC2F63, .sun_direction = 0, .ao_slot = 4, .diffuse_rule = 1.f},
    {.shader_hash = 0x6DD888D9, .lighting_slot = 1, .sun_direction = 0, .ao_slot = 4, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .shadowless_lobe_reads = 2, .diffuse_rule = 1.f},
    {.shader_hash = 0x86DAA88A, .sun_direction = 0, .ao_slot = 6, .diffuse_rule = 1.f},
    {.shader_hash = 0xB2616A57, .lighting_slot = 1, .sun_direction = 0, .ao_slot = 4, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .shadowless_lobe_reads = 2, .diffuse_rule = 1.f},
    {.shader_hash = 0xFB3FC293, .sun_direction = 0, .ao_slot = 4, .diffuse_rule = 1.f},
    {.shader_hash = 0xFC564308, .sun_direction = 0, .ao_slot = 6, .diffuse_rule = 1.f},
    // The game's MSAA (*_ms; its G-buffer multisampled, the camera as the others').
    {.shader_hash = 0x006F587A, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 3, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_highdef
    {.shader_hash = 0x362108F9, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 3, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_highdef
    {.shader_hash = 0x5167CB92, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .lighting_slot = 1, .sun_direction = 0, .shadowless = true, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 3},  // slm_highdef
    {.shader_hash = 0x6B9FD3CD, .standard = true, .gbuffer_slot = 5, .camera_slot = 0, .lighting_slot = 1, .sun_direction = 0, .shadowless = true, .overlay_slot = 3, .overlay_sampler_slot = 4, .overlay_constants_slot = 3},  // slm_lowdef
    {.shader_hash = 0x7358C058, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 3, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_lowdef
    {.shader_hash = 0x75650CEB, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 4, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_lowdef
    {.shader_hash = 0x7B50CFB1, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 4, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_lowdef
    {.shader_hash = 0x84F99EA7, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 4, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_highdef
    {.shader_hash = 0x958EF5CE, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 4, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_highdef
    {.shader_hash = 0x99DEEE40, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 3, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_lowdef
    {.shader_hash = 0xA250EBA2, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 4, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_lowdef
    {.shader_hash = 0xFA91A41F, .standard = true, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0, .overlay_slot = 4, .overlay_sampler_slot = 6, .overlay_constants_slot = 4},  // slm_highdef
    {.shader_hash = 0x172ACDE3, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_lowdef
    {.shader_hash = 0x25DD62CD, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x6260ABCD, .gbuffer_slot = 1, .camera_slot = 0, .lighting_slot = 1, .sun_direction = 0, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .shadowless_lobe_reads = 2, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x6CCDF7BA, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_lowdef
    {.shader_hash = 0x89F739AF, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_lowdef
    {.shader_hash = 0x8B0E5CAA, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0x95C02182, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0xAFDB7895, .gbuffer_slot = 1, .camera_slot = 0, .lighting_slot = 1, .sun_direction = 0, .ambient_final_sites = AMBIENT_SECOND_CUBE, .shadowless = true, .shadowless_lobe_reads = 2, .diffuse_rule = 1.f},  // skinlm_lowdef
    {.shader_hash = 0xE3F77F6A, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_lowdef
    {.shader_hash = 0xF6383D19, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_highdef
    {.shader_hash = 0xFADD954D, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_lowdef
    {.shader_hash = 0xFCD6C263, .gbuffer_slot = 3, .camera_slot = 0, .sun_direction = 0, .diffuse_rule = 1.f},  // skinlm_highdef
}};

bool configured = false;
bool attached = false;
bool addon_registered = false;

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

// The shadow map size and cascades, before the game builds its shadows.
void OnInitDevice(reshade::api::device*) {
  // The Graphics sliders alone: the at-start tests' thread may be writing its own options now (OnPresent waits for it).
  std::array<tw::engine_tweaks::Option*, 5> sliders = {&model_detail, &terrain_detail, &building_detail, &campaign_trees, &shadow_map};
  tw::engine_tweaks::Update(L"empire.retail.dll", sliders, twattila::engine_code::ModelDetailStatus(model_detail.scale), &graphics_sliders_found,
                            graphics_status);
  SetShadowCascades(shadow_cascades_row != 0.f && rays_shadow_the_sun && rays_skip_cascades_row != 0.f
                    && twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength).shadows_only);
}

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
  shader_injection.units_per_metre = twattila::rt_scene::RangeScale();
  twattila::light_bounce::Update(swapchain, twattila::lighting_settings::LightBounceSliders(shader_injection));
  auto rt_settings = twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength);
  // The banners from the shadow pass (SCENE_SHADERS' cascade_keep): the rays' sun shadow replaces their maps.
  rt_settings.casters_out_of_view = rt_settings.sun_shadows;
  // Ray-traced sun shadows replace Bend's too (one shadow method, as Attila's): the sun draws' mask from the rays alone.
  auto sss_settings = twattila::feature_settings::SssSettings(sss_sliders);
  // Theirs once they shadow the sun: where the rays can not run, these stay.
  sss_settings.enabled = sss_settings.enabled && !(rt_settings.sun_shadows && rays_shadow_the_sun);
  twattila::screen_space_shadows::Update(swapchain, sss_settings);
  twattila::texture_lod_bias::SetWrappingTrilinear(lod_bias_trilinear_row != 0.f);
  rt_settings.shadows_only = rt_settings.shadows_only && rays_skip_cascades_row != 0.f;
  SetShadowCascades(shadow_cascades_row != 0.f && rays_shadow_the_sun && rt_settings.shadows_only);
  // The smoke's shadows without rays: the rays bring their own smoke; at Smoke Shadow Quality's Shadow Map it comes from the map.
  auto smoke_map_settings = smoke_map_sliders;
  smoke_map_settings.strength = twattila::rt_scene::SmokeMapStrength(&rt_settings, smoke_map_settings.strength);
  twattila::smoke_map::Update(smoke_map_settings);
  twattila::rt_scene::Update(rt_settings);
  if (const auto answer = twattila::rt_scene::RaysShadowTheSun(); answer.value_or(rays_shadow_the_sun) != rays_shadow_the_sun) {
    rays_shadow_the_sun = *answer;
    reshade::set_config_value(nullptr, "renodx", "RaysShadowTheSun", rays_shadow_the_sun);
  }
  auto aa_settings = twattila::feature_settings::AaSettings(aa_sliders);
  aa_settings.sdr_output = shader_injection.swap_chain_encoding == 2.f;
  aa_settings.main_focal = small_soldiers_as_sprites != 0.f;
  // The AO's and the Light Bounce's histories start again on a camera cut under every method (a fix), as Attila's.
  aa_settings.camera_cut = true;
  // DLAA's and CMAA2's passes in the frame's own curve (the swap chain proxy's decode: 2.2 with Gamma Correction on).
  aa_settings.frame_gamma = TW_FRAME_GAMMA;
  aa_settings.encoded_frame = true;  // hdr_to_screen's output: the After places take the display's encoding
  twattila::rt_scene::Configure(rt_settings, &aa_settings);
  twattila::anti_aliasing::Update(swapchain, aa_settings);
  twattila::feature_settings::UpdateSsr(&shader_injection);
  shader_injection.ssao_scale = twattila::ao_pass::ResolutionScale(shader_injection.ssao_resolution);
  // The rays' AO or the paths' in place of the game's (ssao01) and GT-VBAO's (not drawn), never on top of them (ATN
  // 2026-11-16), as Attila's and Thrones'.
  shader_injection.rt_ambient_alone = twattila::rt_scene::AmbientReplaced() ? 1.f : 0.f;
  shader_injection.ssao_frame =
      twattila::ao_pass::Update(shader_injection.ssao_mode >= 1.f && shader_injection.rt_ambient_alone == 0.f,
                                shader_injection.ssao_temporal != 0.f, shader_injection.ssao_scale, shader_injection.ssao_denoise != 0.f);
  twattila::ao_at_sun::Update(shader_injection.ssao_mode >= 1.f && shader_injection.rt_ambient_alone == 0.f);
  // After the at-start tests' thread (one writer at a time).
  if (!at_start_done.load()) return;
  twattila::engine_code::Update(engine_code_row != 0.f, twattila::engine_code::Game::ROME2, false, false, false, false, false, false, model_detail.scale);
  tw::engine_tweaks::Update(L"empire.retail.dll", graphics_options, twattila::engine_code::ModelDetailStatus(model_detail.scale), &graphics_found,
                            graphics_status);
  twattila::graphics_hooks::Update(
      {
          .unit_detail = {unit_detail[0].scale, unit_detail[1].scale, unit_detail[2].scale, unit_detail[3].scale},
          .dead_units = dead_units.scale,
          .unit_animation = unit_animation.scale,
          .facial_animation = unit_animation.scale,
          .hand_animation = unit_animation.scale,
          .unit_variety = unit_variety.scale,
          .footstep_effects = footstep_effects.scale,
          // While Skip the Shadow Maps leaves the sun's map without casters, the soldiers' shadow distance 0, as Attila's:
          // Rome II's UnitDistances (+0x4497e0) builds index 16 from entity_display_shadow_max_shadow_distance (10000 with
          // entity_display_enable_imposter_shadows off), Attila's source and switch (code read, B).
          .unit_shadows = (twattila::rt_scene::CastersSkipped() ? 0.f : 1.f),
          .sprite_pixels = (small_soldiers_as_sprites != 0.f ? sprite_size : 0.f),
          .focal_pixels = twattila::anti_aliasing::MainFocalPixels(),
      },
      &graphics_hooks_installed, graphics_status, twattila::graphics_hooks::Game::ROME2);
  twattila::shadow_pass::Update(shadow_pass_row != 0.f, twattila::rt_scene::CastersSkipped());
}

}  // namespace

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX - Total War: Rome 2 by ATN";

namespace {

// Graphics 1 of 2's (twattila/graphics_page.hpp): what is true here. The rays' sun shadows and AO replace the
// game's; reflections are the water's alone.
// The game's MSAA keeps the anti-aliasing's DLAA / DLSS and with them every ray-traced effect off (anti_aliasing.hpp).
constexpr twattila::graphics_page::Texts PAGE_TEXTS = {
    .aa_labels = twattila::graphics_page::ATTILA_TEXTS.aa_labels,
    .aa_tooltip = twattila::graphics_page::ATTILA_TEXTS.aa_tooltip,
    .in_game_aa_note = "In-game Anti-Aliasing must be Off for DLSS, FSR, XeSS, Frame Generation and ray tracing (MSAA keeps them off).",
    .reset_tooltip = "Everything on this page but Anti-Aliasing and Upscaling back to the game's: its ambient occlusion,\n"
                     "shadows and reflections. The rest at its default.",
    .no_rays_tooltip = twattila::graphics_page::ATTILA_TEXTS.no_rays_tooltip,
    .rays_tooltip = "Ray-traced shadows, path-traced ambient occlusion and Global Illumination at my settings. The rest of\n"
                    "this page at its default. Needs an upscaler (Anti-Aliasing above).\n"
                    "On NVIDIA also turns DLSS Ray Reconstruction on. Elsewhere Experimental, slower: its own denoisers.",
    .shadow_tooltip = "Game's Shadow Maps: the original. Bend Screen-Space Shadows: those plus fine contact shadows from\n"
                      "what is on screen (Bend Studio's; soldiers, weapons, grass).\n"
                      "DXR: DirectX Raytracing, the sun's shadow from rays in place of the game's shadow maps and of Bend's.\n"
                      "Needs an upscaler.",
    .ao_tooltip = "Soft shadows in corners and where objects meet the ground.\n"
                  "Game's SSAO: everything counts as solid, so soldiers and trees get dark halos.\n"
                  "GT-VBAO (Ground Truth AO with a visibility bitmask): objects have a thickness, so light gets behind\n"
                  "thin ones. With in-game MSAA it needs in-game SSAO on.\n"
                  "RTAO: from rays through the scene, in place of the game's. Needs an upscaler.\n"
                  "ReSTIR GI: Global Illumination's paths bring the sky's light in place of the game's ambient;\n"
                  "turns it on below. Needs an upscaler.",
    .ao_paths_label = "Path-Traced (ReSTIR GI, Experimental)",
    .effects_at_output_tooltip = "While the upscaler renders below 100%, ambient occlusion, Light Bounce and shadow softness keep\n"
                                 "their 100% detail. Looks better, can cost some performance.",
    .reflections_tooltip = "Reflections on water. Need in-game Screen Space Reflections on.\n"
                           "Game's SSR: the original. FidelityFX SSSR: AMD's hierarchical ray march, exact, no gaps, reaching\n"
                           "across the screen, usually faster. DXR: from rays, also what is off screen or hidden. Needs an upscaler.",
    .reflections_rays_label = "Ray-Traced (DXR, Experimental)",
    .untraced_casters_tooltip = "With the game's Tessellation on: the ground and the objects it tessellates also cast ray-traced shadows.",
    .water_caustics_label = "Water Caustics (Experimental)",
    .fog_shadows_label = "Fog Shadows (Experimental)",
    .light_glow_label = "Torch and Fire Light in Fog (Experimental)",
    .light_glow_tooltip = "Torches and fires light the fog around them, with their shafts and shadows in it. Needs Fog Shadows and\n"
                          "Torch and Fire Shadows. 0: off.",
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
#if RENODX_MODS_SWAPCHAIN_VERSION == 2
  renodx::mods::swapchain::resource_upgrade_infos.push_back({
#else
  renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
#endif
      .old_format = reshade::api::format::r8g8b8a8_unorm,
      .new_format = reshade::api::format::r16g16b16a16_float,
      .ignore_size = false,
      .use_resource_view_cloning = true,  // TODO: needed?
      .use_resource_view_hot_swap = true,
      .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
      .usage_include = reshade::api::resource_usage::render_target,
  });
  // The tone mapper's own target, the game's R11G11B10_FLOAT (cleared, drawn by EE1DA45C and read by the next pass alone in all 70
  // frame traces with it): 6 and 5 bits of mantissa step in slow gradients. Its clone is made only at a tone mapper's draw
  // (UpgradeRTVReplaceShader), so the lit scene, the same format and size, stays the game's.
#if RENODX_MODS_SWAPCHAIN_VERSION == 2
  renodx::mods::swapchain::resource_upgrade_infos.push_back({
#else
  renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
#endif
      .old_format = reshade::api::format::r11g11b10_float,
      .new_format = reshade::api::format::r16g16b16a16_float,
      .ignore_size = false,
      .use_resource_view_cloning = true,
      .use_resource_view_hot_swap = true,
      .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
      .usage_include = reshade::api::resource_usage::render_target,
  });

  // Appended Settings (Graphics (Experimental))
  terrain_detail.tweaks = {
      {.name = "terrain_far_shader_distance"},
  };
  building_detail.tweaks = {
      // Battle buildings' LOD distances, copied into a building model's LODs when it loads (as Attila).
      {.name = "battle_building_lod0_distance"},
      {.name = "battle_building_lod1_distance"},
      {.name = "battle_building_lod2_distance"},
      {.name = "battle_building_lod3_distance"},
  };
  const auto unit_distance = [](size_t index, const std::string& key, const std::string& label,
                                const std::string& units) {
    return tw::engine_tweaks::Slider(&unit_detail[index], key, label,
                                     "How far " + units + " stay 3D before turning into flat sprites.\n"
                                     "Higher: heavier for the CPU and GPU.",
                                     8.f, 0.1f);
  };
  // Graphics 2 of 2's tests: Attila's that this game has, then More Tests (more_tests.h).
  engine_tests = twattila::engine_tests::Only(twattila::engine_tests::Attila(), more_tests::ATTILA_TESTS);
  {
    auto more = more_tests::MoreTests();
    engine_tests.insert(engine_tests.end(), more.begin(), more.end());
  }
  // Left out of More Tests (it changes a rule of the game), but still there for a player who had it switched.
  constexpr const char* PLANT_COLLISION_KEY = "GraphicsTest_vegetation_create_default_soft_collision";
  const std::string plant_section = "More Tests: Grass & Trees";
  for (const char* preset : {"renodx-preset1", "renodx-preset2", "renodx-preset3"}) {
    if (float saved = 0.f; reshade::get_config_value(nullptr, preset, PLANT_COLLISION_KEY, saved) && saved != 0.f) {
      engine_tests.insert(std::ranges::find(engine_tests, plant_section, &twattila::engine_tests::EngineTest::section),
                          twattila::engine_tests::Switch(plant_section, PLANT_COLLISION_KEY, "vegetation_create_default_soft_collision",
                                                         "An engine flag of the game's (unsure).", "vegetation_create_default_soft_collision"));
      break;
    }
  }
  campaign_trees.tweaks = {{.name = "rigid_campaign_tree_lod"}};
  graphics_options = {&model_detail, &terrain_detail, &building_detail, &campaign_trees, &shadow_map};
  for (auto& test : engine_tests) graphics_options.push_back(&test.option);
  graphics_status = tw::engine_tweaks::StatusLine();
  // Graphics presets (ATN): MAX (every graphics setting at its maximum) and Reset (all
  // graphics settings at their defaults; not the ambient occlusion, the Light Bounce or the reflections: Graphics 1 of 2's).
  shadow_map.tweaks = {
      {.name = "shadowmap_extreme_quality", .flag = true},
  };
  std::vector<std::pair<std::string, float>> graphics_defaults = {
      {"GraphicsShadowMapSize", 0.f},
      {"GraphicsUnitDetailSmall", 1.f},
      {"GraphicsUnitDetailMedium", 1.f},
      {"GraphicsUnitDetailLarge", 1.f},
      {"GraphicsUnitDetailHuge", 1.f},
      {"GraphicsDeadUnits", 1.f},
      {"GraphicsUnitAnimation", 1.f},
      {"GraphicsUnitVariety", 1.f},
      {"GraphicsFootstepEffects", 1.f},
      {"GraphicsModelDetail", 1.f},
      {"GraphicsTerrainDetail", 1.f},
      {"GraphicsBuildingDetail", 1.f},
      {"GraphicsCampaignDetail", 1.f},
      {"GraphicsSmallSoldiersAsSprites", 0.f},
      {"GraphicsSpriteSize", 20.f},
  };
  for (const auto& test : engine_tests) {
    graphics_defaults.emplace_back(test.key, test.option.scale);
  }
  const std::vector<std::pair<std::string, float>> graphics_max = {
      {"GraphicsShadowMapSize", 1.f},
      {"GraphicsUnitDetailSmall", 8.f},
      {"GraphicsUnitDetailMedium", 8.f},
      {"GraphicsUnitDetailLarge", 8.f},
      {"GraphicsUnitDetailHuge", 8.f},
      {"GraphicsDeadUnits", 1.f},
      {"GraphicsUnitAnimation", 4.f},
      {"GraphicsUnitVariety", 4.f},
      {"GraphicsFootstepEffects", 4.f},
      {"GraphicsModelDetail", 8.f},
      {"GraphicsTerrainDetail", 4.f},
      {"GraphicsBuildingDetail", 8.f},
      {"GraphicsCampaignDetail", 8.f},
  };
  // ATN's own settings: every graphics setting at its default but `changes`.
  const auto atn_preset = [&graphics_defaults](const std::vector<std::pair<std::string, float>>& changes) {
    auto values = graphics_defaults;
    for (const auto& [key, value] : changes) {
      std::ranges::find(values, key, &std::pair<std::string, float>::first)->second = value;
    }
    return values;
  };
  const auto graphics_atn = atn_preset({
      {"GraphicsUnitDetailSmall", 2.f},
      {"GraphicsUnitDetailMedium", 2.f},
      {"GraphicsUnitDetailLarge", 2.f},
      {"GraphicsUnitDetailHuge", 2.f},
      {"GraphicsDeadUnits", 0.5f},
      {"GraphicsUnitVariety", 3.f},
      {"GraphicsFootstepEffects", 3.f},
      {"GraphicsModelDetail", 1.5f},
      {"GraphicsTerrainDetail", 4.f},
      {"GraphicsBuildingDetail", 8.f},
      {"GraphicsShadowMapSize", 1.f},
  });
  // Attila's "With my 4x / 8x unit sizes" (the Unit Sizes mod): the CPU-heavy unit distances down, sprites nearer.
  const auto graphics_atn_large_units = atn_preset({
      {"GraphicsUnitDetailSmall", 0.69f},
      {"GraphicsUnitDetailMedium", 0.69f},
      {"GraphicsUnitDetailLarge", 0.69f},
      {"GraphicsUnitDetailHuge", 0.69f},
      {"GraphicsDeadUnits", 0.5f},
      {"GraphicsUnitAnimation", 1.5f},
      {"GraphicsUnitVariety", 3.f},
      {"GraphicsFootstepEffects", 3.f},
      {"GraphicsBuildingDetail", 3.f},
      {"GraphicsCampaignDetail", 4.f},
      {"GraphicsShadowMapSize", 1.f},
  });
  // Attila's "With vanilla unit sizes": the game's own unit sizes, unit distances a little up.
  const auto graphics_atn_vanilla_units = atn_preset({
      {"GraphicsUnitDetailSmall", 1.2f},
      {"GraphicsUnitDetailMedium", 1.2f},
      {"GraphicsUnitDetailLarge", 1.2f},
      {"GraphicsUnitDetailHuge", 1.2f},
      {"GraphicsDeadUnits", 0.85f},
      {"GraphicsUnitAnimation", 3.f},
      {"GraphicsUnitVariety", 3.f},
      {"GraphicsFootstepEffects", 3.f},
      {"GraphicsBuildingDetail", 4.f},
      {"GraphicsCampaignDetail", 4.f},
      {"GraphicsShadowMapSize", 1.f},
  });
  settings.insert(settings.end(), {
      tw::engine_tweaks::Note(),
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Reset",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Every setting of this page back to its default.",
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
          .tooltip = "Unit Detail 2x, Dead Unit Detail 0.50x, Unit Variety and Footstep Effects 3x, Model Detail 1.50x,\n"
                     "Terrain Detail 4x, Building Detail 8x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [graphics_atn]() { renodx::utils::settings::UpdateSettings(graphics_atn); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With my 4x / 8x unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 0.69x, Dead Unit Detail 0.50x, Unit Animation 1.50x, Unit Variety and Footstep Effects 3x,\n"
                     "Building Detail 3x, Campaign Tree Detail 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [graphics_atn_large_units]() { renodx::utils::settings::UpdateSettings(graphics_atn_large_units); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With vanilla unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 1.20x, Dead Unit Detail 0.85x, Unit Animation, Unit Variety and Footstep Effects 3x,\n"
                     "Building Detail 4x, Campaign Tree Detail 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [graphics_atn_vanilla_units]() { renodx::utils::settings::UpdateSettings(graphics_atn_vanilla_units); },
      },
      unit_distance(0, "GraphicsUnitDetailSmall", "Unit Detail: Foot Soldiers", "foot soldiers"),
      unit_distance(1, "GraphicsUnitDetailMedium", "Unit Detail: Cavalry", "cavalry"),
      unit_distance(2, "GraphicsUnitDetailLarge", "Unit Detail: Elephants", "elephants and other large units"),
      unit_distance(3, "GraphicsUnitDetailHuge", "Unit Detail: Artillery", "artillery and other huge units"),
      tw::engine_tweaks::Slider(&dead_units, "GraphicsDeadUnits", "Dead Unit Detail Distance",
                                "Where dead soldiers turn into flat sprites, x the living ones' distance.\n"
                                "Lower: cheaper battles with many dead.",
                                1.f, 0.05f),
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
                                "Battle: trees and other objects keep their detailed versions farther away.", 8.f),
      tw::engine_tweaks::Slider(&terrain_detail, "GraphicsTerrainDetail", "Terrain Detail Distance",
                                "Detailed terrain shading reaches farther.", 4.f),
      tw::engine_tweaks::Slider(&building_detail, "GraphicsBuildingDetail", "Building Detail Distance",
                                "Battle: buildings keep their detailed versions farther away. From the next battle.",
                                8.f),
      tw::engine_tweaks::Slider(&campaign_trees, "GraphicsCampaignDetail", "Campaign Tree Detail Distance",
                                "Campaign map: trees keep their detail farther away.", 8.f, 0.25f),
      new renodx::utils::settings::Setting{
          .key = "GraphicsSmallSoldiersAsSprites",
          .binding = &small_soldiers_as_sprites,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Small Soldiers as Sprites (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "Soldiers turn into flat sprites once they are smaller on screen than Sprite Size, even within\n"
                     "Unit Detail's distance. Lighter for the CPU in big battles.",
          .labels = {"Off", "On"},
      },
      new renodx::utils::settings::Setting{
          .key = "GraphicsSpriteSize",
          .binding = &sprite_size,
          .default_value = 20.f,
          .label = "Sprite Size",
          .section = "Graphics (Experimental)",
          .tooltip = "How tall soldiers are on screen when they turn into sprites. Higher: sprites nearer, lighter.",
          .min = 4.f,
          .max = 80.f,
          .format = "%.0f px",
          .is_visible = [] { return small_soldiers_as_sprites != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "GraphicsShadowMapSize",
          .binding = &shadow_map.scale,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Shadow Map Size",
          .section = "Graphics (Experimental)",
          .tooltip = "Sharper sun shadows that flicker less, at the highest Shadows setting. More video memory.\n"
                     "Applies after a restart.",
          .labels = {"4096 (Game's)", "8192"},
      },
      // Attila's rows (graphics_page takes them under the rays' shadows' More Options).
      new renodx::utils::settings::Setting{
          .key = "RayTracedShadowCascades",
          .binding = &shadow_cascades_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Two Shadow Cascades Under Rays (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "With Skip the Shadow Maps: the game prepares 2 shadow cascades, as at its lower Shadows settings, instead\n"
                     "of 3 or 4. The rays shadow instead; less CPU time. On, off and the rays' shadows off apply after a restart.",
          .labels = {"Off", "On"},
      },
  });
  {
    const auto reflections = twattila::feature_settings::SsrSettings(&shader_injection);
    settings.insert(settings.end(), reflections.begin(), reflections.end());
  }
  settings.insert(settings.end(), {
      // Attila's Reflection Quality on Rome II's only screen-space reflections, the water's (waterreflection00).
      new renodx::utils::settings::Setting{
          .key = "ssr_quality",
          .binding = &shader_injection.ssr_quality,
          .default_value = 1.f,
          .label = "Reflection Quality",
          .section = "Graphics (Experimental)",
          .tooltip = "Water reflections: finer steps (Game's), or more of them, reaching farther (Hierarchical), so fewer\n"
                     "gaps. Heavier. Below 1x: faster, coarser. Needs in-game Screen Space Reflections on.",
          .min = 0.25f,
          .max = 16.f,
          .format = "%.2fx",
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSkipShadowPass",
          .binding = &shadow_pass_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Skip the Game's Shadow Map Work (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "With ray-traced shadows: the game stops preparing most of the shadow map draws the rays replace.\n"
                     "Less CPU time in forests and big battles.",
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
  // The rays' AO in place of the game's and GT-VBAO (ssao01's rt_ambient_alone, as Attila's); the water's reflections read the
  // ray-traced reflections (TraceWaterReflections): their rows, the water's too.
  twattila::rt_scene::AppendSettings(&settings, &rt_sliders, &aa_sliders, true, true);
  twattila::rt_scene::internal::water_pass = true;
  settings.push_back(twattila::pass_timing::Button(twattila::feature_settings::AA_SECTION));
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterClarity",
      .binding = &twattila::water_effects::water_clarity,
      .default_value = 1.f,
      .label = "Water Clarity",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "How far you see into rivers and lakes in battles. 1: the game's; higher: clearer water.",
      .min = 0.25f,
      .max = 16.f,
      .format = "%.2f",
  });
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterCaustics",
      .binding = &twattila::water_effects::water_caustics,
      .default_value = 0.f,
      .label = "Water Caustics (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Rippling light on river and lake beds in battles. 0: off.",
      .max = 2.f,
      .format = "%.2f",
  });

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
        .recommended_preset = &ApplyRecommendedPreset,
    });
    settings.push_back(setting);
  }

  // Appended Settings (About)
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::Methods({.gtvbao = true, .gtvbgi = true, .auto_thickness = true, .bend = true, .smaa = true,
                                               .cmaa2 = true, .sssr = true, .detours = true}),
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
          .on_change = []() { renodx::utils::platform::LaunchURL("https://www.nexusmods.com/totalwarrome2/mods/38"); },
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

  // Graphics 1 of 2's layout (as Pharaoh's), ATN's RT/PT preset as the defaults of what the methods leave (RT/PT sets the
  // rows below as Attila's does, ATN 2026-11-22), then Settings Mode's pages. Fog Shadows keep their 0 (Experimental: no
  // game run has shown the fog's rays yet; RT/PT turns them on, as ATN's list does, as Pharaoh's), Smoke Shadows
  // (Experimental) theirs (no game run has shown them yet), Water Caustics its 0 (untested here), Steady Bounce Light and Torch
  // and Fire Shadow Lights at their own rows' defaults (both Experimental: off, 32; ATN 2026-11-22, as Thrones'). Sprite
  // Soldier and Far Tree Shadows on, Experimental until a game run has shown them: the shadow maps the rays replace
  // (RAYS_REPLACE_MAPS) held both, so off they cast no sun shadow at all.
  twattila::graphics_page::SetRaysPresetDefaults(&settings);
  for (auto* setting : settings) {
    if (setting->key == "RayTracedFogShadows" || setting->key == "RayTracedSmokeShadows" || setting->key == "WaterCaustics"
        || setting->key == "RayTracedPathKeptCube" || setting->key == "RayTracedLightCount") {
      setting->default_value = 0.f;
    }
    // Torch and fire light in the fog (no particle shader reads it here): off, Experimental (PAGE_TEXTS), as Fog Shadows.
    if (setting->key == "RayTracedLightGlow") {
      setting->default_value = 0.f;
    }
    // Bend's Light Through Banners and Coloured Shadows (the cloth and sails, InstallThin) off, Experimental, as Pharaoh's: no
    // game run has drawn Rome II's cloth yet.
    if (setting->key == "ScreenSpaceShadowsBannerLight") {
      setting->default_value = 0.f;
      setting->label = "Light Through Banners (Experimental)";
      setting->tooltip = "How much sun comes through the shadows cloth and sails cast: they are thin. 0: off.";
    }
    if (setting->key == "ScreenSpaceShadowsColoured") {
      setting->default_value = 0.f;
      setting->label = "Coloured Shadows (Experimental)";
      setting->tooltip = "The sun through cloth and sails takes their colour.";
    }
    // Every reflection here is the water's: the method alone (Water Reflections kept on, unseen). Nothing reads the specular
    // occlusion: its row binds nothing.
    if (setting->key == "RayTracedWaterReflections") {
      setting->default_value = 1.f;
      setting->is_visible = [] { return false; };
    }
    if (setting->key == "RayTracedSpecularOcclusion") {
      setting->binding = nullptr;
      setting->is_visible = [] { return false; };
    }
  }
  // Torch and Fire Shadows from rays (Pharaoh's row), after the preset's defaults: off (no game run has shown the lights read).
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
  twattila::graphics_page::Apply(&settings, {.aa = &aa_sliders, .sss = &sss_sliders, .rt = &rt_sliders, .ssao_mode = &shader_injection.ssao_mode,
                                             .light_bounce_strength = &shader_injection.light_bounce_strength,
                                             .ssr_hierarchical = &shader_injection.ssr_hierarchical,
                                             .smoke_strength = &smoke_map_sliders.strength,
                                             .smoke_quality = &smoke_map_sliders.quality,
                                             .lod_bias_trilinear = &lod_bias_trilinear_row,
                                             .rays_skip_cascades = &rays_skip_cascades_row,
                                             .rays_banner_light = &rays_banner_light_row,
                                             .rays_untraced_casters = &rays_untraced_casters_row,
                                             .rays_sheets_unselfed = &rt_sliders.sheets_unselfed,
                                             .engine_code = &engine_code_row,
                                             .lights_in_bounce = &rt_sliders.lights_in_bounce, .light_ratio = &rt_sliders.light_ratio,
                                             .texts = &PAGE_TEXTS,
                                             .has_dlss_input = true,
                                             .foliage_light_tested = false,
                                             .smoke_map_tested = false,
                                             .smoke_shadows_tested = false,
                                             .far_cards_tested = false,
                                             .water_caustics_tested = false,
                                             .banner_light_tested = false,
                                             .rays_preset_as_attila = true,
                                             .lights_own_row = true});
  // Faster Game CPU Code (engine_code_row) Experimental, off.
  for (auto* setting : settings) {
    if (setting->key != "FasterGameCpuCode") continue;
    setting->default_value = 0.f;
    setting->label += " (Experimental)";
  }
  twattila::feature_settings::AssignPages(&settings, &current_settings_mode, engine_sections, twattila::graphics_page::Sections());

  configured = true;
}

bool AttachAddon() {
  if (attached) return true;
  // Time Each Pass: its draw, dispatch and present events before any other hook of the addon's (registration order is run
  // order); its file rome2_pass_timing.txt.
  twattila::pass_timing::Install("rome2");

  // Failed native-hook removal can retain this DLL across host unload/reload.
  graphics_found = false;
  graphics_sliders_found = false;
  graphics_hooks_installed = false;

  ConfigureAddon();

  twattila::device_loss::Install();
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::present>(OnPresent);
  // Scripted runs (RENODX_TW_SET / SHOT / PROFILE), their seconds counted from the first present as Attila's and Pharaoh's.
  twattila::test_hooks::Install(&settings, true);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_pass::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_at_sun::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ssr_hiz::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);

  // Rows saved at an old default, cleared once per revision. 1: Graphics 1 of 2 (SetRaysPresetDefaults) raised these, hidden
  // here until what they act on is hooked: they show then at ATN's values. 2 (parity round): rows saved hidden at
  // SetRaysPresetDefaults' or the shared row's value, shown now at a default of their own here (Experimental, off). 4:
  // Steady Bounce Light and Torch and Fire Shadow Lights saved at SetRaysPresetDefaults' on and 128, off and 32 now. 5: the
  // casters only the game's shadow maps had, saved off, on now that the rays replace those maps.
  constexpr int SETTINGS_REVISION = 5;
  if (int revision = 0; !reshade::get_config_value(nullptr, "renodx", "SettingsRevision", revision) || revision < SETTINGS_REVISION) {
    const auto clear = [](std::initializer_list<const char*> keys) {
      for (const char* preset : {"renodx-preset1", "renodx-preset2", "renodx-preset3"}) {
        for (const char* key : keys) {
          reshade::set_config_value(nullptr, preset, key, static_cast<const char*>(nullptr));
        }
      }
    };
    if (revision < 1) {
      clear({"RayTracedFarTreeShadows", "RayTracedLightImportance", "RayTracedPathKeptCube", "RayTracedSmokeQuality",
             "RayTracedSpriteShadows", "RayTracedSwayRange"});
    }
    if (revision < 2) {
      clear({"RayTracedFarTreeShadows", "RayTracedLightGlow", "RayTracedSpriteShadows", "ScreenSpaceShadowsBannerLight", "ScreenSpaceShadowsColoured"});
    }
    // 3: Modded Auto Exposure: Sensitivity was in decades of luminance, now stops: a saved value x log2(10), the same look.
    if (revision < 3) {
      for (const char* preset : {"renodx-preset1", "renodx-preset2", "renodx-preset3"}) {
        if (float decades = 0.f; reshade::get_config_value(nullptr, preset, "auto_exposure_highlight_headroom_stops", decades)) {
          reshade::set_config_value(nullptr, preset, "auto_exposure_highlight_headroom_stops", decades * 3.32192809f);
        }
      }
    }
    if (revision < 4) {
      clear({"RayTracedPathKeptCube", "RayTracedLightCount"});
    }
    if (revision < 5) {
      clear({"RayTracedFarTreeShadows", "RayTracedSpriteShadows", "RayTracedUntracedCasters"});
      // More Tests' row for the campaign's trees is gone (Campaign Tree Detail Distance scales the same value): its value kept there.
      for (const char* preset : {"renodx-preset1", "renodx-preset2", "renodx-preset3"}) {
        if (float factor = 1.f; reshade::get_config_value(nullptr, preset, "GraphicsTest_rigid_campaign_tree_lod", factor) && factor != 1.f) {
          reshade::set_config_value(nullptr, preset, "GraphicsCampaignDetail", factor);
        }
      }
    }
    reshade::set_config_value(nullptr, "renodx", "SettingsRevision", SETTINGS_REVISION);
  }

  reshade::get_config_value(nullptr, "renodx", "RaysShadowTheSun", rays_shadow_the_sun);

  // Preset "Off": the game's own look (Rendering Mode SDR, every look slider at the game's value).
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, &ApplySdrPreset);
  twattila::reshade_addons::TurnOffOnce();

  // The at-start tests: written as the game sets its own values (twattila/engine_tests.hpp).
  SyncEarlyLoad();
  twattila::engine_tests::StartAtStart(L"empire.retail.dll", &engine_tests, &at_start_done, &at_start_stop);

  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &shader_injection);

  // Before every other hook of the sun draws, and before the replacements (ao_at_sun.hpp Install).
  twattila::ao_at_sun::Install({.game_passes = GAME_AO_PASSES, .pass = &AO_AT_SUN_DRAW}, LIGHT_BOUNCE_DRAWS);
  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &shader_injection);
  twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH);
  // Before the Light Bounce's (its callback draws the sun draw again).
  // Ray tracing's sun draw hooks first: the screen-space shadows read its trace. lighting_VS_PS as Attila's (WARP sun test,
  // tools/tw/rome2/sun_test): the ambient cube at float 8 (c2-c7, the paths' sky), the sun colour at float 4 (c1, x 0.004
  // with g_hdr_on c11.x: the paths' sun light).
  twattila::rt_scene::InstallSunDraws(LIGHT_BOUNCE_DRAWS, 8, 4);
  twattila::screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS);
  twattila::screen_space_shadows::InstallFoliage(FOLIAGE_VERTEX_SHADERS, AFTER_FOLIAGE_VERTEX_SHADERS);
  // The G-buffer's colour squared (gamma 2: the sun draws' albedo^2, tools/tw/rome2/sun_test).
  twattila::screen_space_shadows::InstallThin(THIN_SHADERS, 2.f);
  // The frame trace (the data run): renodx_trace_now next to the exe traces the next frame, and FrameTrace's frame also at
  // 100% (twattila/frame_trace.hpp). Constants once each, b0-b5 up to 1 KB (the sun PS's camera b0, shadowmap b1, lighting
  // b2, shroud b3, directional_light b4): the sun draws (standard 340CBE9D, skin 1A0532C0), the tone mapper EE1DA45C, the
  // ultra water 58DC6E12, the SSAO resolve 1ED22F9C, battlefog 259AEC56 and the units' VS A30C5E0B (its
  // variant_animation_size b1); all drawn in the 10-27 trace. VT page_touch 28C847C0 (g_page_touch_constants b2: the
  // render-scale fix's reading) and the torches' VFX 97D98192 (cb_vfx b3's g_viewport_offset_scale: the soft particles'
  // depth read below 100%), drawn in every run of ATN's. The units' VS (A30C5E0B, 4 bones 0F1FBD46: their bones in
  // s_animation_map at t0) with their VS inputs at each draw, and instanced draws' counts apart: no unit was captured on
  // 10-27.
  twattila::anti_aliasing::Install(LIGHT_BOUNCE_DRAWS, {.shaders = MOTION_SHADERS,
                                                        .wind_pixel_shader = __motion_wind,
                                                        .unit_pixel_shader = __motion_unit,
                                                        .capture_pixel_shader = __motion_capture,
                                                        .rigid_compute_shader = __motion_rigid},
                                   RENDER_SCALE_READS, {}, {}, twattila::view_share::WHOLE_TEXTURES,
                                   {
                                       .value_hashes = {0x340CBE9D, 0x1A0532C0, 0xEE1DA45C, 0x58DC6E12, 0x1ED22F9C, 0x259AEC56, 0xA30C5E0B,
                                                        0x28C847C0, 0x97D98192},
                                       .value_slots = 6,
                                       .value_floats = 256,
                                       .on_demand = true,
                                       .at_100 = true,
                                       .vertex_input_hashes = {0xA30C5E0B, 0x0F1FBD46},
                                       .instances_apart = true,
                                   });
  // Water Clarity and Caustics at the battle water's draws; Caustics' patch after the render scale's (registered above).
  twattila::water_effects::water_shaders = WATER_SHADERS;
  renodx::utils::pipeline::RegisterOnCreateCallback(twattila::water_effects::OnCreateWater);
  twattila::ui_limit::Install(UI_LIMIT_SHADERS);
  for (const auto& water : WATER_SHADERS) {
    renodx::utils::command_action::Register(
        twattila::water_effects::OnWaterDraw, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &shader_injection,
                                      sizeof(shader_injection), __fg_hdr10);
  // The ambient occlusion pass before ray tracing's (its result multiplied after), as Attila.
  twattila::ao_pass::Install(AO_DRAWS, &shader_injection, sizeof(shader_injection));
  // The sun's per-frame atlas (8192 square R32; 2048 x 1024 at the in-game Shadows 1 and 2) is the map Ray-Traced
  // Shadows Only skips the casters of and the banners come from, never the kept baked map (4096 square R16, also bound
  // at the sun draws: its downsample draws only now and then, A2 trace_09).
  twattila::rt_scene::Host rt_host = twattila::rt_scene::TW_HOST;
  rt_host.cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) {
    return desc.ArraySize == 1 && desc.Width >= 1024 && desc.Format == DXGI_FORMAT_R32_TYPELESS;
  };
  // Ray-Traced Water Reflections: rt_water_surface wrote the water's guides with its depth (TraceWaterReflections); 7C9C8ECF's
  // views are no G-buffer to write them from.
  rt_host.rewrite_guides = [](ID3D11DeviceContext*) {};
  // aa_rr_guides (Attila's) roughness: the traced lobe's linear roughness (R-2033); rt_water_surface's water raw, as Attila's.
  rt_host.lobe_roughness_guide = true;
  // A loading screen lets the rays' scene go at once (the 32-bit address space before the next battle's load), as Attila's.
  rt_host.scene_release = true;
  // The sun shaders read their AO as the whole view, also below 100% (view_share::WHOLE_TEXTURES' s_ssao): ours has the render's size.
  rt_host.sun_ao_whole_view = true;
  // The campaign map's scale: Attila's 0.04. The map is as large as Attila's (679 by 555 units), its buildings stand at the
  // same 0.42 of their models, its trees at 0.025 to 0.035 units a metre (the map has no one scale).
  rt_host.campaign_metre = 0.04f;
  // The shadow pass's banners (cascade_keep): world positions from the game's own constants; that pass comes before the
  // G-buffer (all 13 traces with a banner in it).
  rt_host.cascade_world = true;
  rt_host.cascade_last_view = true;
  twattila::rt_scene::Install(SCENE_SHADERS, AO_DRAWS, rt_host);
  // The cut-outs: the units' clipping pixel shaders, the rigid objects' masks from the shadow pass's alpha test (rigidcommon
  // ps30_shadow_alpha_test 17CAF4B6: in 65 of ATN's 71 traces, 7607 draws; its t0 the diffuse the rigid draws bind at t0).
  twattila::rt_scene::InstallCutOuts(0x17CAF4B6, UNIT_CUT_OUT_PIXEL_SHADERS, RIGID_CUT_OUT_PIXEL_SHADERS);
  for (const uint32_t shader_hash : CAMPAIGN_SHADERS) {
    renodx::utils::command_action::Register(
        OnCampaignDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyWaterRaysDevice);
  // Torch and Fire Shadows: one draw a light (VS E98DDC06, POSITION0 only: a 792-index sphere), the light in point_light_PS b2
  // (c0 position, c1 colour and reach); ours drawn in place of the game's light shaders where the rays are bound (after
  // rt_scene's hook: registration order).
  twattila::rt_scene::InstallPointLights(POINT_LIGHT_SHADERS, 2);
  twattila::rt_scene::InstallLinearFalloff(LINEAR_FALLOFF_LIGHT_SHADERS);
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyLightShadowsDevice);
  for (const uint32_t hash : POINT_LIGHT_SHADERS) {
    renodx::utils::command_action::Register(
        OnLightShadowsDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  // The battle fog's ray-traced shadows and the torches' light in it (its shader replaced: shaders/battlefog00, Attila's form).
  twattila::rt_scene::InstallFogShadows(std::array<uint32_t, 1>{0x259AEC56});
  twattila::rt_scene::InstallSmokeShadows(SMOKE_VERTEX_SHADERS, SMOKE_PIXEL_SHADERS);
  // Ray-Traced Shadows Only (Skip the Shadow Maps): the atlas's casters skipped; its other readers in ATN's runs (the battle
  // water and river, the campaign's sea) take the rays' shadow (WARP tools/tw/rome2/water_r2: t49 unbound bit-identical,
  // t49 = 1 every comparison shadowed).
  twattila::rt_scene::InstallShadowsOnly();
  twattila::shadow_pass::Install();
  twattila::screen_space_shadows::PatchForwardShadows(SHADOW_READER_SHADERS);
  twattila::rt_scene::InstallShadowReaders(SHADOW_READER_SHADERS);
  // After the screen-space shadows' sun draw hooks (they bind t49), before the Light Bounce's.
  twattila::sun_replace_maps::Install(ATLAS_SUN_SHADERS, &RAYS_REPLACE_MAPS);
  // Last of the sun draws' hooks: it draws the sun draws itself (no callback after it runs).
  twattila::light_bounce::Install(LIGHT_BOUNCE_DRAWS);
  twattila::screen_space_shadows::SetExtraOcclusion(&twattila::rt_scene::Occlusion);
  twattila::screen_space_shadows::SetSmokeOcclusion(&twattila::smoke_map::Occlusion);
  // After every other hook on the same draws: the render scale's share of them is bound then, and the upscaler's goes over it.
  twattila::anti_aliasing::InstallSceneReaders({.readers = SCENE_READERS,
                                                .points_shaders = SCENE_POINTS_SHADERS,
                                                .exposure_shader = __exposure,
                                                .late_draws = SCENE_LATE_DRAWS,
                                                .tone_mapper_format = DXGI_FORMAT_R11G11B10_FLOAT});

  twattila::device_loss::InstallLast();

  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;

  twattila::device_loss::Uninstall();
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::unregister_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  twattila::test_hooks::Uninstall();
  twattila::pass_timing::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_pass::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_at_sun::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ssr_hiz::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  renodx::utils::command_action::Unregister(twattila::water_effects::OnWaterDraw);
  renodx::utils::pipeline::UnregisterOnCreateCallback(twattila::water_effects::OnCreateWater);
  twattila::ui_limit::Uninstall();
  renodx::utils::command_action::Unregister(OnCampaignDraw);
  renodx::utils::command_action::Unregister(OnLightShadowsDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyLightShadowsDevice);
  OnDestroyLightShadowsDevice(nullptr);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyWaterRaysDevice);
  OnDestroyWaterRaysDevice(nullptr);
  twattila::engine_tests::StopAtStart(&at_start_stop);
  twattila::anti_aliasing::Uninstall();
  twattila::frame_generation::Uninstall();
  twattila::screen_space_shadows::Uninstall();
  tw::engine_tweaks::Uninstall(graphics_options);
  twattila::engine_code::Uninstall();
  SetShadowCascades(false);
  twattila::graphics_hooks::Uninstall();
  twattila::shadow_pass::Uninstall();
  twattila::sun_replace_maps::Uninstall();
  twattila::light_bounce::Uninstall();
  twattila::ao_at_sun::Uninstall();
  twattila::ao_pass::Uninstall();
  twattila::rt_scene::Uninstall();
  twattila::screen_space_shadows::SetExtraOcclusion(nullptr);
  twattila::screen_space_shadows::SetSmokeOcclusion(nullptr);
  twattila::smoke_map::Uninstall();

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
    if (!twattila::old_addon_files::Register(addon_module, L"renodx-twrome2")) return false;
    addon_registered = true;
  }

  if (twattila::old_addon_files::StandAside(addon_module, L"renodx-twrome2", &settings)) return true;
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
      // Not FALSE when it fails (a host whose ReShade refuses add-ons): after a FALSE the CRT's thread_local cleanup faults in
      // the loader (Warhammer III's add-on in the helper's process: ntdll c0000005 each start). AddonInit fails instead.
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
