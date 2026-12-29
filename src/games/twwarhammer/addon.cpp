/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define ImTextureID ImU64

#define RENODX_MODS_SWAPCHAIN_VERSION 2
#define DEBUG_LEVEL_0

#include <cmath>
#include <format>
#include <shared_mutex>
#include <string>
#include <utility>

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>
// Shadow Casters Out of View: Pharaoh's geometry shaders (Warhammer II's shadow vertex shaders', the same as these).
#include "../twpharaohdynasties/rt_outside_view_unit_gs.h"
#include "../twpharaohdynasties/rt_outside_view_world_gs.h"
#include "./rt_outside_view_colour_world_gs.h"

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../talesofarise_dlss/pixel_trace.hpp"
#include "../twattila/d3d11_alone.hpp"
#include "../twattila/draw_dispatch.hpp"
#include "../twattila/light_bounce.hpp"
#include "../twattila/device_loss.hpp"
#include "../twattila/lighting_settings.hpp"
#include "../twattila/rt_capture_imposter_gs.h"
#include "../twattila/rt_scene.hpp"
#include "../twattila/ao_skip.hpp"
#include "../twattila/anti_aliasing.hpp"
#include "../twattila/ao_filter.hpp"
#include "../twattila/engine_tests.hpp"
#include "../twattila/feature_settings.hpp"
#include "../twattila/graphics_page.hpp"
#include "../twattila/credits.hpp"
#include "../twattila/old_addon_files.hpp"
#include "../twattila/pass_timing.hpp"
#include "../twattila/screen_space_shadows.hpp"
#include "../twattila/smoke_map.hpp"
#include "../twattila/ui_limit.hpp"
#include "../twattila/water_effects.hpp"
#include "../twattila/test_hooks.hpp"
#include "./grass_height.hpp"
#include "./more_tests.h"
#include "./rt_particle_quads_gs.h"
#include "../twrome2/engine_tweaks.hpp"
#include "../twwarhammer2/atlas_far_plane.hpp"
#include "../twwarhammer2/line_sweep_ao.hpp"
#include "../twwarhammer2/modded_auto_exposure.hpp"
#include "../twwarhammer2/particle_smoothing.hpp"
#include "../twwarhammer2/dead_units.hpp"
#include "../twwarhammer2/shadow_cascades.hpp"
#include "../twwarhammer2/sun_ambient.hpp"
#include "../twattila/psycho35_settings.hpp"
#include "../twattila/reshade_addons.hpp"
#include "./shared.h"
#include "../twattila/frame_gamma.hlsli"
#include "./trace_reads.hpp"

constexpr char BUILD_DATE[] = __DATE__;
constexpr char BUILD_TIME[] = __TIME__;

namespace {

ShaderInjectData shader_injection;
float current_settings_mode = 0.f;


bool IsHDRMode() {
  return shader_injection.hdr >= 1.f;
}

// The swap chain's output not SDR (Attila's): at Output SDR the video AutoHDR does nothing (shared.h).
bool IsHdrOutput() {
  return shader_injection.swap_chain_encoding != 2.f;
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

// Hue Clip Emulation's default: Attila's 40, ATN's choice (2026-11-14). WH1's own tone mappers measured closest to the
// game's SDR picture at 80-90 (test/tw_psychov35 part 5 curve 7).
constexpr float HUE_CLIP_DEFAULT = 40.f;

// PsychoV35's defaults that follow the game's response (shared.h): the tone mapper's shadows and its colour.
const std::vector<std::pair<std::string, float>> V35_GAME_RESPONSE = {
    {"v35_contrast", WH1_V35_CONTRAST},
    {"v35_shadows", WH1_V35_SHADOWS},
    {"v35_saturation", WH1_V35_SATURATION},
    {"v35_highlight_contrast", WH1_V35_HIGHLIGHT_CONTRAST},
};

bool IsModdedAutoExposureEnabled() {
  return shader_injection.auto_exposure_highlight_protection == 1.f;
}

float auto_exposure_meter_fix = 1.f;  // Exposure Meter Fix: 1 autoexposure00_meter_fix in 96BCFCBB's place

void ApplyHDRPreset(
    float exposure,
    float highlights,
    float shadows,
    float contrast,
    float purity_scale,
    float cone_response_exponent,
    float bloom,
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
      {"tonemapper", 1.f},
      {"gamma_correction", 1.f},
      {"sky_smooth", 0.f},
      {"sky_smooth_strength", 1.f},
      {"sky_deband", 0.f},
      {"exposure", exposure},
      {"highlights", highlights},
      {"shadows", shadows},
      {"contrast", contrast},
      {"purity_scale", purity_scale},
      {"cone_response_exponent", cone_response_exponent},
      {"hue_shift", hue_shift},
      {"bloom", bloom},
      {"godrays", godrays},
      {"vignette", vignette},
      {"lensflare", 1.f},
      {"distortion", distortion},
      {"dof", 1.f},
      {"fog_strength", 1.f},
      {"filmgrain", filmgrain},
      {"some_indicators", some_indicators},
      {"auto_exposure_highlight_protection", auto_exposure_highlight_protection},
      {"auto_exposure_highlight_headroom_stops", auto_exposure_highlight_headroom_stops},
      {"video_dithering", 1.f},
      {"VfxParticleSmoothing", 0.f},
      {"auto_exposure_meter_fix", 1.f},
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
}

void ApplyResetPreset() {
  ApplyHDRPreset(
      1.0f,  // exposure
      1.0f,  // highlights
      1.0f,  // shadows
      1.0f,  // contrast
      1.0f,  // purity_scale
      1.0f,  // cone_response_exponent
      1.0f,  // bloom
      1.0f,  // godrays
      1.0f,  // vignette
      1.0f,  // distortion
      1.0f,  // filmgrain
      1.0f,  // some_indicators
      0.0f,  // auto_exposure_highlight_protection
      4.0f,  // auto_exposure_highlight_headroom_stops (its default)
      1.0f,  // vfx_fire_brightness
      1.0f,  // vfx_blood_splash_brightness
      1.0f,  // vfx_fog_brightness
      1.0f,  // vfxsnow
      1.0f,  // vfxrain
      1.0f   // hue_shift
        );
  // No Extended mode here: Reset in PsychoV35 (ATN 2026-11-12).
  renodx::utils::settings::UpdateSettings({{"tonemapper", 3.f}, {"video_autohdr", 0.f}});
  renodx::utils::settings::UpdateSettings(twattila::psycho35::Defaults(HUE_CLIP_DEFAULT));
  renodx::utils::settings::UpdateSettings(V35_GAME_RESPONSE);
}

// Recommended (ATN 2026-11-12: every recommended preset in PsychoV35): Reset, PsychoV35, Video AutoHDR 0.20.
void ApplyRecommendedPreset() {
  ApplyResetPreset();
  renodx::utils::settings::UpdateSettings({{"tonemapper", 3.f}, {"video_autohdr", 0.2f}});
}

// SDR (monitors without HDR), as Attila's: Reset, Rendering Mode SDR, no video AutoHDR. Its button also sets Output SDR; a
// first start on a display without Windows HDR takes it by itself (output_encoding's first_start_without_hdr).
void ApplySdrPreset() {
  ApplyResetPreset();
  renodx::utils::settings::UpdateSettings({{"tonemapper", 0.f}, {"video_autohdr", 0.f}});
}

#define UpgradeRTVReplaceShader(value)                                                                \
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

// Our copy of one of the game's pixel shaders with the rays applied (shaders/*_0x<hash>), drawn in its place only where
// rt_scene's hook for that draw (registered before this one) bound the rays at `SLOT`; otherwise the game's own bytes run
// (Warhammer II's).
template <uint32_t HASH, UINT SLOT>
struct RaysShader {
  static constexpr uint32_t SHADER = HASH;
  static inline std::span<const uint8_t> code;
  static inline Microsoft::WRL::ComPtr<ID3D11Device> made_on;  // ours' device
  static inline Microsoft::WRL::ComPtr<ID3D11PixelShader> ours;
  static inline Microsoft::WRL::ComPtr<ID3D11PixelShader> game_shader;

  // BuildRuntimeData: our bytes kept for the swap; the game's shader is left as it is.
  static void Take(renodx::mods::shader::CustomShaders* shaders) {
    code = (*shaders)[HASH].code;
    (*shaders)[HASH] = {.crc32 = HASH, .on_inject = [](auto*) { return false; }};
  }

  static constexpr auto OnDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr) return {};
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> rays;
    native->PSGetShaderResources(SLOT, 1, rays.GetAddressOf());
    if (!rays) return {};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (made_on != device) {
      made_on = device;
      ours.Reset();
    }
    if (!ours) {
      if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, ours.GetAddressOf()))) return {};
      renodx::utils::log::i(std::format("[Total War] First run: {:08X} drawn with the rays (t{}).", HASH, SLOT));
    }
    native->PSGetShader(game_shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
    native->PSSetShader(ours.Get(), nullptr, 0);
    return {.finalize_callback = [](Context& drawn, const void*) {
      auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
      if (drawn_native != nullptr) drawn_native->PSSetShader(game_shader.Get(), nullptr, 0);
      game_shader.Reset();
    }};
  };

  // For a torch's builds that take the game's own torch shadow map too: `ours` reads no map, so it draws only where rays trace the
  // torches; with the screen-space torch shadows alone (32 torches, what the screen shows) the game's map stays.
  static constexpr auto OnMappedDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
    if ((twattila::rt_scene::internal::light_frame.load(std::memory_order_relaxed) & 1u) == 0u) return {};
    return OnDraw(command);
  };

  static void OnDestroyDevice(reshade::api::device*) {
    made_on.Reset();
    ours.Reset();
    game_shader.Reset();
  }
};

// Torch and Fire Shadows (twattila/rt_scene.hpp InstallPointLights, rt_local_lights.hlsli): the point and spot lights' shaders x
// each light's traced visibility (shaders/pointlight00-03, spotlight00-03), the rays' mask at t42. The game has each for skin and
// for everything else. ATN's traces drew the first two (smooth and linear falloff, VS B5B5BFA4) and the spotlight
// 1A9C88C2 (14 of 35 traces, up to 15 lights in its one draw); the rest from the packs. VS F0C3E3A1 of the spot lights is Warhammer
// II's 5E0BC81E, instruction for instruction, its instances (stride 76) too.
using PointLightRays = RaysShader<0xD0C67938, 42>;
using LinearPointLightRays = RaysShader<0x5D1695BC, 42>;
using SkinPointLightRays = RaysShader<0x5B4DA225, 42>;
using LinearSkinPointLightRays = RaysShader<0x2BD69947, 42>;
using SpotLightRays = RaysShader<0x1A9C88C2, 42>;
using GoboSpotLightRays = RaysShader<0xEA9E3CF4, 42>;
using SkinSpotLightRays = RaysShader<0x3B0C50E5, 42>;
using SkinGoboSpotLightRays = RaysShader<0xD852EC35, 42>;
constexpr twattila::rt_scene::LightInstances SPOT_LIGHTS = {.colour = 4, .position = 1, .shadows_only = true};

// One torch or spot light shader's draws: rt_scene's light hook first (it reads the lights and binds the rays' mask), then ours.
// `builds`: the game's shaders of this code, one a shader model; `mapped`: the same times the game's torch shadow map.
template <typename RAYS>
void InstallLightRays(std::span<const uint32_t> builds, std::span<const uint32_t> mapped,
                      const twattila::rt_scene::LightInstances* instances = &twattila::rt_scene::POINT_LIGHTS) {
  twattila::rt_scene::InstallPointLights(builds, twattila::rt_scene::internal::NO_LIGHT_CONSTANTS, instances);
  twattila::rt_scene::InstallPointLights(mapped, twattila::rt_scene::internal::NO_LIGHT_CONSTANTS, instances);
  for (const uint32_t hash : builds) {
    renodx::utils::command_action::Register(
        RAYS::OnDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t hash : mapped) {
    renodx::utils::command_action::Register(
        RAYS::OnMappedDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  reshade::register_event<reshade::addon_event::destroy_device>(RAYS::OnDestroyDevice);
}

template <typename RAYS>
void UninstallLightRays() {
  renodx::utils::command_action::Unregister(RAYS::OnDraw);
  renodx::utils::command_action::Unregister(RAYS::OnMappedDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(RAYS::OnDestroyDevice);
  RAYS::OnDestroyDevice(nullptr);
}

// The rays replace the shadow maps' sun shadow, always (one method: ATN 2026-11-16, no Rays Replace Shadow Maps row; WARP
// test/tw_warhammer_shaders part 29):
// the 24 sun shaders that read the sun's atlas (t1 in each; tools/tw/wh1/wh1_atlas_reads.py, the RDEF census), each
// multiplied by the rays' visibility by the screen-space shadows' patch (screen_space_shadows.hpp Patch): the 6 hardware
// gather 5.0 builds read it through gather4_c at s1 (g_tShadowBuffer_SM50; CF0C5118 among them), the 12 software / hardware
// pcf Shader Model 4.1 builds (g_tShadowBuffer: software, sample_l and their own `lt receiver, stored`; hardware pcf, the
// read itself as the lit share) through sample_l / sample, the 6 gather 4.1 builds (g_tHardShadowBuffer_SM41) through
// gather4 and their own test. Where the rays' shadow is bound at t49 a 1 x 1 texture of 1 (the far plane, a cleared map's
// value) at t1 makes every kind lit (the plain-sampler builds with our point CLAMP sampler at s1: s1 reads t1 alone in every
// sun build), so their patched shadows give the rays' shadow alone; cloud shadows stay the game's, the maps are still drawn
// (their forward readers: water, forward units). A build Patch leaves as it is gets no t49 and keeps the game's maps. The
// game's view and sampler are bound again after the draw (finalize: the Light Bounce draws the sun draw itself and
// bypasses).
constexpr std::array<uint32_t, 6> ATLAS_GATHER_SUN_SHADERS = {0xCF0C5118, 0xB8F4B964, 0x41365626, 0xD9DDB44A, 0x34FEF0FF, 0xA1AF2AEC};
constexpr std::array<uint32_t, 18> ATLAS_SAMPLED_SUN_SHADERS = {
    0x230F2241, 0x4324BBE8, 0x42114392, 0xD56D16EA, 0x7BA77953, 0x9AA0E558, 0xC601C862, 0xA14D4C74, 0xA8D2616A,
    0xD0F4F425, 0xB1AFBCF1, 0xCAD9815A, 0x27AF3D62, 0xA359A234, 0x7BC58986, 0x8A72EA4D, 0x0EADBE7E, 0x110884BF};
constexpr UINT ATLAS_SLOT = 1;
// Skip the Shadow Maps (Experimental, off; under the rays' sun shadows): rt_scene's Ray-Traced Shadows Only skips the
// atlas's casters. Its other readers that light the scene, the waters in each of their four shadow builds, take the rays' shadow
// instead at their shadow's end (screen_space_shadows::PatchForwardShadows with end_site; rt_scene::InstallShadowReaders, the
// main view alone). Left with the emptied map (lit): the forward-lit units and props (0BF2DB7F, BCB9B1D6, 7865CDC9: in every
// trace the user interface's pictures, 133 to 253 pixels high) and the lit particles (122F218C, drawn at half size), whose
// pixels are not the rays'.
float rays_skip_cascades_row = 0.f;
// Light Through All Banners (Experimental, off; Warhammer III's row): the units' banners are rigidtextureblend meshes
// (DBCC30FD, and E7F0D71A with 2 bones: ATN's battles draw 20 a frame), the same shaders as other unit parts, so only with
// this row: thin in the rays (DBCC30FD's capture) and in the screen-space shadows (InstallThin; their vertex shaders' outputs
// start with SV_Position, as sss_thin reads, test/tw_warhammer_shaders part 10).
float rays_banner_light_row = 0.f;
// The interface's shaders that get their 0..1 limit back (twattila/ui_limit.hpp). Their target is R11G11B10 in this
// game, which stops at 0 but not at 1; the screen behind it did. So only those that a shipped layout or their own formula
// takes past 1 and that the limit brings nearer to that screen (test/tw_ui_limit part 4). Not the text outline 15E17324: at
// a layout's strength 2 its alpha passes 1 under a letter's soft edge, and the limit would change the picture there. Without
// it our target goes below 0, the game's doesn't: where two letters' outlines touch, some of what lies behind them shows.
constexpr std::array<uint32_t, 3> UI_LIMIT_SHADERS = {
    0x316B3783,  // Winds of Magic globe
    0xB2AE03BE,  // ring around a round button
    0x63C624B4,  // sepia
};

// Water Clarity and Caustics (Experimental; twattila/water_effects.hpp, as Rome II's): the battle water 44B4A2F0 (ATN's
// battles), g_sea_bed_light_scatter at its lighting_VS_PS's (b3) c10 the base of the depth's power (asm 673). The campaign's
// sea and lake read c10 otherwise (1 - c10.xyz x c10.w): left out. test/tw_warhammer_shaders part 12.
constexpr std::array<twattila::water_effects::WaterShader, 1> WATER_SHADERS = {{
    {.hash = 0x44B4A2F0, .lighting_slot = 3, .world_input = 3, .refraction_slot = 4, .normal_slot = 3},
}};
// The pixel shaders that clip at their base map's alpha 0.5 at TEXCOORD1 (tools/tw/wh1/cut_out_census_wh1.txt and the pack's
// G-buffer shaders, by their asm), cut out in the rays through their vertex shaders' captures with that UV
// (rt_capture_*_cut_out; test/tw_warhammer_shaders parts 13 and 38), always, as Attila's and Warhammer II's. Units (20A9E5FD,
// 3FC5424C, their dismembering twins, the wind units 86460214 / 2335CB90): fur, feathers, capes, hair. Props (51EDFD6E,
// 875BB987): shields, fences, the shroud's (its second discard, oblique triangles against a noise, is a dissolve: left). Beside the
// G-buffer's: the alpha overlays F0BB1D3C / E4BDB3C0 (t4; the latter's second discard is the screen's clip rectangle) and
// forward 0BF2DB7F. Their alpha is the diffuse map's x the instance's fade (TEXCOORD5.w / 1000, 1 when shown), or a vertex
// colour's with g_untextured (debug). Left solid: the screen clip rectangles (7865CDC9, 897EDF09, BCB9B1D6), the
// two-layer and burning masks (rigidtextureblend D855CF5B, branches 4CF47121: level C); the leaves 744FDFF0, campaign
// plants 73C9A8D6 and far cards C5875F67 are masked already (their mask slots).
constexpr std::array<twattila::rt_scene::PixelMask, 101> CUT_OUT_MASKS = {{
    {.pixel_shader = 0x00C84145, .slot = 0, .uv_semantic_index = 1},  // weighted2_default_alpha and 1 more
    {.pixel_shader = 0x04B805CB, .slot = 0, .uv_semantic_index = 1},  // weighted
    {.pixel_shader = 0x05914802, .slot = 0, .uv_semantic_index = 1},  // rigidwithdecaldirtburnmesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0x097E4309, .slot = 0, .uv_semantic_index = 1},  // rigid_character_prop_emissive_alpha
    {.pixel_shader = 0x0BF2DB7F, .slot = 5, .uv_semantic_index = 1},
    {.pixel_shader = 0x0F3BB2E1, .slot = 0, .uv_semantic_index = 1},  // weightedwithburn
    {.pixel_shader = 0x12B1EBA8, .slot = 1, .uv_semantic_index = 1},  // rigidambientmapfiremesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x1599DDC8, .slot = 0, .uv_semantic_index = 1},  // weightedwithburn
    {.pixel_shader = 0x17F8A7AA, .slot = 0, .uv_semantic_index = 1},  // rigidwithdecaldirtmesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0x187DE6F6, .slot = 1, .uv_semantic_index = 1},
    {.pixel_shader = 0x192266AA, .slot = 0, .uv_semantic_index = 1},  // weighted
    {.pixel_shader = 0x1ACA3E8C, .slot = 0, .uv_semantic_index = 1},
    {.pixel_shader = 0x1D98FD0A, .slot = 0, .uv_semantic_index = 1},  // rigidanisotropic ps40_gbuffer_alpha_test
    {.pixel_shader = 0x1F5A0237, .slot = 1, .uv_semantic_index = 1},  // rigidwithdecaldirtmesh ps40_gbuffer_shroud
    {.pixel_shader = 0x235FF6BC, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirtburn
    {.pixel_shader = 0x248ED4C5, .slot = 1, .uv_semantic_index = 1},  // rigidtileddirtmapmesh ps40_gbuffer_shroud
    {.pixel_shader = 0x290E3252, .slot = 1, .uv_semantic_index = 1},
    {.pixel_shader = 0x2A6ABE8C, .slot = 1, .uv_semantic_index = 1},  // rigidwithdirtburnmesh ps40_gbuffer_shroud
    {.pixel_shader = 0x2BD454A6, .slot = 1, .uv_semantic_index = 1},  // rigidambientmapfiremesh ps40_gbuffer_shroud
    {.pixel_shader = 0x2C08C9AF, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecal
    {.pixel_shader = 0x3215C2FC, .slot = 0, .uv_semantic_index = 1},  // rigidambientmapfiremesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0x3310FD74, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirt
    {.pixel_shader = 0x33E54BAF, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirt
    {.pixel_shader = 0x34A05BBD, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirtburn
    {.pixel_shader = 0x35A3732E, .slot = 0, .uv_semantic_index = 1},  // weighted2_tinted_metal_skin_alpha and 1 more
    {.pixel_shader = 0x3622C556, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirt
    {.pixel_shader = 0x39117F51, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecalburn
    {.pixel_shader = 0x3C52434D, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirt
    {.pixel_shader = 0x3EE5C066, .slot = 1, .uv_semantic_index = 1},  // rigidanisotropic ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x3F2B61C5, .slot = 1, .uv_semantic_index = 1},  // rigidtileddirtmapmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x443CFA59, .slot = 0, .uv_semantic_index = 1},  // rigid_faction_colours_alpha
    {.pixel_shader = 0x45438E4B, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecal
    {.pixel_shader = 0x46CD8277, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirt
    {.pixel_shader = 0x4A866FB7, .slot = 1, .uv_semantic_index = 1},  // weighted2_ethereal_standard and 1 more
    {.pixel_shader = 0x4BEC6B08, .slot = 0, .uv_semantic_index = 1},  // weightedwithburn
    {.pixel_shader = 0x4E5AEC90, .slot = 3, .uv_semantic_index = 1},  // weighted2_emissive_wind_alpha.xml ps_main_gbuffer
    {.pixel_shader = 0x50E4EFA6, .slot = 0, .uv_semantic_index = 1},  // weighted2_tinted_metal_emissive_alpha
    {.pixel_shader = 0x54D9FAED, .slot = 0, .uv_semantic_index = 1},  // weighted
    {.pixel_shader = 0x55A5DF52, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecalburn
    {.pixel_shader = 0x57E593E7, .slot = 0, .uv_semantic_index = 1},  // weighted and 4 more
    {.pixel_shader = 0x602386E3, .slot = 1, .uv_semantic_index = 1},  // rigidwithdirtmesh ps40_gbuffer_shroud
    {.pixel_shader = 0x629C15B3, .slot = 0, .uv_semantic_index = 1},  // rigidtileddirtmapmesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0x62D6B112, .slot = 0, .uv_semantic_index = 1},
    {.pixel_shader = 0x66FAED7A, .slot = 1, .uv_semantic_index = 1},  // rigidwithdecaldirtburnmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x6B221536, .slot = 1, .uv_semantic_index = 1},  // weighted2_ethereal_standard_optimized and 1 more
    {.pixel_shader = 0x701DA54D, .slot = 0, .uv_semantic_index = 1},  // rigidwithdecalmesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0x70578B38, .slot = 0, .uv_semantic_index = 1},  // rigidstandard ps_pixel_selection_alpha_test
    {.pixel_shader = 0x7174422B, .slot = 1, .uv_semantic_index = 1},  // rigidwithdecalmesh ps40_gbuffer_shroud
    {.pixel_shader = 0x73233AE1, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirtburn
    {.pixel_shader = 0x7384A1BE, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecal
    {.pixel_shader = 0x73E9648B, .slot = 1, .uv_semantic_index = 1},  // rigidambientmapmesh ps40_gbuffer_shroud
    {.pixel_shader = 0x7655A130, .slot = 1, .uv_semantic_index = 1},  // rigidtileddirtmapfiremesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x7A55AF0D, .slot = 0, .uv_semantic_index = 1},  // weightedwithburn
    {.pixel_shader = 0x7C0A909C, .slot = 0, .uv_semantic_index = 1},
    {.pixel_shader = 0x7C4B0F77, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecal
    {.pixel_shader = 0x82E1FC04, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirtburn
    {.pixel_shader = 0x837FBC3E, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirtburn
    {.pixel_shader = 0x878F755F, .slot = 0, .uv_semantic_index = 1},  // weighted4_tinted_metal_emissive_alpha
    {.pixel_shader = 0x87B81B08, .slot = 1, .uv_semantic_index = 1},  // rigidwithdirtmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x8D01372A, .slot = 0, .uv_semantic_index = 1},  // weighted2_faction_colours_alpha
    {.pixel_shader = 0x92782099, .slot = 0, .uv_semantic_index = 1},  // weighted4_random_colours_alpha
    {.pixel_shader = 0x93CD8B0A, .slot = 1, .uv_semantic_index = 1},  // rigidstandardfire ps40_gbuffer_shroud
    {.pixel_shader = 0x95CA6C62, .slot = 1, .uv_semantic_index = 1},  // rigidanisotropic ps40_gbuffer_shroud
    {.pixel_shader = 0x9BD9E140, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirtburn
    {.pixel_shader = 0x9D28B024, .slot = 0, .uv_semantic_index = 1},  // rigidtileddirtmapfiremesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0xA69AD769, .slot = 0, .uv_semantic_index = 1},  // weighted2_tinted_skin_alpha and 1 more
    {.pixel_shader = 0xA700E98C, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirt
    {.pixel_shader = 0xAB9A9B2D, .slot = 1, .uv_semantic_index = 1},  // rigidstandardfire ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xABE9B60B, .slot = 0, .uv_semantic_index = 1},  // rigid_tinted_metal_emissive_alpha
    {.pixel_shader = 0xAC040709, .slot = 0, .uv_semantic_index = 1},
    {.pixel_shader = 0xAD88F6F5, .slot = 0, .uv_semantic_index = 1},  // rigidwithdirtburnmesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0xAF859766, .slot = 0, .uv_semantic_index = 1},  // weightedwithburn
    {.pixel_shader = 0xB11C5F26, .slot = 1, .uv_semantic_index = 1},  // rigidwithdecalmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xB5BC776F, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirt
    {.pixel_shader = 0xB8E61797, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirt
    {.pixel_shader = 0xB96A98EA, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirt
    {.pixel_shader = 0xBA0C1C66, .slot = 0, .uv_semantic_index = 1},  // rigid_tinted_metal_alpha
    {.pixel_shader = 0xBD8453B9, .slot = 1, .uv_semantic_index = 1},  // rigidwithdirtburnmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xBEBF5C7D, .slot = 1, .uv_semantic_index = 1},  // weighted2_ethereal_standard_overlay and 1 more
    {.pixel_shader = 0xC0A698F9, .slot = 0, .uv_semantic_index = 1},  // rigid_random_decal
    {.pixel_shader = 0xC0C96767, .slot = 0, .uv_semantic_index = 1},  // rigidwithdirtmesh ps40_gbuffer_alpha_test
    {.pixel_shader = 0xC14B280E, .slot = 0, .uv_semantic_index = 1},  // weighted4_orion_wolves
    {.pixel_shader = 0xCB04437C, .slot = 1, .uv_semantic_index = 1},  // rigidwithdecaldirtburnmesh ps40_gbuffer_shroud
    {.pixel_shader = 0xCB3C5387, .slot = 0, .uv_semantic_index = 1},  // weighted
    {.pixel_shader = 0xCB96093D, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirt
    {.pixel_shader = 0xCE7FA2FD, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecaldirt
    {.pixel_shader = 0xCFA5D4E6, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirtburn
    {.pixel_shader = 0xD6C636D7, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirt
    {.pixel_shader = 0xD81BCA10, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecal
    {.pixel_shader = 0xD939A3F2, .slot = 1, .uv_semantic_index = 1},  // rigidwithdecaldirtmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xD9A2BDE3, .slot = 1, .uv_semantic_index = 1},  // rigidtileddirtmapfiremesh ps40_gbuffer_shroud
    {.pixel_shader = 0xDDCC1A22, .slot = 0, .uv_semantic_index = 1},  // rigidstandardfire ps40_gbuffer_alpha_test
    {.pixel_shader = 0xE0483B98, .slot = 1, .uv_semantic_index = 1},  // rigidambientmapmesh ps40_gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xE4BDB3C0, .slot = 4, .uv_semantic_index = 1},
    {.pixel_shader = 0xE6104B81, .slot = 0, .uv_semantic_index = 1},  // weighted
    {.pixel_shader = 0xEBF76DA9, .slot = 0, .uv_semantic_index = 1},  // weightedwithburn
    {.pixel_shader = 0xEF98231F, .slot = 0, .uv_semantic_index = 1},  // weightedwithdecal
    {.pixel_shader = 0xF0BB1D3C, .slot = 4, .uv_semantic_index = 1},
    {.pixel_shader = 0xF2EE049B, .slot = 0, .uv_semantic_index = 1},  // weightedwithdirtburn
    {.pixel_shader = 0xF4333A3C, .slot = 0, .uv_semantic_index = 1},
    {.pixel_shader = 0xFA74B57F, .slot = 0, .uv_semantic_index = 1},  // weighted4_faction_colours_alpha
}};
// Smoke Shadows' particles (Experimental, off): of the particles' pixel shaders in ATN's 36 traces only ps_main_high_quality
// 122F218C (34 traces) is lit and blended over the light buffer, drawn indexed indirect with vs50_main_instancing 9FD3EC63
// (34; the others are decals, the particles' lights and distortion). 9FD3EC63's output signature and its camera constants
// are Warhammer II's 1FC776EF's, 122F218C's emitter constants (t5, 80 bytes) F32116B4's: Warhammer II's quad shader at
// 122F218C's slots (rt_particle_quads.gs_5_0.hlsl; its code is Warhammer II's but for the three slots, fxc -dumpbin).
constexpr std::array<twattila::rt_scene::SmokeVertexShader, 1> SMOKE_VERTEX_SHADERS = {{
    // It binds cb0-cb2 only (camera, cb_vfx_shared, cb_vfx; fxc -dumpbin), as Warhammer II's 1FC776EF: no emitter constants at
    // cb3 for smoke_map's weather test.
    {.hash = 0x9FD3EC63, .quad_shader = __rt_particle_quads, .indirect = true},
}};
constexpr std::array<twattila::rt_scene::SmokePixelShader, 7> SMOKE_PIXEL_SHADERS = {{
    {.hash = 0x122F218C},  // ps_main_high_quality
    // The other shadow settings' builds (in no trace), at the slots their bytes declare.
    {.hash = 0xAF3A79AA},                                       // shader model 4.1
    {.hash = 0xD6120DB1},                                       // hardware PCF
    {.hash = 0xE7DBD180},                                       // software shadows
    {.hash = 0x1AB1B250, .view_shift = 1, .sampler_shift = 1},  // no shadows
    {.hash = 0x63D80213, .view_shift = 1, .sampler_shift = 1},  // ps_main
    {.hash = 0x5B12950D, .view_shift = 1, .sampler_shift = 1},  // ps_main, shader model 4.1
}};
// Smoke Shadows without rays (twattila/smoke_map.hpp; Experimental, off; Warhammer II's): last frame's lit particles from the
// same stream, splatted into a map seen from the sun, dimming the sun draws' t49 (Bend's, the rays' or none).
twattila::smoke_map::Sliders smoke_map_sliders;
// Ray tracing's (twattila/rt_scene.hpp); here for the hooks BuildRuntimeData sets (the water row at F2CCEF86).
twattila::rt_scene::Sliders rt_sliders;
// Skip the Game's Reflection Passes (on by default): under the rays' reflections the resolve's replacement (ssr00) reads
// neither the march's hits (t5) nor the scene's light mips (t6), and nothing else reads them or the hierarchical depth
// (tools/tw/wh1/reader_census_wh1.txt, ATN's 34 frames): those passes go with the march (test part 14). Decided at the depth's
// copy, the first of them, for the frame.
float rays_skip_reflection_passes_row = 1.f;
bool reflection_passes_skipped = false;
float path_reflection_occlusion = 1.f;  // Path-Traced Reflection Occlusion (ssr00's reflection_game_ao: 1 - this)
// The rays' AO or Path-Traced Ambient in place of the game's SSAO and GT-VBAO, never on top of them (ATN 2026-11-16; no
// row: a saved RayTracedAOAlone is ignored). The SSAO's one reader is the sun draws' t_ssao red (the census;
// rt_ambient_combine multiplies the rays' in): while ours stands in for it (twattila/ao_skip.hpp GameSsaoOut, every Total
// War add-on's rule), its four passes are left out and the collect's output, what the sun reads, cleared to open (test
// part 15).
// GT-VBAO this frame: its setting, not under the rays' AO or the paths' (as Attila's rt_ambient_alone; the game's SSAO is
// left out under them, GameSsaoOut).
bool bitmask_ao = false;
// GT-VBAO in the blur's place leaves the sweep's and the collect's outputs unread (the census: sweep -> A, collect A -> B,
// blur_x B -> A, blur_y A -> B, the sun reads B; ours writes all of A from the depth alone, blur_y all of B: test part 26):
// both left out while ours drew in the last frame (its first frame, or a dispatch that failed, keeps them for the game's blur).
bool bitmask_blur_drawn = false;
bool bitmask_blur_last_frame = false;
// Light Through Banners: the sails (as the rays, Attila's sails; part 10: SV_Position first) and the banners with their row.
constexpr std::array<twattila::screen_space_shadows::ThinShader, 4> THIN_SHADERS = {{
    {.hash = 0xE4B46D0E},
    {.hash = 0x52C2D565},
    {.hash = 0xDBCC30FD, .row = &rays_banner_light_row},
    {.hash = 0xE7F0D71A, .row = &rays_banner_light_row},
}};
constexpr std::array<uint32_t, 12> SHADOW_READER_SHADERS = {
    0x44B4A2F0, 0x5C9DF968, 0x0A239262, 0x58755B07,  // waterplane battle
    0x1A3FE75F, 0x7E0790C6, 0x94FF8BC4, 0xFA8ED5D5,  // waterplane campaign_high
    0x0FDF70BF, 0x39362879, 0x235DDA71, 0x391EA7FA,  // waterplane campaign_lake
};
// One occlusion a reflection (shaders/ssr00): the AO the sun draws read (twwarhammer2/sun_ambient.hpp) at the resolve's t45 /
// s5, under Ray-Traced Specular Occlusion or the rays' reflections (test/tw_warhammer_shaders part 30).
constexpr UINT SUN_AMBIENT_SLOT = 45;
constexpr UINT SUN_AMBIENT_SAMPLER_SLOT = 5;

renodx::mods::shader::CustomShaders custom_shaders;
renodx::utils::settings::Settings settings;

void BuildRuntimeData() {
  custom_shaders = {
      UpgradeRTVReplaceShader(0xD275C403),
      UpgradeRTVReplaceShader(0x10759AE3),
      UpgradeRTVReplaceShader(0xCF1B16D3),
      UpgradeRTVReplaceShader(0xF383AEEE),
      UpgradeRTVReplaceShader(0x3BD5AF1A),
      UpgradeRTVReplaceShader(0x2FF3C8C6),
      UpgradeRTVReplaceShader(0x7947F107),
      UpgradeRTVReplaceShader(0x985D7B00),
      UpgradeRTVReplaceShader(0xDDC1F125),
      UpgradeRTVReplaceShader(0x7759B956),  // t09 constant tone mapper with bloom
      UpgradeRTVReplaceShader(0x9C8E40E6),  // t10 constant tone mapper
      __ALL_CUSTOM_SHADERS,
  };
  // Ambient Occlusion: Visibility Bitmask in place of the AO's horizontal blur: the addon's own shader
  // (ao_bitmask_blur, twwarhammer2/line_sweep_ao.hpp) with the blur's bindings; the blur's replacement stays the game's
  // code (Game's costs what it did). The collect always runs: where no blur runs (Warhammer II at some settings), the
  // game's AO stays, never an unwritten one.
  custom_shaders[0xE3DA9A8D].on_draw = [](auto* cmd_list) {
    if (twattila::ao_skip::GameSsaoOut()) return false;
    if (!bitmask_ao) return true;
    bitmask_blur_drawn = tw::line_sweep_ao::DispatchInstead(cmd_list, __ao_bitmask_blur, &shader_injection, sizeof(shader_injection),
                                                            false, __ao_upsample_blur, shader_injection.ssao_resolution != 0.f);
    return !bitmask_blur_drawn;
  };
  // Ours in the game's AO's place: the sweep 0C83DB37 and blur 4C1918DA left out, the collect 38F6D9B6's output cleared to open in its place.
  // GT-VBAO: the sweep and the collect left out (bitmask_blur_last_frame).
  static constexpr auto bitmask_skips_game_ao = [] { return bitmask_ao && bitmask_blur_last_frame; };
  custom_shaders[0x0C83DB37].on_draw = [](auto*) { return !twattila::ao_skip::GameSsaoOut() && !bitmask_skips_game_ao(); };
  custom_shaders[0x4C1918DA].on_draw = [](auto*) { return !twattila::ao_skip::GameSsaoOut(); };
  custom_shaders[0x38F6D9B6].on_draw = [](auto* cmd_list) {
    if (bitmask_skips_game_ao()) return false;
    if (!twattila::ao_skip::GameSsaoOut()) return true;
    twattila::ao_skip::ClearOpen(cmd_list, true);
    return false;
  };

  // Reflections: the ray-traced ones in the resolve (ssr00, twattila/rt_scene.hpp, rt_reflection.hlsli); while they
  // replace the screen-space march, the march (raycast) and its blurs are left out.
  custom_shaders[0x6B80E35B].on_draw = [](auto* cmd_list) {
    twattila::rt_scene::BindReflections(cmd_list, true, true);
    if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) {
      twwarhammer2::sun_ambient::BindCompute(native, SUN_AMBIENT_SLOT, SUN_AMBIENT_SAMPLER_SLOT);
    }
    return true;
  };
  custom_shaders[0x6B80E35B].on_drawn = [](auto* cmd_list) {
    twattila::rt_scene::BindReflections(cmd_list, true, false);
    if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) {
      ID3D11ShaderResourceView* const no_view = nullptr;
      ID3D11SamplerState* const no_sampler = nullptr;
      native->CSSetShaderResources(SUN_AMBIENT_SLOT, 1, &no_view);
      native->CSSetSamplers(SUN_AMBIENT_SAMPLER_SLOT, 1, &no_sampler);
    }
  };
  for (const uint32_t hash : {0x021D7515u, 0x4EBDA7FAu, 0x537CAD4Bu}) {
    custom_shaders[hash].on_draw = twattila::rt_scene::OnReflectionMarch;
  }
  // Skip the Game's Reflection Passes: the hierarchical depth (copy F2CCEF86, gathers 7AA39EE9) and both mip chains
  // (preconvolve copy 4D96DAB5, downscale F9870DE2, blurs E7A82FC2 / 53E74A97); the frame's rays asked for at the copy.
  // Ray-Traced Water Reflections (Experimental, off; Warhammer III's water pass): the battle water 44B4A2F0 draws into the
  // G-buffer and the depth after the sun draws (ATN's traces: its targets 0-2 the sun draws' t5-t7, its depth written), so
  // the frame's rays left from the bed under it. The copy, the pass's first dispatch, reads that depth at t0: the rays
  // traced there leave from the water (its positions, and the guides again: RewriteSunGuides; test part 19).
  custom_shaders[0xF2CCEF86].on_draw = [](auto* cmd_list) {
    if (rt_sliders.water_reflections != 0.f && twattila::rt_scene::internal::active.load(std::memory_order_relaxed)) {
      if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depth;
        native->CSGetShaderResources(0, 1, depth.GetAddressOf());
        const twattila::rt_scene::internal::ComputeState kept(native);
        twattila::rt_scene::Reflections(native, depth.Get());
      }
    }
    reflection_passes_skipped = rays_skip_reflection_passes_row != 0.f && !twattila::rt_scene::OnReflectionMarch(cmd_list);
    return !reflection_passes_skipped;
  };
  for (const uint32_t hash : {0x7AA39EE9u, 0x4D96DAB5u, 0xF9870DE2u, 0xE7A82FC2u, 0x53E74A97u}) {
    custom_shaders[hash].on_draw = [](auto*) { return !reflection_passes_skipped; };
  }
  // Modded Auto Exposure (twwarhammer2/modded_auto_exposure.hpp): last frame's sum copied out of the luma statistics
  // before the game's clear 166E783A, then bound at our 96BCFCBB's t1 and unbound after it.
  custom_shaders[0x166E783A].on_draw = [](auto* cmd_list) {
    if (IsModdedAutoExposureEnabled()) {
      tw::modded_auto_exposure::OnClear(cmd_list);
    }
    return true;
  };
  // Ours or autoexposure00_meter_fix in its place only with a row on; off, the game's own bytes (R-642). No `.code`: mods::shader
  // builds no replacement of its own, so without a shader from LumaStatsPipeline the game's bytes run.
  static constexpr auto luma_stats_code = [] {
    return tw::modded_auto_exposure::LumaStatsCode(IsModdedAutoExposureEnabled(), auto_exposure_meter_fix > 0.50000787f,
                                                   __0x96BCFCBB, __autoexposure00_meter_fix);
  };
  custom_shaders[0x96BCFCBB].code = {};
  custom_shaders[0x96BCFCBB].on_replace = [](auto*) { return !luma_stats_code().empty(); };
  custom_shaders[0x96BCFCBB].get_replacement_pipeline = [](auto* cmd_list) {
    return tw::modded_auto_exposure::LumaStatsPipeline(cmd_list, luma_stats_code(), __autoexposure00_meter_fix);
  };
  custom_shaders[0x96BCFCBB].on_draw = [](auto* cmd_list) {
    // Ray Reconstruction's guides again from the first sun light draw's channels: the water is drawn into them after it. This meter
    // runs once a frame, behind the last such draw (33 of 33 traces with a sun light draw), whichever of its two rows is on.
    // [NV: DLSS-RR Integration Guide 310.9.16 3.4.1: depth, motion and the surface's guides from one surface]
    if (auto* native = twattila::rt_scene::internal::NativeContext(cmd_list); native != nullptr) {
      twattila::anti_aliasing::RewriteReconstructionGuides(native);
    }
    if (IsModdedAutoExposureEnabled()) {
      tw::modded_auto_exposure::BindLastSum(cmd_list, true);
    }
    return true;
  };
  custom_shaders[0x96BCFCBB].on_drawn = [](auto* cmd_list) {
    if (IsModdedAutoExposureEnabled()) {
      tw::modded_auto_exposure::BindLastSum(cmd_list, false);
    }
  };
  // The point lights' shaders: ours only while the rays are bound (RaysShader above).
  PointLightRays::Take(&custom_shaders);
  LinearPointLightRays::Take(&custom_shaders);
  SkinPointLightRays::Take(&custom_shaders);
  LinearSkinPointLightRays::Take(&custom_shaders);
  SpotLightRays::Take(&custom_shaders);
  GoboSpotLightRays::Take(&custom_shaders);
  SkinSpotLightRays::Take(&custom_shaders);
  SkinGoboSpotLightRays::Take(&custom_shaders);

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
        .tooltip = "SDR: the game's SDR tone mapper.\n"
                   "HDR (PsychoV30): the HDR pipeline with PsychoV30.\n"
                   "HDR (PsychoV31): the HDR pipeline with PsychoV31, more grading sliders.\n"
                   "HDR (PsychoV35): the HDR pipeline with Musa's PsychoV35 and Hue Clip Emulation (default).",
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
    //   new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "My settings for 2500nits peak",
    //     .section = "Presets",
    //     .group = "preset-line-1",
    //     .tooltip = "Settings, I would use with a 2500nits screen.",
    //     .on_change = []() {
    //       ApplyHDRPreset(
    //           1.0f,  // exposure
    //           1.0f,  // highlights
    //           1.0f,  // shadows
    //           1.0f,  // contrast
    //           1.0f,  // purity_scale
    //           1.0f,  // cone_response_exponent
    //           1.0f,  // bloom
    //           1.0f,  // godrays
    //           0.0f,  // vignette
    //           0.5f,  // distortion
    //           0.0f,  // filmgrain
    //           0.4f,  // some_indicators
    //           1.0f,  // auto_exposure_highlight_protection
    //           0.4f,  // auto_exposure_highlight_headroom_stops
    //           6.0f,  // vfx_fire_brightness
    //           6.0f,  // vfx_blood_splash_brightness
    //           0.7f,  // vfx_fog_brightness
    //           1.5f,  // vfxsnow
    //           1.5f,  // vfxrain
    //           2.0f   // hue_shift
    //       );
    //     },
    // },
    //     new renodx::utils::settings::Setting{
    //     .value_type = renodx::utils::settings::SettingValueType::BUTTON,
    //     .label = "My settings for 1000nits peak",
    //     .section = "Presets",
    //     .group = "preset-line-1",
    //     .tooltip = "Settings, I would use with a 2500nits screen.",
    //     .on_change = []() {
    //       ApplyHDRPreset(
    //           1.0f,  // exposure
    //           1.0f,  // highlights
    //           1.0f,  // shadows
    //           1.0f,  // contrast
    //           1.0f,  // purity_scale
    //           1.0f,  // cone_response_exponent
    //           1.0f,  // bloom
    //           1.0f,  // godrays
    //           0.0f,  // vignette
    //           0.5f,  // distortion
    //           0.0f,  // filmgrain
    //           0.4f,  // some_indicators
    //           1.0f,  // auto_exposure_highlight_protection
    //           0.4f,  // auto_exposure_highlight_headroom_stops
    //           2.5f,  // vfx_fire_brightness
    //           3.0f,  // vfx_blood_splash_brightness
    //           0.7f,  // vfx_fog_brightness
    //           1.3f,  // vfxsnow
    //           1.3f,  // vfxrain
    //           2.0f   // hue_shift
    //       );
    //     },
    // },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Recommended",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "HDR (PsychoV35) and Video AutoHDR 0.20, the rest at its default.\n"
                   "Peak, Paper White, UI brightness, Settings Mode and output settings are kept.",
        .on_change = []() { ApplyRecommendedPreset(); },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Reset",
        .section = "Presets",
        .group = "preset-line-1",
        .tooltip = "Resets all image tuning and VFX sliders to their default HDR values.\n"
                   "Peak, Paper White, UI brightness, Settings Mode and output settings are kept.",
        .on_change = []() {
          ApplyResetPreset();
        },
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
        .tooltip = "Hue shift of bright highlights, like SDR: fire and explosions turn orange/yellow instead of pink/red.\n0 = none, 1 = PsychoV30 default (like my old addons), 2 = full.",
        .min = 0.00f,
        .max = 2.00f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
        .is_visible = IsPsychoV30Mode,
    },

    ///EXTRA-----////

    // new renodx::utils::settings::Setting{
    //     .key = "bloom",
    //     .binding = &shader_injection.bloom,
    //     .default_value = 1.f,
    //     .label = "Bloom",
    //     .section = "Extra",
    //     .tooltip = "Bloom multiplier.",
    //     .min = 0.f,
    //     .max = 1000.f,
    //     .format = "%.2f",
    //     .is_enabled = IsHDRMode,
    //     .is_visible = IsAdvancedSettings,
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "godrays",
    //     .binding = &shader_injection.godrays,
    //     .default_value = 1.f,
    //     .label = "Godrays",
    //     .section = "Extra",
    //     .tooltip = "Multiplier on godrays.  Needs in-game Sun Rays setting on.",
    //     .min = 0.f,
    //     .max = 2.f,
    //     .format = "%.2f",
    //     .is_enabled = IsHDRMode,  
    //     .is_visible = IsAdvancedSettings,
    // },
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
        .label = "Lens Flare",
        .section = "Extra",
        .tooltip = "Sun lens flares. 0 = off.",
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
        .max = 1.f,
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
    // Attila's row (Experimental): the game's markers are x 30 (units, buildings), x 12 (fire arcs) or x 20 (deployment
    // zones) in HDR; shaders/markersbattle00-02, test/tw_warhammer_shaders part 17.
    new renodx::utils::settings::Setting{
        .key = "some_indicators",
        .binding = &shader_injection.some_indicators,
        .default_value = 1.f,
        .label = "Unit/Building Indicator Brightness (Experimental)",
        .section = "Extra",
        .tooltip = "How bright unit and building markers, fire arcs and deployment zones are in HDR. 1 = the game's.",
        .min = 0.f,
        .max = 2.f,
        .format = "%.2f",
        .is_enabled = IsHDRMode,
    },
    new renodx::utils::settings::Setting{
        .key = "VfxParticleSmoothing",
        .binding = &twwarhammer2::particle_smoothing::row,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Smooth Half-Size Particles (Experimental)",
        .section = "Extra",
        .tooltip = "Smoke, fire and dust the game draws at half size flicker less.\n"
                   "Small cost.",
        .labels = {"Off", "On"},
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
        .label = "Fog & Sky Smoothing",
        .section = "Extra",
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
        .section = "Extra",
        .tooltip = "Smooths the sky's banding and adds fine dither.\n"
                   "Higher: removes wider bands, softens sky details more.",
        .labels = {"Off", "Low", "Medium", "High"},
    },
    // new renodx::utils::settings::Setting{
    //     .key = "filmgrain",
    //     .binding = &shader_injection.filmgrain,
    //     .default_value = 1.f,
    //     .label = "Filmgrain",
    //     .section = "Extra",
    //     .tooltip = "Multiplier on filmgrain. Needs in-game setting on.",
    //     .min = 0.f,
    //     .max = 2.f,
    //     .format = "%.2f",
    //     .is_enabled = IsHDRMode,
    //     .is_visible = IsAdvancedSettings,
    // },
    // new renodx::utils::settings::Setting{
    //     .key = "some_indicators",
    //     .binding = &shader_injection.someindicators,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 0.4f,
    //     .label = "Brightness of some Unit/Building Indicator ",
    //     .section = "Extra",
    //     .tooltip = "Brightness of selected highlight indicators, particularly useful at night.",
    //     .min = 0.0f,
    //     .max = 1.0f,
    //     .format = "%.1f",
    //     .is_visible = IsAdvancedSettings,
    // },
    


    // Auto Exposure //////////////////////////////////////////////////////////////////////////////////////
    // Attila's rows (Experimental, off): the metered maximum capped at last frame's average (shaders/autoexposure00, twwarhammer2/modded_auto_exposure.hpp;
    // test/tw_warhammer_shaders part 25).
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
        .default_value = 4.0f,
        .label = "Modded Auto Exposure: Sensitivity",
        .section = "Extra (Experimental)",
        .tooltip = "Maximum metered highlight above the frame average, in stops. Lower values protect exposure more strongly. Higher values are closer to stock.",
        .min = 1.0f,
        .max = 8.0f,
        .format = "%.0f",
        .is_enabled = IsModdedAutoExposureEnabled,
    },
    // Exposure Meter Fix (on by default, ATN's rule for the four games that have it): compute_luma_stats with a barrier after
    // its groupshared set (autoexposure00_meter_fix), so the metered sum is the true one, the same every run; off: the
    // game's own bytes (R-642).
    new renodx::utils::settings::Setting{
        .key = "auto_exposure_meter_fix",
        .binding = &auto_exposure_meter_fix,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Exposure Meter Fix",
        .section = "Extra",
        .tooltip = "Fixes the game's light meter on NVIDIA GPUs: the same view gets the same exposure every time.",
        .labels = {"Off", "On"},
    },
    // VFX //////////////////////////////////////////////////////////////////////////////////////
    // new renodx::utils::settings::Setting{
    //     .key = "vfx_fire_brightness",
    //     .binding = &shader_injection.vfxfirebrightness,
    //     .value_type = renodx::utils::settings::SettingValueType::FLOAT,
    //     .default_value = 1.0f,
    //     .label = "VFX Brightness: fire/smoke/unit's dust",
    //     .section = "VFX (Requires Shadow at least on medium)",
    //     .tooltip = "Fire, embers, sparks, smoke, and .... Recommmendation is max 10 with modded auto exposure.",
    //     .min = 1.0f,
    //     .max = 30.0f,
    //     .format = "%.0f",
    //     .is_visible = IsAdvancedSettings,
    // },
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


// Graphics (Experimental): engine values x the sliders (their tweaks are filled in ConfigureAddon).
tw::engine_tweaks::Option unit_detail[5];  // very small, small, medium, large, very large units
tw::engine_tweaks::Option dead_units;  // twwarhammer2/dead_units.hpp
tw::engine_tweaks::Option unit_animation;
tw::engine_tweaks::Option unit_variety;
tw::engine_tweaks::Option footstep_effects;
tw::engine_tweaks::Option tree_detail;
tw::engine_tweaks::Option bush_detail;
tw::engine_tweaks::Option terrain_detail;
tw::engine_tweaks::Option terrain_draw;
tw::engine_tweaks::Option campaign_detail;
tw::engine_tweaks::Option campaign_draw;
tw::engine_tweaks::Option shadow_distance;
tw::engine_tweaks::Option small_shadows;
tw::engine_tweaks::Option unit_shadows;
// Shadow Map Size: the game's shadowmap_extreme_quality (8192 at the highest Shadows setting).
tw::engine_tweaks::Option shadow_map = {.scale = 0.f};
// Two Shadow Cascades Under Rays (Experimental): the highest Shadows setting's cascades as the lowest's (shadow_cascades.hpp).
float shadow_cascades_row = 0.f;
// Whether the rays shadowed the sun (rt_scene::RaysShadowTheSun): this session's answer, until there is one the last
// session's. Where they can't run (no helper, no ray tracing, the game's MSAA), these cascades would be all the sun
// shadows there are.
bool rays_shadow_the_sun = false;
twwarhammer2::shadow_cascades::Options shadow_cascades;
// Every engine option above, then the tests' (Graphics 2 of 2: more_tests.h, twattila/engine_tests.hpp).
std::vector<tw::engine_tweaks::Option*> graphics_options;
std::vector<twattila::engine_tests::EngineTest> engine_tests;
std::atomic<bool> at_start_done = false;
std::atomic<bool> at_start_stop = false;
HMODULE addon_module_handle = nullptr;
twattila::feature_settings::SssSliders sss_sliders;
twattila::feature_settings::AaSliders aa_sliders;
// Texture LOD Bias on All Textures (Graphics 1 of 2, Experimental): the trilinear samplers too
// (texture_lod_bias.hpp SetWrappingTrilinear).
float lod_bias_trilinear_row = 0.f;
// The shadow pass's casters in the rays' scene (SCENE_SHADERS' cascade_keep entries): Shadow Casters Out of View
// (Experimental, off: no game run has shown them yet).
float rays_units_out_of_view_row = 0.f;
// The scene's families drawn in no trace (level B: SCENE_SHADERS' held_row): Rarer Objects in the Rays. On: the rays always
// replace the shadow maps, so without it these objects have no sun shadow at all.
float rays_untraced_casters_row = 1.f;

void SyncEarlyLoad() { twattila::engine_tests::SyncEarlyLoad(addon_module_handle, engine_tests); }
renodx::utils::settings::Setting* graphics_status = nullptr;
bool graphics_found = false;
// The graphics watch's values (4 hardware breakpoints).
constexpr std::array<std::string_view, 4> WATCHED_VALUES = {"tree_lod_scaler", "scrub_lod_distance_default", "campaign_culling_ratio", "terrain_visible_tiles"};

// The pixel trace's position, % of the screen's width and height.
std::array<float, 2> traced_pixel = {50.f, 50.f};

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

// The shadow map size and cascades, before the game builds its shadows; Ray-Traced Shadows Only as OnPresent's. No rays in
// the game's DirectX 12 mode: its own cascades.
void OnInitDevice(reshade::api::device* device) {
  const bool sun_shadows = device->get_api() == reshade::api::device_api::d3d11
                           && twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength).sun_shadows;
  twwarhammer2::shadow_cascades::Set(&shadow_cascades,
                                     shadow_cascades_row != 0.f && rays_shadow_the_sun && sun_shadows && rays_skip_cascades_row != 0.f,
                                     1.f);
  // The at-start tests are their thread's until it is done (one writer at a time): the others alone, found again by OnPresent.
  auto options = graphics_options;
  bool found = graphics_found;
  if (!at_start_done.load()) {
    std::erase_if(options, [](const tw::engine_tweaks::Option* option) {
      return std::ranges::any_of(engine_tests, [option](const auto& test) { return test.at_start && &test.option == option; });
    });
  }
  tw::engine_tweaks::Update(nullptr, options, nullptr, &found, graphics_status);
}

// DLAA / DLSS object motion (twattila/anti_aliasing.hpp, as Attila's): the game's shaders whose things move on
// their own and their motion versions (tools\tw\attila_motion\port_motion.py, GPU-checked by test_motion.py).
using twattila::anti_aliasing::MotionKind;
constexpr std::array<twattila::anti_aliasing::MotionShader, 37> MOTION_SHADERS = {{
    {.hash = 0x0EA8B7F1, .motion_shader = __motion_unit_weighted_0ea8, .kind = MotionKind::UNIT},
    {.hash = 0x1857BB54, .motion_shader = __motion_ocean_shallow_ocean2_1857, .kind = MotionKind::HISTORY, .history_textures = 0b101},
    {.hash = 0x1A7891F6, .motion_shader = __motion_tree_campaignvegetation_1a78},
    {.hash = 0x1CEFE3BB, .motion_shader = __motion_rigid_rope_1cef, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rope_1cef},
    {.hash = 0x1CF62070, .motion_shader = __motion_grass_grass_1cf6},
    {.hash = 0x20A9E5FD, .motion_shader = __motion_unit_weighted_20a9, .kind = MotionKind::UNIT},
    {.hash = 0x2335CB90, .motion_shader = __motion_unit_weighted4_wind_alpha_xml_2335, .kind = MotionKind::UNIT},
    {.hash = 0x29F7B3D7, .motion_shader = __motion_branch_branch_v3_29f7},
    {.hash = 0x2F6FFDA0, .motion_shader = __motion_unit_weighted_2f6f, .kind = MotionKind::UNIT},
    {.hash = 0x306EDC60, .motion_shader = __motion_unit_weighted_306e, .kind = MotionKind::UNIT},
    {.hash = 0x308BB4D5, .motion_shader = __motion_leaf_leaf_v3_308b},
    {.hash = 0x327CC0DB, .motion_shader = __motion_branch_branch_v3_327c},
    {.hash = 0x3F139F3D, .motion_shader = __motion_unit_weighted_3f13, .kind = MotionKind::UNIT},
    {.hash = 0x3FC5424C, .motion_shader = __motion_unit_weighted_3fc5, .kind = MotionKind::UNIT},
    {.hash = 0x4CB13100, .motion_shader = __motion_sail_sailsymbol_4cb1, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sailsymbol_4cb1},
    {.hash = 0x51EDFD6E, .motion_shader = __motion_rigid_rigidstandard_51ed, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidstandard_51ed},
    {.hash = 0x52C2D565, .motion_shader = __motion_sail_sail_52c2, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sail_52c2},
    {.hash = 0x77A5A3E5, .motion_shader = __motion_ocean_deep_ocean2_77a5, .kind = MotionKind::HISTORY, .history_textures = 0b1},
    {.hash = 0x7BD6E8CB, .motion_shader = __motion_rope_rope_7bd6, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_rope_rope_7bd6},
    {.hash = 0x84797031, .motion_shader = __motion_tree_campaignvegetation_8479},
    {.hash = 0x851C6D2A, .motion_shader = __motion_grass_grass_851c},
    {.hash = 0x86460214, .motion_shader = __motion_unit_weighted2_emissive_wind_8646, .kind = MotionKind::UNIT},
    {.hash = 0x875BB987, .motion_shader = __motion_rigid_rigid_default_875b, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigid_default_875b},
    {.hash = 0x8CC6A6C1, .motion_shader = __motion_ocean_coast_ocean2_8cc6, .kind = MotionKind::HISTORY, .history_textures = 0b10101},
    {.hash = 0xA8612F21, .motion_shader = __motion_sail_sailsymbol_a861, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sailsymbol_a861},
    {.hash = 0xC1334DA8, .motion_shader = __motion_unit_weightedwithburn_c133, .kind = MotionKind::UNIT},
    {.hash = 0xC1E79772, .motion_shader = __motion_rigid_rigidtextureblendwind_c1e7, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidtextureblendwind_c1e7},
    {.hash = 0xD1A96B76, .motion_shader = __motion_vertexpush_d1a9},
    {.hash = 0xD26C7B7A, .motion_shader = __motion_branch_branch_v3_d26c},
    {.hash = 0xD2CBAF72, .motion_shader = __motion_oldocean_ocean_d2cb},
    {.hash = 0xDA2B125C, .motion_shader = __motion_unit_weightedwithburn_da2b, .kind = MotionKind::UNIT},
    {.hash = 0xDBCC30FD, .motion_shader = __motion_rigid_rigidtextureblend_dbcc, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidtextureblend_dbcc},
    {.hash = 0xE4B46D0E, .motion_shader = __motion_sail_sail_e4b4, .kind = MotionKind::DEFORMED, .record_shader = __motion_capture_sail_sail_e4b4},
    {.hash = 0xE7F0D71A, .motion_shader = __motion_unit_banner_e7f0, .kind = MotionKind::UNIT},  // the units' floating banners
    {.hash = 0xEDAC68AD, .motion_shader = __motion_leaf_leaf_v3_edac},
    {.hash = 0xF336AA76, .motion_shader = __motion_leaf_leaf_v3_f336},
    {.hash = 0xF6DBA4F4, .motion_shader = __motion_rigid_rigidambientmapfiremesh_f6db, .kind = MotionKind::RIGID, .record_shader = __motion_record_rigid_rigidambientmapfiremesh_f6db},
}};

// Light Bounce (twattila/light_bounce.hpp): directionallight.hlsl's sun light draws, their camera at b2 (the reflection's at b1),
// the G-buffer's channels 1-4 from their first slot.
// Ray tracing's scene (twattila/rt_scene.hpp; tools\tw\rt_port.py): the main view's terrain, rigid objects, tree
// branches and leaves and units, and their capture versions (world positions; leaves also UVs).
// The floating unit banners (rigidtextureblend, 2 bones, E7F0D71A) stay out: the game gives them no shadow (no atlas draw in
// any of ATN's 2026-11-14 traces). So does the campaign's far terrain (rigidterrain geometry_41_global, CDCF1ADD): no atlas
// draw either, and no trace shows where it lies against the near terrain.
// The sprite soldiers' G-buffer pixel shader (imposter ps40_main_gbuffer): their scene draws (SCENE_SHADERS' imposter rows).
constexpr std::array<twattila::rt_scene::PixelMask, 1> IMPOSTER_MASKS = {{{.pixel_shader = 0x6D01619A}}};
constexpr std::array<twattila::rt_scene::SceneShader, 51> SCENE_SHADERS = {{
    {.hash = 0x10401C91, .capture_shader = __rt_capture_terrain_geom_new, .terrain = true},
    {.hash = 0x06AB0766, .capture_shader = __rt_capture_terrain_geom_new_sm41, .terrain = true},
    {.hash = 0x5696080B, .capture_shader = __rt_capture_terrain_custom, .terrain = true},
    {.hash = 0x2A7775B0, .capture_shader = __rt_capture_terrain_custom_material, .terrain = true},
    {.hash = 0x7858BE0F, .capture_shader = __rt_capture_terrain_custom_sm41, .terrain = true},
    {.hash = 0xBDCF1803, .capture_shader = __rt_capture_terrain_custom_material_sm41, .terrain = true},
    {.hash = 0x51EDFD6E, .capture_shader = __rt_capture_rigid_standard, .rows_shader = __motion_record_rigid_rigidstandard_51ed, .cut_out_shader = __rt_capture_rigid_standard_cut_out, .clip_cut_outs = true,
     .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0xF6DBA4F4, .capture_shader = __rt_capture_rigid_standard_sm41, .rows_shader = __motion_record_rigid_rigidambientmapfiremesh_f6db},
    // Rigid objects with the game's Tessellation on (vs40_displacement E168387B, HS F04A8DF4, DS 7C266A97: 3-control-point patches; in no
    // trace, level B): F6DBA4F4's placement and world position (the same instructions and input signature), the patches without the
    // domain shader's displacement, which fades out 5 to 20 m from the camera; Rarer Objects in the Rays.
    // WARP against the game's bytes: test/tw_rays_captures (T).
    {.hash = 0xE168387B, .capture_shader = __rt_capture_rigid_standard_sm41, .rows_shader = __motion_record_rigid_rigidambientmapfiremesh_f6db,
     .patch_triangles = true, .held_row = &rays_untraced_casters_row},
    {.hash = 0x875BB987, .capture_shader = __rt_capture_rigid_default, .cut_out_shader = __rt_capture_rigid_default_cut_out, .clip_cut_outs = true,
     .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0xD1A96B76, .capture_shader = __rt_capture_rigid_vertexpush},
    {.hash = 0xDBCC30FD, .capture_shader = __rt_capture_rigid_blend, .rows_shader = __motion_record_rigid_rigidtextureblend_dbcc, .thin_row = &rays_banner_light_row},
    {.hash = 0xC1E79772, .capture_shader = __rt_capture_rigid_blend_wind, .rows_shader = __motion_record_rigid_rigidtextureblendwind_c1e7},
    {.hash = 0x29F7B3D7, .capture_shader = __rt_capture_branch},
    {.hash = 0xD26C7B7A, .capture_shader = __rt_capture_branch_sm40},
    {.hash = 0x327CC0DB, .capture_shader = __rt_capture_branch_sm41},
    {.hash = 0xF336AA76, .capture_shader = __rt_capture_leaf, .foliage = true},
    {.hash = 0x308BB4D5, .capture_shader = __rt_capture_leaf_sm40, .foliage = true},
    {.hash = 0xEDAC68AD, .capture_shader = __rt_capture_leaf_sm41, .foliage = true},
    {.hash = 0x20A9E5FD, .capture_shader = __rt_capture_unit, .cut_out_shader = __rt_capture_unit_cut_out, .clip_cut_outs = true, .dynamic = true, .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0x3FC5424C, .capture_shader = __rt_capture_unit_4_bones, .cut_out_shader = __rt_capture_unit_4_bones_cut_out, .clip_cut_outs = true, .dynamic = true, .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0x0EA8B7F1, .capture_shader = __rt_capture_unit_sm41, .dynamic = true},
    {.hash = 0x2F6FFDA0, .capture_shader = __rt_capture_unit_4_bones_sm41, .dynamic = true},
    {.hash = 0x3F139F3D, .capture_shader = __rt_capture_unit_4_bones_dismember, .cut_out_shader = __rt_capture_unit_4_bones_dismember_cut_out, .clip_cut_outs = true, .dynamic = true, .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0x306EDC60, .capture_shader = __rt_capture_unit_4_bones_dismember_sm41, .dynamic = true},
    {.hash = 0xC1334DA8, .capture_shader = __rt_capture_unit_dismember, .cut_out_shader = __rt_capture_unit_dismember_cut_out, .clip_cut_outs = true, .dynamic = true, .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0xDA2B125C, .capture_shader = __rt_capture_unit_dismember_sm41, .dynamic = true},
    {.hash = 0x86460214, .capture_shader = __rt_capture_unit_emissive_wind, .cut_out_shader = __rt_capture_unit_emissive_wind_cut_out, .clip_cut_outs = true, .dynamic = true, .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0x2335CB90, .capture_shader = __rt_capture_unit_4_bones_wind, .cut_out_shader = __rt_capture_unit_4_bones_wind_cut_out, .clip_cut_outs = true, .dynamic = true, .uv_semantic = "TEXCOORD", .uv_semantic_index = 1},
    {.hash = 0x1CF62070, .capture_shader = __rt_capture_grass_1cf6, .dynamic = true, .foliage = true, .grass = true},
    {.hash = 0x851C6D2A, .capture_shader = __rt_capture_grass_851c, .dynamic = true, .foliage = true, .grass = true},
    // The campaign's plants and forests (rigidcampaignvegetation vs40_main; ATN's trace 13: 116 draws), placed, standing and
    // still as Attila's, cut out by their diffuse map's alpha (73C9A8D6 t1). Its sm_4_1 twin 1A7891F6 (the MSAA G-buffer's,
    // F2BEEA62: the diffuse map at t1 too; in no trace) is the same code, signatures and constants (fxc -dumpbin).
    {.hash = 0x84797031, .capture_shader = __rt_capture_campaign_vegetation, .rows_shader = __rt_rows_campaign_vegetation, .foliage = true, .still = true, .mask_slot = 1},
    {.hash = 0x1A7891F6, .capture_shader = __rt_capture_campaign_vegetation, .rows_shader = __rt_rows_campaign_vegetation, .foliage = true, .still = true, .mask_slot = 1},
    // The campaign's trees (rigidcampaigntrees vs40_main; in none of ATN's traces) and the props' liquid
    // (rigid_character_prop_liquid vs40_main; in none): placed by their instance rows (POSITION1-3, rt_rows_campaign_trees / prop_liquid),
    // their world the game's TEXCOORD0 (test part 21). The trees' G-buffer PS D61D20DE clips nothing: solid. Their shadow VS
    // (3888C71F; the liquid's is 0E0E36F6, held) is not: trees out of view cast no rays' shadow.
    {.hash = 0xA8BB2DB2, .capture_shader = __rt_capture_campaign_trees, .rows_shader = __rt_rows_campaign_trees},
    {.hash = 0x766D159E, .capture_shader = __rt_capture_prop_liquid, .rows_shader = __rt_rows_prop_liquid},
    // Far trees' cards (rigidtreebillboard vs40_main; ATN's battles: 18-20 draws a frame), turned to the sun (Far Tree Shadows),
    // cut out by their tree map's alpha (C5875F67 t3). Its sm_5_0 and sm_4_1 twins B9C6AA36 (the MSAA G-buffer's, E6F4B7E7 /
    // 5314925A) and C2A5FA81 (the debug views') are the same code, signatures and constants, their tree map at t3 too; in no
    // trace.
    {.hash = 0xCA6BCF19, .capture_shader = __rt_capture_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 3},
    {.hash = 0xB9C6AA36, .capture_shader = __rt_capture_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 3},
    {.hash = 0xC2A5FA81, .capture_shader = __rt_capture_far_tree, .dynamic = true, .foliage = true, .sun_facing = true, .far_tree = true, .mask_slot = 3},
    // Cloth (in none of ATN's traces: level B), captured every frame as Attila's and Rome II's (the CPU moves them): sails
    // (sail vs40_main E4B46D0E; its sm_4_1 twin 52C2D565 the same code and signatures) thin, their world the world_matrix (cb1)
    // x the vertex; ropes solid as Rome II's 4F90C2B5: rope vs40_main 7BD6E8CB (a ribbon turned to the camera, make_wind_motion_vs.py
    // :world) and the instanced vs40_main_rigid 1CEFE3BB (turned in the camera's view space: rt_capture_rope_rigid). The sail
    // symbols (sailsymbol 4CB13100 / A8612F21, depth 186E462C) lie on their sail (its world_matrix and inputs): left out as
    // Attila, Rome II and Pharaoh leave theirs. Test part 23.
    {.hash = 0xE4B46D0E, .capture_shader = __rt_capture_sail, .dynamic = true, .thin = true},
    {.hash = 0x52C2D565, .capture_shader = __rt_capture_sail, .dynamic = true, .thin = true},
    {.hash = 0x7BD6E8CB, .capture_shader = __rt_capture_rope, .dynamic = true},
    {.hash = 0x1CEFE3BB, .capture_shader = __rt_capture_rope_rigid, .dynamic = true},
    // The shadow pass's casters into the atlas, what is out of the main view (Shadow Casters Out of View): fx__rigidcommon
    // vs40_shadow, fx__weighted vs40_shadow and its 4 bones, Warhammer II's E2C36310, 2EE37868, 2A54DBEE (the same code and
    // signatures), so Pharaoh's rt_outside_view as there. Every frame as drawn.
    {.hash = 0x0E0E36F6, .dynamic = true, .cascade_keep = __rt_outside_view_world},
    // The campaign trees' shadow VS (rigidcampaigntrees vs40_shadow; in no trace): COLOR0 before its world (TEXCOORD0), so
    // the shared GS's RT_COLOR_WORLD variant (test part 22).
    {.hash = 0x3888C71F, .dynamic = true, .cascade_keep = __rt_outside_view_colour_world},
    {.hash = 0x2E5BBBA1, .dynamic = true, .cascade_keep = __rt_outside_view_unit},
    {.hash = 0x63BA47F1, .dynamic = true, .cascade_keep = __rt_outside_view_unit},
    // The cloth's shadow pass (in no trace): sail vs40_depth F91E642E and rope vs40_depth CF629296 write the world at TEXCOORD0
    // (RT_WORLD); the rigid rope's vs40_depth_rigid 52D806A0 writes its centre line there, so its capture version runs in its
    // place (the ribbon as the shadow camera sees it, SceneShader::cascade_world). Test part 23.
    {.hash = 0xF91E642E, .dynamic = true, .thin = true, .cascade_keep = __rt_outside_view_world},
    {.hash = 0xCF629296, .dynamic = true, .cascade_keep = __rt_outside_view_world},
    {.hash = 0x52D806A0, .capture_shader = __rt_capture_rope_rigid, .dynamic = true, .cascade_keep = __rt_outside_view_world, .cascade_world = true},
    // The sprite soldiers (imposter vs40_main_gs: points its gs_main turns into cards; in no trace, level B): streamed out through
    // twattila/rt_capture_imposter_gs in place of gs_main (SceneShader::capture_geometry_shader), the card turned to the sun; only
    // the G-buffer draw (ps40_main_gbuffer 6D01619A: its t0's alpha the cut-out, from 0.376), as Sprite Soldier Shadows
    // (on by default). WARP against the game's bytes: test/tw_rays_captures (381E079E + 12D3A4BC, 883D12E7 + D6954DFC).
    {.hash = 0x381E079E, .dynamic = true, .foliage = true, .sun_facing = true, .capture_geometry_shader = __rt_capture_imposter_gs, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT, .pixel_masks = IMPOSTER_MASKS},
    {.hash = 0x883D12E7, .dynamic = true, .foliage = true, .sun_facing = true, .capture_geometry_shader = __rt_capture_imposter_gs, .mask_limit = &twattila::rt_scene::SPRITE_SOLDIER_LIMIT, .pixel_masks = IMPOSTER_MASKS},
}};

// The 3D sprites (unit markers, routing flags): they test against the scene's depth after the upscaler, stretched for them
// below 100% (Attila's FULL_DEPTH_SHADERS): sprite.hlsl vertex_3d, vertex_3d_gamma, routing_flag_vertex_3d_gamma,
// sprite_depth_out_gamma_correct.
constexpr std::array<uint32_t, 4> FULL_DEPTH_SHADERS = {0xFA658C01, 0x6FF808D1, 0xB68904FA, 0x814F1360};

// The game's passes that read render-size textures at the display's size (texture slots), below 100%.
// The overlays' readers, as Attila's (twattila/addon.cpp RENDER_SCALE_READS): the overlays are drawn by the main camera into
// display-sized targets, so below 100% into their render share; the ocean reads them at the uv its vertex shader projects,
// the sun (slm) and the campaign's planes through g_overlay_view_projection: no camera chain view_share finds. Their share
// only while the overlay is display-sized or a halving (else as at 100%). Census: tools/tw/round_notes/bugs_1117/bug4_census.py.
constexpr std::array<twattila::view_share::RegionRead, 35> RENDER_SCALE_READS = {{
    // The water refraction, a half-size pass drawn whole (its readers: view_share::REFRACTION_TEXTURES): bent reads end at its
    // edge as at 100%, not in the part the render scale leaves undrawn.
    {.shader_hash = 0xAF922A59, .slots = 0b11, .whole = true},  // 3 channels
    {.shader_hash = 0xE97DC3A0, .slots = 0b1, .whole = true},  // 4 channels
    {.shader_hash = 0x404B4343, .slots = 0b11},  // shadow depth analysis
    // environment_specular_light ps40_copy: the SSR resolve's output (display-size, the view in its share) added to the scene
    // at the render viewport (ATN's DLSS Performance / Ultra Performance traces, 2026-11-14 03:30).
    {.shader_hash = 0x69A57B14, .slots = 0b1},
    // ocean: the colour overlays.
    {.shader_hash = 0x3815AFD4, .slots = 0b110000000},  // ocean ps40_main_high
    {.shader_hash = 0x3C063692, .slots = 0b1100000},  // ocean ps40_main_low (pcf)
    {.shader_hash = 0x5D9D01CA, .slots = 0b1100000000},  // ocean ps40_main_high (pcf)
    {.shader_hash = 0x8C4B1744, .slots = 0b1100000000},  // ocean ps40_main_high (gather_5_0)
    {.shader_hash = 0x982BEDFA, .slots = 0b1100000000},  // ocean ps40_main_high (software)
    {.shader_hash = 0xA8DC0EF6, .slots = 0b1100000},  // ocean ps40_main_low (gather_4_1)
    {.shader_hash = 0xF650C2BA, .slots = 0b1100000},  // ocean ps40_main_low (gather_5_0)
    {.shader_hash = 0xFC8D178A, .slots = 0b1100000000},  // ocean ps40_main_high (gather_4_1)
    // directionallight slm: the overlay.
    {.shader_hash = 0x230F2241, .slots = 0b10000000000},  // directionallight ps40_slm_highdef (software)
    {.shader_hash = 0x27AF3D62, .slots = 0b10000000000},  // directionallight ps40_slm_highdef (gather_4_1)
    {.shader_hash = 0x2B3F8DC8, .slots = 0b1000000000},  // directionallight ps40_slm_highdef
    {.shader_hash = 0x41365626, .slots = 0b10000000000},  // directionallight ps41_slm_edges_ms (gather_5_0)
    {.shader_hash = 0x42114392, .slots = 0b10000000000},  // directionallight ps41_slm_interior_ms (software)
    {.shader_hash = 0x7BC58986, .slots = 0b10000000000},  // directionallight ps41_slm_edges_ms (gather_4_1)
    {.shader_hash = 0x8A72EA4D, .slots = 0b10000000000},  // directionallight ps41_slm_interior_ms (gather_4_1)
    {.shader_hash = 0xA8D2616A, .slots = 0b10000000000},  // directionallight ps41_slm_edges_ms (pcf)
    {.shader_hash = 0xC601C862, .slots = 0b10000000000},  // directionallight ps40_slm_highdef (pcf)
    {.shader_hash = 0xC65915B6, .slots = 0b1000000000},  // directionallight ps41_slm_interior_ms
    {.shader_hash = 0xCF0C5118, .slots = 0b10000000000},  // directionallight ps40_slm_highdef (gather_5_0)
    {.shader_hash = 0xD0F4F425, .slots = 0b10000000000},  // directionallight ps41_slm_interior_ms (pcf)
    {.shader_hash = 0xD56D16EA, .slots = 0b10000000000},  // directionallight ps41_slm_edges_ms (software)
    {.shader_hash = 0xD9DDB44A, .slots = 0b10000000000},  // directionallight ps41_slm_interior_ms (gather_5_0)
    {.shader_hash = 0xDA9B8767, .slots = 0b1000000000},  // directionallight ps41_slm_edges_ms
    // the campaign's sea, shroud plane and map quad: the overlay.
    {.shader_hash = 0x1A3FE75F, .slots = 0b100000000},  // waterplane ps40_campaign_high (gather_5_0)
    {.shader_hash = 0x25FBCCE4, .slots = 0b10000000},  // waterplane ps40_campaign_low (gather_4_1)
    {.shader_hash = 0x4B7D8635, .slots = 0b10000000},  // waterplane ps40_campaign_low (pcf)
    {.shader_hash = 0x7E0790C6, .slots = 0b100000000},  // waterplane ps40_campaign_high (gather_4_1)
    {.shader_hash = 0x94FF8BC4, .slots = 0b100000000},  // waterplane ps40_campaign_high (software)
    {.shader_hash = 0xC5925713, .slots = 0b10000000},  // waterplane ps40_campaign_high
    {.shader_hash = 0xF8A1864D, .slots = 0b10000000},  // waterplane ps40_campaign_low (gather_5_0)
    {.shader_hash = 0xFA8ED5D5, .slots = 0b100000000},  // waterplane ps40_campaign_high (pcf)
}};

// The 31 sun light shaders. Their diffuse ambient is the spherical harmonics (t_world_spherical_harmonics, if on
// lighting_VS_PS c11.z: on in every battle and campaign frame of ATN's 2026-11-14 traces) or the ambient cube; the
// ambient patch sits after both (AMBIENT_AFTER_HARMONICS_Z) and rt_sun reads the harmonics (sky_harmonics_slot, the RDEFs).
// `shadowless`: the builds without a sun shadow (the game's Shadows Off, its low sun and their MSAA ones): the rays' and Bend's
// shadow on their sun colour, once on every read, the skins' too, as their shadowed twins take the game's (B8F4B964's last mad).
using twattila::light_bounce::AMBIENT_AFTER_HARMONICS_Z;
constexpr std::array<twattila::light_bounce::SunDraw, 31> LIGHT_BOUNCE_DRAWS = {{
    {.shader_hash = 0x230F2241, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 9, .overlay_constants_slot = 6},
    {.shader_hash = 0x27AF3D62, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 9, .overlay_constants_slot = 6},
    {.shader_hash = 0x2B3F8DC8, .standard = true, .gbuffer_slot = 4, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 2, .overlay_slot = 9, .overlay_sampler_slot = 8, .overlay_constants_slot = 5},
    {.shader_hash = 0xC601C862, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 9, .overlay_constants_slot = 6},
    {.shader_hash = 0xCF0C5118, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 9, .overlay_constants_slot = 6},
    {.shader_hash = 0x9547FB5E, .standard = true, .gbuffer_slot = 3, .camera_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 1},
    {.shader_hash = 0x1CE77E85, .gbuffer_slot = 4, .camera_slot = 2, .lighting_slot = 3, .ao_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 2},
    {.shader_hash = 0x4324BBE8, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},
    {.shader_hash = 0xA14D4C74, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},
    {.shader_hash = 0xA359A234, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},
    {.shader_hash = 0xB8F4B964, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},
    // The game's MSAA (*_ms; its G-buffer multisampled, the camera as the others').
    {.shader_hash = 0x41365626, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_edges
    {.shader_hash = 0x42114392, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_interior
    {.shader_hash = 0x7BC58986, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_edges
    {.shader_hash = 0x8A72EA4D, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_interior
    {.shader_hash = 0xA8D2616A, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_edges
    {.shader_hash = 0xC65915B6, .standard = true, .gbuffer_slot = 4, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 2, .overlay_slot = 9, .overlay_sampler_slot = 4, .overlay_constants_slot = 5},  // slm_interior
    {.shader_hash = 0xD0F4F425, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_interior
    {.shader_hash = 0xD56D16EA, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_edges
    {.shader_hash = 0xD9DDB44A, .standard = true, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 5, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3, .overlay_slot = 10, .overlay_sampler_slot = 5, .overlay_constants_slot = 6},  // slm_interior
    {.shader_hash = 0xDA9B8767, .standard = true, .gbuffer_slot = 4, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 2, .overlay_slot = 9, .overlay_sampler_slot = 4, .overlay_constants_slot = 5},  // slm_edges
    {.shader_hash = 0x0C2B2229, .gbuffer_slot = 4, .camera_slot = 2, .lighting_slot = 3, .ao_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 2},  // skinlm_interior
    {.shader_hash = 0x0EADBE7E, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_interior
    {.shader_hash = 0x110884BF, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_edges
    {.shader_hash = 0x34FEF0FF, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_interior
    {.shader_hash = 0x7BA77953, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_edges
    {.shader_hash = 0x8647AA2A, .gbuffer_slot = 4, .camera_slot = 2, .lighting_slot = 3, .ao_slot = 1, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .shadowless = true, .sky_harmonics_slot = 2},  // skinlm_edges
    {.shader_hash = 0x9AA0E558, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_interior
    {.shader_hash = 0xA1AF2AEC, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_edges
    {.shader_hash = 0xB1AFBCF1, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_edges
    {.shader_hash = 0xCAD9815A, .gbuffer_slot = 5, .camera_slot = 2, .lighting_slot = 4, .ao_slot = 2, .ambient_final_sites = AMBIENT_AFTER_HARMONICS_Z, .sky_harmonics_slot = 3},  // skinlm_interior
}};

// What only the campaign map draws: its borders and the shroud (vertex shaders; in every campaign trace of ATN's, in no battle's).
constexpr std::array<uint32_t, 2> CAMPAIGN_SHADERS = {0x7414407E, 0x42A7712F};
constexpr auto OnCampaignDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  twattila::frame_history::campaign_frames.store(2, std::memory_order_relaxed);
  return {};
};

void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain, const reshade::api::rect*,
               const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  if (auto& campaign_frames = twattila::frame_history::campaign_frames; campaign_frames.load(std::memory_order_relaxed) != 0) {
    campaign_frames.fetch_sub(1, std::memory_order_relaxed);
  }
  // FSR's view-space unit (Shared::metres_per_unit), as Warhammer III's: a campaign unit is 1 / campaign_metre metres.
  twattila::dlaa_bridge::bridge.metres_per_unit = 1.f / twattila::rt_scene::RangeScale();
  twwarhammer2::sun_ambient::OnPresent();
  // Before any setting is read this frame (as Attila's): DLSS never starts on another vendor's GPU, a saved DLSS or a
  // preset's is XeSS on Intel's, else FSR.
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native()));
  if (aa_sliders.method == 5.f && !twattila::dlaa_bridge::OnNvidia()) {
    renodx::utils::settings::UpdateSettings({{"AntiAliasing", (twattila::dlaa_bridge::gpu_vendor == 0x8086 ? 7.f : 6.f)}});
  }
  twwarhammer2::particle_smoothing::OnPresent();
  talesofarise::pixel_trace::OnPresent(queue);
  shader_injection.units_per_metre = twattila::rt_scene::RangeScale();
  twattila::light_bounce::Update(swapchain, twattila::lighting_settings::LightBounceSliders(shader_injection));
  reflection_passes_skipped = false;
  twattila::rt_scene::Settings rt_settings = twattila::rt_scene::SettingsOf(rt_sliders, aa_sliders, shader_injection.light_bounce_strength);
  // The rays' AO in place of the game's SSAO, never multiplied into it (the first trace, a dropout's first frame back).
  rt_settings.ambient_alone = true;
  // The guides hold the G-buffer's linear roughness (aa_rr_guides): alpha its square [NV: DLSS-RR Integration Guide 310.9.16 3.4.4 and
  // its appendix, EnvBRDFApprox2: alpha = roughness x roughness].
  rt_settings.reflection_squared_lobe = true;
  bitmask_ao = shader_injection.ssao_mode >= 1.f && !rt_settings.ambient_occlusion && !rt_settings.path_ambient;
  bitmask_blur_last_frame = std::exchange(bitmask_blur_drawn, false);
  // GT-VBAO's Temporal Smoothing (its noise moving each frame) and Denoiser (twattila/ao_filter.hpp).
  static uint32_t ao_frame = 0;
  shader_injection.ssao_frame =
      (bitmask_ao && shader_injection.ssao_temporal != 0.f) ? static_cast<float>(++ao_frame % 64) : 0.f;
  twattila::ao_filter::Update(swapchain, {.temporal = bitmask_ao && shader_injection.ssao_temporal != 0.f,
                                          .edge_fix = shader_injection.ssao_edge_fix != 0.f,
                                          .denoise = bitmask_ao && shader_injection.ssao_denoise != 0.f});
  rt_settings.casters_out_of_view = rt_settings.sun_shadows && rays_units_out_of_view_row != 0.f;
  // Skip the Shadow Maps: Ray-Traced Shadows Only's skip of the atlas's casters (with the rays' sun shadows alone).
  rt_settings.shadows_only = rt_settings.sun_shadows && rays_skip_cascades_row != 0.f;
  // Fog Shadows alone light no surface: no Ray Reconstruction for them (as Warhammer III's and Pharaoh's).
  rt_settings.cheap_fog_alone = true;
  twattila::texture_lod_bias::SetWrappingTrilinear(lod_bias_trilinear_row != 0.f);
  // Ray-traced shadows replace the screen-space ones too (Graphics 1 of 2's DXR: in place of Bend's).
  auto sss_settings = twattila::feature_settings::SssSettings(sss_sliders);
  // Theirs once they shadow the sun: where the rays can not run, these stay.
  sss_settings.enabled = sss_settings.enabled && !(rt_settings.sun_shadows && rays_shadow_the_sun);
  twattila::screen_space_shadows::Update(swapchain, sss_settings);
  // Smoke Shadows without rays: off under the rays' sun shadows (their own Smoke Shadows, the map's too at Low).
  auto smoke_map_settings = smoke_map_sliders;
  smoke_map_settings.strength = twattila::rt_scene::SmokeMapStrength(&rt_settings, smoke_map_settings.strength);
  twattila::smoke_map::Update(smoke_map_settings);
  // Path-Traced Reflection Occlusion: the specular occlusion traced for the reflections under Path-Traced Ambient, in place
  // of the game's AO (its own row keeps it whole); not with the rays' reflections (ssr00 keeps the game's AO for their misses).
  const bool reflections_occluded = rt_settings.path_ambient && !rt_settings.specular_occlusion && !rt_settings.reflections
                                    && path_reflection_occlusion > 0.f;
  rt_settings.specular_occlusion = rt_settings.specular_occlusion || reflections_occluded;
  shader_injection.reflection_game_ao = reflections_occluded ? (1.f - path_reflection_occlusion) : 0.f;
  twattila::rt_scene::Update(rt_settings);
  if (const auto answer = twattila::rt_scene::RaysShadowTheSun(); answer.value_or(rays_shadow_the_sun) != rays_shadow_the_sun) {
    rays_shadow_the_sun = *answer;
    reshade::set_config_value(nullptr, "renodx", "RaysShadowTheSun", rays_shadow_the_sun);
  }
  auto aa_settings = twattila::feature_settings::AaSettings(aa_sliders);
  aa_settings.sdr_output = !IsHdrOutput();
  // DLAA's and CMAA2's passes in the frame's own curve (2.2 with Gamma Correction on: the swap chain proxy's decode).
  aa_settings.frame_gamma = TW_FRAME_GAMMA;
  // t00, t09 and t10 write light in every mode, SDR too: every hdr_to_screen (t01-t08) encodes after them (log, x
  // g_inv_gamma_output, exp in the shipped bytes).
  aa_settings.linear_frame = true;
  aa_settings.camera_cut = true;  // the AO, reflection and Light Bounce histories start again on a camera cut under every method
  twattila::rt_scene::Configure(rt_settings, &aa_settings);
  twattila::anti_aliasing::Update(swapchain, aa_settings);
  // After the at-start tests' thread (one writer at a time).
  if (!at_start_done.load()) return;
  const bool rays_can_run = swapchain->get_device()->get_api() == reshade::api::device_api::d3d11;
  twwarhammer2::shadow_cascades::Set(&shadow_cascades, shadow_cascades_row != 0.f && rays_shadow_the_sun && rays_can_run && rt_settings.shadows_only, 1.f);
  tw::engine_tweaks::Update(nullptr, graphics_options, nullptr, &graphics_found, graphics_status);
  twwarhammer2::dead_units::Update(twwarhammer2::dead_units::WARHAMMER, dead_units.scale, graphics_status);
}

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX - Total War: Warhammer by ATN";  // TODO: change me!

namespace {

// Graphics 1 of 2's (twattila/graphics_page.hpp): what is true here (as Warhammer II's). The rays' sun shadows replace the
// game's shadow maps (always: no Rays Replace Shadow Maps row; the gather 5.0, software / hardware pcf and gather 4.1 sun
// builds alike),
// ray-traced AO in place of the game's SSAO (its line sweeps);
// reflections on the game's SSR resolve; point lights, the battle fog, the battle water and the lit particles hooked.
constexpr twattila::graphics_page::Texts PAGE_TEXTS = {
    .aa_labels = twattila::graphics_page::ATTILA_TEXTS.aa_labels,
    .aa_tooltip = twattila::graphics_page::ATTILA_TEXTS.aa_tooltip,
    .reset_tooltip = "Everything on this page but Anti-Aliasing and Upscaling back to the game's: its ambient occlusion,\n"
                     "shadows and reflections. The rest at its default.",
    .no_rays_tooltip = "Bend Screen-Space Shadows (Length 480), GT-VBAO and GT-VBGI at their Recommended settings.\n"
                       "The rest of this page at its default.",
    .rays_tooltip = "Ray-traced shadows and reflections, path-traced ambient occlusion and Global Illumination at my\n"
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
    .water_reflections_tooltip = "Rivers and lakes reflect what the rays find from their own surface, also off screen.\n"
                                 "Off: the rays start at the bed under the water.",
    .fog_shadows_label = "Fog Shadows (Experimental)",
    .reflections_tooltip = "Reflections on water, armour and metal. Need in-game Screen Space Reflections on.\n"
                           "Game's SSR: the original. DXR: from rays, also what is off screen or hidden. Needs an upscaler.",
    .untraced_casters_tooltip = "Objects the game tessellates (its Tessellation on) also cast ray-traced shadows.\n"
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
    #if RENODX_MODS_SWAPCHAIN_VERSION == 2
      renodx::mods::swapchain::resource_upgrade_infos.push_back({
    #else
      renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
    #endif
          .old_format = reshade::api::format::r11g11b10_float,
          .new_format = reshade::api::format::r16g16b16a16_float,
          .ignore_size = false,
          .use_resource_view_cloning = true,  // TODO: needed?
          .use_resource_view_hot_swap = true,
          .aspect_ratio = renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER,
          .usage_include = reshade::api::resource_usage::render_target,
      });

  // Appended Settings (Graphics (Experimental))
  talesofarise::pixel_trace::file_prefix = "warhammer";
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
  // Only tweaks the game's code reads (tools\tw\tw_tweak_survey.py): battle_entity_lod*, battle_building_lod*,
  // campaign_tree_lod* and campaign_grass_lod* are never read (Model / Building Detail removed).
  tree_detail.tweaks = {
      // The tree display's LOD distance factor (1.35), on the camera distance: lower keeps detail farther.
      {.name = "tree_lod_scaler", .inverse = true},
  };
  bush_detail.tweaks = {
      // Scrub LOD distance (175 m), copied into each scrub when it loads.
      {.name = "scrub_lod_distance_default"},
  };
  terrain_detail.tweaks = {
      {.name = "terrain_far_shader_distance"},
  };
  terrain_draw.tweaks = {
      {.name = "terrain_visible_tiles"},
  };
  campaign_detail.tweaks = {
      {.name = "rigid_campaign_tree_lod"},
  };
  campaign_draw.tweaks = {
      // The campaign map's culling: objects smaller than this share of the view (0.003) are not drawn.
      {.name = "campaign_culling_ratio", .inverse = true},
  };
  shadow_distance.tweaks = {
      {.name = "shadowmap_split_scale"},
  };
  small_shadows.tweaks = {
      // Objects smaller than this share of their distance (0.02) cast no shadow.
      {.name = "cull_small_shadow_size", .inverse = true},
  };
  unit_shadows.tweaks = {
      {.name = "VERY_SMALL_IMPOSTER_SHADOW_DISTANCE"},
      {.name = "SMALL_IMPOSTER_SHADOW_DISTANCE"},
      {.name = "MEDIUM_IMPOSTER_SHADOW_DISTANCE"},
      {.name = "LARGE_IMPOSTER_SHADOW_DISTANCE"},
      {.name = "VERY_LARGE_IMPOSTER_SHADOW_DISTANCE"},
      {.name = "entity_display_shadow_max_shadow_distance"},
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
  shadow_cascades = twwarhammer2::shadow_cascades::Make(twwarhammer2::shadow_cascades::Game::WARHAMMER);
  graphics_options = {&unit_detail[0], &unit_detail[1], &unit_detail[2], &unit_detail[3], &unit_detail[4], &unit_animation, &unit_variety, &footstep_effects, &tree_detail, &bush_detail, &terrain_detail, &terrain_draw, &campaign_detail, &campaign_draw, &shadow_distance, &small_shadows, &unit_shadows, &shadow_map,
                      &shadow_cascades.count, &shadow_cascades.split_row, &shadow_cascades.tile};
  for (auto& test : engine_tests) graphics_options.push_back(&test.option);
  graphics_status = new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::TEXT,
      .label = "Engine values: not searched yet",
      .section = "Graphics (Experimental)",
  };
  // Graphics presets (ATN): MAX (every graphics setting at its maximum) and Reset (all graphics settings and tests at their
  // defaults, as Attila's; not the ambient occlusion or the Light Bounce).
  shadow_map.tweaks = {
      {.name = "shadowmap_extreme_quality", .flag = true},
  };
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
      {"GraphicsTreeDetail", 1.f},
      {"GraphicsBushDetail", 1.f},
      {"GraphicsTerrainDetail", 1.f},
      {"GraphicsTerrainDraw", 1.f},
      {"GraphicsCampaignDetail", 1.f},
      {"GraphicsCampaignDraw", 1.f},
      {"GraphicsShadowDistance", 1.f},
      {"GraphicsSmallShadows", 1.f},
      {"GraphicsUnitShadows", 1.f},
      {"GrassHeightDistance", 1.f},
  };
  for (const auto& test : engine_tests) {
    // Its option's start: the game's (1x, Game's or -1).
    graphics_defaults.emplace_back(test.key, test.option.scale);
  }
  const std::vector<std::pair<std::string, float>> graphics_max = {
      {"GraphicsShadowMapSize", 1.f},
      {"GraphicsUnitDetailVerySmall", 8.f},
      {"GraphicsUnitDetailSmall", 8.f},
      {"GraphicsUnitDetailMedium", 8.f},
      {"GraphicsUnitDetailLarge", 8.f},
      {"GraphicsUnitDetailVeryLarge", 8.f},
      {"GraphicsDeadUnits", 1.f},
      {"GraphicsUnitAnimation", 4.f},
      {"GraphicsUnitVariety", 4.f},
      {"GraphicsFootstepEffects", 4.f},
      {"GraphicsTreeDetail", 4.f},
      {"GraphicsBushDetail", 4.f},
      {"GraphicsTerrainDetail", 4.f},
      {"GraphicsTerrainDraw", 4.f},
      {"GraphicsCampaignDetail", 4.f},
      {"GraphicsCampaignDraw", 8.f},
      {"GraphicsShadowDistance", 4.f},
      {"GraphicsSmallShadows", 8.f},
      {"GraphicsUnitShadows", 4.f},
  };
  // Attila's two (ATN's settings with the Unit Sizes mod's 4x / 8x units, and with the game's), as this game has the rows:
  // Unit Animation also holds the faces and hands.
  const auto with_units = [&graphics_defaults](float unit_detail_scale, float dead_scale, float animation) {
    auto values = graphics_defaults;
    for (const auto& [key, value] : std::vector<std::pair<std::string, float>>{
             {"GraphicsUnitDetailVerySmall", unit_detail_scale},
             {"GraphicsUnitDetailSmall", unit_detail_scale},
             {"GraphicsUnitDetailMedium", unit_detail_scale},
             {"GraphicsUnitDetailLarge", unit_detail_scale},
             {"GraphicsUnitDetailVeryLarge", unit_detail_scale},
             {"GraphicsDeadUnits", dead_scale},
             {"GraphicsUnitAnimation", animation},
             {"GraphicsUnitVariety", 3.f},
             {"GraphicsFootstepEffects", 3.f},
             {"GraphicsCampaignDetail", 4.f},
             {"GraphicsShadowMapSize", 1.f},
         }) {
      std::ranges::find(values, key, &std::pair<std::string, float>::first)->second = value;
    }
    return values;
  };
  settings.insert(settings.end(), {
      tw::engine_tweaks::Note(),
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
          .label = "With my 4x / 8x unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 0.69x, Dead Unit Detail 0.50x, Unit Animation 1.50x, Unit Variety and Footstep Effects\n"
                     "3x, Campaign Tree Detail 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [values = with_units(0.69f, 0.5f, 1.5f)]() { renodx::utils::settings::UpdateSettings(values); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "With vanilla unit sizes",
          .section = "Graphics (Experimental)",
          .group = "graphics-presets",
          .tooltip = "Unit Detail 1.20x, Dead Unit Detail 0.85x, Unit Animation, Unit Variety and Footstep Effects 3x,\n"
                     "Campaign Tree Detail 4x, Shadow Map Size 8192. The rest at its default.",
          .on_change = [values = with_units(1.2f, 0.85f, 3.f)]() { renodx::utils::settings::UpdateSettings(values); },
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
      tw::engine_tweaks::Slider(&tree_detail, "GraphicsTreeDetail", "Tree Detail Distance",
                                "Trees keep their detailed versions farther away. Heavier.", 4.f),
      tw::engine_tweaks::Slider(&bush_detail, "GraphicsBushDetail", "Bush Detail Distance",
                                "Bushes and scrub keep their detail farther away. From the next load.", 4.f),
      tw::engine_tweaks::Slider(&terrain_detail, "GraphicsTerrainDetail", "Terrain Detail Distance",
                                "Detailed terrain reaches farther.", 4.f),
      tw::engine_tweaks::Slider(&terrain_draw, "GraphicsTerrainDraw", "Terrain Draw Distance",
                                "More terrain is drawn in the distance. Heavier.", 4.f),
      tw::engine_tweaks::Slider(&campaign_detail, "GraphicsCampaignDetail", "Campaign Tree Detail Distance",
                                "Campaign map: trees keep their detail farther away.", 4.f),
      tw::engine_tweaks::Slider(&campaign_draw, "GraphicsCampaignDraw", "Campaign Draw Distance",
                                "Campaign map: small objects stay visible farther away. Heavier.", 8.f),
      tw::engine_tweaks::Slider(&shadow_distance, "GraphicsShadowDistance", "Shadow Distance",
                                "Sun shadows reach farther, but are less sharp up close.", 4.f, 0.5f),
      tw::engine_tweaks::Slider(&small_shadows, "GraphicsSmallShadows", "Small Object Shadows",
                                "Small objects keep their shadows farther away. Heavier.", 8.f),
      tw::engine_tweaks::Slider(&unit_shadows, "GraphicsUnitShadows", "Unit Shadow Distance",
                                "Soldiers keep their shadows farther away. Heavier.", 4.f),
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
      new renodx::utils::settings::Setting{
          .key = "RayTracedShadowCascades",
          .binding = &shadow_cascades_row,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Two Shadow Cascades Under Rays (Experimental)",
          .section = "Graphics (Experimental)",
          .tooltip = "With ray-traced shadows and Skip the Shadow Maps: at the highest Shadows setting the game prepares\n"
                     "2 shadow cascades, as at the lowest, instead of 4. Faster in forests. On, off and the rays' shadows off\n"
                     "apply after a restart.",
          .labels = {"Off", "On"},
      },
      graphics_status,
      // The pixel trace (talesofarise_dlss/pixel_trace.hpp), one frame on request; its marker only while it is open.
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
          .section = "Graphics (Experimental)",
          .on_draw = [] {
            if (!ImGui::TreeNode("Pixel trace")) return false;
            ImGui::SliderFloat2("Traced pixel (% of width, height)", traced_pixel.data(), 0.f, 100.f, "%.1f%%");
            // A red cross marks the pixel, the red line the traced line through it.
            const ImVec2 screen = ImGui::GetIO().DisplaySize;
            const ImVec2 cross = {screen.x * traced_pixel[0] / 100.f, screen.y * traced_pixel[1] / 100.f};
            const float half_line = screen.x * talesofarise::pixel_trace::LINE_WIDTH * 0.5f;
            ImDrawList* foreground = ImGui::GetForegroundDrawList(nullptr);
            foreground->AddLine({cross.x - half_line, cross.y}, {cross.x + half_line, cross.y}, IM_COL32(255, 0, 0, 255), 1.f);
            foreground->AddLine({cross.x, cross.y - 12.f}, {cross.x, cross.y + 12.f}, IM_COL32(255, 0, 0, 255), 2.f);
            if (ImGui::Button("Trace these pixels for one frame")) {
              talesofarise::pixel_trace::Request(traced_pixel[0] / 100.f, traced_pixel[1] / 100.f);
            }
            if (ImGui::IsItemHovered()) {
              ImGui::SetTooltip("Saves every pass that changes the pixels under the red line during the next frame\n"
                                "to warhammer_pixel_trace.txt next to the game's exe (one short hitch). Put the cross\n"
                                "on something too dark.");
            }
            ImGui::TextWrapped("%s", talesofarise::pixel_trace::Status().c_str());
            ImGui::TreePop();
            return false;
          },
      },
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
  // Attila's row: the grass shaders' own distance (g_inv_lod_distance, 100 m) / the row (grass_height.hpp). Experimental:
  // none of ATN's 36 traces drew grass (level B: test/tw_warhammer_shaders part 18 on the game's bytes).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "GrassHeightDistance",
      .binding = &shader_injection.grass_height_distance,
      .default_value = 1.f,
      .label = "Grass Height Distance (Experimental)",
      .section = twattila::engine_tests::GRASS,
      .tooltip = "Grass blades shrink and fade into the ground with distance, gone at 100 m (the game's).\n"
                 "Higher: full grass farther away.",
      .min = 0.25f,
      .max = 10.f,
      .format = "%.2fx",
  });
  twattila::engine_tests::Append(&settings, &engine_tests, SyncEarlyLoad);

  // Appended Settings (Ambient Occlusion, Global Illumination, Screen-Space Shadows, Anti-Aliasing)
  twattila::lighting_settings::Append(&settings, &shader_injection);
  twattila::feature_settings::AppendSss(&settings, &sss_sliders);
  twattila::feature_settings::AppendAa(&settings, &aa_sliders, true, true);
  twattila::rt_scene::AppendSettings(&settings, &rt_sliders, &aa_sliders, true, true);
  settings.push_back(twattila::pass_timing::Button(twattila::feature_settings::AA_SECTION));
  // Ray-Traced Water Reflections' rows shown: the water pass at F2CCEF86.
  twattila::rt_scene::internal::water_pass = true;
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "WaterClarity",
      .binding = &twattila::water_effects::water_clarity,
      .default_value = 1.f,
      .label = "Water Clarity (Experimental)",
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
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedSkipGameReflections",
      .binding = &rays_skip_reflection_passes_row,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 1.f,
      .label = "Skip the Game's Reflection Passes",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Leaves out the game's screen-space reflection passes the rays' reflections replace: the same picture,\n"
                 "a little faster.",
  });
  // Path-Traced Reflection Occlusion (Attila's row, on: ours in place of the game's AO): under Path-Traced Ambient ssr00's
  // reflections take the traced specular occlusion at this strength in place of the game's screen-space AO (0: the game's
  // own, nothing traced for it). The page shows it under Path-Traced Ambient (twattila/graphics_page.hpp).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "PathTracedReflectionOcclusion",
      .binding = &path_reflection_occlusion,
      .default_value = 1.f,
      .label = "Path-Traced Reflection Occlusion",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Reflections darken where something blocks the sky: no bright sky in dark corners.\n"
                 "0: off.",
      .max = 1.f,
      .format = "%.2f",
      .is_visible = [] {
        return rt_sliders.light_bounce == 2.f && rt_sliders.path_ambient != 0.f && rt_sliders.specular_occlusion == 0.f
               && rt_sliders.reflections == 0.f && twattila::feature_settings::Upscaling(aa_sliders);
      },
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
        .preset_off_rows = {{"auto_exposure_meter_fix", 0.f}},
    });
    settings.push_back(setting);
  }

  // Appended Settings (About)
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::Methods({.gtvbao = true, .gtvbgi = true, .auto_thickness = true, .bend = true,
                                               .smaa = true, .cmaa2 = true, .detours = true}),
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
          .on_change = []() { renodx::utils::platform::LaunchURL("https://www.nexusmods.com/totalwarwarhammer/mods/1"); },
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

  // Graphics 1 of 2's layout (as Warhammer II's and Pharaoh's), ATN's RT/PT preset as the defaults of what the methods leave,
  // then Settings Mode's pages. Skip the
  // Shadow Maps, Shadow Casters Out of View and Light Through Foliage Experimental, off (the *_tested flags).
  // The paths' sky from the game's ambient (the spherical harmonics or the cube, rt_sun) and Path-Traced AO in the AO methods
  // (Experimental), as Warhammer II's: ATN's 2026-11-14 traces show g_hdr_on and g_use_spherical_harmonics on.
  twattila::graphics_page::SetRaysPresetDefaults(&settings);
  // Fog Shadows and the torches' light in it start off (Experimental: no game run has shown them here), Smoke Shadows too
  // (Experimental and left out of RT/PT: smoke_shadows_tested), Specular Occlusion, Water
  // Caustics and Ray-Traced Water Reflections too (Experimental); RT/PT turns them on, as Attila's (rays_preset_as_attila).
  // Before Apply: No RT/PT and Reset read these defaults as the page is built.
  for (auto* setting : settings) {
    if (setting->key == "RayTracedFogShadows" || setting->key == "RayTracedLightGlow" || setting->key == "RayTracedSmokeShadows"
        || setting->key == "RayTracedSpecularOcclusion" || setting->key == "RayTracedSpriteShadows"
        || setting->key == "RayTracedFarTreeShadows" || setting->key == "WaterCaustics" || setting->key == "RayTracedWaterReflections") {
      setting->default_value = 0.f;
    }
  }
  // Torch and Fire Shadows from rays (Warhammer III's row): after the preset's defaults, so it starts off (Experimental: no game
  // run has shown them here yet); RT/PT turns it on, as ATN's list does.
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedPointLightShadows",
      .binding = &rt_sliders.local_lights,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Torch and Fire Shadows (Experimental)",
      .section = twattila::feature_settings::AA_SECTION,
      .tooltip = "Torches, fires and spot lights cast their shadows from rays too.\n"
                 "With Path-Traced Global Illumination torches and fires also light what the screen never saw.",
      .labels = {"Off", "On"},
  });
  twattila::graphics_page::Apply(&settings, {.aa = &aa_sliders, .sss = &sss_sliders, .rt = &rt_sliders, .ssao_mode = &shader_injection.ssao_mode,
                                             .light_bounce_strength = &shader_injection.light_bounce_strength,
                                             .smoke_strength = &smoke_map_sliders.strength,
                                             .smoke_quality = &smoke_map_sliders.quality,
                                             .lod_bias_trilinear = &lod_bias_trilinear_row,
                                             .rays_units_out_of_view = &rays_units_out_of_view_row,
                                             .units_out_of_view_tested = false,
                                             .rays_skip_cascades = &rays_skip_cascades_row,
                                             .rays_banner_light = &rays_banner_light_row,
                                             .rays_untraced_casters = &rays_untraced_casters_row,
                                             .rays_sheets_unselfed = &rt_sliders.sheets_unselfed,
                                             .lights_in_bounce = &rt_sliders.lights_in_bounce, .light_ratio = &rt_sliders.light_ratio,
                                             .texts = &PAGE_TEXTS,
                                             .foliage_light_tested = false,
                                             .smoke_map_tested = false,
                                             .smoke_shadows_tested = false,
                                             .water_caustics_tested = false,
                                             .rays_preset_as_attila = true,
                                             .lights_own_row = true});
  // Skip the Shadow Maps here: the waters take the rays' shadow (SHADOW_READER_SHADERS).
  for (auto* setting : settings) {
    if (setting->key == "RayTracedUntracedCasters") {
      setting->label = "Rarer Objects in the Rays";
    }
    if (setting->key == "RayTracedSkipCascades") {
      setting->tooltip = "Nothing is drawn into the game's shadow maps. Faster with many units and buildings.\n"
                         "Water takes the rays' shadow too.";
    }
  }
  twattila::feature_settings::AssignPages(&settings, &current_settings_mode, engine_sections, twattila::graphics_page::Sections());

  configured = true;
}

bool AttachAddon() {
  if (attached) return true;
  // Time Each Pass: before every other draw hook (a skipped draw still gets its stamp).
  twattila::pass_timing::Install("wh1");

  ConfigureAddon();
  tw::engine_tweaks::watch::StartIfRequested(graphics_options, WATCHED_VALUES, 300);

  twattila::device_loss::Install();
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::present>(OnPresent);
  // The data run's RENODX_TW_SET / SHOT / PROFILE (nothing without them), timed from the first present.
  twattila::test_hooks::Install(&settings, true);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::ao_filter::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::depth_levels::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  // Smooth Half-Size Particles at the alpha composition's cross-bilateral upsample E88CBE3C (34 of ATN's 36 traces).
  reshade::register_event<reshade::addon_event::destroy_device>(twwarhammer2::particle_smoothing::OnDestroyDevice);
  twwarhammer2::particle_smoothing::Install(0xE88CBE3C);

  // Rows saved at an old default, cleared once: Ray-Traced Water Reflections was hidden at 1 (it did nothing) before the
  // water pass, Sprite Soldier Shadows at RT/PT's 1 (SetRaysPresetDefaults) before the sprite soldiers were in the rays; now
  // both Experimental, off.
  twattila::graphics_page::ClearSavedRows(1, {"RayTracedWaterReflections"});
  twattila::graphics_page::ClearSavedRows(2, {"RayTracedSpriteShadows"});
  // Rays Replace Shadow Maps was saved at its old Experimental 0; the row is gone since (the rays always replace) and nothing
  // reads the key.
  twattila::graphics_page::ClearSavedRows(3, {"RayTracedReplaceShadowMaps"});
  // Rarer Objects in the Rays was saved at its old Experimental 0; now on by default (off, they cast no sun shadow).
  twattila::graphics_page::ClearSavedRows(4, {"RayTracedUntracedCasters"});
  // Exposure Meter Fix was saved at its old Experimental 0; now on by default.
  twattila::graphics_page::ClearSavedRows(5, {"auto_exposure_meter_fix"});
  // Rarer Objects in the Rays again: the page's three presets still wrote 0 (its default came after the page took them).
  twattila::graphics_page::ClearSavedRows(6, {"RayTracedUntracedCasters"});
  reshade::get_config_value(nullptr, "renodx", "RaysShadowTheSun", rays_shadow_the_sun);
  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, nullptr);
  twattila::reshade_addons::TurnOffOnce();

  // The at-start tests: written as the game sets its own values (twattila/engine_tests.hpp).
  SyncEarlyLoad();
  twattila::engine_tests::StartAtStart(nullptr, &engine_tests, &at_start_done, &at_start_stop);

  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &shader_injection);

  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &shader_injection);
  twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH);
  // Before the Light Bounce's (its callback draws the sun draw again).
  // Ray tracing's at the sun draws first: its trace for the screen-space shadows and the AO filter after it.
  // The shadow pass's casters (cascade_keep) as Warhammer II's: their constants kept, world positions; the atlas the sun's
  // one 8192 R32 map (the sun draws' t1 in ATN's traces).
  twattila::rt_scene::Host rt_host = twattila::rt_scene::TW_HOST;
  rt_host.cascade_world = true;
  rt_host.cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) {
    return desc.ArraySize == 1 && desc.Width == desc.Height && desc.Format == DXGI_FORMAT_R32_TYPELESS;
  };
  // The point lights' diffuse scale: their shaders' 0.318310 x 0.01 (g_hdr_on 1; the sun's too).
  rt_host.local_light_scale = 0.0031831f;
  // Ray-Traced Water Reflections (F2CCEF86): the guides again from the sun draw's G-buffer channels, the water drawn into
  // them since (TW_HOST's RewriteGuides reads PS slots 0-2: the reflection pass is compute).
  rt_host.rewrite_guides = twattila::anti_aliasing::RewriteSunGuides;
  // The campaign map's scale: 17 objects have a campaign and a battle model of one shape, and with the scale the map's file
  // places each at they stand at 0.041 units a metre (5,463 placed, the median; 10 to 90 %: 0.027 to 0.064; the map has no
  // one scale). Its trees, drawn at about a third of their model, agree.
  rt_host.campaign_metre = 0.04f;
  // Its people and animals are drawn far larger than its houses: 0.66 of life size, Warhammer II's.
  rt_host.campaign_figure_metre = 0.66f;
  twattila::rt_scene::Install(SCENE_SHADERS, {}, rt_host);
  for (const uint32_t shader_hash : CAMPAIGN_SHADERS) {
    renodx::utils::command_action::Register(
        OnCampaignDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  // Torch and Fire Shadows: the point lights (one instanced draw each, VS B5B5BFA4; its instances POSITION1 the colour, POSITION2
  // the place and reach, as Warhammer II's) and the spot lights (SPOT_LIGHTS), ours over the game's shader while their rays are
  // bound. Each: the builds without the game's torch shadow maps (shader model 4.0, 4.1, 5.0), then those with them (4.1, 5.0).
  InstallLightRays<PointLightRays>(std::to_array<uint32_t>({0xD0C67938, 0xBF3B58DD, 0x4DAF16C5}), std::to_array<uint32_t>({0xF4281CB1, 0xF497D42B}));
  InstallLightRays<LinearPointLightRays>(std::to_array<uint32_t>({0x5D1695BC, 0x48508161, 0xBA2AD949}), std::to_array<uint32_t>({0xC2B8B5DF, 0x9165CE19}));
  InstallLightRays<SkinPointLightRays>(std::to_array<uint32_t>({0x5B4DA225, 0xAC6AE0BB, 0x3FEC7C41}), std::to_array<uint32_t>({0xF6F9F51D, 0x3DEC920F}));
  InstallLightRays<LinearSkinPointLightRays>(std::to_array<uint32_t>({0x2BD69947, 0xF7137136, 0x1718B164}), std::to_array<uint32_t>({0xEB027BCE, 0xE6FAFCEB}));
  twattila::rt_scene::InstallLinearFalloff(std::to_array<uint32_t>(
      {0x5D1695BC, 0x48508161, 0xBA2AD949, 0xC2B8B5DF, 0x9165CE19, 0x2BD69947, 0xF7137136, 0x1718B164, 0xEB027BCE, 0xE6FAFCEB}));
  InstallLightRays<SpotLightRays>(std::to_array<uint32_t>({0x1A9C88C2, 0xA9185A03, 0x0252C145}), {}, &SPOT_LIGHTS);
  InstallLightRays<GoboSpotLightRays>(std::to_array<uint32_t>({0xEA9E3CF4, 0xD1DDCC16, 0x399204BA}), {}, &SPOT_LIGHTS);
  InstallLightRays<SkinSpotLightRays>(std::to_array<uint32_t>({0x3B0C50E5, 0xA7070CDC, 0x85D6BC53}), {}, &SPOT_LIGHTS);
  InstallLightRays<SkinGoboSpotLightRays>(std::to_array<uint32_t>({0xD852EC35, 0x85798227, 0x4252B3FF}), {}, &SPOT_LIGHTS);
  // Fog Shadows: the battle fog (shaders/battlefog00, E684D54E: 34 of ATN's 36 traces draw it at the render viewport) reads
  // this frame's fog shadows where they are bound (test/tw_warhammer_shaders part 16).
  twattila::rt_scene::InstallFogShadows(std::array<uint32_t, 1>{0xE684D54E});
  twattila::rt_scene::InstallSmokeShadows(SMOKE_VERTEX_SHADERS, SMOKE_PIXEL_SHADERS);
  // The Debug View's Screen-Space AO: before every other sun draw hook (they replace the AO the draw reads). No AO pass hook
  // keeps it here (the game's AO is compute line sweeps).
  twattila::rt_scene::InstallSunDebugAmbient(LIGHT_BOUNCE_DRAWS, &rt_sliders);
  // Ray tracing's sun draw hooks first: the screen-space shadows read its trace. The ambient cube at c2 and the sun colour at c1
  // as Attila's (the sun PS's lighting_VS_PS RDEF); the paths' sky and sun in rt_sun.cs_5_0.hlsl. Not hooked: the unlit (ulm) and
  // default reflection sun PS (ED3BDD4C drawn in the 10-27 battle trace): they write the G-buffer's colour or black, no light.
  twattila::rt_scene::InstallSunDraws(LIGHT_BOUNCE_DRAWS, 8, 4);
  twattila::screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS);
  // Skip the Shadow Maps: the atlas's casters skipped (Ray-Traced Shadows Only); its forward readers patched as they are
  // created to take the rays' occlusion at t49, bound at their draws only then (test/tw_warhammer_shaders part 8).
  twattila::screen_space_shadows::PatchForwardShadows(SHADOW_READER_SHADERS, true, true);
  twattila::rt_scene::InstallShadowReaders(SHADOW_READER_SHADERS, true);
  twattila::rt_scene::InstallShadowsOnly();
  twattila::rt_scene::InstallCutOutMasks(CUT_OUT_MASKS);
  // Light Through Foliage: the G-buffer's channel 3 alpha byte, bit 128 (Warhammer III's: the leaves' 744FDFF0 writes 128,
  // the sun shaders let the sun through from behind only there; test/tw_warhammer_shaders part 11).
  twattila::screen_space_shadows::foliage_material_bit = 128;
  // Light Through Banners' Coloured Shadows: the G-buffer's colour is linear (the sun shaders' diffuse, part 10).
  twattila::screen_space_shadows::InstallThin(THIN_SHADERS, 1.f);
  // The rays replace the atlas's sun shadow: after the screen-space shadows' and before the Light Bounce's.
  reshade::register_event<reshade::addon_event::destroy_device>(tw::modded_auto_exposure::OnDestroyDevice);
  twwarhammer2::atlas_far_plane::Install(ATLAS_GATHER_SUN_SHADERS, ATLAS_SAMPLED_SUN_SHADERS, ATLAS_SLOT);
  // The data run's frame traces (tools\tw\wh1\plan_1114.md; twattila/frame_trace.hpp): on demand (renodx_trace_now next to the
  // exe) and at 100% too. The camera's g_screen_size / g_viewport_dimensions at c27 / c29 as Attila's (the sun PS's camera RDEF,
  // 230F2241: offsets 432 / 464). Constants once each (the sun PS bind cb0-cb6): the 11 single-sampled sun PS (directionallight
  // slm / skinlm), the tone mappers (basic D275C403, constant 9C8E40E6, with bloom 7759B956, with bloom and gamma 50DEBCD2), the
  // point and spot lights' VS (B5B5BFA4 / 7053708A, F0C3E3A1 / 90EA5679), the battle fog (E684D54E, its VS E768F804), the battle
  // water (waterplane gather 4.1 / 5.0: 5C9DF968, 44B4A2F0) and river (B5C25930), the lit particles (63D80213, 122F218C; their
  // blend and the dynamic-light one's, C4D57D81) and their VS's buffers (3883A15B, 9FD3EC63); the lights' instances with
  // FrameTraceReads (trace_reads.hpp).
  // The game maps some uvs to its viewport itself (uv x (c29.zw x c31.xy): the weather effects 3619B413, 4BEEAAE2, 5B006315,
  // 9A369793; tools\tw\wh1\scale_census_wh1_base.txt): view_share leaves them.
  twattila::view_share::SetViewportChains(true);
  twattila::anti_aliasing::Install(LIGHT_BOUNCE_DRAWS, {.shaders = MOTION_SHADERS,
                                                        .wind_pixel_shader = __motion_wind,
                                                        .unit_pixel_shader = __motion_unit,
                                                        .capture_pixel_shader = __motion_capture,
                                                        .rigid_compute_shader = __motion_rigid},
                                   RENDER_SCALE_READS, {}, FULL_DEPTH_SHADERS, twattila::view_share::REFRACTION_TEXTURES,
                                   {
                                       .value_hashes = {0x230F2241, 0x27AF3D62, 0x2B3F8DC8, 0xC601C862, 0xCF0C5118, 0x9547FB5E, 0x1CE77E85,
                                                        0x4324BBE8, 0xA14D4C74, 0xA359A234, 0xB8F4B964, 0xD275C403, 0x9C8E40E6, 0x7759B956,
                                                        0x50DEBCD2, 0xB5B5BFA4, 0x7053708A, 0xF0C3E3A1, 0x90EA5679, 0xE684D54E, 0xE768F804,
                                                        0x5C9DF968, 0x44B4A2F0, 0xB5C25930, 0x63D80213, 0x122F218C},
                                       .value_slots = 7,
                                       .value_floats = 256,
                                       .on_demand = true,
                                       .at_100 = true,
                                       .blend_hashes = {0x63D80213, 0x122F218C, 0xC4D57D81},
                                       .vertex_input_hashes = {0x3883A15B, 0x9FD3EC63},
                                       .instances_apart = true,
                                       .draw_reads = twwarhammer::trace_reads::Read,
                                   });
  // Water Clarity and Caustics at the battle water's draws; Caustics' patch on top of Skip the Shadow Maps' forward patch
  // (registered above), as part 12 chains them.
  twattila::water_effects::water_shaders = WATER_SHADERS;
  renodx::utils::pipeline::RegisterOnCreateCallback(twattila::water_effects::OnCreateWater);
  twattila::ui_limit::Install(UI_LIMIT_SHADERS);
  for (const auto& water : WATER_SHADERS) {
    renodx::utils::command_action::Register(
        twattila::water_effects::OnWaterDraw, {.shader_hash = water.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  // Grass Height Distance: the grass shaders' distance read x cb8, bound at their draws (after view_share's patches).
  twwarhammer::grass_height::Install(&shader_injection.grass_height_distance);
  reshade::register_event<reshade::addon_event::destroy_device>(twwarhammer::grass_height::OnDestroyDevice);
  twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &shader_injection,
                                      sizeof(shader_injection), __fg_hdr10);
  // Before the Light Bounce: it draws the sun draws itself (no callback after it runs).
  twattila::ao_filter::Install(LIGHT_BOUNCE_DRAWS);
  // One occlusion a reflection: the AO the sun draws read, after the rays' combine and the AO filter bound theirs, before the
  // Light Bounce's (it draws the sun draw itself).
  twwarhammer2::sun_ambient::Install(LIGHT_BOUNCE_DRAWS);
  twattila::light_bounce::Install(LIGHT_BOUNCE_DRAWS);
  twattila::screen_space_shadows::SetExtraOcclusion(&twattila::rt_scene::Occlusion);
  // Smoke Shadows without rays: the smoke's dimming into the sun draws' t49 (their x(1 - t49) patch), after the rays' occlusion.
  twattila::screen_space_shadows::SetSmokeOcclusion(&twattila::smoke_map::Occlusion);

  reshade::register_event<reshade::addon_event::destroy_device>(tw::line_sweep_ao::OnDestroyDevice);
  twattila::device_loss::InstallLast();

  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;

  twattila::pass_timing::Uninstall();
  twattila::device_loss::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(tw::line_sweep_ao::OnDestroyDevice);
  tw::line_sweep_ao::internal::ReleaseObjects();
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::unregister_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  twattila::test_hooks::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::light_bounce::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::ao_filter::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::depth_levels::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::screen_space_shadows::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::anti_aliasing::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::rt_scene::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::smoke_map::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twwarhammer2::particle_smoothing::OnDestroyDevice);
  twwarhammer2::particle_smoothing::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::water_effects::OnDestroyDevice);
  renodx::utils::command_action::Unregister(twattila::water_effects::OnWaterDraw);
  renodx::utils::pipeline::UnregisterOnCreateCallback(twattila::water_effects::OnCreateWater);
  twattila::ui_limit::Uninstall();
  twwarhammer::grass_height::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(twwarhammer::grass_height::OnDestroyDevice);
  renodx::utils::command_action::Unregister(OnCampaignDraw);
  UninstallLightRays<PointLightRays>();
  UninstallLightRays<LinearPointLightRays>();
  UninstallLightRays<SkinPointLightRays>();
  UninstallLightRays<LinearSkinPointLightRays>();
  UninstallLightRays<SpotLightRays>();
  UninstallLightRays<GoboSpotLightRays>();
  UninstallLightRays<SkinSpotLightRays>();
  UninstallLightRays<SkinGoboSpotLightRays>();
  twwarhammer2::sun_ambient::Uninstall();
  twwarhammer2::atlas_far_plane::Uninstall();
  reshade::unregister_event<reshade::addon_event::destroy_device>(tw::modded_auto_exposure::OnDestroyDevice);
  tw::modded_auto_exposure::OnDestroyDevice(nullptr);
  twattila::engine_tests::StopAtStart(&at_start_stop);
  twattila::anti_aliasing::Uninstall();
  twattila::frame_generation::Uninstall();
  twattila::screen_space_shadows::Uninstall();
  twattila::light_bounce::Uninstall();
  twattila::rt_scene::Uninstall();
  twattila::screen_space_shadows::SetExtraOcclusion(nullptr);
  twattila::screen_space_shadows::SetSmokeOcclusion(nullptr);
  twattila::smoke_map::Uninstall();
  twattila::ao_filter::Uninstall();
  talesofarise::pixel_trace::Stop();
  tw::engine_tweaks::Uninstall(graphics_options);
  twwarhammer2::dead_units::Uninstall();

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
    if (!twattila::old_addon_files::Register(addon_module, L"renodx-twwarhammer")) return false;
    addon_registered = true;
  }

  if (twattila::old_addon_files::StandAside(addon_module, L"renodx-twwarhammer", &settings)) return true;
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
