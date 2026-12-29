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
#include <cassert>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./camera_cut.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_generation.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./light_bounce.hpp"
#include "./middle_grey.hpp"
#if defined(RENODX_TW_TRACED_GI_FORM) || defined(RENODX_TW_SKIN_STENCIL)
#include "./material_id.hpp"
#include "./output_bindings.hpp"
#endif
#include "./object_motion.hpp"
#include "./reflex.hpp"
#include "./smaa/AreaTex.h"
#include "./smaa/SearchTex.h"
#include "./texture_lod_bias.hpp"
#include "./upscaler_feed.hpp"
#include "./view_share.hpp"

// Anti-aliasing (Experimental): SMAA 1x (smaa/SMAA.hlsl, MIT, Jimenez et al. 2013) or CMAA2 (cmaa2/CMAA2.hlsl, Apache
// 2.0, Copyright (c) 2018 Intel Corporation), as compute shaders right after the game's tone mapper (its replaced
// shaders' on_drawn: before the UI), on its output at the display's size. That target (no unordered access) is copied,
// anti-aliased into the addon's result and copied back. The upscalers instead run on the lit scene before the tone mapper
// where the game's readers of it are known (InstallSceneReaders). SMAA works on the output as it is (Attila: t00's, linear; the
// edges of Pharaoh / Troy its root); CMAA2 on a BT.2020 copy (aa_cmaa2_prepare: no sign stored), only the pixels it changed
// converted back (aa_cmaa2_resolve). Every compute binding is put back after. D3D11.
// TAA and SMAA T2x (ATN: edge AA cannot fix grass): the main view's camera is jittered as the game uploads its
// constants (camera_VS_PS: a perspective camera with the display's viewport, written through Map / Unmap or
// UpdateSubresource; its projection, view-projection and their inverses moved by the frame's sub-pixel offset: TAA
// Halton (2, 3) over 8 frames, SMAA T2x SMAA's two); the sun light draws give the camera the scene was lit with (the
// buffer they read) and its depth, and after the tone mapper this frame (SMAA T2x: SMAA'd with that frame's sub-sample)
// is blended with the history reprojected by the camera (aa_taa_resolve), then sharpened (aa_taa_sharpen). Cameras
// uploaded after the tone mapper (the UI's) are left as they are; a frame without a main view (menus) ends the jitter.
// DLAA's motion (TAA's with TAA Motion Vectors on Objects): the camera's from the depth, and for what moves on its own its
// own (object_motion.hpp).
namespace twattila::anti_aliasing {

using Microsoft::WRL::ComPtr;

enum class Method : uint8_t {
  OFF = 0,
  SMAA = 1,
  CMAA2 = 2,
  SMAA_T2X = 3,
  TAA = 4,
  DLAA = 5,  // NVIDIA's, through the 64-bit helper (dlaa_bridge.hpp)
  FSR = 6,   // AMD's, the same way (dlaa_helper/upscale_d3d12.hpp)
  XESS = 7,  // Intel's, the same way
};

// An upscaler in the helper: the same frame path, textures, jitter, render scale and object motion for all.
constexpr bool Upscales(Method method) { return method >= Method::DLAA; }

// A method that jitters the main view's camera and keeps its camera and depth each frame: SMAA T2x, TAA, an upscaler.
constexpr bool Temporal(Method method) {
  return method == Method::SMAA_T2X || method == Method::TAA || Upscales(method);
}

// The bridge's upscaler (dlaa_bridge.h's UPSCALER_*) for an upscaling method; DLSS for the others.
constexpr uint32_t UpscalerOf(Method method) {
  return Upscales(method) ? static_cast<uint32_t>(method) - static_cast<uint32_t>(Method::DLAA) : dlaa_bridge::UPSCALER_DLSS;
}

// The object motion's types under their old names (the addons' MOTION_SHADERS).
using object_motion::MotionKind;
using object_motion::MotionShader;
using ObjectMotion = object_motion::Shaders;

// A pass of the game that reads the lit scene after the last draw into it (its luma, its tone mappers): its shader, the
// slot and stage it reads the scene at.
struct SceneReader {
  uint32_t shader_hash = 0;
  UINT scene_slot = 0;
  bool compute = false;
  // A tone mapper: only its draws into a display-size target, RGBA16 or SceneReaders::tone_mapper_format, are the main view's
  // (a portrait's are not). Where it reads its black and white points: a 1x1 texture's xy at `points_slot`, or the first two
  // values of its constants at `constant_points_slot`.
  bool tone_mapper = false;
  std::optional<UINT> points_slot = std::nullopt;
  bool constant_points = false;
  UINT constant_points_slot = 1;
  // A pixel shader behind the tone mapper that reads the lit scene again beside render-size textures (Troy's and Pharaoh's
  // glow). It gets the result where this frame has one and never starts the upscaler; cb12 below 100%: xy 0 (the scene is
  // whole), zw the frame's share for the rest.
  bool behind_tone_mapper = false;
};

// The game's scene readers and what its tone mapper's exposure comes from (InstallSceneReaders).
struct SceneReaders {
  std::span<const SceneReader> readers;
  std::span<const uint32_t> points_shaders;  // write the points texture the next frame's tone mapper reads
  std::span<const uint8_t> exposure_shader;  // exposure.cs_5_0.hlsl
  std::span<const uint32_t> late_draws;      // can draw into the scene after its first reader (OnLateSceneDraw)
  // The main view's tone mapper's target beside RGBA16 (Rome II's: R11G11B10_FLOAT).
  DXGI_FORMAT tone_mapper_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
};

// aa_rr_surface_guides.cs_5_0.hlsl, a host's whose solid things lit in their own draw give Ray Reconstruction their own
// surface (surface_export.hpp), set before the device's objects are made; empty: none do.
static std::span<const uint8_t> surface_guides_shader = {};
// aa_rr_guides_last.cs_5_0.hlsl, a host's whose fog lies in the picture Ray Reconstruction gets (64-bit Attila): that fog over
// its two colour guides too. Empty: they stay.
static std::span<const uint8_t> last_guides_shader = {};
// Its test switches, read once. RENODX_TW_RR_FOG_GUIDES=1: the fog, until test F has passed, then on for all (0: the guides without it [NV: RTX
// Remix's and the glTF renderer's]). RENODX_TW_RR_GRAY_GUIDES=1: the forest's bright and gray guide.
struct LastGuides {
  bool fogged = false;
  bool gray = false;
};
inline const LastGuides& LastGuidesAsked() {
  static const LastGuides asked = [] {
    const auto on = [](const wchar_t* name) {
      std::array<wchar_t, 4> value = {};
      GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
      return value[0] == L'1';
    };
    return LastGuides{.fogged = on(L"RENODX_TW_RR_FOG_GUIDES"), .gray = on(L"RENODX_TW_RR_GRAY_GUIDES")};
  }();
  return asked;
}

// aa_dlaa_prepare_depth.cs_5_0.hlsl, a host's whose moving draws write how much further from the camera they were
// (object_motion.hpp KnowsPast), set as that one; empty: the shared motion has x and y alone.
static std::span<const uint8_t> depth_change_shader = {};

// Settings::shine_marks, aa_rr_guides' g_shine_marks: which surfaces get NO_SHINE_MARK (material_id.hlsli).
constexpr uint32_t SHINE_MARKS_NONE = 0;
constexpr uint32_t SHINE_MARKS_NVIDIA = 1;  // no F0
constexpr uint32_t SHINE_MARKS_GAME = 2;    // the game's own factor is 0
// Settings::water_guide's values, aa_rr_guides' g_water_guide (its comment says what each writes).
constexpr uint32_t WATER_GUIDE_NVIDIA = 0;
constexpr uint32_t WATER_GUIDE_CONSTANT = 1;
constexpr uint32_t WATER_GUIDE_FADED = 2;
constexpr uint32_t WATER_GUIDE_WATER_ONLY = 3;  // a test arm: the bed under the water in no guide (black diffuse albedo)

// aa_rr_late_guides.cs_5_0.hlsl, a host's under Settings::late_guides (set before the device's objects are made).
static std::span<const uint8_t> late_guides_shader = {};

// FSR's masks (InstallFsrMasks; empty: a host without them): aa_fsr_masks.cs_5_0.hlsl, and the particles' pixel shaders that write
// their cover to SV_Target1.
static std::span<const uint8_t> fsr_masks_shader = {};
static std::span<const uint32_t> masked_particle_shaders = {};

struct Settings {
  Method method = Method::OFF;
  int quality = 2;               // 0 low, 1 medium, 2 high, 3 ultra
  bool extra_sharpness = false;  // CMAA2's
  float history_weight = 0.9f;   // TAA: the history's share each frame
  float sharpening = 0.25f;      // TAA, SMAA T2x
  float fsr_sharpness = 0.f;     // FSR's RCAS, 0-1 (0: off)
  float dlss_sharpness = 0.f;    // DLSS's, by the host's sharpener (InstallSharpener), 0-1 (0: off)
  uint32_t dlaa_preset = 0;      // DLAA: NVSDK_NGX_DLSS_Hint_Render_Preset (0: NVIDIA's)
  float render_scale = 1.f;      // DLAA below 1: DLSS (the 3D image drawn at this fraction of the display's size)
  bool effects_at_output = true;  // DLSS: the effects' resolutions follow the render scale (frame_history::effect_share)
  bool ray_reconstruction = false;          // DLAA / DLSS: NVIDIA's Ray Reconstruction (guides from the G-buffer)
  uint32_t ray_reconstruction_preset = 0;  // NVSDK_NGX_RayReconstruction_Hint_Render_Preset (0: NVIDIA's)
  // Ray Reconstruction's specular hit distance without this frame's RT reflections: "infinitely far" (dlaa_bridge
  // Prepare's `hit_distance_fill`, D-17 F1; ATN 12-08 Q53: on in every add-on with Ray Reconstruction); off: none.
  bool reflection_distance_hint = true;
  // Path-Traced Torch Light's textures in the set (dlaa_bridge PrepareOptions::torch_di; rt_scene.hpp Configure: the row with
  // a denoiser for it).
  bool torch_di = false;
  // The sun's share out of the torches' memory in the set, and its colour (dlaa_bridge PrepareOptions::sun_share, sun_share_tint).
  bool sun_share = false;
  bool sun_share_tint = false;
  // The scene's middle grey for the paths' firefly filter (middle_grey.hpp; rt_scene.hpp Configure: rays bring light).
  bool middle_grey = false;
  // The smoke's maps for the fog in the set (dlaa_bridge PrepareOptions::fog_smoke; rt_scene.hpp Configure).
  bool fog_smoke = false;
  bool water_lobe = false;  // Far Water From Waves' texture in the set (dlaa_bridge PrepareOptions::water_lobe)
  bool fog_march = false;  // the fog march's picture in the set (dlaa_bridge PrepareOptions::fog_march)
  bool late_light = false;  // late light's textures in the set (dlaa_bridge PrepareOptions::late_light)
  // Torch light for smoke in the set, its cells (dlaa_bridge PrepareOptions::volume_cells; rt_scene.hpp Configure).
  std::array<uint32_t, 3> volume_cells = {};
  bool volume_sun = false;  // the sun's share for smoke alone (PrepareOptions::volume_sun)
  uint32_t volume_quality = 0;  // its quality (RT_VOLUME_*; 0: none), for the cells of `render_size_inputs`
  // The shared inputs at the size the game draws at, below 100 % before the tone mapper (dlaa_bridge PrepareOptions::input_size;
  // Update, SetWillChange, OnReshadePresent). Off: the display's size.
  bool render_size_inputs = false;
  // The ray tracing textures one effect alone fills (dlaa_bridge PrepareOptions::bounce, light_mask, tint).
  bool bounce_textures = true;
  bool light_mask = true;
  bool tint = true;
  uint32_t places = 1;  // the textures of the pixels' places (dlaa_bridge PrepareOptions::places; rt_scene.hpp Configure)
  // The upscaler on the lit scene before the tone mapper, just before the first pass that reads it, so the game's bloom,
  // automatic exposure and tone mapper all read its result at the display's size [NV: DLSS Programming Guide 310.9.16
  // 3.1: in post-processing before tone mapping, as close to its start as possible; DLSS-RR Integration Guide 3.1]. Needs
  // InstallSceneReaders; without it (and off) after the tone mapper, on its output.
  bool before_tone_map = false;
  // After the tone mapper, the square root of its colour for DLSS L, M and Ray Reconstruction (upscaler_feed.hpp
  // SquareRootFeed); off: its light as it is for DLSS and Ray Reconstruction in every mode, for a host whose tone mapper
  // writes linear in every mode (Attila's t00: its DLSS Input row). The hosts without the row keep the root.
  bool tone_mapped_root = true;
  // Before the tone mapper, DLSS's mode (dlaa_bridge::RenderSizesMode): the scene drawn at NGX's own size for it. None
  // (Custom; FSR, XeSS), or no size of NGX's: at `render_scale`.
  std::optional<dlaa_bridge::RenderSizesMode> dlss_mode = std::nullopt;
  // The helper started at the first present with DLSS on, its runtimes made in the menus (dlaa_bridge::WarmAhead); off: at
  // the first battle picture.
  bool warm_ahead = false;
  bool ray_tracing = false;               // DLAA / DLSS: the bridge's ray tracing textures (rt_scene.hpp)
  // DLAA / DLSS: the G-buffer guides for ray tracing's paths (path tracing, reflections) and the reflections' textures.
  bool ray_traced_guides = false;
  // The guides at the ray tracing's trace point too, before its request (TraceGuides; rt_core.hpp TraceTakesGuides says for
  // what), at every method.
  bool trace_guides = false;
  // Ray Reconstruction's guides again before it runs (`late_guides_shader`), where the game drew after the sun light draws:
  // its water (KeepWaterBed: with what shows through it) and what the reflection pass has not seen (KeepReflectionDepth)
  // [NV: DLSS-RR Integration Guide 310.9.16 3.4.1, 3.4.8, 3.4.9: the surface its depth and motion are of]. Off: a host whose
  // G-buffer's later writes are not checked.
  bool late_guides = false;
  // Some of the game's surfaces give off light of their own: Ray Reconstruction gets its own diffuse albedo guide with it (`rr_guides`'
  // u6; dlaa_bridge PrepareOptions::glow_guide). Not with late_guides or a surface_guides_shader: those write the rays' guide alone.
  bool glow_guide = false;
  bool ray_traced_reflections = false;
  // The whole reflections' textures in the set: the game's cube and the surfaces' F0 (dlaa_bridge PrepareOptions::environment,
  // specular_f0; rt_scene.hpp Configure).
  bool whole_reflections = false;
  bool sky_picture = false;  // that cube's texture without them too: NVIDIA's Sky Light
  bool fog_sky = false;  // that cube's texture with room for the one the game's fog reads, without them too: the haze on the Light Bounce's paths
  uint32_t shine_marks = SHINE_MARKS_NONE;  // the guides' marks for those reflections
  float water_roughness = 0.f;  // the guides' least roughness on water (rt_scene's Softer Water Reflections; 0: their own)
  // The guides' roughness by the traced reflections' Squared Lobe (rt_scene Configure; the helper's PATH_SQUARED_LOBE).
  bool reflection_squared_lobe = false;
  // Attila 64: the guides' roughness by the highlight of the game's own torch look instead (rt_scene Configure).
  bool game_shine = false;
  // Ray Reconstruction's specular guide on water: WATER_GUIDE_NVIDIA (the DLSS-RR guide's, Attila 64's default),
  // WATER_GUIDE_CONSTANT (the add-ons without its row) or WATER_GUIDE_FADED.
  uint32_t water_guide = WATER_GUIDE_CONSTANT;
  // Ray Reconstruction gets the lit scene without what is see-through too, before the tone mapper (ColorBefore) [NV: DLSS-RR
  // Integration Guide 310.9.16 3.4.11, "Color Before Transparency", for its presets Default, E and F]. Needs
  // InstallColorBefore.
  bool color_before_transparency = false;
  uint32_t frame_generation = 0;           // DLAA / DLSS: frames shown per rendered frame (2-6; 1 Dynamic; 0 off: frame_generation.hpp)
  uint32_t frame_backend = dlaa_bridge::FG_BACKEND_DLSS;  // which makes them
  uint32_t reflex = 0;        // NVIDIA Reflex: 0 off, 1 on, 2 on + boost (with frame generation: on whatever this is)
  uint32_t frame_limit = 0;   // Reflex's limit, frames per second (0: none)
  uint32_t frame_preset = 0;  // frame generation's NVIDIA preset A-C as 1-3 (0: the driver's)
  bool hud_recomposition = true;
  bool hud_layer = false;         // frame generation gets the HUD's own opacity (frame_generation.hpp HudLayer)
  bool hud_layer_shown = false;   // as it holds in the shown picture (frame_generation.hpp Settings)
  uint32_t frame_debug_view = 0;  // frame generation's: 1 the HUD-less image, 2 the UI layer tinted (0: off)
  bool sdr_output = false;        // the swap chain shows SDR: frame generation's window too
  // DLSS: the textures' levels below 100% (texture_lod_bias.hpp): 0 the game's, 1 as sharp as at the display size, 2
  // one step sharper (NVIDIA's advice), 3 two.
  int texture_lod_bias = 2;
  // DLAA / DLSS (Object Motion Vectors), TAA (TAA Motion Vectors): the units', props' and cloth's own motion
  // (object_motion.hpp redraws them); off, the camera's alone.
  bool object_motion = true;
  // Motion Vector Precision (R-2396; the host's row, DLSS alone): R32G32_FLOAT or R16G16_FLOAT from the in-draw targets
  // to what DLSS gets [NV: DLSS Programming Guide 310.9.16 3.6.1; DLSS-RR Integration Guide 3.4.6] (MotionFormatsFor).
  // UNKNOWN, a host without the row (Thrones' in-draw targets too): the formats before the row, the in-draw targets
  // R32G32_FLOAT, the upscalers R16G16_FLOAT.
  DXGI_FORMAT motion_format = DXGI_FORMAT_UNKNOWN;
  // DLAA / DLSS's Debug View: 0 off, 1 the motion NVIDIA gets, 2 the objects' own (aa_dlaa_finish), 3 no camera motion
  // (the objects' alone: aa_dlaa_prepare), 4 the warp error (last frame's input moved along the motion, minus this one's).
  uint32_t debug_view = 0;
  // The frame's gamma (frame_gamma.hlsli TW_FRAME_GAMMA): 2.2, DLAA's and CMAA2's passes decode and encode at it (aa.hlsli
  // AaFrameGamma22: the frame's own curve with Gamma Correction on); 2, their 2.0.
  float frame_gamma = 2.f;
  // The frame's first tone mapper draw writes linear (Attila's, Thrones' and the Warhammers' t00; rrbi_ G0): SMAA, CMAA2 and
  // DLSS take it as it is (Apply; aaf_ 11-26), FSR and XeSS too (aaf3_ 11-27); Ray Reconstruction stays at `frame_gamma`
  // with `tone_mapped_root`.
  bool linear_frame = false;
  // The After place is the display's encoding, not the tone mapper's light (Rome II: hdr_to_screen, behind its R11G11B10 tone
  // mapper): DLSS Input "After, Linear" decodes it at `frame_gamma` too.
  bool encoded_frame = false;
  // A host wants MainFocalPixels under every method (Small Soldiers as Sprites): the camera uploads are watched and the
  // display's size read under Off, SMAA and CMAA2 too. ours: TAA's camera path (JitterCamera, OnSunDraw's main-view
  // test) kept for one more caller; nothing jittered or written back outside a temporal method (spr_ 3.2).
  bool main_focal = false;
  // A host whose own histories read camera_cut::frame_cut (the AO filter, the reflections' resolve, the Light Bounce, the
  // particle history): the camera uploads are watched and the cut tested under Off, SMAA and CMAA2 too, as main_focal.
  bool camera_cut = false;
};

namespace internal {

// aa.hlsli's aa_settings.
struct ShaderSettings {
  std::array<float, 4> metrics = {};
  float smaa_threshold = 0.f;
  float smaa_search_steps = 0.f;
  float smaa_search_steps_diag = 0.f;
  float smaa_corner_rounding = 0.f;
  float cmaa2_edge_threshold = 0.f;
  float cmaa2_local_contrast = 0.f;
  float cmaa2_simple_shape_blur = 0.f;
  float frame_gamma = 2.f;  // Settings::frame_gamma
  std::array<float, 4> smaa_subsample_indices = {};
  std::array<float, 4> dlaa_debug = {};  // the view, the input size, the colour's encoding for the upscaler
  std::array<float, 4> reconstruction = {};  // x: the limit of Ray Reconstruction's picture (0: none)
};
// aa.hlsli g_dlaa_debug.x's frame without an upscaler's result, and .w's scene light.
constexpr float DLAA_DEBUG_STRETCH = 5.f;
constexpr float DLAA_FEED_SCENE_LIGHT = 2.f;
// The brightest channel of the picture Ray Reconstruction gets, in the scene's middle greys: a guard against lone bright
// pixels [NV: RTXPT 303b408 SampleUI.h:276 DLSSRRBrightnessClampK, its default; Sample.cpp:2277; Docs\intro\step-2.md:177].
// At least 737 times the tone mapper's white. DLSS's guides ask for no limit (DLSS Programming Guide 310.9.16 3.1.2; DLSS-RR
// Integration Guide 3.4.5).
constexpr float RECONSTRUCTION_BRIGHTEST_GREYS = 4096.f;

// aa_rr_guides' b0: which way each pixel looks (the guides of Attila, Pharaoh, Troy and Warhammer II read it; the others ignore it).
struct GuidesCamera {
  std::array<float, 16> inverse_view_projection = {};
  std::array<float, 3> position = {};
  float pixel_angle = 0.f;  // aa_rr_guides_last's gray arm (RENODX_TW_RR_GRAY_GUIDES): a pixel's size one metre away; 0: off
  std::array<float, 2> inverse_render_size = {};
  float water_roughness = 0.f;  // Settings::water_roughness
  uint32_t reflection_squared_lobe = 0;  // Settings::reflection_squared_lobe (Attila's guide; Pharaoh's and Troy's stop before it)
  uint32_t water_guide = WATER_GUIDE_CONSTANT;  // Settings::water_guide (Attila's guide)
  float water_fade_motion = 1.f;  // WATER_GUIDE_FADED's motion to the constant: one display pixel in render pixels
  uint32_t water_census = 0;      // 1: a traced frame's water motion census (u4)
  uint32_t late_layers = 0;       // aa_rr_late_guides: LATE_*; aa_rr_guides_models: WATER_ALONE, GAME_SHINE
  uint32_t shine_marks = SHINE_MARKS_NONE;  // aa_rr_guides_models: Settings::shine_marks
  std::array<uint32_t, 3> padding_end = {};
};
constexpr uint32_t LATE_BED = 1;         // t6-t10 are this frame's (WaterBed)
constexpr uint32_t LATE_SEA = 2;         // b2 and b3 are
constexpr uint32_t LATE_PASS_DEPTH = 4;  // t5 is (Runtime::pass_depth)
constexpr uint32_t LATE_FILLED = 8;      // no reflection wrote the hit distances: they are the sun light draws' (WriteGuides)
constexpr uint32_t LATE_BENT = 16;       // the helper wrote its lobes' normals into the guides: they stay
constexpr uint32_t LATE_RIVER = 64;      // b1 is this frame's (WaterBed)
constexpr uint32_t WATER_ALONE = 32;     // the guides are this frame's sun light draws' already: the water drawn since alone (WriteGuides)
constexpr uint32_t GAME_SHINE = 128;     // Settings::game_shine
static_assert(sizeof(GuidesCamera) == 128 && offsetof(GuidesCamera, shine_marks) == 112 && offsetof(GuidesCamera, water_guide) == 96
              && offsetof(GuidesCamera, water_fade_motion) == 100 && offsetof(GuidesCamera, water_census) == 104);
static_assert(offsetof(GuidesCamera, water_roughness) == dlaa_bridge::RR_LAST_CAMERA * sizeof(float));  // aa_rr_guides_last's part

// aa.hlsli's aa_taa: the cameras in the game's register layout, for places from this frame's eye (CamerasFromEye).
struct TaaCameras {
  std::array<float, 16> view_projection = {};
  std::array<float, 16> inverse_view_projection = {};
  std::array<float, 16> previous_view_projection = {};
};
struct TaaConstants {
  TaaCameras cameras;
  std::array<float, 2> projection_z = {};
  float history_weight = 0.f;
  float reset = 1.f;
  float sharpening = 0.f;
  std::array<float, 2> jitter = {};
  float object_motion = 0.f;  // TAA Motion Vectors on Objects: 1
  std::array<float, 4> census = {};  // x 1: a traced frame's motion census bound at aa_dlaa_prepare's u3
};

// camera_VS_PS's registers (16 bytes each): projection c5-c8, view_projection c9-c12, inv_projection c17-c20,
// inv_view_projection c21-c24, g_screen_size c27, g_viewport_dimensions c29 (size, its reciprocal); the first 30 read
// (Attila's buffer holds 36, Rome II's 35).
constexpr size_t CAMERA_BYTES = 30 * 16;
constexpr size_t PROJECTION = 5;
constexpr size_t VIEW_PROJECTION = 9;
constexpr size_t INVERSE_PROJECTION = 17;
constexpr size_t INVERSE_VIEW_PROJECTION = 21;
constexpr size_t TIME = 26;  // time_in_sec (.x)
constexpr size_t SCREEN_SIZE = 27;
constexpr size_t VIEWPORT = 29;

// A main view camera.
struct Camera {
  std::array<float, 16> view_projection = {};          // without the jitter
  std::array<float, 16> inverse_view_projection = {};  // with it (as the depth was drawn)
  std::array<float, 2> projection_z = {};             // projection _m22, _m32
  std::array<float, 3> position = {};                 // camera_position (c0)
  std::array<float, 16> projection = {};               // without the jitter (Ray Reconstruction's camera)
  std::array<float, 16> inverse_projection = {};
  float time = 0.f;                                   // time_in_sec (the wind's)
  std::array<float, 2> jitter_clip = {};              // the jitter its uploaded rows got: clip x / y per w (0: none)
  bool valid = false;
};

using frame_history::UploadedRowsFromEye;

// A constant buffer that has held the main view's camera, and its last upload's (not valid: another camera since).
struct Upload {
  ID3D11Buffer* buffer = nullptr;
  ComPtr<ID3D11Buffer> held;  // the same: no later buffer gets its address, and with it its camera
  uint64_t frame = 0;         // of its last upload (UPLOAD_FRAMES)
  Camera camera;
};

// SMAA's presets, low to ultra: threshold, search steps, diagonal search steps (none below high), corner rounding
// [REF: smaa/SMAA.hlsl:304-323 SMAA_PRESET_LOW .. ULTRA; Low and Medium set SMAA_DISABLE_CORNER_DETECTION, whose weights
// rounding 100 gives: SMAADetect*CornerPattern's factor stays 1, :1108-1130].
constexpr std::array<std::array<float, 4>, 4> SMAA_PRESETS = {{
    {0.15f, 4.f, 0.f, 100.f},
    {0.1f, 8.f, 0.f, 100.f},
    {0.1f, 16.f, 8.f, 25.f},
    {0.05f, 32.f, 16.f, 25.f},
}};
// CMAA2's presets' edge thresholds, low to ultra [REF: cmaa2/CMAA2.hlsl:140-146 CMAA2_STATIC_QUALITY_PRESET 0-3].
constexpr std::array<float, 4> CMAA2_THRESHOLDS = {0.15f, 0.1f, 0.07f, 0.05f};
constexpr UINT UAV_COUNT = 8;  // CMAA2's u0-u7
constexpr UINT SRV_COUNT = 8;  // TAA's resolve, DLAA's Debug View: t0-t7

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  bool late_scene_draws = false;  // seen on this device: the upscaler's place is the tone mapper's own read (OnLateSceneDraw)
  AskAgain again;  // PrepareSize's storage
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11SamplerState> linear_clamp;
  ComPtr<ID3D11SamplerState> point_clamp;
  ShaderSettings uploaded = {};
  ComPtr<ID3D11ComputeShader> smaa_edges;
  ComPtr<ID3D11ComputeShader> smaa_weights;
  ComPtr<ID3D11ComputeShader> smaa_blend;
  ComPtr<ID3D11ShaderResourceView> area_srv;
  ComPtr<ID3D11ShaderResourceView> search_srv;
  ComPtr<ID3D11ComputeShader> cmaa2_prepare;
  ComPtr<ID3D11ComputeShader> cmaa2_edges;
  ComPtr<ID3D11ComputeShader> cmaa2_args;
  ComPtr<ID3D11ComputeShader> cmaa2_candidates;
  ComPtr<ID3D11ComputeShader> cmaa2_apply;
  ComPtr<ID3D11ComputeShader> cmaa2_resolve;
  ComPtr<ID3D11ComputeShader> taa_resolve;
  ComPtr<ID3D11ComputeShader> taa_sharpen;
  ComPtr<ID3D11ComputeShader> dlaa_prepare;
  ComPtr<ID3D11ComputeShader> dlaa_prepare_depth;  // depth_change_shader
  ComPtr<ID3D11ComputeShader> dlaa_finish;
  ComPtr<ID3D11ComputeShader> rr_guides;  // Ray Reconstruction's guides, written in `guides_frame`
  ComPtr<ID3D11ComputeShader> rr_late_guides;  // late_guides_shader
  ComPtr<ID3D11ComputeShader> rr_surface_guides;  // surface_guides_shader
  ComPtr<ID3D11ComputeShader> rr_last_guides;  // last_guides_shader; null: the card has no typed unordered access loads
  ComPtr<ID3D11Buffer> guides_camera;
  uint64_t guides_frame = UINT64_MAX;
  // The last frame they were written from that frame's sun light draws' G-buffer (OnSunDraw, or TraceGuides at a trace
  // there after the keep): OnSunDraw's write skips then. A trace-point write before the keep (the game's AO pass) does
  // not count: what the game draws into the G-buffer between them (Attila's projected decals) reaches Ray
  // Reconstruction and the paths through the sun light draws' write.
  uint64_t sun_guides_frame = UINT64_MAX;
  // KeepWaterBed: at `frame`'s first water draw the depth before it, the sun light draws' diffuse albedo, specular albedo
  // and roughness guides; the lighting constants of `river_frame`'s first river or plane draw and of `sea_frame`'s first sea or
  // lake draw (Water Clarity makes them different), and that one's own constants.
  struct WaterBed {
    uint64_t frame = UINT64_MAX;
    uint64_t river_frame = UINT64_MAX;
    uint64_t sea_frame = UINT64_MAX;
    std::array<dlaa_bridge::Texture, 4> textures;
    ComPtr<ID3D11Buffer> lighting;
    ComPtr<ID3D11Buffer> sea_lighting;
    ComPtr<ID3D11Buffer> sea;
  } water_bed;
  // Settings::color_before_transparency: `source` (the lit scene) as it was after `frame`'s fog, in its own format, with
  // InstallColorBefore's shaders drawn in again: no see-through layer over the first solid surface, the sky and the fog in it
  // [REF: dxvk-remix a437ee8 composite.comp.slang, its form of the guide's input].
  // For Ray Reconstruction `texture` is the picture shared with the helper itself, for FSR's masks a copy of its own.
  // In the scene's format: the clouds, the sun and the overlay are blended, and where a blend rounds differently Ray Reconstruction
  // takes every cloud for a see-through thing [NV: DLSS-RR Integration Guide 310.9.16 3.4.11, "the same image format"].
  struct ColorBefore {
    uint64_t frame = UINT64_MAX;
    ComPtr<ID3D11Texture2D> source;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
  } color_before;
  // FSR's masks: the share of the lit scene `frame`'s particles leave (R8_UNORM, the display's size; 1: none drawn), and the
  // game's particle blends with that share as their second target.
  struct ParticleCover {
    uint64_t frame = UINT64_MAX;
    std::array<UINT, 2> size = {};  // that it was made for, or could not be (no `rtv` then)
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
  } particle_cover;
  std::vector<std::pair<ComPtr<ID3D11BlendState>, ComPtr<ID3D11BlendState>>> cover_blends;
  dlaa_bridge::Texture mask_exposure;  // the tone mapper's scale for the masks alone, 1x1 (no share: FSR keeps its own exposure)
  ComPtr<ID3D11ComputeShader> fsr_masks;
  // WATER_GUIDE_FADED: the water's motion, made at RewriteGuides as the AA pass makes Ray Reconstruction's (the bridge's
  // size; the bridge's own motion is not written there: the helper's traces read it). Freed under the other guides.
  dlaa_bridge::Texture water_motion;
  // The bridge's size its making failed at: tried once a device and size, not each frame.
  std::array<uint32_t, 3> water_motion_refused = {};  // the size and format that failed
  uint64_t trace_motion_frame = UINT64_MAX;  // the last frame WriteTraceMotion wrote the bridge's motion
  // What its last write was made from, beside the depth (object_motion.hpp undrawn_depth).
  struct TraceMotion {
    struct Inputs {
      TaaConstants taa;
      std::array<float, 4> metrics = {};
      std::array<const ID3D11ShaderResourceView*, 3> object_motion = {};  // compared only
    } inputs;
    bool written = false;  // by the last request; false: the write before it still stood
    bool depth_change = false;  // it has the view depth's change in its z (dlaa_bridge.h RT_SCENE_MOTION_DEPTH)
  } trace_motion;
  bool motion_joined = false;  // WriteMotion's last: made against last frame's camera (else every motion is 0)
  ComPtr<ID3D11Buffer> taa_constants;
  ComPtr<ID3D11ComputeShader> exposure;  // SceneReaders::exposure_shader
  // The target's size and the method: its copy, the result and the method's working storage.
  UINT width = 0;
  UINT height = 0;
  Method method = Method::OFF;
  ComPtr<ID3D11Texture2D> color;
  ComPtr<ID3D11ShaderResourceView> color_srv;
  // DLAA: the tone mapper's output read as it is (no copy into `color`) where it can be: its view, by its texture.
  ComPtr<ID3D11Texture2D> frame_texture;
  ComPtr<ID3D11ShaderResourceView> frame_srv;
  ComPtr<ID3D11Texture2D> result;
  ComPtr<ID3D11UnorderedAccessView> result_uav;
  ComPtr<ID3D11ShaderResourceView> result_srv;  // what the scene's readers get in its place (OnSceneRead)
  // The Debug View's Warp Error: last frame's input (as `color`), made and copied only while that view is on.
  ComPtr<ID3D11Texture2D> warp_history;
  ComPtr<ID3D11ShaderResourceView> warp_history_srv;
  ComPtr<ID3D11UnorderedAccessView> smaa_edges_uav;
  ComPtr<ID3D11ShaderResourceView> smaa_edges_srv;
  ComPtr<ID3D11UnorderedAccessView> smaa_weights_uav;
  ComPtr<ID3D11ShaderResourceView> smaa_weights_srv;
  ComPtr<ID3D11UnorderedAccessView> work_uav;
  ComPtr<ID3D11ShaderResourceView> work_srv;
  // CMAA2's u1-u7: edges, shape candidates, blend locations, blend items, list heads, control, dispatch arguments.
  std::array<ComPtr<ID3D11UnorderedAccessView>, UAV_COUNT - 1> cmaa2_storage;
  ComPtr<ID3D11Buffer> cmaa2_arguments;
  // TAA / SMAA T2x: the results (this frame's and the last, in turn), their distances, the scene's depth copied.
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> history_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> history_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> distance_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> distance_srvs;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  DXGI_FORMAT depth_format = DXGI_FORMAT_UNKNOWN;
  AskAgain depth_again;
  size_t history_index = 0;  // the one written this frame
  bool history_valid = false;
  // DLSS below 100%: the depth stretched for the 3D sprites after the tone mapper (UpscaleDepth; made at its first use,
  // `upscale_tried` then): its own context state, shaders, depth and rasterizer states and constants.
  bool upscale_tried = false;
  ComPtr<ID3DDeviceContextState> upscale_state;
  ComPtr<ID3D11VertexShader> upscale_vertex_shader;
  ComPtr<ID3D11PixelShader> upscale_pixel_shader;
  ComPtr<ID3D11DepthStencilState> upscale_depth_state;
  ComPtr<ID3D11RasterizerState> upscale_rasterizer;
  ComPtr<ID3D11Buffer> upscale_constants;
  ComPtr<ID3D11Buffer> sun_jitter;  // OnSunDiscDraw's, for the sun disc's vertex shader
};

// The tone mapper's black and white points as a frame left them: a 1x1 texture's xy, or constants' first two values.
struct ExposurePoints {
  ComPtr<ID3D11ShaderResourceView> texture;
  ComPtr<ID3D11Buffer> constants;
  uint64_t frame = UINT64_MAX;
  bool drawn = false;  // by the game's own points pass, or constants; else what the tone mapper had bound (ReplaceScene)

  [[nodiscard]] bool Known() const { return texture || constants; }
};

// What the upscaler gets besides the picture: a change starts its history again once (Apply).
struct UpscalerInput {
  upscaler_feed::ColorStage stage = upscaler_feed::ColorStage::TONE_MAPPED;
  bool square_root = false;
  bool exposure = false;
  uint32_t preset = 0;
  float frame_gamma = 0.f;  // after the tone mapper: aa_dlaa_prepare's (Gamma Correction moves it); before it: 0, not read
  DXGI_FORMAT motion_format = DXGI_FORMAT_UNKNOWN;  // the bridge's (Settings::motion_format)

  bool operator==(const UpscalerInput&) const = default;
};

struct Runtime {
  std::shared_mutex mutex;
  Settings settings = {};
  UINT display_width = 0;
  UINT display_height = 0;
  bool logged_unusable = false;
  bool logged_msaa = false;
  bool logged_camera = false;
  uint64_t frame = 0;
  std::array<float, 2> jitter = {};        // pixels, x right, y up
  UINT render_width = 0;                   // DLSS: the 3D image's size (else the display's)
  UINT render_height = 0;
  // The frame `camera` is from: its first sight at the game's AO pass or a sun light draw (NoteCamera), under every watching
  // method and any sample count; `scene_depth` only from a one-sample sun light draw under a temporal method.
  uint64_t camera_frame = UINT64_MAX;
  uint64_t msaa_frame = UINT64_MAX;        // the last frame a sun light draw's depth was the game's MSAA (GameMsaa)
  uint64_t tonemapped_frame = UINT64_MAX;
  // The frame whose 3D part is over: at the upscaler's place before the tone mapper (EvaluateScene), else with the tone
  // mapper. No jitter, scaled viewport or LOD bias after it.
  uint64_t scene_end_frame = UINT64_MAX;
  uint64_t view_3d_frame = UINT64_MAX;     // the tone mapper drew, any method or none (FrameTrace's 3D view)
  uint64_t applied_frame = UINT64_MAX;     // the last frame TAA / SMAA T2x ran
  uint64_t sharpened_frame = UINT64_MAX;   // the last frame the host's sharpener ran
  uint64_t debug_view_frame = UINT64_MAX;  // before the tone mapper: the last frame its Debug View had its turn
  uint64_t upscaled_frame = UINT64_MAX;    // the last frame DLSS answered
  uint64_t fog_numbers_frame = UINT64_MAX;  // the last frame the battle fog's numbers were written (NoteFogNumbers)
  uint64_t depth_upscaled_frame = UINT64_MAX;  // DLSS below 100%: the last frame UpscaleDepth ran
  uint64_t copy_upscaled_frame = UINT64_MAX;   // the same for the scene's depth's copy (Install's full_depth_copy)
  // The upscaler before the tone mapper: this frame's scene (its readers are told by it), whether the result stands in
  // for it and whether the frame was drawn below 100%; a reader's own view until its draw is done; the last frame a reader
  // saw the scene with a camera; this frame only prepares (Update: the size asked for is not drawn yet).
  ComPtr<ID3D11Resource> scene;
  bool scene_replaced = false;
  bool scene_scaled = false;
  ComPtr<ID3D11ShaderResourceView> reader_view;
  uint64_t scene_seen_frame = UINT64_MAX;
  bool scene_waits = false;
  // The shared inputs' size (Update). Below the display's the set is exchanged between two frames: `exchange_frame`, the present that
  // announced it (SetWillChange), is the one that makes it (OnReshadePresent). `held_frames`: frames in a row drawn at the size
  // before while something is not ready. `sizes_known`: NGX's for the mode, or none is needed.
  std::array<UINT, 2> input_size = {};
  uint64_t exchange_frame = UINT64_MAX;
  uint32_t held_frames = 0;
  bool sizes_known = true;
  // The display, the device and the helper `size_asks` counts for.
  std::tuple<UINT, UINT, ID3D11Device5*, uint32_t> sizes_asked_of = {};
  // By feature: the requests of this display the helper answered without NGX's render sizes for it (NGX_SIZE_ASKS).
  std::array<uint32_t, dlaa_bridge::RENDER_SIZES_FEATURES> size_asks = {};
  std::array<uint32_t, 3> no_size_logged = {};  // the mode and the display NGX last had no size for
  // The exposure's points: the last noted and those before; the tone mapper drew and none were noted (AutoExposure then).
  std::array<ExposurePoints, 2> points;
  bool no_points = false;
  middle_grey::Readback grey_readback;
  uint32_t no_grey_frames = 0;  // in a row: the points known, no grey from them
  bool logged_no_grey = false;
  bool logged_points = false;
  std::optional<UpscalerInput> upscaler_input;  // the last evaluation's
  // The set has the texture for ColorBefore (Update: the settings and the upscaler's place alone, not what the helper answers,
  // or a refused Ray Reconstruction would make the set again and again).
  bool color_before_asked = false;
  uint64_t narrow_scene_frames = 0;  // frames in a row whose lit scene was R11G11B10F (PrepareBridge; UPLOAD_FRAMES: it stays it)
  bool logged_color_before = false;  // no copy for an evaluation (until there is one again)
  bool logged_masks = false;         // FSR's masks: made from now on
  bool logged_cover = false;         // the first particle draw with its cover beside the scene (OnMaskedParticleDraw)
  // What a particle draw with the cover beside the scene replaced (OnMaskedParticleDraw).
  struct MaskedDraw {
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11BlendState> blend;
    std::array<float, 4> blend_factor = {};
    UINT sample_mask = 0;
  } masked_draw;
  bool full_depth_copy = false;
  Camera camera;
  Camera previous_camera;
  // Camera cuts (OnSunDraw): the test's rates, the last frame's first main-view sun light draw's time, the first cut
  // logged.
  camera_cut::Tracker cut_tracker;
  std::chrono::steady_clock::time_point last_camera_time;
  bool logged_cut = false;
  // The main view's projection _m11 at its last sun light draw, under any watching method and sample count (MainFocalPixels);
  // kept over frames without one.
  float focal_projection = 0.f;
  std::vector<Upload> uploads;
  ID3D11Buffer* main_camera = nullptr;  // the main view's camera buffer at its last sun light draw (an identity: not held)
  ComPtr<ID3D11Texture2D> scene_depth;
  bool late_motion = false;  // the next WriteTraceMotion writes again, with the late surfaces in the depth (WriteLateGuides)
  // The depth the frame's reflection pass read (KeepReflectionDepth): the game's copy of the G-buffer's, last made right
  // before that pass (Attila's), so the final depth is nearer than it where something was drawn since. The campaign's shroud
  // writes its own depth into that copy later: never farther than the G-buffer's.
  ComPtr<ID3D11ShaderResourceView> pass_depth;
  uint64_t late_draw_frame = UINT64_MAX;  // the last frame with a draw the late guides are for (KeepWaterBed, OnLateDepthDraw)
  // The refraction's texture of the frame's water draws (KeepWaterBed): the game draws it once a frame, before its water.
  ComPtr<ID3D11ShaderResourceView> water_refraction;
  // The G-buffer channels 1-4 (normal, colour, constants, depth) of the frame's first main-view sun light draw, kept under
  // every temporal method in `gbuffer_frame` and held over the next present only: the next frame's trace before its keep
  // (the AO pass, or a sun light draw where rt_scene's hook runs first) reads the same textures (TraceGuides).
  // RewriteSunGuides writes from channels 1-3 too.
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> guides_gbuffer;
  uint64_t gbuffer_frame = UINT64_MAX;
  bool logged_trace_guides = false;  // TraceGuides refused a trace's depth (until it writes again)
  // G-1 (ArmGuidesCheck): armed for the next trace-point write; that write's frame, the bridge's four guides' digests
  // before it (the frame before's) and after it.
  bool guides_check_armed = false;
  uint64_t guides_check_frame = UINT64_MAX;
  std::array<uint64_t, 4> guides_check_before = {};
  std::array<uint64_t, 4> guides_check_trace = {};
  DeviceObjects objects;
};

static Runtime runtime;
// A temporal method, Settings::main_focal or Settings::camera_cut: the camera uploads and the sun light draws are watched
// (else every event returns at once).
static std::atomic_bool camera_watched = false;
// The kept channel 4's texture (Runtime::guides_gbuffer; 0: none) and the destination of the game's copy of it this frame
// (OnCopyResource; 0: none): Attila's and Thrones' AO pass reads that copy.
static std::atomic<uintptr_t> kept_depth = 0;
static std::atomic<uintptr_t> depth_copy = 0;
// Settings::before_tone_map for this frame (OnSceneRead), and whether the tone mapper's points are noted for it.
static std::atomic_bool before_tone_map = false;
static std::atomic_bool exposure_wanted = false;
// Runtime::color_before_asked and Ray Reconstruction runs, or FSR's masks: the frame's copy is made (OnFogDrawn,
// OnDrawnBeforeTransparency).
static std::atomic_bool color_before_wanted = false;
// The tone mapper's points noted for the paths' firefly filter (Settings::middle_grey) and Ray Reconstruction's limit too.
static std::atomic_bool grey_wanted = false;
// FSR runs and takes masks (Shared::fsr_inputs): the particles' cover is drawn and the masks are made (InstallFsrMasks).
static std::atomic_bool masks_wanted = false;
// The display's width << 32 | height at the last present (0: no method that reads it), for the settings of the next one.
static std::atomic<uint64_t> display_size = 0;
// The host's sharpener (InstallSharpener).
static std::atomic<void (*)(ID3D11DeviceContext*, ID3D11Texture2D*, float)> sharpener = nullptr;
static SceneReaders scene_readers;
// DLSS: this frame's 3D span (present to Runtime::scene_end_frame) draws at the render size: viewports and scissors at the
// display's size (or a power-of-two fraction of it) at 0, 0 scaled, and the main camera's viewport dimensions. The
// game's post passes take their texture coordinates from the pixel position and the screen size (the tone mapper:
// g_screen_size.zw x vpos), so the image stays in the targets' top-left corner, which DLSS then upscales.
static std::atomic_bool scaling = false;
// The main view's viewport bound now (DLSS: scaled from the display's size) and whether its textures are biased
// (texture_lod_bias.hpp).
static std::atomic_bool main_view = false;
static std::atomic_bool lod_biased = false;
// DLSS: the last viewports and scissor rectangles scaled and the game's own (put back after the tone mapper: the game
// draws on without binding them again, Rome II's lens flares; Attila's lens flare and unit markers kept the scissor).
template <typename T>
struct BoundScaled {
  std::mutex mutex;
  uint32_t count = 0;
  std::array<T, 16> scaled = {};
  std::array<T, 16> original = {};
};
static BoundScaled<reshade::api::viewport> bound_viewports;
static BoundScaled<reshade::api::rect> bound_scissors;
// A camera buffer this thread mapped for writing, and where.
static thread_local ID3D11Buffer* mapped_buffer = nullptr;
static thread_local std::byte* mapped_data = nullptr;

// DLSS: a viewport or scissor length in the 3D span, the display's or a power-of-two fraction of it (half-size and
// smaller passes), as the same fraction of the render size.
inline bool ScaledLength(float length, UINT display, UINT render, float* scaled) {
  for (UINT shift = 0; shift <= 4; ++shift) {
    if (length == static_cast<float>(display >> shift)) {
      *scaled = static_cast<float>(std::max(render >> shift, 1u));
      return true;
    }
  }
  return false;
}

// The game's immediate D3D11 context behind a command list; null: another.
inline ID3D11DeviceContext* ImmediateContext(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  return (native != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) ? native : nullptr;
}

// A constant buffer that may hold a camera.
inline bool CameraSized(ID3D11Buffer* buffer) {
  if (buffer == nullptr) return false;
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  return (desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 && desc.ByteWidth >= CAMERA_BYTES && desc.ByteWidth <= 4096;
}

using frame_history::Inverse;

// aa_dlaa_prepare's and aa_taa_resolve's cameras: a pixel's place from its depth, then where both frames' cameras see it. They
// use the place for nothing else, so it is taken from `camera`'s eye (frame_history::RowsFromEye): from the map's origin
// float32 rounds a moving camera's motion by up to 0.14 pixels at 1 km (tw_before_tonemap B18). In doubles, the inverse
// of the rows with the jitter (as the depth was drawn); the game's matrices where the eye or the inverse is none.
inline TaaCameras CamerasFromEye(const Camera& camera, const Camera& previous) {
  const auto rows = frame_history::RowsFromEye(camera.view_projection, camera.position);
  auto jittered = rows;
  for (size_t component = 0; component < 4; ++component) {
    jittered[component] += camera.jitter_clip[0] * rows[12 + component];
    jittered[4 + component] += camera.jitter_clip[1] * rows[12 + component];
  }
  const auto inverse = Inverse(std::span<const double, 16>(jittered));
  if (!inverse || !std::ranges::all_of(camera.position, [](float axis) { return std::isfinite(axis); })) {
    return {
        .view_projection = camera.view_projection,
        .inverse_view_projection = camera.inverse_view_projection,
        .previous_view_projection = previous.view_projection,
    };
  }
  return {
      .view_projection = frame_history::Stored(rows),
      .inverse_view_projection = frame_history::Stored(*inverse),
      .previous_view_projection = frame_history::Stored(frame_history::RowsFromEye(previous.view_projection, camera.position)),
  };
}

// An upload into `buffer` (`data`: at least CAMERA_BYTES): the main view's camera noted and jittered; true: `data`
// changed.
inline bool JitterCamera(ID3D11Buffer* buffer, std::byte* data) {
#if defined(RENODX_TW_TRACED_GI_FORM)
  light_bounce::CameraUploaded(buffer);
#endif
  std::array<float, CAMERA_BYTES / 4> c;
  std::memcpy(c.data(), data, CAMERA_BYTES);
  const auto reg = [&](size_t index, size_t component) -> float& { return c[index * 4 + component]; };
  const std::unique_lock lock(runtime.mutex);
  auto upload = std::ranges::find(runtime.uploads, buffer, &Upload::buffer);
  const bool display_viewport = runtime.display_width != 0
                                && reg(VIEWPORT, 0) == static_cast<float>(runtime.display_width)
                                && reg(VIEWPORT, 1) == static_cast<float>(runtime.display_height);
  // DLSS: in the 3D span every camera of the display's screen with its viewport at the display's size or a
  // power-of-two fraction of it (the main view's, its passes', half-size views') gets that fraction of the render size,
  // as its viewports (so the main camera's jitter below is in render pixels too).
  float scaled_width = 0.f;
  float scaled_height = 0.f;
  const bool scaled = scaling.load(std::memory_order_relaxed) && runtime.scene_end_frame != runtime.frame
                      && reg(SCREEN_SIZE, 0) == static_cast<float>(runtime.display_width)
                      && reg(SCREEN_SIZE, 1) == static_cast<float>(runtime.display_height)
                      && ScaledLength(reg(VIEWPORT, 0), runtime.display_width, runtime.render_width, &scaled_width)
                      && ScaledLength(reg(VIEWPORT, 1), runtime.display_height, runtime.render_height, &scaled_height);
  if (scaled) {
    reg(VIEWPORT, 0) = scaled_width;
    reg(VIEWPORT, 1) = scaled_height;
    reg(VIEWPORT, 2) = 1.f / scaled_width;
    reg(VIEWPORT, 3) = 1.f / scaled_height;
  }
  // A perspective projection (its last column 0, 0, 1, 0) with the display's viewport.
  if (reg(PROJECTION + 3, 0) != 0.f || reg(PROJECTION + 3, 1) != 0.f || reg(PROJECTION + 3, 2) != 1.f
      || reg(PROJECTION + 3, 3) != 0.f || !display_viewport) {
    if (upload != runtime.uploads.end()) upload->camera.valid = false;
    if (scaled) {
      std::memcpy(data, c.data(), CAMERA_BYTES);
    }
    return scaled;
  }
  if (upload == runtime.uploads.end()) {
    upload = runtime.uploads.insert(runtime.uploads.end(), Upload{.buffer = buffer, .held = buffer});
    if (!runtime.logged_camera) {
      renodx::utils::log::i("[Total War] Anti-aliasing: the main view's camera found.");
      runtime.logged_camera = true;
    }
  }
  upload->frame = runtime.frame;
  auto& camera = upload->camera;
  std::copy_n(c.begin() + VIEW_PROJECTION * 4, 16, camera.view_projection.begin());
  camera.position = {reg(0, 0), reg(0, 1), reg(0, 2)};
  std::copy_n(c.begin() + PROJECTION * 4, 16, camera.projection.begin());
  std::copy_n(c.begin() + INVERSE_PROJECTION * 4, 16, camera.inverse_projection.begin());
  camera.projection_z = {reg(PROJECTION + 2, 2), reg(PROJECTION + 2, 3)};
  camera.time = reg(TIME, 0);
  camera.valid = true;
  camera.jitter_clip = {};
  if (runtime.scene_end_frame == runtime.frame || (runtime.jitter[0] == 0.f && runtime.jitter[1] == 0.f)) {
    std::copy_n(c.begin() + INVERSE_VIEW_PROJECTION * 4, 16, camera.inverse_view_projection.begin());
    if (scaled) {
      std::memcpy(data, c.data(), CAMERA_BYTES);
    }
    return scaled;
  }
  // Clip x / y move by the jitter x w: in the projection (column 0 / 1, row 2) and the view-projection (+ x its w).
  const float jitter_x = 2.f * runtime.jitter[0] / reg(VIEWPORT, 0);
  const float jitter_y = 2.f * runtime.jitter[1] / reg(VIEWPORT, 1);
  reg(PROJECTION, 2) += jitter_x;
  reg(PROJECTION + 1, 2) += jitter_y;
  for (size_t component = 0; component < 4; ++component) {
    reg(VIEW_PROJECTION, component) += jitter_x * reg(VIEW_PROJECTION + 3, component);
    reg(VIEW_PROJECTION + 1, component) += jitter_y * reg(VIEW_PROJECTION + 3, component);
  }
  camera.jitter_clip = {jitter_x, jitter_y};
  // The inverses again, in doubles: float32 cofactors of rows that hold the map's coordinates put every place a pixel shows 5 to
  // 40 mm off at 200 m, the whole frame the same way. Stored as the game reads them, the most of it is about halved, a single
  // frame can be worse (places from the camera have none of it: UploadedRowsFromEye).
  const auto invert = [&](size_t from, size_t to) {
    std::array<double, 16> rows;
    std::copy_n(&c[from * 4], rows.size(), rows.begin());
    if (const auto inverse = Inverse(rows)) {
      std::ranges::copy(frame_history::Stored(*inverse), &c[to * 4]);
    }
  };
  invert(PROJECTION, INVERSE_PROJECTION);
  invert(VIEW_PROJECTION, INVERSE_VIEW_PROJECTION);
  std::copy_n(c.begin() + INVERSE_VIEW_PROJECTION * 4, 16, camera.inverse_view_projection.begin());
  std::memcpy(data, c.data(), CAMERA_BYTES);
  return true;
}

inline void OnMapBufferRegion(reshade::api::device* device, reshade::api::resource resource, uint64_t offset, uint64_t,
                              reshade::api::map_access access, void** data) {
  reflex::internal::OnFrameCall(device);
  if (!camera_watched.load(std::memory_order_relaxed) || access == reshade::api::map_access::read_only || offset != 0
      || data == nullptr || *data == nullptr) {
    return;
  }
  // The flag is the D3D11 device's: another API's device in the same process (an overlay, a second route) is not.
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* buffer = reinterpret_cast<ID3D11Buffer*>(resource.handle);
  if (!CameraSized(buffer)) return;
  mapped_buffer = buffer;
  mapped_data = static_cast<std::byte*>(*data);
}

// Before the native Unmap, while the pointer is still valid.
inline void OnUnmapBufferRegion(reshade::api::device*, reshade::api::resource resource) {
  if (mapped_buffer == nullptr || mapped_buffer != reinterpret_cast<ID3D11Buffer*>(resource.handle)) return;
  JitterCamera(mapped_buffer, mapped_data);
  mapped_buffer = nullptr;
  mapped_data = nullptr;
}

// UpdateSubresource: the main camera's uploaded jittered instead (true: the game's update skipped).
inline bool OnUpdateBufferRegion(reshade::api::device* device, const void* data, reshade::api::resource resource,
                                 uint64_t offset, uint64_t size) {
  reflex::internal::OnFrameCall(device);
  if (!camera_watched.load(std::memory_order_relaxed) || data == nullptr || offset != 0) return false;
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  auto* buffer = reinterpret_cast<ID3D11Buffer*>(resource.handle);
  if (!CameraSized(buffer)) return false;
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  if (size != UINT64_MAX && size < desc.ByteWidth) return false;
  std::vector<std::byte> copy(desc.ByteWidth);
  std::memcpy(copy.data(), data, copy.size());
  if (!JitterCamera(buffer, copy.data())) return false;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  ComPtr<ID3D11DeviceContext> context;
  native->GetImmediateContext(context.GetAddressOf());
  context->UpdateSubresource(buffer, 0, nullptr, copy.data(), 0, 0);
  return true;
}

inline void OnBindViewports(reshade::api::command_list* cmd_list, uint32_t first, uint32_t count,
                            const reshade::api::viewport* viewports) {
  reflex::internal::OnFrameCall(cmd_list);
  const bool scaled_frame = scaling.load(std::memory_order_relaxed);
  if ((!scaled_frame && !lod_biased.load(std::memory_order_relaxed)) || count == 0 || count > 16) {
    main_view.store(false, std::memory_order_relaxed);
    return;
  }
  std::array<reshade::api::viewport, 16> scaled = {};
  bool changed = false;
  bool main = false;
  {
    const std::shared_lock lock(runtime.mutex);
    // The main view: its first viewport the display's (scaled to the render size below), until the 3D part ends.
    main = runtime.scene_end_frame != runtime.frame && first == 0 && viewports[0].x == 0.f && viewports[0].y == 0.f
           && viewports[0].width == static_cast<float>(runtime.display_width)
           && viewports[0].height == static_cast<float>(runtime.display_height);
    for (uint32_t index = 0; scaled_frame && index < count; ++index) {
      scaled[index] = viewports[index];
      auto& viewport = scaled[index];
      float width = 0.f;
      float height = 0.f;
      if (viewport.x == 0.f && viewport.y == 0.f
          && ScaledLength(viewport.width, runtime.display_width, runtime.render_width, &width)
          && ScaledLength(viewport.height, runtime.display_height, runtime.render_height, &height)) {
        viewport.width = width;
        viewport.height = height;
        changed = true;
      }
    }
  }
  main_view.store(main, std::memory_order_relaxed);
  if (changed) {
    cmd_list->bind_viewports(first, count, scaled.data());
    if (first == 0) {
      const std::unique_lock viewport_lock(bound_viewports.mutex);
      bound_viewports.count = count;
      std::copy_n(scaled.begin(), count, bound_viewports.scaled.begin());
      std::copy_n(viewports, count, bound_viewports.original.begin());
    }
  }
}

// Every present: the texture LOD bias for the next frames' main view while an upscaler runs, at 100% too: log2 of render /
// display width, minus the choice's steps for sharper (texture_lod_bias::SharperSteps, XeSS one less; off: none) [NV: DLSS
// Programming Guide 310.9.16 3.5: log2(render / display) - 1, -1 for DLAA], and whether the module tracks the samplers.
inline void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain*, const reshade::api::rect*,
                      const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  float bias = 0.f;
  {
    const std::shared_lock lock(runtime.mutex);
    const int choice = runtime.settings.texture_lod_bias;
    const bool upscaled = Upscales(runtime.settings.method) && runtime.upscaled_frame != UINT64_MAX
                          && runtime.upscaled_frame + 1 >= runtime.frame;
    if (choice != 0 && runtime.display_width != 0 && (upscaled || runtime.render_width < runtime.display_width)) {
      bias = std::log2(static_cast<float>(runtime.render_width) / static_cast<float>(runtime.display_width))
             - texture_lod_bias::SharperSteps(choice, runtime.settings.method == Method::XESS);
    }
  }
  lod_biased.store(bias != 0.f, std::memory_order_relaxed);
  texture_lod_bias::SetTracking(queue, bias != 0.f);
  texture_lod_bias::SetBias(bias);
}

inline void OnBindScissorRects(reshade::api::command_list* cmd_list, uint32_t first, uint32_t count,
                               const reshade::api::rect* rects) {
  if (!scaling.load(std::memory_order_relaxed) || count == 0 || count > 16) return;
  std::array<reshade::api::rect, 16> scaled = {};
  bool changed = false;
  {
    const std::shared_lock lock(runtime.mutex);
    for (uint32_t index = 0; index < count; ++index) {
      scaled[index] = rects[index];
      auto& rect = scaled[index];
      float right = 0.f;
      float bottom = 0.f;
      if (rect.left == 0 && rect.top == 0
          && ScaledLength(static_cast<float>(rect.right), runtime.display_width, runtime.render_width, &right)
          && ScaledLength(static_cast<float>(rect.bottom), runtime.display_height, runtime.render_height, &bottom)) {
        rect.right = static_cast<int32_t>(right);
        rect.bottom = static_cast<int32_t>(bottom);
        changed = true;
      }
    }
  }
  if (changed) {
    cmd_list->bind_scissor_rects(first, count, scaled.data());
    if (first == 0) {
      const std::unique_lock scissor_lock(bound_scissors.mutex);
      bound_scissors.count = count;
      std::copy_n(scaled.begin(), count, bound_scissors.scaled.begin());
      std::copy_n(rects, count, bound_scissors.original.begin());
    }
  }
}

// A traced frame's census: `count` zeroed counts behind a raw UAV for a shader's InterlockedAdds; null (marked in the
// trace as `what`'s failure) when it cannot be made.
inline ComPtr<ID3D11UnorderedAccessView> CensusUav(ID3D11Device* device, UINT count, std::string_view what) {
  const D3D11_BUFFER_DESC census_desc = {.ByteWidth = count * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC census_view = {
      .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
      .Buffer = {.FirstElement = 0, .NumElements = count, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  const std::vector<uint32_t> zeros(count, 0u);
  const D3D11_SUBRESOURCE_DATA zero_data = {.pSysMem = zeros.data()};
  ComPtr<ID3D11Buffer> census;
  ComPtr<ID3D11UnorderedAccessView> uav;
  if (FAILED(device->CreateBuffer(&census_desc, &zero_data, census.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(census.Get(), &census_view, uav.GetAddressOf()))) {
    frame_trace::Mark(std::format("{}: its counts could not be made", what));
    return nullptr;
  }
  return uav;
}

// CensusUav's counts, read back at once (the GPU waited for); empty (marked in the trace as `what`'s failure) when not.
inline std::vector<uint32_t> ReadCensus(ID3D11DeviceContext* native, ID3D11UnorderedAccessView* uav, std::string_view what) {
  ComPtr<ID3D11Resource> census;
  uav->GetResource(census.GetAddressOf());
  ComPtr<ID3D11Buffer> buffer;
  D3D11_BUFFER_DESC desc = {};
  if (SUCCEEDED(census.As(&buffer))) buffer->GetDesc(&desc);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING,
                                          .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  if (buffer && SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf()))) {
    native->CopyResource(staging.Get(), buffer.Get());
  }
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (!staging || FAILED(native->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    frame_trace::Mark(std::format("{}: its counts could not be read", what));
    return {};
  }
  const auto* counts = static_cast<const uint32_t*>(mapped.pData);
  std::vector<uint32_t> read(counts, counts + desc.ByteWidth / 4);
  native->Unmap(staging.Get(), 0);
  return read;
}

// Far Water From Waves (its host sets both, water_builds.hpp): this frame's lobe of the rivers (null: none), and it cleaned by the G-buffer.
static ID3D11ShaderResourceView* (*water_lobe)() = nullptr;
static void (*clean_water_lobe)(ID3D11DeviceContext* native, ID3D11ShaderResourceView* colour, ID3D11ShaderResourceView* material) = nullptr;

// The G-buffer guides (aa_rr_guides into the bridge's) from the main view's G-buffer channels 1-3 (`gbuffer`), the
// compute bindings it changes put back, over the render size. `water_motion` (RewriteGuides under WATER_GUIDE_FADED: the water's motion, its
// t3; else null): Faded's fade, and on a traced frame the water's motion census (u4) into one trace line. `targets`
// (G-1's scratch textures; null: the bridge's guides) in the bridge's guides' order and formats. `drawn_depth` (Apply under
// Settings::late_guides: the frame's final depth): aa_rr_late_guides instead. False: not
// single-sampled 2D views (nothing written).
inline bool WriteGuides(ID3D11DeviceContext* native, const std::array<ID3D11ShaderResourceView*, 3>& gbuffer,
                        ID3D11ShaderResourceView* water_motion = nullptr,
                        const std::array<ID3D11UnorderedAccessView*, 4>* targets = nullptr,
                        ID3D11ShaderResourceView* drawn_depth = nullptr) {
  constexpr UINT VIEWS = 11;
  constexpr UINT STORAGE = 7;
  constexpr UINT CONSTANTS = 4;
  const bool single_sample = std::ranges::all_of(gbuffer, [](ID3D11ShaderResourceView* view) {
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
    if (view != nullptr) view->GetDesc(&view_desc);
    return view != nullptr && view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D;
  });
  if (!single_sample) return false;
#if defined(RENODX_TW_TRACED_GI_FORM) || defined(RENODX_TW_SKIN_STENCIL)
  // The game's stencil as it is now (the skin; the water drawn over it since): its texture may be the game's target here. And the sun
  // the rays take, for the skin it lights.
  constexpr UINT MODEL_SLOT = 11;  // aa_rr_guides.cs game_stencil, rt_sun
  constexpr UINT MODEL_VIEWS = 2;
  const OutputsOff outputs_off(native);
  std::array<ID3D11ShaderResourceView*, MODEL_VIEWS> game_model_views = {};
  native->CSGetShaderResources(MODEL_SLOT, MODEL_VIEWS, game_model_views.data());
  const std::array<ID3D11ShaderResourceView*, MODEL_VIEWS> model_views = {
      material_id::Stencil(runtime.objects.device.Get(), runtime.guides_gbuffer[3].Get()), dlaa_bridge::bridge.rt_sun.srv.Get()};
  native->CSSetShaderResources(MODEL_SLOT, MODEL_VIEWS, model_views.data());
  constexpr UINT LOBE_SLOT = 13;  // aa_rr_guides.cs water_lobe
  ComPtr<ID3D11ShaderResourceView> game_lobe_slot;
  native->CSGetShaderResources(LOBE_SLOT, 1, game_lobe_slot.GetAddressOf());
  auto* const lobe = (water_lobe != nullptr ? water_lobe() : nullptr);
  native->CSSetShaderResources(LOBE_SLOT, 1, &lobe);
#endif
  auto& bridge = dlaa_bridge::bridge;
  ComPtr<ID3D11ComputeShader> game_shader;
  native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
  std::array<ID3D11ShaderResourceView*, VIEWS> game_views = {};
  native->CSGetShaderResources(0, VIEWS, game_views.data());
  std::array<ID3D11UnorderedAccessView*, STORAGE> game_uavs = {};
  native->CSGetUnorderedAccessViews(0, STORAGE, game_uavs.data());
  std::array<ID3D11Buffer*, CONSTANTS> game_constants = {};
  native->CSGetConstantBuffers(0, CONSTANTS, game_constants.data());
  ComPtr<ID3D11SamplerState> game_sampler;
  native->CSGetSamplers(0, 1, game_sampler.GetAddressOf());
  constexpr std::string_view CENSUS = "water motion census";
  ComPtr<ID3D11UnorderedAccessView> census;
  if (water_motion != nullptr && frame_trace::Tracing()) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    census = CensusUav(device.Get(), 9, CENSUS);
  }
  const auto& water_bed = runtime.objects.water_bed;
  uint32_t late_layers = 0;
  if (drawn_depth != nullptr) {
    late_layers = (runtime.pass_depth ? LATE_PASS_DEPTH : 0u)
                  | ((water_bed.frame == runtime.frame && runtime.settings.water_guide != WATER_GUIDE_WATER_ONLY) ? LATE_BED : 0u)
                  | (water_bed.sea_frame == runtime.frame ? LATE_SEA : 0u)
                  | (water_bed.river_frame == runtime.frame ? LATE_RIVER : 0u)
                  | ((bridge.hit_distance_filled && !bridge.hit_distance_written) ? LATE_FILLED : 0u)
                  | (bridge.normals_bent ? LATE_BENT : 0u);
  } else if (targets == nullptr && runtime.objects.sun_guides_frame == runtime.frame
             && (bridge.hit_distance_filled || bridge.hit_distance_written || !bridge.hit_distance_fill)) {
    late_layers = WATER_ALONE;
  }
  const GuidesCamera guides_camera = {
      .inverse_view_projection = runtime.camera.inverse_view_projection,
      .position = runtime.camera.position,
      .inverse_render_size = {1.f / static_cast<float>(runtime.render_width), 1.f / static_cast<float>(runtime.render_height)},
      .water_roughness = runtime.settings.water_roughness,
      .reflection_squared_lobe = runtime.settings.reflection_squared_lobe ? 1u : 0u,
      .water_guide = runtime.settings.water_guide,
      // d_water_1210 4.11 item 2: Faded's end at one display pixel a frame (measured at 100%: 1 render pixel there).
      .water_fade_motion = static_cast<float>(runtime.render_width) / static_cast<float>(runtime.display_width),
      .water_census = census ? 1u : 0u,
      .late_layers = late_layers | (runtime.settings.game_shine ? GAME_SHINE : 0u),
      .shine_marks = runtime.settings.shine_marks,
  };
  native->UpdateSubresource(runtime.objects.guides_camera.Get(), 0, nullptr, &guides_camera, 0, 0);
  std::array<ID3D11UnorderedAccessView*, STORAGE> guides = {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(),
                                                            bridge.normals.uav.Get(), bridge.roughness.uav.Get(), census.Get()};
  if (targets != nullptr) {
    std::ranges::copy(*targets, guides.begin());
  } else if (drawn_depth == nullptr && bridge.rr_diffuse_albedo.uav) {
    guides[6] = bridge.rr_diffuse_albedo.uav.Get();
  } else {
    // Attila's shader has the F0 there; no game has both (PrepareBridge asserts it).
    guides[6] = bridge.specular_f0.uav.Get();
  }
  std::array<ID3D11ShaderResourceView*, VIEWS> inputs = {gbuffer[0], gbuffer[1], gbuffer[2], water_motion};
  std::array<ID3D11Buffer*, CONSTANTS> constants = {runtime.objects.guides_camera.Get()};
#if defined(RENODX_TW_TRACED_GI_FORM)
  // What a pixel's hit distance is without a reflection traced there (the shader's u5), before this frame's reflections; a
  // frame that has theirs keeps them, one whose shared paths brought them too (the water's guides come after its bounce).
  // Evaluate's own fill is then not needed.
  if (drawn_depth == nullptr && targets == nullptr && bridge.hit_distance_fill && !bridge.hit_distance_written
      && bridge.unified_frame == UINT32_MAX) {
    guides[5] = bridge.rr_hit_distance.uav.Get();
    bridge.hit_distance_filled = true;
  }
#endif
  if (drawn_depth != nullptr) {
    if (bridge.hit_distance_written || bridge.hit_distance_filled) guides[5] = bridge.rr_hit_distance.uav.Get();
    inputs[4] = drawn_depth;
    inputs[5] = runtime.pass_depth.Get();
    for (size_t index = 0; index < water_bed.textures.size(); ++index) inputs[6 + index] = water_bed.textures[index].srv.Get();
    inputs[10] = runtime.water_refraction.Get();
    native->CSSetSamplers(0, 1, runtime.objects.linear_clamp.GetAddressOf());
    constants[1] = water_bed.lighting.Get();
    constants[2] = water_bed.sea.Get();
    constants[3] = water_bed.sea_lighting.Get();
  }
  constexpr std::array<UINT, STORAGE> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
  native->CSSetShader((drawn_depth != nullptr ? runtime.objects.rr_late_guides : runtime.objects.rr_guides).Get(), nullptr, 0);
  native->CSSetShaderResources(0, VIEWS, inputs.data());
  native->CSSetUnorderedAccessViews(0, STORAGE, guides.data(), KEEP_COUNTS.data());
  native->CSSetConstantBuffers(0, CONSTANTS, constants.data());
  native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);
  native->CSSetShader(game_shader.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, CONSTANTS, game_constants.data());
  native->CSSetSamplers(0, 1, game_sampler.GetAddressOf());
  native->CSSetShaderResources(0, VIEWS, game_views.data());
  native->CSSetUnorderedAccessViews(0, STORAGE, game_uavs.data(), KEEP_COUNTS.data());
  for (auto* view : game_views) {
    if (view != nullptr) view->Release();
  }
  for (auto* uav : game_uavs) {
    if (uav != nullptr) uav->Release();
  }
  for (auto* buffer : game_constants) {
    if (buffer != nullptr) buffer->Release();
  }
  if (census) {
    if (const std::vector<uint32_t> counts = ReadCensus(native, census.Get(), CENSUS); counts.size() == 9) {
      frame_trace::Mark(std::format(
          "{} (Faded's motion; {} x {} render pixels, 1 display pixel = {:.4f} render pixels), water "
          "pixels by display pixels a frame: 0 {}, (0, 0.1) {}, [0.1, 0.25) {}, [0.25, 0.5) {}, [0.5, 1) {}, [1, 2) {}, "
          "[2, 4) {}, >= 4 {}, non-finite {}",
          CENSUS, runtime.render_width, runtime.render_height, guides_camera.water_fade_motion, counts[0], counts[1], counts[2],
          counts[3], counts[4], counts[5], counts[6], counts[7], counts[8]));
    }
  }
#if defined(RENODX_TW_TRACED_GI_FORM) || defined(RENODX_TW_SKIN_STENCIL)
  native->CSSetShaderResources(MODEL_SLOT, MODEL_VIEWS, game_model_views.data());
  for (auto* view : game_model_views) {
    if (view != nullptr) view->Release();
  }
  native->CSSetShaderResources(LOBE_SLOT, 1, game_lobe_slot.GetAddressOf());
#endif
  return true;
}

// G-1's digests (FNV-1a 64 over the render size's pixels, row by row) of the guides' four textures in WriteGuides' order (diffuse albedo,
// specular albedo, normals, roughness); 0: one not read.
inline std::array<uint64_t, 4> GuidesDigests(ID3D11DeviceContext* native, const std::array<ID3D11Texture2D*, 4>& textures) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  std::array<uint64_t, 4> digests = {};
  for (size_t index = 0; index < textures.size(); ++index) {
    D3D11_TEXTURE2D_DESC desc = {};
    textures[index]->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) continue;
    native->CopyResource(staging.Get(), textures[index]);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(native->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) continue;
    const uint32_t row_bytes = reshade::api::format_row_pitch(static_cast<reshade::api::format>(desc.Format), std::min(desc.Width, runtime.render_width));
    const UINT rows = std::min(desc.Height, runtime.render_height);
    uint64_t digest = 0xcbf29ce484222325ull;
    for (UINT row = 0; row < rows; ++row) {
      const auto* bytes = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch);
      for (uint32_t offset = 0; offset < row_bytes; ++offset) digest = (digest ^ bytes[offset]) * 0x100000001b3ull;
    }
    native->Unmap(staging.Get(), 0);
    digests[index] = digest;
  }
  return digests;
}

// A camera's view = inverse projection x view-projection (the registers' matrices act on column vectors): its rows 0-2
// the camera's axes. The camera cut's poses (OnSunDraw), Ray Reconstruction's and frame generation's cameras (Apply).
inline std::array<float, 16> CameraView(const Camera& camera) {
  std::array<float, 16> view = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) {
        view[row * 4 + column] += camera.inverse_projection[row * 4 + k] * camera.view_projection[k * 4 + column];
      }
    }
  }
  return view;
}

// The frame's first sight of the main view's camera (`camera`; OnSunDraw, NoteMainCamera): whether it jumped from the
// last frame's (camera_cut.hpp: a minimap click, a unit card, a settlement list; or by the engine's own word for this
// frame), told before any pass that keeps a history runs (camera_cut::frame_cut). The clock is read on every frame's
// first, joined or not, so a test never spans a gap. RENODX_TW_TEST_CAMERA_CUT (test runs; unset as players get it):
// "off" the old rule (CUT-G2's control: no cut by either), "log:<file>" one TSV line per frame (CUT-G1's data;
// tw_camera_cut replays it). Under the lock.
inline void NoteCamera(const Camera& camera) {
  static const std::wstring cut_switch = [] {
    std::array<wchar_t, 1024> value = {};
    const DWORD length =
        GetEnvironmentVariableW(L"RENODX_TW_TEST_CAMERA_CUT", value.data(), static_cast<DWORD>(value.size()));
    return std::wstring(value.data(), (length < value.size() ? length : 0));
  }();
  static std::ofstream cut_log = (cut_switch.starts_with(L"log:")
                                      ? std::ofstream(std::filesystem::path(cut_switch.substr(4)))
                                      : std::ofstream());
  const auto now = std::chrono::steady_clock::now();
  const float seconds = std::chrono::duration<float>(now - runtime.last_camera_time).count();
  runtime.last_camera_time = now;
  const bool joined = runtime.camera_frame + 1 == runtime.frame && runtime.camera.valid;
  camera_cut::Measure measure = {};
  camera_cut::Pose previous_pose = {};
  camera_cut::Pose pose = {};
  if (!joined) {
    runtime.cut_tracker = {};
  } else if (cut_switch != L"off") {
    const auto pose_of = [](const Camera& seen) {
      const std::array<float, 16> view = CameraView(seen);
      camera_cut::Pose camera_pose = {.position = seen.position};
      for (size_t row = 0; row < 3; ++row) {
        camera_pose.axes[row] = {view[row * 4], view[row * 4 + 1], view[row * 4 + 2]};
      }
      return camera_pose;
    };
    previous_pose = pose_of(runtime.camera);
    pose = pose_of(camera);
    measure = camera_cut::Test(previous_pose, pose, seconds, camera_cut::move_limit.load(std::memory_order_relaxed),
                               &runtime.cut_tracker);
  }
  // Taken in every frame, so an old word never waits for a later one.
  const camera_cut::EngineCut engine_cut =
      camera_cut::TakeEngineCut(static_cast<uint32_t>(runtime.frame), GetCurrentThreadId(), (joined ? &measure : nullptr),
                                dlaa_bridge::bridge.metres_per_unit);
  const bool engine_told = engine_cut == camera_cut::EngineCut::CUT && cut_switch != L"off";
  const bool cut = measure.cut || engine_told;
  if (joined && cut_switch != L"off") {
    if (frame_trace::Tracing()) {
      frame_trace::Mark(std::format("camera: moved {:.3f}, turned {:.3f} degrees, cut {}", measure.move,
                                    measure.turn_degrees, (cut ? "yes" : "no")));
    }
    // The first cut of a session, later ones with Log Details: an event, never a per-frame line.
    if (cut && (!runtime.logged_cut || dlaa_bridge::bridge.details)) {
      const char* teller = "its jump";
      if (engine_told) {
        teller = (measure.cut ? "the engine and its jump" : "the engine");
      }
      renodx::utils::log::i(std::format(
          "[Total War] Anti-aliasing: a camera cut (moved {:.1f} m, turned {:.1f} degrees; told by {}): the anti-aliasing / "
          "upscaler / frame generation history and the add-on's own start again there.",
          measure.move * dlaa_bridge::bridge.metres_per_unit, measure.turn_degrees, teller));
      runtime.logged_cut = true;
    }
    // An engine's word that is not used, once a session.
    static bool unused_logged = false;
    if (!unused_logged
        && (engine_cut == camera_cut::EngineCut::OTHER_FRAME || engine_cut == camera_cut::EngineCut::OTHER_THREAD)) {
      unused_logged = true;
      renodx::utils::log::w(std::format(
          "[Total War] Anti-aliasing: the engine told a camera cut {}: not used, the camera's own jump decides (said once)",
          (engine_cut == camera_cut::EngineCut::OTHER_FRAME ? "after its frame's camera was read"
                                                            : "on another thread than the one that draws")));
    }
  }
  if (cut_log.is_open()) {
    // frame, joined, seconds, the previous and this pose (position, right, up, forward), move, turn, the jump test's cut,
    // the engine's word (camera_cut::EngineCut) and what came with it on this thread (camera_cut::EngineJump: serial,
    // place, target; 0 without a word): shortest round-trip floats, so the replay recomputes every decision of the test
    // bit for bit.
    std::string line = std::format("{}\t{}\t{}", runtime.frame, (joined ? 1 : 0), seconds);
    for (const camera_cut::Pose* logged : {&previous_pose, &pose}) {
      line += std::format("\t{}\t{}\t{}", logged->position[0], logged->position[1], logged->position[2]);
      for (const auto& axis : logged->axes) {
        line += std::format("\t{}\t{}\t{}", axis[0], axis[1], axis[2]);
      }
    }
    line += std::format("\t{}\t{}\t{}\t{}", measure.move, measure.turn_degrees, (measure.cut ? 1 : 0),
                        static_cast<uint32_t>(engine_cut));
    camera_cut::EngineJump jump = {};
    if (engine_cut != camera_cut::EngineCut::NONE && engine_cut != camera_cut::EngineCut::OTHER_THREAD) {
      jump = camera_cut::engine_jump;
    }
    line += std::format("\t{}", jump.serial);
    for (const std::array<float, 3>& point : {jump.place, jump.target}) {
      line += std::format("\t{}\t{}\t{}", point[0], point[1], point[2]);
    }
    cut_log << line << '\n'
            << std::flush;
  }
  camera_cut::frame_cut.store(cut, std::memory_order_relaxed);
  if (cut) {
    camera_cut::untold_cut.store(true, std::memory_order_relaxed);
  }
  runtime.previous_camera = runtime.camera;
  runtime.camera_frame = runtime.frame;
}

// The sun light draws (the main view's lighting): the main view's focal (any method, any sample count); its camera (one
// the uploads noted) and, at the frame's first, the camera cut (any watching method, any sample count); under a temporal
// method also the depth-stencil buffer (the display's size, one sample) for this frame.
constexpr auto OnSunDraw = []<typename T, typename Context>(
                               Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (!camera_watched.load(std::memory_order_relaxed)) return {};
    auto* native = ImmediateContext(command.cmd_list);
    if (native == nullptr) return {};
    const auto& sun_draw = command.template GetCallbackData<T>();
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
    ComPtr<ID3D11DepthStencilView> depth_stencil;
    native->OMGetRenderTargets(0, nullptr, depth_stencil.GetAddressOf());
    if (!camera || !depth_stencil) return {};
    ComPtr<ID3D11Resource> resource;
    depth_stencil->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return {};
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const std::unique_lock lock(runtime.mutex);
    const auto upload = std::ranges::find(runtime.uploads, camera.Get(), &Upload::buffer);
    const bool is_main_view = upload != runtime.uploads.end() && upload->camera.valid
                              && desc.Width == runtime.display_width && desc.Height == runtime.display_height;
    // deviation: from TAA's rule (one-sample depth), the main view's focal is kept under the game's MSAA, because a
    // projection needs no 1-sample depth.
    if (is_main_view) {
      runtime.focal_projection = upload->camera.projection[5];
      if (runtime.camera_frame != runtime.frame) {
        NoteCamera(upload->camera);
      }
      runtime.camera = upload->camera;
    }
    const bool temporal = Temporal(runtime.settings.method);
    if (temporal && desc.SampleDesc.Count != 1) {
      runtime.msaa_frame = runtime.frame;
      if (!runtime.logged_msaa) {
        renodx::utils::log::w("[Total War] Anti-aliasing: the game's MSAA is on: turn the in-game anti-aliasing off for "
                              "TAA / SMAA T2x / DLAA / DLSS.");
        runtime.logged_msaa = true;
      }
    }
    if (!is_main_view || desc.SampleDesc.Count != 1) return {};
    // The frame's first: its G-buffer channels 1-4 kept (normal, colour, constants: each game's aa_rr_guides reads what its
    // G-buffer keeps there; the depth), before the method's and the guides' returns (d_r1994 4.2 step 0).
    if (runtime.gbuffer_frame != runtime.frame) {
      std::array<ID3D11ShaderResourceView*, 4> gbuffer = {};
      native->PSGetShaderResources(sun_draw.gbuffer_slot, 4, gbuffer.data());
      for (size_t index = 0; index < gbuffer.size(); ++index) runtime.guides_gbuffer[index].Attach(gbuffer[index]);
      runtime.gbuffer_frame = runtime.frame;
      ComPtr<ID3D11Resource> depth;
      if (runtime.guides_gbuffer[3]) {
        runtime.guides_gbuffer[3]->GetResource(depth.GetAddressOf());
      }
      const auto kept = reinterpret_cast<uintptr_t>(depth.Get());
      if (kept_depth.exchange(kept, std::memory_order_relaxed) != kept) {
        depth_copy.store(0, std::memory_order_relaxed);
      }
      // G-1 (d_r1994 9; ArmGuidesCheck) after an armed trace-point write this frame: the guides written again from the
      // kept channels into scratch textures, their digests against that write's (bar: normals, diffuse albedo and
      // roughness equal; a difference names a G-buffer write between the trace point and the sun light draws, or, in the
      // normals' skin bit, a sun or a camera that moved between them). Its
      // must-fail control, read first: the same from a scratch copy of channel 1 with one texel's bytes inverted (the
      // game's G-buffer untouched), whose normals digest must differ from the trace-point write's, else G-1 is VOID.
      // Printed, no bar: specular albedo (the trace point's had the frame before's camera) and the bridge's guides
      // before the trace-point write against the second write (the moving-camera form). Into the log.
      if (runtime.guides_check_frame == runtime.frame) {
        runtime.guides_check_frame = UINT64_MAX;
        auto& bridge = dlaa_bridge::bridge;
        ComPtr<ID3D11Device> device;
        native->GetDevice(device.GetAddressOf());
        const std::array<ID3D11Texture2D*, 4> guides = {bridge.diffuse_albedo.texture.Get(), bridge.specular_albedo.texture.Get(),
                                                        bridge.normals.texture.Get(), bridge.roughness.texture.Get()};
        std::array<ComPtr<ID3D11Texture2D>, 4> scratch;
        std::array<ComPtr<ID3D11UnorderedAccessView>, 4> scratch_uavs;
        bool made = true;
        for (size_t index = 0; index < guides.size() && made; ++index) {
          D3D11_TEXTURE2D_DESC guide_desc = {};
          guides[index]->GetDesc(&guide_desc);
          guide_desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
          guide_desc.MiscFlags = 0;
          made = SUCCEEDED(device->CreateTexture2D(&guide_desc, nullptr, scratch[index].GetAddressOf()))
                 && SUCCEEDED(device->CreateUnorderedAccessView(scratch[index].Get(), nullptr, scratch_uavs[index].GetAddressOf()));
        }
        // The control's channel 1: the kept one copied, the render's middle texel read through a staging texel, inverted.
        ComPtr<ID3D11Resource> normal;
        runtime.guides_gbuffer[0]->GetResource(normal.GetAddressOf());
        ComPtr<ID3D11Texture2D> normal_texture;
        D3D11_TEXTURE2D_DESC normal_desc = {};
        if (SUCCEEDED(normal.As(&normal_texture))) {
          normal_texture->GetDesc(&normal_desc);
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC normal_view_desc = {};
        runtime.guides_gbuffer[0]->GetDesc(&normal_view_desc);
        D3D11_TEXTURE2D_DESC control_desc = normal_desc;
        control_desc.Usage = D3D11_USAGE_DEFAULT;
        control_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        control_desc.CPUAccessFlags = 0;
        control_desc.MiscFlags = 0;
        D3D11_TEXTURE2D_DESC texel_desc = control_desc;
        texel_desc.Width = 1;
        texel_desc.Height = 1;
        texel_desc.MipLevels = 1;
        texel_desc.ArraySize = 1;
        texel_desc.Usage = D3D11_USAGE_STAGING;
        texel_desc.BindFlags = 0;
        texel_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> control;
        ComPtr<ID3D11ShaderResourceView> control_view;
        ComPtr<ID3D11Texture2D> texel;
        made = made && normal_texture && SUCCEEDED(device->CreateTexture2D(&control_desc, nullptr, control.GetAddressOf()))
               && SUCCEEDED(device->CreateShaderResourceView(control.Get(), &normal_view_desc, control_view.GetAddressOf()))
               && SUCCEEDED(device->CreateTexture2D(&texel_desc, nullptr, texel.GetAddressOf()));
        const UINT x = runtime.render_width / 2;
        const UINT y = runtime.render_height / 2;
        const D3D11_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (made) {
          native->CopyResource(control.Get(), normal_texture.Get());
          native->CopySubresourceRegion(texel.Get(), 0, 0, 0, 0, control.Get(), 0, &box);
        }
        if (!made || FAILED(native->Map(texel.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
          renodx::utils::log::w("[Total War] G-1: its scratch textures could not be made or read: not run.");
        } else {
          const uint32_t texel_bytes = std::min(reshade::api::format_row_pitch(static_cast<reshade::api::format>(normal_desc.Format), 1), 16u);
          std::array<uint8_t, 16> inverted = {};
          std::memcpy(inverted.data(), mapped.pData, texel_bytes);
          native->Unmap(texel.Get(), 0);
          for (uint8_t& byte : inverted) byte = static_cast<uint8_t>(~byte);
          native->UpdateSubresource(control.Get(), 0, &box, inverted.data(), texel_bytes, texel_bytes);
          const std::array<ID3D11UnorderedAccessView*, 4> targets = {scratch_uavs[0].Get(), scratch_uavs[1].Get(), scratch_uavs[2].Get(),
                                                                     scratch_uavs[3].Get()};
          const std::array<ID3D11Texture2D*, 4> written = {scratch[0].Get(), scratch[1].Get(), scratch[2].Get(), scratch[3].Get()};
          WriteGuides(native, {runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get(), runtime.guides_gbuffer[2].Get()}, nullptr, &targets);
          const std::array<uint64_t, 4> second = GuidesDigests(native, written);
          WriteGuides(native, {control_view.Get(), runtime.guides_gbuffer[1].Get(), runtime.guides_gbuffer[2].Get()}, nullptr, &targets);
          const std::array<uint64_t, 4> mutated = GuidesDigests(native, written);
          const auto& trace = runtime.guides_check_trace;
          const auto& before = runtime.guides_check_before;
          const bool valid = mutated[2] != trace[2];
          const bool equal = second[0] == trace[0] && second[2] == trace[2] && second[3] == trace[3];
          renodx::utils::log::i(std::format(
              "[Total War] G-1 frame {}: control (channel 1's texel {}, {} inverted) normals {:016x}, the trace point's {:016x}: {}.",
              runtime.frame, x, y, mutated[2], trace[2], valid ? "differ (valid)" : "equal: G-1 VOID"));
          renodx::utils::log::i(std::format(
              "[Total War] G-1 frame {}: {} (normals, diffuse albedo, roughness: trace point {:016x} {:016x} {:016x}, first sun light "
              "draw {:016x} {:016x} {:016x}{}). Printed: specular albedo {}; the frame before's normals {:016x} {} the sun light "
              "draw's (the moving-camera form).",
              runtime.frame, !valid ? "VOID" : (equal ? "PASS" : "FAIL"), trace[2], trace[0], trace[3], second[2], second[0], second[3],
              equal ? "" : ": a G-buffer write between the trace point and the sun light draws", (second[1] == trace[1]) ? "equal" : "differs",
              before[2], (before[2] == second[2]) ? "equal to" : "differs from"));
        }
      }
    }
    if (!temporal) return {};
    runtime.main_camera = camera.Get();
    runtime.scene_depth = texture;
    object_motion::NoteSceneDepth(texture.Get());
#if defined(RENODX_TW_TRACED_GI_FORM)
    // The Light Bounce composite's lighting models (this callback runs before the Light Bounce's own on the draw), only where
    // it can take the draw.
    if (light_bounce::internal::takes_runs.load(std::memory_order_relaxed)) {
      // Not runtime.objects.device: PrepareDevice sets it after these draws, so the first 3D frame has none yet.
      ComPtr<ID3D11Device> device;
      native->GetDevice(device.GetAddressOf());
      material_id::Write(native, device.Get(), runtime.guides_gbuffer[3].Get(), {runtime.render_width, runtime.render_height});
    }
#endif
    // Ray Reconstruction's and the paths' guides from the kept channels, once a frame.
    auto& objects = runtime.objects;
    auto& bridge = dlaa_bridge::bridge;
    if (!Upscales(runtime.settings.method) || !(runtime.settings.ray_reconstruction || runtime.settings.ray_traced_guides)
        || objects.sun_guides_frame == runtime.frame || !objects.rr_guides || !bridge.guides) {
      return {};
    }
    if (WriteGuides(native, {runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get(), runtime.guides_gbuffer[2].Get()})) {
      objects.guides_frame = runtime.frame;
      objects.sun_guides_frame = runtime.frame;
    }
    return {};
  }
};

// The game's copy of the kept channel 4 (Attila's AO pass reads a copy of the depth-stencil buffer made just before it):
// its destination this frame, for TraceGuides and DepthCopySource; anything else copied into it: it is that copy no more.
inline bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource dest) {
  reflex::internal::OnFrameCall(cmd_list);
  const uintptr_t kept = kept_depth.load(std::memory_order_relaxed);
  if (kept != 0 && source.handle == kept) {
    depth_copy.store(dest.handle, std::memory_order_relaxed);
  } else if (dest.handle == depth_copy.load(std::memory_order_relaxed)) {
    depth_copy.store(0, std::memory_order_relaxed);
  }
  auto& undrawn_depth = object_motion::internal::undrawn_depth;
  if (dest.handle == reinterpret_cast<uint64_t>(undrawn_depth.load(std::memory_order_relaxed))) {
    undrawn_depth.store(nullptr, std::memory_order_relaxed);
  }
  return false;
}

// The device's shaders, samplers and SMAA's textures; false: not available.
inline bool PrepareDevice(ID3D11Device* device) {
  auto& objects = runtime.objects;
  if (objects.device.Get() == device) return static_cast<bool>(objects.settings);
  objects = {};
  objects.device = device;
  const auto compute = [&](const auto& code, ComPtr<ID3D11ComputeShader>* shader) {
    return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const auto sampler = [&](D3D11_FILTER filter, ComPtr<ID3D11SamplerState>* state) {
    const D3D11_SAMPLER_DESC desc = {
        .Filter = filter,
        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .ComparisonFunc = D3D11_COMPARISON_NEVER,
        .MaxLOD = D3D11_FLOAT32_MAX,
    };
    return SUCCEEDED(device->CreateSamplerState(&desc, state->GetAddressOf()));
  };
  const auto lookup = [&](UINT width, UINT height, DXGI_FORMAT format, const unsigned char* bytes, UINT pitch,
                          ComPtr<ID3D11ShaderResourceView>* srv) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = width,
        .Height = height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_IMMUTABLE,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
    };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes, .SysMemPitch = pitch};
    ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, srv->GetAddressOf()));
  };
  const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(ShaderSettings), .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC taa_desc = {.ByteWidth = sizeof(TaaConstants), .Usage = D3D11_USAGE_DEFAULT,
                                      .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC guides_camera_desc = {.ByteWidth = sizeof(GuidesCamera), .Usage = D3D11_USAGE_DEFAULT,
                                                .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC sun_jitter_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const bool made = compute(__aa_smaa_edges, &objects.smaa_edges) && compute(__aa_smaa_weights, &objects.smaa_weights)
                    && compute(__aa_smaa_blend, &objects.smaa_blend) && compute(__aa_cmaa2_prepare, &objects.cmaa2_prepare)
                    && compute(__aa_cmaa2_edges, &objects.cmaa2_edges) && compute(__aa_cmaa2_args, &objects.cmaa2_args)
                    && compute(__aa_cmaa2_candidates, &objects.cmaa2_candidates)
                    && compute(__aa_cmaa2_apply, &objects.cmaa2_apply)
                    && compute(__aa_cmaa2_resolve, &objects.cmaa2_resolve)
                    && compute(__aa_taa_resolve, &objects.taa_resolve) && compute(__aa_taa_sharpen, &objects.taa_sharpen)
                    && compute(__aa_dlaa_prepare, &objects.dlaa_prepare) && compute(__aa_dlaa_finish, &objects.dlaa_finish)
#if defined(RENODX_TW_TRACED_GI_FORM)
                    && compute(__aa_rr_guides_models, &objects.rr_guides)
#else
                    && compute(__aa_rr_guides, &objects.rr_guides)
#endif
                    && (late_guides_shader.empty() || compute(late_guides_shader, &objects.rr_late_guides))
                    && (fsr_masks_shader.empty() || compute(fsr_masks_shader, &objects.fsr_masks))
                    && (surface_guides_shader.empty() || compute(surface_guides_shader, &objects.rr_surface_guides))
                    && (depth_change_shader.empty() || compute(depth_change_shader, &objects.dlaa_prepare_depth))
                    && sampler(D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, &objects.linear_clamp)
                    && sampler(D3D11_FILTER_MIN_MAG_MIP_POINT, &objects.point_clamp)
                    && lookup(AREATEX_WIDTH, AREATEX_HEIGHT, DXGI_FORMAT_R8G8_UNORM, areaTexBytes, AREATEX_PITCH,
                              &objects.area_srv)
                    && lookup(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, DXGI_FORMAT_R8_UNORM, searchTexBytes, SEARCHTEX_PITCH,
                              &objects.search_srv)
                    && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()))
                    && SUCCEEDED(device->CreateBuffer(&taa_desc, nullptr, objects.taa_constants.GetAddressOf()))
                    && SUCCEEDED(device->CreateBuffer(&guides_camera_desc, nullptr, objects.guides_camera.GetAddressOf()))
                    && SUCCEEDED(device->CreateBuffer(&sun_jitter_desc, nullptr, objects.sun_jitter.GetAddressOf()))
                    && (scene_readers.exposure_shader.empty() || compute(scene_readers.exposure_shader, &objects.exposure));
  if (!made) {
    renodx::utils::log::w("[Total War] Anti-aliasing: could not create its shaders or textures.");
    objects = {};
    objects.device = device;
  } else if (!last_guides_shader.empty()) {
    // Not one of the above: it reads what it writes. A card without such loads refuses it, and the guides' format is asked for by itself:
    // it is not in the set that comes with them [Microsoft: "Typed unordered access view (UAV) loads", D3D11: "optionally and individually"].
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 guide = {.InFormat = DXGI_FORMAT_R11G11B10_FLOAT};
    if (FAILED(device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &guide, sizeof(guide)))
        || (guide.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD) == 0
        || FAILED(device->CreateComputeShader(last_guides_shader.data(), last_guides_shader.size(), nullptr, objects.rr_last_guides.ReleaseAndGetAddressOf()))) {
      renodx::utils::log::i("[Total War] Anti-aliasing: this GPU can not read a texture while it writes it: no fog in Ray Reconstruction's guides.");
    }
  }
  return made;
}

// PrepareSize's storage let go (the shaders stay).
inline void ReleaseStorage() {
  auto& objects = runtime.objects;
  objects.width = 0;
  objects.water_motion = {};
  objects.color.Reset();
  objects.color_srv.Reset();
  objects.frame_texture.Reset();
  objects.frame_srv.Reset();
  objects.result.Reset();
  objects.result_uav.Reset();
  objects.result_srv.Reset();
  objects.warp_history.Reset();
  objects.warp_history_srv.Reset();
  objects.smaa_edges_uav.Reset();
  objects.smaa_edges_srv.Reset();
  objects.smaa_weights_uav.Reset();
  objects.smaa_weights_srv.Reset();
  objects.work_uav.Reset();
  objects.work_srv.Reset();
  objects.cmaa2_storage = {};
  objects.cmaa2_arguments.Reset();
  objects.history_uavs = {};
  objects.history_srvs = {};
  objects.distance_uavs = {};
  objects.distance_srvs = {};
  objects.depth.Reset();
  objects.depth_srv.Reset();
  objects.depth_format = DXGI_FORMAT_UNKNOWN;
  objects.history_valid = false;
}

// The storage for `method` on a `width` x `height` RGBA16 target; false: not available. The frame and the result in one
// format of their own: a typeless target's would make all of it again at each of a frame's two callers.
inline bool PrepareSize(ID3D11Device* device, UINT width, UINT height, Method method) {
  auto& objects = runtime.objects;
  // One that could not be made: at once at another size or method, on another device or once the method was off, else after a wait.
  if (objects.width == width && objects.height == height && objects.method == method) {
    if (objects.result) return true;
    if (objects.again.Waits(runtime.frame)) return false;
  } else {
    objects.again = {};
  }
  ReleaseStorage();
  // A texture with a float view (`uav` / `srv` null: no such view).
  const auto texture = [&](UINT texture_width, UINT texture_height, DXGI_FORMAT texture_format, DXGI_FORMAT view_format,
                           ComPtr<ID3D11Texture2D>* made, ComPtr<ID3D11UnorderedAccessView>* uav,
                           ComPtr<ID3D11ShaderResourceView>* srv) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = texture_width,
        .Height = texture_height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = texture_format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = static_cast<UINT>((uav != nullptr ? D3D11_BIND_UNORDERED_ACCESS : 0)
                                       | (srv != nullptr ? D3D11_BIND_SHADER_RESOURCE : 0)),
    };
    ComPtr<ID3D11Texture2D> local;
    ComPtr<ID3D11Texture2D>* target = (made != nullptr ? made : std::addressof(local));
    if (FAILED(device->CreateTexture2D(&desc, nullptr, target->GetAddressOf()))) return false;
    if (uav != nullptr) {
      const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = view_format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      if (FAILED(device->CreateUnorderedAccessView(target->Get(), &view, uav->GetAddressOf()))) return false;
    }
    if (srv != nullptr) {
      const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
          .Format = view_format,
          .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
          .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
      };
      if (FAILED(device->CreateShaderResourceView(target->Get(), &view, srv->GetAddressOf()))) return false;
    }
    return true;
  };
  // A buffer of `count` elements of `stride` bytes (raw: 4-byte words) for unordered access.
  const auto buffer = [&](UINT count, UINT stride, bool raw, UINT extra_flags, const void* initial,
                          ComPtr<ID3D11UnorderedAccessView>* uav, ComPtr<ID3D11Buffer>* made) {
    const D3D11_BUFFER_DESC desc = {
        .ByteWidth = count * stride,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        .MiscFlags = (raw ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) | extra_flags,
        .StructureByteStride = (raw ? 0 : stride),
    };
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = initial};
    ComPtr<ID3D11Buffer> local;
    ComPtr<ID3D11Buffer>* target = (made != nullptr ? made : std::addressof(local));
    if (FAILED(device->CreateBuffer(&desc, (initial != nullptr ? &data : nullptr), target->GetAddressOf()))) return false;
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {
        .Format = (raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN),
        .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.FirstElement = 0, .NumElements = (raw ? count * stride / 4 : count),
                   .Flags = static_cast<UINT>(raw ? D3D11_BUFFER_UAV_FLAG_RAW : 0)},
    };
    return SUCCEEDED(device->CreateUnorderedAccessView(target->Get(), &view, uav->GetAddressOf()));
  };
  // CMAA2's sizes as its sample's (enough for dense foliage), its edges two pixels per texel.
  const UINT half_width = (width + 1) / 2;
  const UINT pixels = width * height;
  constexpr std::array<UINT, 16> ZEROS = {};
  auto& storage = objects.cmaa2_storage;
  // An upscaler reads the frame itself (Apply): no copy of it.
  bool made =
      (Upscales(method)
       || texture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.color, nullptr, &objects.color_srv))
      && texture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.result, &objects.result_uav,
                 &objects.result_srv);
  if (method == Method::SMAA || method == Method::SMAA_T2X) {
    made = made
           && texture(width, height, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_UNORM, nullptr, &objects.smaa_edges_uav,
                      &objects.smaa_edges_srv)
           && texture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr,
                      &objects.smaa_weights_uav, &objects.smaa_weights_srv);
  }
  if (method == Method::SMAA_T2X || method == Method::TAA) {
    // SMAA T2x's SMAA result (the working copy), the histories and distances.
    made = made
           && texture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr,
                      &objects.work_uav, &objects.work_srv);
    for (size_t index = 0; made && index < 2; ++index) {
      made = texture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr,
                     &objects.history_uavs[index], &objects.history_srvs[index])
             && texture(width, height, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, nullptr, &objects.distance_uavs[index],
                        &objects.distance_srvs[index]);
    }
  } else if (method == Method::CMAA2) {
    made = made
           && texture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr,
                      &objects.work_uav, &objects.work_srv)
           && texture(half_width, height, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8_UINT, nullptr, &storage[0], nullptr)
           && buffer(pixels / 4, 4, false, 0, nullptr, &storage[1], nullptr)
           && buffer((pixels + 3) / 6, 4, false, 0, nullptr, &storage[2], nullptr)
           && buffer(pixels / 2, 8, false, 0, nullptr, &storage[3], nullptr)
           && texture(half_width, (height + 1) / 2, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT, nullptr, &storage[4],
                      nullptr)
           && buffer(16, 4, true, 0, ZEROS.data(), &storage[5], nullptr)
           && buffer(4, 4, true, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, nullptr, &storage[6], &objects.cmaa2_arguments);
  }
  if (made) {
    objects.again = {};
  } else {
    if (objects.again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Anti-aliasing: could not create its textures (", width, " x ", height, "): off until it can.");
    }
    ReleaseStorage();
  }
  objects.width = width;
  objects.height = height;
  objects.method = method;
  return made;
}

// The scene's depth copied (`source`: the main view's depth-stencil buffer) for TAA / SMAA T2x; null: unusable.
inline ID3D11ShaderResourceView* CopyDepth(ID3D11Device* device, ID3D11DeviceContext* native, ID3D11Texture2D* source) {
  auto& objects = runtime.objects;
  D3D11_TEXTURE2D_DESC desc = {};
  source->GetDesc(&desc);
  if (desc.Width != objects.width || desc.Height != objects.height) {
    // Once a pair of sizes: TAA, SMAA T2x and DLAA / DLSS are off while it lasts.
    static std::array<uint32_t, 4> logged_sizes = {};
    if (const std::array<uint32_t, 4> sizes = {desc.Width, desc.Height, objects.width, objects.height}; sizes != logged_sizes) {
      logged_sizes = sizes;
      renodx::utils::log::w(std::format("[Total War] Anti-aliasing: the scene's depth is {}x{}, the frame {}x{}: not applied.", desc.Width,
                                        desc.Height, objects.width, objects.height));
    }
    return nullptr;
  }
  if (objects.depth_format != desc.Format) {
    objects.depth_again = {};
  }
  if (objects.depth_format != desc.Format || (!objects.depth_srv && !objects.depth_again.Waits(runtime.frame))) {
    objects.depth.Reset();
    objects.depth_srv.Reset();
    objects.depth_format = desc.Format;
    const auto [typeless, view_format] = frame_history::DepthFormats(desc.Format);
    D3D11_TEXTURE2D_DESC copy_desc = desc;
    copy_desc.Format = typeless;
    copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy_desc.CPUAccessFlags = 0;
    copy_desc.MiscFlags = 0;
    copy_desc.Usage = D3D11_USAGE_DEFAULT;
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
        .Format = view_format,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
    };
    const bool made = (typeless != DXGI_FORMAT_UNKNOWN)
                      && SUCCEEDED(device->CreateTexture2D(&copy_desc, nullptr, objects.depth.GetAddressOf()))
                      && SUCCEEDED(device->CreateShaderResourceView(objects.depth.Get(), &view_desc, objects.depth_srv.GetAddressOf()));
    if (made) {
      objects.depth_again = {};
    } else {
      objects.depth.Reset();
      objects.depth_srv.Reset();
    }
    if (made || objects.depth_again.Failed(runtime.frame)) {
      renodx::utils::log::i("[Total War] Anti-aliasing: the scene's depth (format ", static_cast<int>(desc.Format), ") ",
                            (made ? "copied for TAA." : "could not be copied: off until it can."));
    }
  }
  if (!objects.depth_srv) return nullptr;
  native->CopyResource(objects.depth.Get(), source);
  return objects.depth_srv.Get();
}

// DLSS below 100%, after the tone mapper: the scene's depth (`depth` through `view`) holds the render size's picture in
// its top-left corner while the game draws its 3D sprites at the display's size against it (the unit markers above the
// units: they failed where the corner's picture stood). It is stretched over the whole target (nearest; depth_upscale.ps
// from a copy, depth always written, stencil kept) in a context state of its own.
inline void UpscaleDepth(ID3D11DeviceContext* native, ID3D11DepthStencilView* view, ID3D11Texture2D* depth) {
  auto& objects = runtime.objects;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11Device1> device1;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(device.As(&device1)) || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  if (!objects.upscale_tried) {
    objects.upscale_tried = true;
    const D3D_FEATURE_LEVEL level = device1->GetFeatureLevel();
    const UINT state_flags = ((device1->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0
                                  ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED
                                  : 0);
    const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL,
                                                 .DepthFunc = D3D11_COMPARISON_ALWAYS};
    const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device1->CreateDeviceContextState(state_flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr,
                                                 objects.upscale_state.GetAddressOf()))
        || FAILED(device1->CreateVertexShader(__depth_upscale_vs.data(), __depth_upscale_vs.size(), nullptr,
                                              objects.upscale_vertex_shader.GetAddressOf()))
        || FAILED(device1->CreatePixelShader(__depth_upscale.data(), __depth_upscale.size(), nullptr, objects.upscale_pixel_shader.GetAddressOf()))
        || FAILED(device1->CreateDepthStencilState(&depth_desc, objects.upscale_depth_state.GetAddressOf()))
        || FAILED(device1->CreateRasterizerState(&rasterizer_desc, objects.upscale_rasterizer.GetAddressOf()))
        || FAILED(device1->CreateBuffer(&constants_desc, nullptr, objects.upscale_constants.GetAddressOf()))) {
      objects.upscale_state.Reset();
      renodx::utils::log::w("[Total War] Anti-aliasing: the depth upscale for the UI's 3D sprites could not be made.");
    }
  }
  if (!objects.upscale_state) return;
  D3D11_TEXTURE2D_DESC desc = {};
  depth->GetDesc(&desc);
  ID3D11ShaderResourceView* copy = CopyDepth(device.Get(), native, depth);
  if (copy == nullptr || desc.SampleDesc.Count != 1) return;
  // The camera's jitter (y up) as it moved the picture (y down).
  const std::array<float, 4> share = {static_cast<float>(runtime.render_width) / static_cast<float>(desc.Width),
                                      static_cast<float>(runtime.render_height) / static_cast<float>(desc.Height),
                                      runtime.jitter[0], -runtime.jitter[1]};
  native->UpdateSubresource(objects.upscale_constants.Get(), 0, nullptr, share.data(), 0, 0);
  ComPtr<ID3DDeviceContextState> game_state;
  context1->SwapDeviceContextState(objects.upscale_state.Get(), game_state.GetAddressOf());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(desc.Width), .Height = static_cast<float>(desc.Height), .MaxDepth = 1.f};
  ID3D11Buffer* constants = objects.upscale_constants.Get();
  native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  native->VSSetShader(objects.upscale_vertex_shader.Get(), nullptr, 0);
  native->PSSetShader(objects.upscale_pixel_shader.Get(), nullptr, 0);
  native->PSSetShaderResources(0, 1, &copy);
  native->PSSetConstantBuffers(0, 1, &constants);
  native->OMSetDepthStencilState(objects.upscale_depth_state.Get(), 0);
  native->RSSetState(objects.upscale_rasterizer.Get());
  native->RSSetViewports(1, &viewport);
  native->OMSetRenderTargets(0, nullptr, view);
  native->Draw(3, 0);
  ID3D11ShaderResourceView* no_view = nullptr;
  native->PSSetShaderResources(0, 1, &no_view);
  native->OMSetRenderTargets(0, nullptr, nullptr);
  context1->SwapDeviceContextState(game_state.Get(), nullptr);
}

// A draw of the game's 3D sprites (Install's `full_depth_shaders`) against the scene's depth: DLSS below 100%, after the
// tone mapper, the depth stretched first (once a frame). With Install's `full_depth_copy`, a depth of the scene's depth's
// size and format (its copy) the same way, once a frame.
constexpr auto OnFullDepthDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  const std::unique_lock lock(runtime.mutex);
  const bool copy_pending = runtime.full_depth_copy && runtime.copy_upscaled_frame != runtime.frame;
  if ((runtime.depth_upscaled_frame == runtime.frame && !copy_pending) || runtime.scene_end_frame != runtime.frame || !runtime.scene_depth
      || runtime.render_width == 0 || runtime.render_width >= runtime.display_width) {
    return {};
  }
  ComPtr<ID3D11DepthStencilView> view;
  native->OMGetRenderTargets(0, nullptr, view.GetAddressOf());
  if (!view) return {};
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth;
  if (resource.Get() == runtime.scene_depth.Get()) {
    if (runtime.depth_upscaled_frame == runtime.frame) return {};
    runtime.depth_upscaled_frame = runtime.frame;
    depth = runtime.scene_depth;
  } else {
    if (!copy_pending || FAILED(resource.As(&depth))) return {};
    D3D11_TEXTURE2D_DESC scene_desc = {};
    D3D11_TEXTURE2D_DESC desc = {};
    runtime.scene_depth->GetDesc(&scene_desc);
    depth->GetDesc(&desc);
    if (desc.Width != scene_desc.Width || desc.Height != scene_desc.Height || desc.Format != scene_desc.Format) return {};
    runtime.copy_upscaled_frame = runtime.frame;
  }
  UpscaleDepth(native, view.Get(), depth.Get());
  return {};
};

// The compute stage for the addon's own passes: the game's shader, views, constants and samplers held here and put back at
// the scope's end; the anti-aliasing's constants and samplers bound.
struct ComputeScope {
  explicit ComputeScope(ID3D11DeviceContext* context) : native(context) {
    native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    native->CSGetShaderResources(0, SRV_COUNT, game_views.data());
    native->CSGetUnorderedAccessViews(0, UAV_COUNT, game_uavs.data());
    native->CSGetConstantBuffers(0, 2, game_constants.data());
    native->CSGetSamplers(0, 2, game_samplers.data());
    const auto& objects = runtime.objects;
    const std::array<ID3D11Buffer*, 2> constants = {objects.settings.Get(), objects.taa_constants.Get()};
    native->CSSetConstantBuffers(0, 2, constants.data());
    const std::array<ID3D11SamplerState*, 2> samplers = {objects.linear_clamp.Get(), objects.point_clamp.Get()};
    native->CSSetSamplers(0, 2, samplers.data());
  }
  ComputeScope(const ComputeScope&) = delete;
  ComputeScope& operator=(const ComputeScope&) = delete;
  ~ComputeScope() {
    native->CSSetShader(game_shader.Get(), nullptr, 0);
    native->CSSetUnorderedAccessViews(0, UAV_COUNT, game_uavs.data(), KEEP_COUNTS.data());
    native->CSSetShaderResources(0, SRV_COUNT, game_views.data());
    native->CSSetConstantBuffers(0, 2, game_constants.data());
    native->CSSetSamplers(0, 2, game_samplers.data());
    const auto release = [](const auto& bound) {
      for (auto* object : bound) {
        if (object != nullptr) object->Release();
      }
    };
    release(game_views);
    release(game_uavs);
    release(game_constants);
    release(game_samplers);
  }

  // The views off first, then the unordered access views, then the views: D3D11 drops a binding whose resource is still
  // bound the other way.
  void Bind(ID3D11ComputeShader* shader, const std::array<ID3D11ShaderResourceView*, SRV_COUNT>& views,
            const std::array<ID3D11UnorderedAccessView*, UAV_COUNT>& uavs) const {
    constexpr std::array<ID3D11ShaderResourceView*, SRV_COUNT> NO_VIEWS = {};
    native->CSSetShader(shader, nullptr, 0);
    native->CSSetShaderResources(0, SRV_COUNT, NO_VIEWS.data());
    native->CSSetUnorderedAccessViews(0, UAV_COUNT, uavs.data(), KEEP_COUNTS.data());
    native->CSSetShaderResources(0, SRV_COUNT, views.data());
  }

  static constexpr std::array<UINT, UAV_COUNT> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX,
                                                              UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
  ID3D11DeviceContext* native;
  ComPtr<ID3D11ComputeShader> game_shader;
  std::array<ID3D11ShaderResourceView*, SRV_COUNT> game_views = {};
  std::array<ID3D11UnorderedAccessView*, UAV_COUNT> game_uavs = {};
  std::array<ID3D11Buffer*, 2> game_constants = {};
  std::array<ID3D11SamplerState*, 2> game_samplers = {};
};

inline void UploadSettings(ID3D11DeviceContext* native, const ShaderSettings& settings) {
  auto& objects = runtime.objects;
  if (std::memcmp(&settings, &objects.uploaded, sizeof(ShaderSettings)) == 0) return;
  native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &settings, 0, 0);
  objects.uploaded = settings;
}

// `width` x `height`'s reciprocals and itself (aa.hlsli g_aa_metrics).
constexpr std::array<float, 4> Metrics(UINT width, UINT height) {
  return {1.f / static_cast<float>(width), 1.f / static_cast<float>(height), static_cast<float>(width), static_cast<float>(height)};
}

// The black and white points the frame's tone mapper reads: the last noted before this frame (its own passes write the
// next frame's).
inline const ExposurePoints& FramePoints() {
  return runtime.points[0].frame == runtime.frame ? runtime.points[1] : runtime.points[0];
}

// Whether the upscaler reads the tone mapper's exposure with the scene: preset K [NV: DLSS Programming Guide 310.9.16 3.9:
// presets J and K read it, L always exposes itself, M as tested; DLSS-RR Integration Guide 3.7: Ray Reconstruction
// ignores it] and XeSS [its developer guide asks for the exposure scale of a colour that is not exposed; FSR recommends
// its automatic exposure].
inline bool WantsExposure(const Settings& settings) {
  const bool reconstruct = settings.ray_reconstruction && !dlaa_bridge::bridge.rr_refused;
  return !scene_readers.exposure_shader.empty()
         && (settings.method == Method::XESS
             || (settings.method == Method::DLAA && !reconstruct
                 && upscaler_feed::NamedPreset(settings.dlaa_preset, settings.render_scale) == upscaler_feed::PRESET_K));
}

// The motion textures' formats for the frame's settings.
struct MotionFormats {
  DXGI_FORMAT drawn = DXGI_FORMAT_R32G32_FLOAT;     // the in-draw targets' (object_motion.hpp)
  DXGI_FORMAT upscaler = DXGI_FORMAT_R16G16_FLOAT;  // the bridge's motion (PrepareOptions::motion_format) and the water's
  DXGI_FORMAT depth = DXGI_FORMAT_R32_FLOAT;        // the bridge's depth (PrepareOptions::depth_format)
};

// Settings::motion_format under DLSS, where its row shows; elsewhere, and for a host without the row, the formats before
// it (MotionFormats' defaults). FSR and XeSS take R16G16_FLOAT motion [AMD: FidelityFX SDK 2.4.0 super-resolution-
// upscaler.md:152, "will not currently benefit from the increased precision"; Intel: xess_sr_developer_guide_english.md:372,
// "XeSS-SR accepts motion vectors in the format R16G16_FLOAT"].
inline MotionFormats MotionFormatsFor(const Settings& settings) {
  // RENODX_TW_DLSS_INPUTS_16BIT=1 (a test switch for the timing runs, R-2396; unset as players get it): the upscalers'
  // depth R16_FLOAT and motion R16G16_FLOAT, the in-draw targets as the row says. One log line when it is on.
  static const bool inputs_16bit = [] {
    std::array<char, 4> value = {};
    const DWORD length = GetEnvironmentVariableA("RENODX_TW_DLSS_INPUTS_16BIT", value.data(), static_cast<DWORD>(value.size()));
    const bool set = std::string_view(value.data(), (length < value.size() ? length : 0)) == "1";
    if (set) {
      renodx::utils::log::i("[Total War] Test: RENODX_TW_DLSS_INPUTS_16BIT=1: the upscalers' depth R16_FLOAT, their motion R16G16_FLOAT.");
    }
    return set;
  }();
  const bool row = settings.method == Method::DLAA && settings.motion_format != DXGI_FORMAT_UNKNOWN;
  const DXGI_FORMAT drawn = (row ? settings.motion_format : DXGI_FORMAT_R32G32_FLOAT);
  if (inputs_16bit) return {.drawn = drawn, .upscaler = DXGI_FORMAT_R16G16_FLOAT, .depth = DXGI_FORMAT_R16_FLOAT};
  if (!row) return {};
  return {.drawn = drawn, .upscaler = settings.motion_format};
}

// How long what the game showed counts: its camera's buffers (Update), and an R11G11B10F scene while its RGBA16F twin may still come
// (PrepareBridge) [OURS OP-405: NVIDIA's programs know the format from their settings; path-traced torches need the set before their
// light asks for the twin, at a time nobody knows].
constexpr uint64_t UPLOAD_FRAMES = 120;

// Whether an upscaler with `settings` runs before the tone mapper.
inline bool BeforeToneMap(const Settings& settings) {
  return settings.before_tone_map && !scene_readers.readers.empty() && Upscales(settings.method);
}

// The set shared with the helper for the frame's settings; false: not available (yet). `ask_only`: nothing is made, true: a set
// stands that is not the one asked for.
inline bool PrepareBridge(ID3D11Device* device, bool ask_only = false) {
  const auto& settings = runtime.settings;
  assert(!settings.glow_guide || (!settings.late_guides && surface_guides_shader.empty()));
  assert(!(settings.glow_guide && settings.whole_reflections));  // one slot (WriteGuides, guides[6])
  const MotionFormats formats = MotionFormatsFor(settings);
  // Ray Reconstruction's colour and its picture before what is see-through in one format, the lit scene's own where three channels
  // hold it [NV: DLSS-RR Integration Guide 310.9.16 3.4.5 "any standard 3-channel format", 3.4.11 "the same image format"]. The narrow
  // one only where the scene stays it: with Light Bounce or path-traced torches every new light buffer is R11G11B10F until a present
  // makes its twin (light_bounce.hpp SwitchTwin), and another format makes the whole set again (ray tracing and Ray Reconstruction
  // opened again, the game waiting). Without them it is the game's own for good: no wait.
  D3D11_TEXTURE2D_DESC scene_desc = {};
  if (ComPtr<ID3D11Texture2D> scene; runtime.color_before_asked && runtime.scene && SUCCEEDED(runtime.scene.As(&scene))) {
    scene->GetDesc(&scene_desc);
  }
  if (!runtime.color_before_asked) {
    runtime.narrow_scene_frames = 0;
  } else if (!runtime.scene) {
    // At a present (SetWillChange, OnReshadePresent) the frame has no scene yet: what the last one showed stands.
  } else if (scene_desc.Format != DXGI_FORMAT_R11G11B10_FLOAT) {
    runtime.narrow_scene_frames = 0;
  } else if (settings.torch_di || light_bounce::internal::twin_coming.load(std::memory_order_relaxed)) {
    runtime.narrow_scene_frames = std::min(runtime.narrow_scene_frames + 1u, UPLOAD_FRAMES);
  } else {
    runtime.narrow_scene_frames = UPLOAD_FRAMES;
  }
  const bool prepared = dlaa_bridge::Prepare(
      device, runtime.objects.width, runtime.objects.height,
      settings.ray_reconstruction || settings.ray_traced_guides || settings.trace_guides, settings.ray_tracing,
      frame_generation::Format(), settings.ray_traced_reflections, UpscalerOf(settings.method), settings.frame_backend,
      (runtime.color_before_asked ? (1u << dlaa_bridge::RR_EXTRA_COLOR_BEFORE) : 0u),
      settings.ray_reconstruction && settings.reflection_distance_hint,
      {.input_size = ((settings.render_size_inputs && BeforeToneMap(settings)) ? runtime.input_size : std::array<UINT, 2>{}),
       .ask_only = ask_only,
       .motion_format = formats.upscaler,
       .motion_depth = object_motion::KnowsPast() && !depth_change_shader.empty(),
       .depth_format = formats.depth,
       .color_format = (runtime.narrow_scene_frames == UPLOAD_FRAMES ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT),
       .exposure_texture = exposure_wanted.load(std::memory_order_relaxed) && !runtime.no_points,
       .fg_haze = frame_generation::HazeInstalled(),
       .fg_hud_alpha = frame_generation::HudLayerWanted(),
       .glow_guide = settings.glow_guide && settings.ray_reconstruction,
       .environment = settings.whole_reflections || settings.sky_picture || settings.fog_sky,
       .fog_sky = settings.fog_sky,
       .specular_f0 = settings.whole_reflections,
       .torch_di = settings.torch_di,
       .sun_share = settings.sun_share,
       .sun_share_tint = settings.sun_share_tint,
       .geo_normal = object_motion::KnowsPast(),
       .fog_smoke = settings.fog_smoke,
       .fsr_masks = settings.method == Method::FSR && !fsr_masks_shader.empty(),
       .late_light = settings.late_light,
       .water_lobe = settings.water_lobe,
       // Of the frame that will be traced, where its size is known before the set is made.
       .volume_cells = (settings.render_size_inputs && settings.volume_quality != 0 && BeforeToneMap(settings))
                           ? dlaa_bridge::VolumeCells(settings.volume_quality, runtime.input_size[0], runtime.input_size[1])
                           : settings.volume_cells,
       .volume_sun = settings.volume_sun,
       .bounce = settings.bounce_textures,
       .light_mask = settings.light_mask,
       .tint = settings.tint,
       .places = settings.places,
       .fog_march = settings.fog_march});
  // Another display, device or helper: NGX's sizes may be asked for again.
  const auto& bridge = dlaa_bridge::bridge;
  if (const std::tuple asked_of = {bridge.width, bridge.height, bridge.device.Get(), bridge.restarts};
      prepared && !ask_only && std::exchange(runtime.sizes_asked_of, asked_of) != asked_of) {
    runtime.size_asks = {};
  }
  return prepared;
}

// The Debug View's Warp Error: the frame's input for the next frame's, in a copy made and kept while that view is on (its
// first frame compares with nothing). `source`: the frame in its top-left corner; the copy has the display's size.
inline void KeepWarpHistory(ID3D11DeviceContext* native, ID3D11Texture2D* source) {
  auto& objects = runtime.objects;
  if (runtime.settings.debug_view != 4u) {
    objects.warp_history.Reset();
    objects.warp_history_srv.Reset();
    return;
  }
  D3D11_TEXTURE2D_DESC source_desc = {};
  source->GetDesc(&source_desc);
  if (source_desc.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS) {
    source_desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;  // a view without a description needs a typed texture
  }
  D3D11_TEXTURE2D_DESC history_desc = {};
  if (objects.warp_history) {
    objects.warp_history->GetDesc(&history_desc);
  }
  if (history_desc.Format != source_desc.Format) {
    objects.result->GetDesc(&history_desc);
    history_desc.Format = source_desc.Format;
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (FAILED(device->CreateTexture2D(&history_desc, nullptr, objects.warp_history.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateShaderResourceView(objects.warp_history.Get(), nullptr, objects.warp_history_srv.ReleaseAndGetAddressOf()))) {
      objects.warp_history.Reset();
      objects.warp_history_srv.Reset();
      return;
    }
  }
  const D3D11_BOX drawn = {.left = 0, .top = 0, .front = 0, .right = runtime.render_width, .bottom = runtime.render_height, .back = 1};
  native->CopySubresourceRegion(objects.warp_history.Get(), 0, 0, 0, 0, source, 0, &drawn);
}

// FSR's masks: this frame's cover target (DeviceObjects::particle_cover), white at the frame's first use; null: it could not be
// made at this size. With runtime.mutex held, after PrepareDevice.
inline ID3D11RenderTargetView* FrameCover(ID3D11DeviceContext* native) {
  auto& cover = runtime.objects.particle_cover;
  if (const std::array<UINT, 2> size = {runtime.display_width, runtime.display_height}; cover.size != size) {
    cover = {.size = size};
    const D3D11_TEXTURE2D_DESC desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    auto* device = runtime.objects.device.Get();
    if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, cover.srv.GetAddressOf()))
        || FAILED(device->CreateRenderTargetView(texture.Get(), nullptr, cover.rtv.GetAddressOf()))) {
      cover = {.size = size};
      renodx::utils::log::w("[Total War] Anti-aliasing: the particles' cover could not be made (video memory?): FSR gets no masks.");
    }
  }
  if (cover.rtv && cover.frame != runtime.frame) {
    cover.frame = runtime.frame;
    constexpr std::array<float, 4> NOTHING_DRAWN = {1.f, 1.f, 1.f, 1.f};
    native->ClearRenderTargetView(cover.rtv.Get(), NOTHING_DRAWN.data());
  }
  return cover.rtv.Get();
}

// `texture` read in its own format, the view kept for as long as it stays the same one; null: it can not be read.
inline ID3D11ShaderResourceView* FrameView(ID3D11Device* device, ID3D11Texture2D* texture) {
  auto& objects = runtime.objects;
  if (objects.frame_texture.Get() != texture) {
    objects.frame_texture = texture;
    objects.frame_srv.Reset();
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
        .Format = (desc.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS ? DXGI_FORMAT_R16G16B16A16_FLOAT : desc.Format),
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
    if ((desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0) {
      device->CreateShaderResourceView(texture, &view_desc, objects.frame_srv.GetAddressOf());
    }
  }
  return objects.frame_srv.Get();
}

// SMAA, CMAA2, SMAA T2x, TAA or an upscaler on `target` (`scaled`: below 100%, its top-left render size holds the frame),
// the compute stage's bindings put back after. `stage`: the tone mapper's output, or an upscaler's lit scene before it
// (EvaluateScene; Attila: R11G11B10F), its result left in `result` for the scene's readers (nothing copied into `target`).
inline void Apply(ID3D11DeviceContext* native, ID3D11Texture2D* target, bool scaled, upscaler_feed::ColorStage stage) {
  const bool scene_linear = stage == upscaler_feed::ColorStage::SCENE_LINEAR;
  auto& objects = runtime.objects;
  const int quality = std::clamp(runtime.settings.quality, 0, 3);
  const bool sharp = runtime.settings.extra_sharpness;
  const Method method = runtime.settings.method;
  const bool t2x = (method == Method::SMAA_T2X);
  // SMAA T2x's sub-sample this frame (its jitter: Update).
  std::array<float, 4> subsample_indices = {};
  if (t2x) {
    subsample_indices = ((runtime.frame & 1) == 0) ? std::array<float, 4>{1.f, 1.f, 1.f, 0.f}
                                                   : std::array<float, 4>{2.f, 2.f, 2.f, 0.f};
  }
  // TAA / SMAA T2x / DLAA need this frame's camera and depth (once a frame); the history only right after a frame they
  // ran.
  ID3D11ShaderResourceView* depth_view = nullptr;
  bool continued = false;
  constexpr std::string_view MOTION_CENSUS = "motion census";
  ComPtr<ID3D11UnorderedAccessView> motion_census;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (Temporal(method)) {
    if (runtime.camera_frame != runtime.frame || !runtime.scene_depth || runtime.applied_frame == runtime.frame) return;
    depth_view = CopyDepth(device.Get(), native, runtime.scene_depth.Get());
    if (depth_view == nullptr) return;
    const uint32_t sets = dlaa_bridge::bridge.sets;
    if (Upscales(method) && !PrepareBridge(device.Get())) return;
    // A set made just now has none of the guides this frame wrote (an option changed after the present). Before the tone mapper the
    // frame is shown without an evaluation [NV: RTX Remix a437ee8 rtx_dlss.cpp:258-262 writeFallbackOutput]: DLSS in Ray
    // Reconstruction's place would let that go for one frame. After it nothing stretches a frame: evaluated without them.
    if (Upscales(method) && dlaa_bridge::bridge.sets != sets && (objects.guides_frame == runtime.frame || objects.sun_guides_frame == runtime.frame)) {
      objects.guides_frame = UINT64_MAX;
      objects.sun_guides_frame = UINT64_MAX;
      if (scene_linear) return;
    }
    const bool joined = (objects.history_valid || Upscales(method)) && runtime.applied_frame + 1 == runtime.frame
                        && runtime.previous_camera.valid;
    // A joined frame whose camera jumped (OnSunDraw's camera_cut::frame_cut) starts the history again as a gap does:
    // TAA's reset, the bridge's reset (DLSS, Ray Reconstruction, FSR, XeSS, frame generation) and the previous camera all
    // follow `continued`.
    continued = joined && !camera_cut::frame_cut.load(std::memory_order_relaxed);
    // A traced frame: the motion census (aa_dlaa_prepare's u3: five counts), read back at once into one trace line.
    if (Upscales(method) && frame_trace::Tracing()) {
      motion_census = CensusUav(device.Get(), 8, MOTION_CENSUS);
    }
    const TaaConstants taa = {
        .cameras = CamerasFromEye(runtime.camera, (continued ? runtime.previous_camera : runtime.camera)),
        .projection_z = runtime.camera.projection_z,
        .history_weight = (t2x ? 0.5f : std::clamp(runtime.settings.history_weight, 0.f, 0.980087f)),
        .reset = (continued ? 0.f : 1.f),
        .sharpening = runtime.settings.sharpening,
        // The camera's jitter (y up) as it moves the picture (y down).
        .jitter = {runtime.jitter[0], -runtime.jitter[1]},
        .object_motion = ((method == Method::TAA && runtime.settings.object_motion) ? 1.f : 0.f),
        .census = {(motion_census ? 1.f : 0.f)},
    };
    native->UpdateSubresource(objects.taa_constants.Get(), 0, nullptr, &taa, 0, 0);
  }
  // DLAA's input: DLSS, the render size.
  const UINT input_width = (scaled ? runtime.render_width : objects.width);
  const UINT input_height = (scaled ? runtime.render_height : objects.height);
  // The colour's encoding for the upscaler (upscaler_feed.hpp says when and why). Attila / Thrones after the tone mapper:
  // t00's light (Settings::tone_mapped_root off), or in HDR its light or its root (Settings::linear_frame), for Ray
  // Reconstruction there and in SDR t00 itself, ~t00^1.1 with Gamma Correction on (rrbi_ G0).
  const bool reconstruct = runtime.settings.ray_reconstruction && objects.guides_frame == runtime.frame;
  const float frame_gamma = ((method == Method::DLAA && !runtime.settings.tone_mapped_root && !runtime.settings.encoded_frame)
                                     || (runtime.settings.linear_frame && (method != Method::DLAA || !reconstruct))
                                 ? 1.f
                                 : runtime.settings.frame_gamma);
  const UpscalerInput input = {
      .stage = stage,
      .square_root = upscaler_feed::SquareRootFeed(stage, upscaler_feed::NamedPreset(runtime.settings.dlaa_preset, runtime.settings.render_scale),
                                                   reconstruct, method == Method::DLAA, runtime.settings.tone_mapped_root),
      .exposure = scene_linear && dlaa_bridge::bridge.options.exposure_texture && FramePoints().Known(),
      .preset = runtime.settings.dlaa_preset,
      .frame_gamma = (scene_linear ? 0.f : frame_gamma),
      .motion_format = dlaa_bridge::bridge.options.motion_format,
  };
  dlaa_bridge::bridge.color_square_root = input.square_root;
  const ShaderSettings settings = {
      .metrics = Metrics(objects.width, objects.height),
      .smaa_threshold = SMAA_PRESETS[quality][0],
      .smaa_search_steps = SMAA_PRESETS[quality][1],
      .smaa_search_steps_diag = SMAA_PRESETS[quality][2],
      .smaa_corner_rounding = SMAA_PRESETS[quality][3],
      .cmaa2_edge_threshold = CMAA2_THRESHOLDS[quality],
      // [REF: cmaa2/CMAA2.hlsl:151-156, CMAA2_EXTRA_SHARPNESS 1 / 0]
      .cmaa2_local_contrast = (sharp ? 0.15f : 0.1f),
      .cmaa2_simple_shape_blur = (sharp ? 0.07f : 0.1f),
      // aa.hlsli AaFrameLinear at 1. DLSS and Ray Reconstruction without the root: t00's light in every mode [NV: DLSS
      // Programming Guide 310.9.16 3.1.2, linear]. Settings::linear_frame (ours, ATN's word 11-26, aaf_'s 4K table), with the
      // root: presets K / L / M get the light (K) or its root (L / M; darkest tenth PQ code 11 -> 7, truth 5.6), SMAA's
      // edges the root. Ray
      // Reconstruction keeps ~t00^1.1 (on the root: 2x the noise, fireflies 25 % darker). FSR gets the light, as its HDR
      // flag expects (FidelityFX SDK 2.4.0 super-resolution-upscaler.md:312: "linear color space"; aaf3_ 11-27, 4K:
      // darkest tenth PQ 12.5 -> 9.5, 15-20 % too bright -> within 3 %; t00^2.2 in RGBA16F loses t00 below ~4.5e-4).
      // XeSS too (xess_sr_developer_guide_english.md:299-300: "any linear color format"; ATN 11-27: darkest tenth PQ
      // 9.4 -> 6.3, the darkest band kept; its cost, fine contrast darker: u1 1.04 -> 0.78).
      .frame_gamma = frame_gamma,
      .smaa_subsample_indices = subsample_indices,
      // Before the tone mapper its Debug Views are drawn after it (DrawDebugView); 3 (no camera motion) is the input's.
      .dlaa_debug = {((scene_linear && runtime.settings.debug_view != 3u) ? 0.f : static_cast<float>(runtime.settings.debug_view)),
                     static_cast<float>(input_width), static_cast<float>(input_height),
                     (scene_linear ? DLAA_FEED_SCENE_LIGHT : (input.square_root ? 1.f : 0.f))},
      // Read in the scene's light alone (aa_dlaa_prepare), as RTXPT's. Not for the DLSS that runs in a refused one's place.
      // No grey known yet: none.
      .reconstruction = {((reconstruct && !dlaa_bridge::bridge.rr_refused)
                              ? RECONSTRUCTION_BRIGHTEST_GREYS * middle_grey::latest.load(std::memory_order_relaxed)
                              : 0.f)},
  };
  UploadSettings(native, settings);

  const ComputeScope compute(native);
  const auto bind = [&compute](ID3D11ComputeShader* shader, const std::array<ID3D11ShaderResourceView*, SRV_COUNT>& views,
                               const std::array<ID3D11UnorderedAccessView*, UAV_COUNT>& uavs) { compute.Bind(shader, views, uavs); };
  const UINT groups_x = (objects.width + 7) / 8;
  const UINT groups_y = (objects.height + 7) / 8;
  // The frame: DLAA reads the tone mapper's output (before it, EvaluateScene's scene: Attila's R11G11B10F light)
  // itself through a view of its own format where it can be read (its render targets off meanwhile: D3D11 drops a view
  // of a texture still bound for output; a 4K copy less: ~0.1 ms), the rest an RGBA16 copy. The scene is bound as a
  // view, so it always gets its own: the copy would cross format groups for R11G11B10F, which D3D11 drops.
  ID3D11ShaderResourceView* frame_view = objects.color_srv.Get();
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
  ComPtr<ID3D11DepthStencilView> game_depth_target;
  bool targets_off = false;
  if (Upscales(method)) {
    if (auto* target_view = FrameView(device.Get(), target); target_view != nullptr) {
      native->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth_target.GetAddressOf());
      native->OMSetRenderTargets(0, nullptr, nullptr);
      targets_off = true;
      frame_view = target_view;
    }
  }
  if (!targets_off) {
    if (!objects.color) {
      // An upscaler reads the frame itself; the copy only where that has no view.
      D3D11_TEXTURE2D_DESC copy_desc = {};
      objects.result->GetDesc(&copy_desc);
      copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      if (FAILED(device->CreateTexture2D(&copy_desc, nullptr, objects.color.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(objects.color.Get(), nullptr, objects.color_srv.GetAddressOf()))) {
        objects.color.Reset();
        return;
      }
      frame_view = objects.color_srv.Get();
    }
    native->CopyResource(objects.color.Get(), target);
  }
  // Rigid objects: which meshes move (object_motion.hpp); the frame's motion targets for DLAA's and TAA's motion (none
  // written: the camera's alone).
  object_motion::Resolve(native, runtime.frame);
  const auto object_motion_views = object_motion::Target(native, runtime.frame);

  if (method == Method::SMAA || t2x) {
    bind(objects.smaa_edges.Get(), {objects.color_srv.Get()}, {objects.smaa_edges_uav.Get()});
    native->Dispatch(groups_x, groups_y, 1);
    bind(objects.smaa_weights.Get(), {objects.smaa_edges_srv.Get(), objects.area_srv.Get(), objects.search_srv.Get()},
         {objects.smaa_weights_uav.Get()});
    native->Dispatch(groups_x, groups_y, 1);
    // SMAA T2x: into the working copy, then blended with the last frame below.
    ID3D11UnorderedAccessView* blended = (t2x ? objects.work_uav : objects.result_uav).Get();
    bind(objects.smaa_blend.Get(), {objects.color_srv.Get(), objects.smaa_weights_srv.Get()}, {blended});
    native->Dispatch(groups_x, groups_y, 1);
  }
  if (method == Method::SMAA_T2X || method == Method::TAA) {
    // This frame (SMAA T2x: SMAA'd) with the history into this frame's history, sharpened into the result.
    const size_t current = objects.history_index;
    const size_t last = 1 - current;
    ID3D11ShaderResourceView* frame = (t2x ? objects.work_srv : objects.color_srv).Get();
    bind(objects.taa_resolve.Get(),
         {frame, objects.history_srvs[last].Get(), depth_view, objects.distance_srvs[last].Get(), object_motion_views.redrawn.Get(),
          object_motion_views.drawn_motion.Get(), object_motion_views.drawn_depth.Get()},
         {objects.history_uavs[current].Get(), objects.distance_uavs[current].Get()});
    native->Dispatch(groups_x, groups_y, 1);
    bind(objects.taa_sharpen.Get(), {objects.history_srvs[current].Get()}, {objects.result_uav.Get()});
    native->Dispatch(groups_x, groups_y, 1);
    objects.history_index = last;
    objects.history_valid = true;
    runtime.applied_frame = runtime.frame;
  } else if (method == Method::CMAA2) {
    // CMAA2's passes as its DX11 sample's: the edges and candidates, the indirect arguments, the shapes, the arguments
    // again, the deferred colours into the working copy (now written, no longer read).
    std::array<ID3D11UnorderedAccessView*, UAV_COUNT> storage = {};
    for (size_t index = 0; index < objects.cmaa2_storage.size(); ++index) {
      storage[index + 1] = objects.cmaa2_storage[index].Get();
    }
    bind(objects.cmaa2_prepare.Get(), {objects.color_srv.Get()}, {objects.work_uav.Get()});
    native->Dispatch(groups_x, groups_y, 1);
    bind(objects.cmaa2_edges.Get(), {objects.work_srv.Get()}, storage);
    native->Dispatch((objects.width + 27) / 28, (objects.height + 27) / 28, 1);
    native->CSSetShader(objects.cmaa2_args.Get(), nullptr, 0);
    native->Dispatch(2, 1, 1);
    native->CSSetShader(objects.cmaa2_candidates.Get(), nullptr, 0);
    native->DispatchIndirect(objects.cmaa2_arguments.Get(), 0);
    native->CSSetShader(objects.cmaa2_args.Get(), nullptr, 0);
    native->Dispatch(1, 2, 1);
    storage[0] = objects.work_uav.Get();
    bind(objects.cmaa2_apply.Get(), {}, storage);
    native->DispatchIndirect(objects.cmaa2_arguments.Get(), 0);
    bind(objects.cmaa2_resolve.Get(), {objects.work_srv.Get(), objects.color_srv.Get()}, {objects.result_uav.Get()});
    native->Dispatch(groups_x, groups_y, 1);
  }
  bool resolved = true;
  std::optional<frame_generation::Inputs> generation;
  if (Upscales(method)) {
    // NVIDIA's inputs into the shared textures (DLSS: the render size's top-left, its metrics for the preparation), its
    // DLAA / DLSS in the helper (the GPU waits for it), back into the result; no result (helper not ready or gone): the
    // frame as it is.
    if (scaled) {
      ShaderSettings input_settings = settings;
      input_settings.metrics = Metrics(input_width, input_height);
      UploadSettings(native, input_settings);
    }
    dlaa_bridge::BeforeSharedWrites(native);
    bind((dlaa_bridge::bridge.options.motion_depth ? objects.dlaa_prepare_depth : objects.dlaa_prepare).Get(),
         {frame_view, depth_view, object_motion_views.redrawn.Get(), object_motion_views.drawn_motion.Get(),
          object_motion_views.drawn_depth.Get()},
         {dlaa_bridge::bridge.color.uav.Get(), dlaa_bridge::bridge.depth.uav.Get(), dlaa_bridge::bridge.motion.uav.Get(),
          motion_census.Get()});
    native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);
    object_motion::internal::undrawn_depth.store(nullptr, std::memory_order_relaxed);  // no trace request's motion any more
    bind(nullptr, {}, {});
    if (pass_dump::Recording()) {
      // For test\tw_game_draws (test only): the motion the upscaler gets, and what moved on its own in it.
      const pass_dump::Pass dump(native, "aa.motion");
      pass_dump::Resource(native, "aa.motion", dlaa_bridge::bridge.motion.texture.Get());
      pass_dump::Resource(native, "aa.redrawn", object_motion_views.redrawn.Get());
      pass_dump::Resource(native, "aa.drawn_motion", object_motion_views.drawn_motion.Get());
      pass_dump::Resource(native, "aa.drawn_depth", object_motion_views.drawn_depth.Get());
    }
    if (motion_census) {
      if (const std::vector<uint32_t> counts = ReadCensus(native, motion_census.Get(), MOTION_CENSUS); counts.size() == 8) {
        frame_trace::Mark(std::format(
            "{} ({} x {} pixels): at infinity {}, behind last frame's camera {}, beyond FP16 {}, objects' non-finite {}, "
            "non-finite at the guard {}",
            MOTION_CENSUS, input_width, input_height, counts[0], counts[1], counts[2], counts[3], counts[4]));
      }
    }
    // The picture before what is see-through (OnFogDrawn). The fog drew into the last frame's set: a new one since holds nothing.
    const auto& before = objects.color_before;
    const bool color_before = reconstruct && color_before_wanted.load(std::memory_order_relaxed) && before.frame == runtime.frame
                              && before.source.Get() == target
                              && before.texture == dlaa_bridge::bridge.rr_extra_textures[dlaa_bridge::RR_EXTRA_COLOR_BEFORE].texture;
    if (color_before) {
      if (settings.reconstruction[0] != 0.f) {
        // Its limit last, as the colour's: over the clouds and the sun too, which were drawn into it after the fog. As it is into the
        // result (the upscaler has not answered yet: nothing in it is read any more), from there back with the colour's own settings.
        const ShaderSettings limited = objects.uploaded;
        ShaderSettings whole = limited;
        whole.reconstruction = {};
        UploadSettings(native, whole);
        bind(objects.dlaa_prepare.Get(), {before.srv.Get()}, {objects.result_uav.Get()});
        native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);
        UploadSettings(native, limited);
        bind(objects.dlaa_prepare.Get(), {objects.result_srv.Get()}, {dlaa_bridge::bridge.rr_extra_textures[dlaa_bridge::RR_EXTRA_COLOR_BEFORE].uav.Get()});
        native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);
        bind(nullptr, {}, {});
      }
      frame_trace::Mark("picture before particles: given to Ray Reconstruction");
      runtime.logged_color_before = false;
    } else if (reconstruct && color_before_wanted.load(std::memory_order_relaxed) && !std::exchange(runtime.logged_color_before, true)) {
      renodx::utils::log::i("[Total War] Anti-aliasing: Ray Reconstruction gets no picture before particles in this frame (no fog, or the "
                            "shared picture has another format or size).");
    }
    // The tone mapper's scale (exposure.cs_5_0.hlsl) into `output`, 1x1.
    const auto write_exposure = [&](ID3D11UnorderedAccessView* output) {
      const auto& points = FramePoints();
      native->CSSetConstantBuffers(0, 1, points.constants.GetAddressOf());
      bind(objects.exposure.Get(), {points.texture.Get()}, {output});
      native->Dispatch(1, 1, 1);
      bind(nullptr, {}, {});
      native->CSSetConstantBuffers(0, 1, objects.settings.GetAddressOf());
    };
    // FSR's masks: the particles' cover, and on the scene's own light what differs from the picture before what is see-through, with
    // the tone mapper's scale on both (Unreal's scene, which AMD's form reads, is exposed already [AMD: FFXFSRTemporalUpscaler.cpp
    // 4.1.2 :1783, View.PreExposure]). FSR's own exposure stays automatic: this one goes nowhere else.
    const bool fsr_masks = method == Method::FSR && masks_wanted.load(std::memory_order_relaxed) && dlaa_bridge::bridge.options.fsr_masks
                           && FrameCover(native) != nullptr;
    if (fsr_masks) {
      auto& exposure = objects.mask_exposure;
      if (!exposure.uav) {
        const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
        if (FAILED(device->CreateTexture2D(&desc, nullptr, exposure.texture.GetAddressOf()))
            || FAILED(device->CreateShaderResourceView(exposure.texture.Get(), nullptr, exposure.srv.GetAddressOf()))
            || FAILED(device->CreateUnorderedAccessView(exposure.texture.Get(), nullptr, exposure.uav.GetAddressOf()))) {
          exposure = {};
        }
      }
      const bool difference = scene_linear && before.frame == runtime.frame && before.source.Get() == target && FramePoints().Known()
                              && objects.exposure && exposure.uav;
      if (difference) write_exposure(exposure.uav.Get());
      bind(objects.fsr_masks.Get(),
           {frame_view, (difference ? before.srv.Get() : nullptr), objects.particle_cover.srv.Get(),
            (difference ? exposure.srv.Get() : nullptr)},
           {dlaa_bridge::bridge.fsr_masks[dlaa_bridge::FSR_MASK_COMPOSITION].uav.Get(),
            dlaa_bridge::bridge.fsr_masks[dlaa_bridge::FSR_MASK_REACTIVE].uav.Get()});
      native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);
      bind(nullptr, {}, {});
      frame_trace::Mark(difference ? "FSR's masks: from the particles' cover and the picture before them" : "FSR's masks: from the particles' cover alone");
      if (!std::exchange(runtime.logged_masks, true)) {
        renodx::utils::log::i(std::format("[Total War] Anti-aliasing: FSR gets masks for smoke, fire and what else is see-through ({}).",
                                          (difference ? "their cover and light" : "their cover")));
      }
    }
    if (scaled) UploadSettings(native, settings);
    // The guides are the sun light draws' G-buffer's (on water RewriteGuides', the water's alone, as its rays need them); the
    // depth and motion above have what was drawn since, or Ray Reconstruction gets two surfaces in one pixel.
    // Before the solid things' own surfaces: this one knows only that something was drawn there. A frame without such a
    // draw has nothing for it to write.
    if (reconstruct && runtime.settings.late_guides && objects.rr_late_guides && runtime.gbuffer_frame == runtime.frame
        && runtime.late_draw_frame == runtime.frame) {
      WriteGuides(native, {runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get(), runtime.guides_gbuffer[2].Get()},
                  (runtime.settings.water_guide == WATER_GUIDE_FADED ? dlaa_bridge::bridge.motion.srv.Get() : nullptr), nullptr, depth_view);
    }
    // Ray Reconstruction's guides where a solid thing lit itself in its own draw since they were written: its own surface
    // (surface_export.hpp), at the camera they were written with.
    if (const auto surface = object_motion::Surface(runtime.frame);
        reconstruct && objects.rr_surface_guides && surface[surface_export::DEPTH]) {
      const auto& bridge = dlaa_bridge::bridge;
      native->CSSetConstantBuffers(0, 1, objects.guides_camera.GetAddressOf());
      bind(objects.rr_surface_guides.Get(),
           {surface[surface_export::NORMAL].Get(), surface[surface_export::ALBEDO].Get(), surface[surface_export::SPECULAR].Get(),
            surface[surface_export::DEPTH].Get(), depth_view},
           {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(), bridge.normals.uav.Get(), bridge.roughness.uav.Get(),
            ((bridge.hit_distance_written || bridge.hit_distance_filled) ? bridge.rr_hit_distance.uav.Get() : nullptr)});
      native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);
      bind(nullptr, {}, {});
      native->CSSetConstantBuffers(0, 1, objects.settings.GetAddressOf());
    }
    // The last writer of the two colour guides: the fog in the picture lies over them too, "inseparable" [NV:
    // dx12_forest_ray_tracing fog_apply.comp.hlsl:39, renderer.cpp:2466-2475]. Only by this frame's numbers: a frame without a
    // fog draw has none in its picture. The next frame's trace request comes before its sun light draws write the guides again and
    // looks cloth's colour up in them: rt_core.hpp TraceTakesGuides has them written before it.
    // Where this frame's shared paths brought what the mirrors show, the helper paints that into the guides (rr_psr.hlsl), so it runs this
    // pass itself behind it (rr_guides.hpp): never both.
    dlaa_bridge::RayReconstruction reconstruction = {.preset = runtime.settings.ray_reconstruction_preset};
    const bool gray_guides = LastGuidesAsked().gray;
    const bool fogged = LastGuidesAsked().fogged && runtime.fog_numbers_frame == runtime.frame && dlaa_bridge::bridge.rt_sun.srv;
    if (reconstruct && objects.rr_last_guides && (fogged || gray_guides)) {
      const auto& bridge = dlaa_bridge::bridge;
      const GuidesCamera guides_camera = {
          .inverse_view_projection = runtime.camera.inverse_view_projection,
          .position = runtime.camera.position,
          .pixel_angle = (gray_guides ? (2.f / (std::abs(runtime.camera.projection[5]) * static_cast<float>(input_height))) : 0.f),
          .inverse_render_size = {1.f / static_cast<float>(input_width), 1.f / static_cast<float>(input_height)},
      };
      if (bridge.unified_frame == UINT32_MAX) {
        native->UpdateSubresource(objects.guides_camera.Get(), 0, nullptr, &guides_camera, 0, 0);
        native->CSSetConstantBuffers(0, 1, objects.guides_camera.GetAddressOf());
        bind(objects.rr_last_guides.Get(), {depth_view, (fogged ? bridge.rt_sun.srv.Get() : nullptr)},
             {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get()});
        native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);
        bind(nullptr, {}, {});
        native->CSSetConstantBuffers(0, 1, objects.settings.GetAddressOf());
      } else {
        reconstruction.last_guides = (fogged ? dlaa_bridge::RR_LAST_FOG : 0u) | (gray_guides ? dlaa_bridge::RR_LAST_GRAY : 0u);
        std::memcpy(reconstruction.last_camera.data(), &guides_camera, sizeof(reconstruction.last_camera));
      }
    }
    if (input.exposure) {
      write_exposure(dlaa_bridge::bridge.dlss_exposure_texture.uav.Get());
    }
    // Ray Reconstruction (its guides written this frame): its camera (CameraView), given NVIDIA as row-vector matrices
    // (their transposes). FSR and XeSS: the projection alone.
    if (reconstruct || method != Method::DLAA) {
      const Camera& camera = runtime.camera;
      const std::array<float, 16> view = CameraView(camera);
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          reconstruction.world_to_view[column * 4 + row] = view[row * 4 + column];
          reconstruction.view_to_clip[column * 4 + row] = camera.projection[row * 4 + column];
        }
      }
    }
    // The camera's jitter (y up) as it moves the picture (y down), as TAA's. Another input than the last evaluation's starts
    // the upscaler's history again: its frames hold the other encoding or exposure.
    const bool input_changed = std::exchange(runtime.upscaler_input, input) != input;
    resolved = dlaa_bridge::Evaluate(
        native, input_width, input_height, runtime.jitter[0], -runtime.jitter[1], !continued || input_changed,
        runtime.settings.dlaa_preset, reconstruct ? &reconstruction : nullptr,
        (method != Method::DLAA ? &reconstruction.view_to_clip : nullptr),
        {.extra_written = (color_before ? (1u << dlaa_bridge::RR_EXTRA_COLOR_BEFORE) : 0u),
         .fsr_sharpness = runtime.settings.fsr_sharpness,
         .exposure_texture = input.exposure,
         .fsr_masks_written = fsr_masks});
    if (resolved) {
      bind(objects.dlaa_finish.Get(),
           {dlaa_bridge::bridge.output.srv.Get(), frame_view, dlaa_bridge::bridge.motion.srv.Get(),
            object_motion_views.redrawn.Get(), depth_view, object_motion_views.drawn_motion.Get(),
            object_motion_views.drawn_depth.Get(), objects.warp_history_srv.Get()},
           {objects.result_uav.Get()});
      native->Dispatch(groups_x, groups_y, 1);
    }
    // Frame generation: the frame's DLAA inputs and camera (CameraView; near and far from the projection's z row).
    if (resolved && frame_generation::Wanted()) {
      const Camera& camera = runtime.camera;
      const Camera& previous = (continued ? runtime.previous_camera : runtime.camera);
      frame_generation::Inputs inputs = {
          .width = input_width,
          .height = input_height,
          .jitter_x = runtime.jitter[0],
          .jitter_y = -runtime.jitter[1],
          .reset = !continued,
      };
      frame_generation::SetCamera(&inputs, camera.projection, CameraView(camera), camera.view_projection,
                                  previous.view_projection, camera.position);
      const float depth_scale = camera.projection[10];
      const float depth_offset = camera.projection[11];
      inputs.near_plane = (depth_scale != 0.f ? -depth_offset / depth_scale : 0.10000587f);
      inputs.far_plane = (depth_scale != 1.f ? depth_scale * inputs.near_plane / (depth_scale - 1.f) : 100002.62f);
      generation = inputs;
    }
    runtime.applied_frame = runtime.frame;
    if (resolved) runtime.upscaled_frame = runtime.frame;
  }
  bind(nullptr, {}, {});
  if (!scene_linear) {
    // This frame's input: the target still holds it.
    if (Upscales(method)) KeepWarpHistory(native, target);
    if (resolved) native->CopyResource(target, objects.result.Get());
  }
  // Before the tone mapper the HUD-less image comes from a later pass (hdr_to_screen: KeepOutput).
  if (generation) {
    frame_generation::KeepFrame(native, (scene_linear ? nullptr : target), *generation);
  }
  if (targets_off) {
    native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth_target.Get());
    for (auto* game_target : game_targets) {
      if (game_target != nullptr) game_target->Release();
    }
  }
}

// dlaa_bridge's before-trace step: this frame's motion into the bridge's before the frame's first trace request, so the
// helper's traces read this frame's motion, not the last one's (gbf_ F5; the AA pass writes it again later, with what was
// drawn since, for the upscaler). aa_dlaa_prepare with its motion target alone (the colour and depth targets unbound:
// their writes dropped), the cameras as MotionView takes them: the sun light draws' once they ran this frame, else the
// main view's buffer's last upload (a trace at the game's AO pass, before them). History as the AA pass's, but not started
// again at a camera cut (known by then: NoteCamera): a cut frame keeps its camera's motion, off the screen where it jumped.
// WriteMotion: that pass from `depth` (the scene's: a depth-stencil buffer at the display's size) and this frame's object
// motion so far into `motion` (the bridge's, or RewriteGuides' water motion); false: not written. With runtime.mutex held.
// `trace` (WriteTraceMotion's): its last write stands where nothing was drawn into `depth` or the objects' motion since and
// the cameras, the render size and the objects' views are the same [NV: dxvk-remix a437ee8 d3d9_device.cpp:1420, 1695, 5870-5882:
// what is made from a target is out of date once something may have written that target, and its next reader makes it again]
// [OURS OP-471: each draw's depth state is asked, there the bind counts: this game keeps the depth bound where it only tests it].
inline bool WriteMotion(ID3D11DeviceContext* native, ID3D11Texture2D* depth, ID3D11UnorderedAccessView* motion,
                        DeviceObjects::TraceMotion* trace = nullptr) {
  auto& objects = runtime.objects;
  const bool with_depth = trace != nullptr && dlaa_bridge::bridge.options.motion_depth;
  const bool sun_drawn = runtime.camera_frame == runtime.frame;
  const auto upload = std::ranges::find(runtime.uploads, runtime.main_camera, &Upload::buffer);
  if (!Upscales(runtime.settings.method) || !objects.dlaa_prepare || !objects.settings || motion == nullptr || depth == nullptr
      || runtime.render_width == 0 || runtime.render_height == 0
      || (!sun_drawn && (upload == runtime.uploads.end() || !upload->camera.valid))) {
    return false;
  }
  const Camera& camera = (sun_drawn ? runtime.camera : upload->camera);
  const Camera& previous = (sun_drawn ? runtime.previous_camera : runtime.camera);
  const bool joined = runtime.applied_frame + 1 == runtime.frame && previous.valid;
  const TaaConstants taa = {
      .cameras = CamerasFromEye(camera, (joined ? previous : camera)),
      .projection_z = camera.projection_z,
      .reset = (joined ? 0.f : 1.f),
  };
  // The render size's metrics (the AA pass uploads its own again).
  ShaderSettings settings = objects.uploaded;
  settings.metrics = {1.f / static_cast<float>(runtime.render_width), 1.f / static_cast<float>(runtime.render_height),
                      static_cast<float>(runtime.render_width), static_cast<float>(runtime.render_height)};
  const auto object_motion_views = object_motion::Target(native, runtime.frame);
  const DeviceObjects::TraceMotion::Inputs inputs = {
      .taa = taa,
      .metrics = settings.metrics,
      .object_motion = {object_motion_views.redrawn.Get(), object_motion_views.drawn_motion.Get(), object_motion_views.drawn_depth.Get()},
  };
  static_assert(sizeof(inputs) == sizeof(inputs.taa) + sizeof(inputs.metrics) + sizeof(inputs.object_motion), "compared byte by byte");
  if (trace != nullptr) {
    trace->written = objects.trace_motion_frame != runtime.frame || object_motion::internal::undrawn_depth.load(std::memory_order_relaxed) != depth
                     || std::memcmp(&trace->inputs, &inputs, sizeof(inputs)) != 0;
    if (!trace->written) return true;
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ID3D11ShaderResourceView* depth_view = CopyDepth(device.Get(), native, depth);
  if (depth_view == nullptr) return false;
  native->UpdateSubresource(objects.taa_constants.Get(), 0, nullptr, &taa, 0, 0);
  native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &settings, 0, 0);
  objects.uploaded = settings;

  ComPtr<ID3D11ComputeShader> game_shader;
  native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
  std::array<ID3D11ShaderResourceView*, 5> game_views = {};
  native->CSGetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
  std::array<ID3D11UnorderedAccessView*, 4> game_uavs = {};
  native->CSGetUnorderedAccessViews(0, static_cast<UINT>(game_uavs.size()), game_uavs.data());
  std::array<ID3D11Buffer*, 2> game_constants = {};
  native->CSGetConstantBuffers(0, static_cast<UINT>(game_constants.size()), game_constants.data());
  constexpr std::array<UINT, 4> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
  constexpr std::array<ID3D11ShaderResourceView*, 5> NO_VIEWS = {};
  const std::array<ID3D11ShaderResourceView*, 5> views = {nullptr, depth_view, object_motion_views.redrawn.Get(),
                                                          object_motion_views.drawn_motion.Get(),
                                                          object_motion_views.drawn_depth.Get()};
  const std::array<ID3D11UnorderedAccessView*, 4> uavs = {nullptr, nullptr, motion, nullptr};
  const std::array<ID3D11Buffer*, 2> constants = {objects.settings.Get(), objects.taa_constants.Get()};
  // The views off first (D3D11 drops a binding whose resource is still bound the other way), as Apply's.
  native->CSSetShader((with_depth ? objects.dlaa_prepare_depth : objects.dlaa_prepare).Get(), nullptr, 0);
  native->CSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), KEEP_COUNTS.data());
  native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  native->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);

  native->CSSetShader(game_shader.Get(), nullptr, 0);
  native->CSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(game_uavs.size()), game_uavs.data(), KEEP_COUNTS.data());
  native->CSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
  native->CSSetConstantBuffers(0, static_cast<UINT>(game_constants.size()), game_constants.data());
  for (auto* view : game_views) {
    if (view != nullptr) view->Release();
  }
  for (auto* uav : game_uavs) {
    if (uav != nullptr) uav->Release();
  }
  for (auto* buffer : game_constants) {
    if (buffer != nullptr) buffer->Release();
  }
  objects.motion_joined = joined;
  if (trace != nullptr) {
    trace->inputs = inputs;
    // Not while what moves has targets of two channels yet, and where nothing moved the camera's is every pixel's.
    trace->depth_change = with_depth && (object_motion_views.depth_change || !object_motion_views.drawn_motion);
  }
  return true;
}

// WriteMotion from the texture of `depth_view` where it has the format of the sun light draws' depth (else CopyDepth would
// make its copy again twice a frame). With runtime.mutex held.
inline bool WriteMotionOf(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth_view, ID3D11UnorderedAccessView* motion) {
  ComPtr<ID3D11Resource> resource;
  depth_view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  if (SUCCEEDED(resource.As(&depth))) depth->GetDesc(&depth_desc);
  D3D11_TEXTURE2D_DESC scene_desc = {};
  if (runtime.scene_depth) runtime.scene_depth->GetDesc(&scene_desc);
  return depth && depth_desc.Format == scene_desc.Format && WriteMotion(native, depth.Get(), motion);
}

// dlaa_bridge::RT_SCENE_TRACE_MOTION (R-1022): the bridge's motion is this frame's against last frame's camera, and
// RT_SCENE_MOTION_DEPTH where its z holds the view depth's change (of the water by the reflections' request, whose rays leave from it:
// it was drawn into the depth, so that request writes again); else 0. Not where it could not be written, on a frame without a last one (its motion is 0: the frame after one without DLSS and TAA),
// on a camera cut or before this frame's camera was seen (a cut not told yet), nor for a host whose objects' motion is not
// found every frame (object_motion::Shaders::past_compute_shader): the helper's denoisers then keep their own camera's
// motion, and nothing is written, for nobody would read it. Written at the frame's first request (a trace at the game's AO pass, before the sun light draws), and again at each
// later one that something was drawn before (the ocean, rivers, props: WriteMotion's `trace`). The helper is done with the
// last one by then: it reads the motion in the one command list between its wait for a request's value and its signal of the next (rt_d3d12.hpp Trace, Paths, Di),
// which the game's GPU was told to wait for right after that request (dlaa_bridge.hpp Request), or is told here
// (BeforeSharedWrites, where that request had no result).
inline uint32_t WriteTraceMotion(ID3D11DeviceContext* native) {
  const std::unique_lock lock(runtime.mutex);
  auto& bridge = dlaa_bridge::bridge;
  auto& objects = runtime.objects;
  const bool late = std::exchange(runtime.late_motion, false);
  if (!bridge.motion.uav || !object_motion::KnowsPast()) return 0;
  const bool early = !runtime.scene_depth;
  // Before the frame's first sun light draw its depth is the kept channel 4, the same depth-stencil buffer, once the game
  // copied it this frame for its AO pass (TraceGuides' from_copy).
  ComPtr<ID3D11Texture2D> depth = runtime.scene_depth;
  if (early && runtime.gbuffer_frame + 1 >= runtime.frame && runtime.guides_gbuffer[3] && depth_copy.load(std::memory_order_relaxed) != 0) {
    ComPtr<ID3D11Resource> kept;
    runtime.guides_gbuffer[3]->GetResource(kept.GetAddressOf());
    kept.As(&depth);
  }
  auto& undrawn_depth = object_motion::internal::undrawn_depth;
  if (late) {
    undrawn_depth.store(nullptr, std::memory_order_relaxed);
  }
  // The helper's last frame-generation present may still copy the bridge's motion (a no-op before a trace request, which
  // waited for it already).
  dlaa_bridge::BeforeSharedWrites(native);
  if (!WriteMotion(native, depth.Get(), bridge.motion.uav.Get(), &objects.trace_motion)) return 0;
  if (objects.trace_motion.written) {
    objects.trace_motion_frame = runtime.frame;
    undrawn_depth.store((object_motion::internal::draws_watched.load(std::memory_order_relaxed) ? depth.Get() : nullptr), std::memory_order_relaxed);
  }
  if (frame_trace::Tracing()) {
    if (!objects.trace_motion.written) {
      frame_trace::Mark("bridge motion kept: nothing drawn since its last write");
    } else {
      frame_trace::Mark(late ? "bridge motion written with the late surfaces" : (early ? "bridge motion written before the sun light draws" : "bridge motion written after the first sun light draw"));
    }
  }
  if (!objects.motion_joined || runtime.camera_frame != runtime.frame || camera_cut::frame_cut.load(std::memory_order_relaxed)) return 0;
  return dlaa_bridge::RT_SCENE_TRACE_MOTION | (objects.trace_motion.depth_change ? dlaa_bridge::RT_SCENE_MOTION_DEPTH : 0u);
}

// Object motion's view of a draw with `camera`: DLAA or TAA ran last frame, `camera` holds the main view's camera uploaded
// this frame, and last frame's is known (the sun light draws': this frame's once they ran).
inline bool MotionView(ID3D11Buffer* camera, object_motion::View* view) {
  const std::shared_lock lock(runtime.mutex);
  if ((!Upscales(runtime.settings.method) && runtime.settings.method != Method::TAA) || runtime.applied_frame + 1 != runtime.frame) return false;
  const auto upload = std::ranges::find(runtime.uploads, camera, &Upload::buffer);
  const Camera& previous = (runtime.camera_frame == runtime.frame ? runtime.previous_camera : runtime.camera);
  if (upload == runtime.uploads.end() || !upload->camera.valid || !previous.valid) return false;
  *view = {
      .frame = runtime.frame,
      .width = runtime.display_width,
      .height = runtime.display_height,
      .constants = {.current = upload->camera.view_projection,
                    .previous = previous.view_projection,
                    .times = {previous.time, upload->camera.time, static_cast<float>(runtime.render_width),
                              static_cast<float>(runtime.render_height)},
                    .game_jitter = {upload->camera.jitter_clip[0], upload->camera.jitter_clip[1], 0.f, 0.f},
                    .eye = {upload->camera.position[0], upload->camera.position[1], upload->camera.position[2], 0.f},
                    .previous_eye = {previous.position[0], previous.position[1], previous.position[2], 0.f}},
      .camera_cut = camera_cut::frame_cut.load(std::memory_order_relaxed),
  };
  return true;
}

// DLSS below 100%: the game's own viewports and scissor rectangles back where the scaled ones are still bound: after the
// tone mapper (the game draws on without binding them again), or at the upscaler's place before it (EvaluateScene).
inline void RestoreGameViewportsAndScissors(ID3D11DeviceContext* native) {
  std::array<D3D11_VIEWPORT, 16> current = {};
  UINT count = static_cast<UINT>(current.size());
  native->RSGetViewports(&count, current.data());
  {
    const std::unique_lock viewport_lock(bound_viewports.mutex);
    const auto& bound = bound_viewports;
    bool still_scaled = count == bound.count && count != 0;
    for (UINT index = 0; index < count && still_scaled; ++index) {
      const auto& viewport = bound.scaled[index];
      still_scaled = current[index].TopLeftX == viewport.x && current[index].TopLeftY == viewport.y
                     && current[index].Width == viewport.width && current[index].Height == viewport.height;
    }
    if (still_scaled) {
      std::array<D3D11_VIEWPORT, 16> original = {};
      for (UINT index = 0; index < count; ++index) {
        const auto& viewport = bound.original[index];
        original[index] = {viewport.x, viewport.y, viewport.width, viewport.height, viewport.min_depth, viewport.max_depth};
      }
      native->RSSetViewports(count, original.data());
    }
  }
  std::array<D3D11_RECT, 16> rects = {};
  UINT rect_count = static_cast<UINT>(rects.size());
  native->RSGetScissorRects(&rect_count, rects.data());
  const std::unique_lock scissor_lock(bound_scissors.mutex);
  const auto& bound = bound_scissors;
  bool still_scaled = rect_count == bound.count && rect_count != 0;
  for (UINT index = 0; index < rect_count && still_scaled; ++index) {
    const auto& rect = bound.scaled[index];
    still_scaled = rects[index].left == rect.left && rects[index].top == rect.top && rects[index].right == rect.right
                   && rects[index].bottom == rect.bottom;
  }
  if (still_scaled) {
    for (UINT index = 0; index < rect_count; ++index) {
      const auto& rect = bound.original[index];
      rects[index] = {rect.left, rect.top, rect.right, rect.bottom};
    }
    native->RSSetScissorRects(rect_count, rects.data());
  }
}

// The interface's draws at the display's size. In a frame with a main view they come after its 3D part. With that part still open at
// one and no main camera uploaded, this frame has none (a loading screen's first: `scaling` follows the frame before): the part ends
// here, and the viewport and scissor scaled as they were bound are the display's again.
constexpr auto OnInterfaceDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!scaling.load(std::memory_order_relaxed)) return {};
  auto* native = ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  native->RSGetViewports(&count, &viewport);
  const std::unique_lock lock(runtime.mutex);
  // Upload::frame, not its camera's `valid`: another view written into the same buffer later clears that one.
  if (count == 0 || viewport.Width != static_cast<float>(runtime.render_width) || viewport.Height != static_cast<float>(runtime.render_height)
      || std::ranges::any_of(runtime.uploads, [](const Upload& upload) { return upload.frame == runtime.frame; })) {
    return {};
  }
  scaling.store(false);
  main_view.store(false, std::memory_order_relaxed);
  runtime.scene_end_frame = runtime.frame;
  RestoreGameViewportsAndScissors(native);
  return {};
};

// The feature whose render sizes DLSS's modes take, and how many answers without its sizes a set gets before the picked share
// is drawn instead [OURS: a helper that never gives them would else keep the upscaler off].
inline dlaa_bridge::RenderSizesFeature NgxSizesFeature(const Settings& settings) {
  return (settings.ray_reconstruction && !dlaa_bridge::bridge.rr_refused) ? dlaa_bridge::RENDER_SIZES_RR : dlaa_bridge::RENDER_SIZES_DLSS;
}
constexpr uint32_t NGX_SIZE_ASKS = 120;

using dlaa_bridge::HelperAnswers;

// A frame drawn below 100% without an upscaler's result: `view`'s corner of the render size stretched over the display into
// `result`, read where the jitter moved it (aa_dlaa_finish's DLAA_DEBUG_STRETCH). After PrepareDevice and PrepareSize.
inline void StretchCorner(ID3D11DeviceContext* native, ID3D11ShaderResourceView* view) {
  const auto& objects = runtime.objects;
  const TaaConstants taa = {.jitter = {runtime.jitter[0], -runtime.jitter[1]}};
  native->UpdateSubresource(objects.taa_constants.Get(), 0, nullptr, &taa, 0, 0);
  UploadSettings(native, {
                             .metrics = Metrics(objects.width, objects.height),
                             .dlaa_debug = {DLAA_DEBUG_STRETCH, static_cast<float>(runtime.render_width),
                                            static_cast<float>(runtime.render_height), DLAA_FEED_SCENE_LIGHT},
                         });
  const ComputeScope compute(native);
  compute.Bind(objects.dlaa_finish.Get(), {nullptr, view}, {objects.result_uav.Get()});
  native->Dispatch((objects.width + 7) / 8, (objects.height + 7) / 8, 1);
  compute.Bind(nullptr, {}, {});
}

// The upscaler's place before the tone mapper, at the frame's first reader of the lit scene (`scene`, its `view`): the 3D
// part of the frame ends here, then the upscaler runs on the scene into `result` for its readers (scene_replaced).
// Below 100% without a result (the helper busy or gone, a refused size, no camera) the scene's corner is stretched there:
// the rest of the frame draws at the display's size either way. While the size asked for is not the drawn one (the
// helper starting, NGX's sizes on their way) nothing is evaluated: one upscaler feature is made, at its final size.
inline void EvaluateScene(ID3D11DeviceContext* native, ID3D11Texture2D* scene, ID3D11ShaderResourceView* view) {
  auto& objects = runtime.objects;
  runtime.scene_end_frame = runtime.frame;
  runtime.scene = scene;
  runtime.scene_scaled = scaling.exchange(false);
  main_view.store(false, std::memory_order_relaxed);
  if (runtime.scene_scaled) RestoreGameViewportsAndScissors(native);
  if (grey_wanted.load(std::memory_order_relaxed)) {
    const auto& points = FramePoints();
    ComPtr<ID3D11Resource> resource;
    if (points.texture) {
      points.texture->GetResource(&resource);
    } else if (points.constants) {
      resource = points.constants;
    }
    const float grey = runtime.grey_readback.Update(native, resource.Get());
    middle_grey::latest.store(grey, std::memory_order_relaxed);
    // Its first frames have none yet: the readback is three frames late.
    runtime.no_grey_frames = (resource && grey == 0.f) ? (runtime.no_grey_frames + 1) : 0;
    if (constexpr uint32_t NO_GREY_FRAMES = 60; runtime.no_grey_frames == NO_GREY_FRAMES && !std::exchange(runtime.logged_no_grey, true)) {
      D3D11_SHADER_RESOURCE_VIEW_DESC points_desc = {};
      if (points.texture) points.texture->GetDesc(&points_desc);
      renodx::utils::log::i(std::format("[Total War] The scene's middle grey is not known (the tone mapper's points: {}): no firefly filter, "
                                        "no limit for Ray Reconstruction's picture.",
                                        (points.texture ? std::format("format {}", static_cast<uint32_t>(points_desc.Format)) : std::string("constants"))));
    }
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  const Method method = runtime.settings.method;
  if (!PrepareDevice(device.Get()) || !PrepareSize(device.Get(), runtime.display_width, runtime.display_height, method)) return;
  const bool seen = runtime.camera_frame == runtime.frame && runtime.scene_depth;
  if (seen) {
    runtime.scene_seen_frame = runtime.frame;
  }
  if (seen && runtime.scene_waits) {
    // The set that stands answers as it is; it is exchanged between two frames, once the sizes are known (SetWillChange).
    const auto& bridge = dlaa_bridge::bridge;
    const std::array<uint32_t, 2> display = {runtime.display_width, runtime.display_height};
    // As Prepare asks of a set: on this device, its fence not at all ones (a GPU reset). The sizes' request goes through both.
    ComPtr<ID3D11Device5> device5;
    const bool stands = runtime.settings.render_size_inputs && std::array<uint32_t, 2>{bridge.width, bridge.height} == display
                        && !bridge.watchdog.failed.load() && SUCCEEDED(device.As(&device5)) && bridge.device == device5
                        && (!bridge.fence || bridge.fence->GetCompletedValue() != UINT64_MAX);
    if ((stands || PrepareBridge(device.Get())) && HelperAnswers() && runtime.settings.dlss_mode && method == Method::DLAA
        && runtime.size_asks[NgxSizesFeature(runtime.settings)] < NGX_SIZE_ASKS
        && !dlaa_bridge::NgxRenderSizes(NgxSizesFeature(runtime.settings), display)) {
      // Of the feature in use alone: for Ray Reconstruction's the helper starts its D3D12 device and NVIDIA's runtime on it,
      // 0.7 s more of this thread's wait at a session's first battle with it off (R-2647). Turned on later: asked for then.
      dlaa_bridge::AskRenderSizes(native, 1u << NgxSizesFeature(runtime.settings));
      // Not while the helper still opens (no answer: seconds to minutes after a driver update; the sizes come with it).
      if (!dlaa_bridge::Opening() && !dlaa_bridge::NgxRenderSizes(NgxSizesFeature(runtime.settings), display)
          && ++runtime.size_asks[NgxSizesFeature(runtime.settings)] == NGX_SIZE_ASKS) {
        renodx::utils::log::w("[Total War] Anti-aliasing: NGX gave no render sizes: the picked share of the display is drawn.");
      }
    }
  } else {
    Apply(native, scene, runtime.scene_scaled, upscaler_feed::ColorStage::SCENE_LINEAR);
  }
  runtime.scene_replaced = runtime.upscaled_frame == runtime.frame;
  frame_trace::Mark(runtime.scene_replaced ? "scene read: the upscaler ran before it" : "scene read: no upscaler's result");
  if (runtime.scene_replaced || !runtime.scene_scaled) return;
  StretchCorner(native, view);
  runtime.scene_replaced = true;
}

// The upscaler's Debug View over the tone mapper's output (`target`) when it ran before it: the motion it got, the
// objects' own or the warp error, from its inputs.
inline void DrawDebugView(ID3D11DeviceContext* native, ID3D11Texture2D* target) {
  auto& objects = runtime.objects;
  const auto& bridge = dlaa_bridge::bridge;
  const auto motion = object_motion::Target(native, runtime.frame);
  UploadSettings(native, {
                             .metrics = Metrics(objects.width, objects.height),
                             .dlaa_debug = {static_cast<float>(runtime.settings.debug_view), static_cast<float>(runtime.render_width),
                                            static_cast<float>(runtime.render_height), DLAA_FEED_SCENE_LIGHT},
                         });
  {
    const ComputeScope compute(native);
    compute.Bind(objects.dlaa_finish.Get(),
                 {nullptr, bridge.color.srv.Get(), bridge.motion.srv.Get(), motion.redrawn.Get(), objects.depth_srv.Get(),
                  motion.drawn_motion.Get(), motion.drawn_depth.Get(), objects.warp_history_srv.Get()},
                 {objects.result_uav.Get()});
    native->Dispatch((objects.width + 7) / 8, (objects.height + 7) / 8, 1);
    compute.Bind(nullptr, {}, {});
  }
  native->CopyResource(target, objects.result.Get());
}

// A display-size, one-sample texture behind `view`; null: another.
inline ComPtr<ID3D11Texture2D> MainViewTexture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
  if (view == nullptr) return nullptr;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return nullptr;
  texture->GetDesc(desc);
  const bool main = desc->Width == runtime.display_width && desc->Height == runtime.display_height && desc->SampleDesc.Count == 1
                    && desc->ArraySize == 1;
  return main ? texture : nullptr;
}

// Whether the tone mapper's points are noted: for the upscaler's exposure, the middle grey or FSR's masks.
inline bool PointsWanted() {
  return exposure_wanted.load(std::memory_order_relaxed) || grey_wanted.load(std::memory_order_relaxed)
         || masks_wanted.load(std::memory_order_relaxed);
}

constexpr bool IsRgba16(DXGI_FORMAT format) {
  return format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R16G16B16A16_TYPELESS;
}

// The points the next frame's tone mapper reads (ExposurePoints), once a frame each (a later note in a frame: that one's).
inline void NotePoints(ComPtr<ID3D11ShaderResourceView> texture, ComPtr<ID3D11Buffer> constants, bool drawn) {
  auto& points = runtime.points;
  if (points[0].frame != runtime.frame) {
    std::swap(points[0], points[1]);
  }
  points[0] = {.texture = std::move(texture), .constants = std::move(constants), .frame = runtime.frame, .drawn = drawn};
  runtime.no_points = false;
}

// A draw that writes the next frame's black and white points (SceneReaders::points_shaders): its 1x1 target noted.
constexpr auto OnPointsDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!PointsWanted()) return {};
  auto* native = ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (!target) return {};
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  const std::unique_lock lock(runtime.mutex);
  // The game takes two textures in turn: last time's view of this one.
  for (const auto& noted : runtime.points) {
    ComPtr<ID3D11Resource> held;
    if (noted.texture) noted.texture->GetResource(held.GetAddressOf());
    if (held == resource) {
      NotePoints(noted.texture, nullptr, true);
      return {};
    }
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> view;
  if (SUCCEEDED(device->CreateShaderResourceView(resource.Get(), nullptr, view.GetAddressOf()))) {
    NotePoints(view, nullptr, true);
  }
  return {};
};

// Whether a reader of the lit scene (`reader`) gets the upscaler's result in its place for this draw: the frame's first
// one starts the evaluation; later ones only where they read that same scene, before the tone mapper has drawn (a depth
// of field pass's new picture, a portrait or a small view is never replaced), or behind it where the table says so.
inline bool ReplaceScene(ID3D11DeviceContext* native, const SceneReader& reader) {
  const std::unique_lock lock(runtime.mutex);
  if (runtime.tonemapped_frame == runtime.frame && !reader.behind_tone_mapper) return false;
  D3D11_TEXTURE2D_DESC desc = {};
  if (reader.tone_mapper) {
    ComPtr<ID3D11RenderTargetView> target;
    native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
    if (!MainViewTexture(target.Get(), &desc) || !(IsRgba16(desc.Format) || desc.Format == scene_readers.tone_mapper_format)) return false;
  }
  ComPtr<ID3D11ShaderResourceView> view;
  if (reader.compute) {
    native->CSGetShaderResources(reader.scene_slot, 1, view.GetAddressOf());
  } else {
    native->PSGetShaderResources(reader.scene_slot, 1, view.GetAddressOf());
  }
  const ComPtr<ID3D11Texture2D> scene = MainViewTexture(view.Get(), &desc);
  if (!scene || (desc.Format != DXGI_FORMAT_R11G11B10_FLOAT && !IsRgba16(desc.Format))) return false;
  if (reader.constant_points && PointsWanted()) {
    ComPtr<ID3D11Buffer> constants;
    native->PSGetConstantBuffers(reader.constant_points_slot, 1, constants.GetAddressOf());
    if (constants) NotePoints(nullptr, constants, true);
  }
  if (runtime.scene_end_frame != runtime.frame) {
    if (reader.behind_tone_mapper) return false;
    // The engine still draws into it after this reader: the game's own scene here, below 100% its corner by the reader's share.
    if (runtime.objects.late_scene_draws && !reader.tone_mapper) return false;
    EvaluateScene(native, scene.Get(), view.Get());
  }
  if (reader.points_slot && PointsWanted()) {
    ComPtr<ID3D11ShaderResourceView> points;
    native->PSGetShaderResources(*reader.points_slot, 1, points.GetAddressOf());
    ComPtr<ID3D11Resource> read;
    if (points) points->GetResource(read.GetAddressOf());
    // The exposure given is the one this tone mapper multiplies by (the two textures' turns were read from traces).
    if (const auto& noted = FramePoints();
        noted.drawn && runtime.upscaler_input && runtime.upscaler_input->exposure && !runtime.logged_points) {
      ComPtr<ID3D11Resource> given;
      if (noted.texture) noted.texture->GetResource(given.GetAddressOf());
      if (read != given) {
        renodx::utils::log::w("[Total War] Anti-aliasing: the tone mapper reads other black and white points than the upscaler's exposure came from.");
        runtime.logged_points = true;
      }
    }
    // No points pass drew this frame (some frames clear its texture instead): the next frame's exposure from what is read now.
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC points_desc = {};
    if (read && SUCCEEDED(read.As(&texture))) texture->GetDesc(&points_desc);
    if (runtime.points[0].frame != runtime.frame && points_desc.Width == 1 && points_desc.Height == 1) {
      NotePoints(points, nullptr, false);
    }
  }
  if (!runtime.scene_replaced || runtime.scene.Get() != scene.Get()) return false;
  runtime.reader_view = view;
  ID3D11ShaderResourceView* result = runtime.objects.result_srv.Get();
  if (reader.compute) {
    native->CSSetShaderResources(reader.scene_slot, 1, &result);
  } else {
    native->PSSetShaderResources(reader.scene_slot, 1, &result);
  }
  // Below 100% the result fills the display: the reader takes its inputs as whole views (render_scale.hlsli: shares 1), one
  // behind the tone mapper the scene alone (its other inputs are the render size's).
  // view_share's own callback ran before this one (the command-wide ones run first) and binds the next draw's again.
  if (runtime.scene_scaled && reader.behind_tone_mapper) {
    view_share::internal::Bind(native,
                               {0.f, 0.f, static_cast<float>(runtime.render_width) / static_cast<float>(runtime.display_width),
                                static_cast<float>(runtime.render_height) / static_cast<float>(runtime.display_height)},
                               reshade::api::pipeline_stage::pixel_shader);
  } else if (runtime.scene_scaled) {
    view_share::internal::Bind(native, {1.f, 1.f, 1.f, 1.f},
                               reader.compute ? reshade::api::pipeline_stage::compute_shader : reshade::api::pipeline_stage::pixel_shader);
  }
  return true;
}

// A draw of the engine's 3D UI layer (SceneReaders::late_draws) into the lit scene after the upscaler took it: it is missing
// in this frame's result, so from the next frame on the upscaler runs at the tone mapper's own read, with the layer in the
// scene. [OURS: NVIDIA has the UI after the upscaler; the engine draws this layer into the lit scene with the scene's
// depth, so it is upscaled with it, as before this change.]
constexpr auto OnLateSceneDraw = []<typename T, typename Context>(
                                     Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!before_tone_map.load(std::memory_order_relaxed)) return {};
  auto* native = ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (!target) return {};
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  const std::unique_lock lock(runtime.mutex);
  if (runtime.objects.late_scene_draws || runtime.scene_end_frame != runtime.frame || runtime.tonemapped_frame == runtime.frame
      || runtime.scene != resource) {
    return {};
  }
  runtime.objects.late_scene_draws = true;
  renodx::utils::log::i(std::format("[Total War] Anti-aliasing: the game draws into the scene after its first reader (shader "
                                    "0x{:08X}): the upscaler runs at the tone mapper from the next frame on.",
                                    command.template GetCallbackData<T>()));
  if (runtime.color_before_asked) {
    renodx::utils::log::i("[Total War] Anti-aliasing: the picture before particles would lack that draw: Ray Reconstruction gets none any more.");
  }
  return {};
};

// The main view's lit scene where it is the one target bound (no UAV beside it) and its whole view is drawn, with the bound
// `target` and `depth`; null: another.
inline ComPtr<ID3D11Texture2D> BoundLitScene(ID3D11DeviceContext* native, ComPtr<ID3D11RenderTargetView>* target,
                                             ComPtr<ID3D11DepthStencilView>* depth) {
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> output_views = {};
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), depth->ReleaseAndGetAddressOf(), 0,
                                                    static_cast<UINT>(output_views.size()), output_views.data());
  target->Attach(targets[0]);
  bool alone = true;
  for (auto* other : std::span(targets).subspan(1)) {
    if (other == nullptr) continue;
    alone = false;
    other->Release();
  }
  for (auto* output_view : output_views) {
    if (output_view == nullptr) continue;
    alone = false;
    output_view->Release();
  }
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  native->RSGetViewports(&count, &viewport);
  if (!alone || count == 0 || viewport.TopLeftX != 0.f || viewport.TopLeftY != 0.f
      || viewport.Width != static_cast<float>(runtime.render_width) || viewport.Height != static_cast<float>(runtime.render_height)) {
    return nullptr;
  }
  D3D11_TEXTURE2D_DESC desc = {};
  ComPtr<ID3D11Texture2D> scene = MainViewTexture(target->Get(), &desc);
  return (scene && (desc.Format == DXGI_FORMAT_R11G11B10_FLOAT || IsRgba16(desc.Format))) ? scene : nullptr;
}

// The fog drew over the lit scene (its shader's own registration: rt_scene.hpp OnFogDraw has no post callback without fog
// shadows): the main view's rectangle kept for ColorBefore. What the game draws after it is see-through, but for what
// OnDrawnBeforeTransparency adds.
constexpr auto OnFogDrawn = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!color_before_wanted.load(std::memory_order_relaxed)) return {};
  return {.post_callback = [](Context& drawn, const void*) {
    auto* native = ImmediateContext(drawn.cmd_list);
    if (native == nullptr) return;
    const std::unique_lock lock(runtime.mutex);
    if (runtime.scene_end_frame == runtime.frame) return;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    const ComPtr<ID3D11Texture2D> scene = BoundLitScene(native, &target, &depth);
    if (!scene) return;
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    if (!PrepareDevice(device.Get())) return;
    auto& copy = runtime.objects.color_before;
    D3D11_TEXTURE2D_DESC desc = {};
    scene->GetDesc(&desc);
    const DXGI_FORMAT format = (IsRgba16(desc.Format) ? DXGI_FORMAT_R16G16B16A16_FLOAT : desc.Format);
    if (runtime.color_before_asked) {
      // Ray Reconstruction's, by the colour's own shader straight into the shared picture: the same bits where nothing is drawn over
      // it, as every difference counts as a see-through thing [NV: DLSS-RR Integration Guide 310.9.16 3.4.11, a "snapshot of noisy color
      // buffer before any transparencies are rendered on top"]. No plain copy: the shader's max() turns the scene's NaN into 0 in both.
      // Where the clouds are drawn over such a texel this picture is the cloud over 0, the colour 0.
      const auto& shared = dlaa_bridge::bridge.rr_extra_textures[dlaa_bridge::RR_EXTRA_COLOR_BEFORE];
      D3D11_TEXTURE2D_DESC shared_desc = {};
      if (shared.texture) {
        shared.texture->GetDesc(&shared_desc);
      }
      // Not in a set of another format or size (PrepareBridge's wait, a frame before the first set): none this frame.
      if (shared_desc.Width != desc.Width || shared_desc.Height != desc.Height || shared_desc.Format != format) return;
      if (copy.texture != shared.texture) {
        copy = {.texture = shared.texture, .srv = shared.srv};
        if (FAILED(device->CreateRenderTargetView(shared.texture.Get(), nullptr, copy.rtv.GetAddressOf()))) {
          copy = {};
          return;
        }
      }
      ID3D11ShaderResourceView* scene_view = FrameView(device.Get(), scene.Get());
      if (scene_view == nullptr) return;
      ShaderSettings settings = runtime.objects.uploaded;
      settings.metrics = Metrics(runtime.render_width, runtime.render_height);
      settings.dlaa_debug[3] = DLAA_FEED_SCENE_LIGHT;
      settings.reconstruction = {};  // its limit comes last, with the frame's own grey (Apply)
      UploadSettings(native, settings);
      dlaa_bridge::BeforeSharedWrites(native);
      // The scene is the bound target: off while it is read.
      native->OMSetRenderTargets(0, nullptr, nullptr);
      {
        const ComputeScope compute(native);
        compute.Bind(runtime.objects.dlaa_prepare.Get(), {scene_view}, {shared.uav.Get()});
        native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);
        compute.Bind(nullptr, {}, {});
      }
      native->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
      copy.source = scene;
      copy.frame = runtime.frame;
      frame_trace::Mark("picture before particles: drawn after the fog");
      return;
    }
    D3D11_TEXTURE2D_DESC made = {};
    if (copy.texture) copy.texture->GetDesc(&made);
    if (made.Width != desc.Width || made.Height != desc.Height || made.Format != format) {
      copy = {};
      desc = {.Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
              .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
      if (FAILED(device->CreateTexture2D(&desc, nullptr, copy.texture.GetAddressOf()))
          || FAILED(device->CreateRenderTargetView(copy.texture.Get(), nullptr, copy.rtv.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(copy.texture.Get(), nullptr, copy.srv.GetAddressOf()))) {
        copy = {};
        if (!std::exchange(runtime.logged_color_before, true)) {
          renodx::utils::log::w("[Total War] Anti-aliasing: the picture before particles could not be made (video memory?): FSR's masks take "
                                "the particles' cover alone.");
        }
        return;
      }
    }
    const D3D11_BOX box = {.right = runtime.render_width, .bottom = runtime.render_height, .back = 1};
    native->CopySubresourceRegion(copy.texture.Get(), 0, 0, 0, 0, scene.Get(), 0, &box);
    copy.source = scene;
    copy.frame = runtime.frame;
    frame_trace::Mark("picture before particles: copied after the fog");
  }};
};

// A draw into the lit scene after the fog that is no see-through layer over a solid surface (InstallColorBefore): once more
// into ColorBefore, with the game's depth, blend and constants (the clouds and the sun test depth and write none, the overlay
// has none bound: 469 frame traces).
constexpr auto OnDrawnBeforeTransparency = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                || std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    if (!color_before_wanted.load(std::memory_order_relaxed)) return {};
    return {.post_callback = [](Context& drawn, const void*) {
      auto* native = ImmediateContext(drawn.cmd_list);
      if (native == nullptr) return;
      const std::unique_lock lock(runtime.mutex);
      const auto& copy = runtime.objects.color_before;
      if (copy.frame != runtime.frame || runtime.scene_end_frame == runtime.frame) return;
      ComPtr<ID3D11RenderTargetView> target;
      ComPtr<ID3D11DepthStencilView> depth;
      if (BoundLitScene(native, &target, &depth) != copy.source) return;
      native->OMSetRenderTargets(1, copy.rtv.GetAddressOf(), depth.Get());
      frame_history::DrawAgain(native, drawn.arguments);
      native->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
    }};
  } else {
    return {};
  }
};

// FSR's masks: the game's particle blend `game` with the particles' cover as its second target, made once: what is left there
// x (1 - alpha), as the scene under them. Another blend than over (added light): the cover stays.
inline ID3D11BlendState* CoverBlend(ID3D11Device* device, ID3D11BlendState* game) {
  auto& blends = runtime.objects.cover_blends;
  if (const auto known = std::ranges::find(blends, game, [](const auto& entry) { return entry.first.Get(); }); known != blends.end()) {
    return known->second.Get();
  }
  D3D11_BLEND_DESC desc = CD3D11_BLEND_DESC(D3D11_DEFAULT);
  if (game != nullptr) game->GetDesc(&desc);
  if (!desc.IndependentBlendEnable) {
    std::ranges::fill(desc.RenderTarget, D3D11_RENDER_TARGET_BLEND_DESC(desc.RenderTarget[0]));
    desc.IndependentBlendEnable = TRUE;
  }
  const bool over = desc.RenderTarget[0].BlendEnable && desc.RenderTarget[0].DestBlend == D3D11_BLEND_INV_SRC_ALPHA;
  desc.RenderTarget[1] = {
      .BlendEnable = TRUE,
      .SrcBlend = D3D11_BLEND_ZERO,
      .DestBlend = D3D11_BLEND_INV_SRC_COLOR,
      .BlendOp = D3D11_BLEND_OP_ADD,
      .SrcBlendAlpha = D3D11_BLEND_ZERO,
      .DestBlendAlpha = D3D11_BLEND_ONE,
      .BlendOpAlpha = D3D11_BLEND_OP_ADD,
      .RenderTargetWriteMask = static_cast<UINT8>(over ? D3D11_COLOR_WRITE_ENABLE_RED : 0),
  };
  ComPtr<ID3D11BlendState> cover;
  device->CreateBlendState(&desc, cover.GetAddressOf());
  blends.emplace_back(game, cover);
  return cover.Get();
}

// FSR's masks: a particle draw into the lit scene (one of masked_particle_shaders': the add-on's replacement, which writes its cover
// to SV_Target1, is what the game made at their creation) gets the cover beside it. Registered after the hooks that ask for one
// target. The game's targets and blend go back at finalize (a bypass runs no post callback).
constexpr auto OnMaskedParticleDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!masks_wanted.load(std::memory_order_relaxed)) return {};
  auto* native = ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  const std::unique_lock lock(runtime.mutex);
  if (runtime.scene_end_frame == runtime.frame) return {};
  auto& game = runtime.masked_draw;
  // Particle Resolution's layer is bound instead: its composite has the cover (LayerCover).
  if (!BoundLitScene(native, &game.target, &game.depth)) {
    game = {};
    return {};
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  native->OMGetBlendState(game.blend.ReleaseAndGetAddressOf(), game.blend_factor.data(), &game.sample_mask);
  ID3D11RenderTargetView* cover = (PrepareDevice(device.Get()) ? FrameCover(native) : nullptr);
  ID3D11BlendState* blend = (cover != nullptr ? CoverBlend(device.Get(), game.blend.Get()) : nullptr);
  if (blend == nullptr) {
    game = {};
    return {};
  }
  const std::array targets = {game.target.Get(), cover};
  native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), game.depth.Get());
  native->OMSetBlendState(blend, game.blend_factor.data(), game.sample_mask);
  if (!std::exchange(runtime.logged_cover, true)) {
    renodx::utils::log::i(std::format("[Total War] Anti-aliasing: FSR's masks: the first smoke or fire drew its cover (shader {:08X}).", command.matched_shader_hash));
  }
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto* context = ImmediateContext(drawn.cmd_list);
    const std::unique_lock finalize_lock(runtime.mutex);
    auto& put_back = runtime.masked_draw;
    context->OMSetRenderTargets(1, put_back.target.GetAddressOf(), put_back.depth.Get());
    context->OMSetBlendState(put_back.blend.Get(), put_back.blend_factor.data(), put_back.sample_mask);
    put_back = {};
  }};
};

// A draw or dispatch of a scene reader (InstallSceneReaders). The game's view goes back at finalize: also when a later
// callback leaves the draw out (a bypass runs no post callback).
constexpr auto OnSceneRead = []<typename T, typename Context>(
                                 Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!before_tone_map.load(std::memory_order_relaxed)) return {};
  auto* native = ImmediateContext(command.cmd_list);
  const auto& reader = command.template GetCallbackData<T>();
  if (native == nullptr || !ReplaceScene(native, reader)) return {};
  return {
      .post_data = std::addressof(reader),
      .finalize_callback = [](Context& drawn, const void* data) {
        const auto& replaced = *static_cast<const SceneReader*>(data);
        auto* context = ImmediateContext(drawn.cmd_list);
        const std::unique_lock lock(runtime.mutex);
        if (replaced.compute) {
          context->CSSetShaderResources(replaced.scene_slot, 1, runtime.reader_view.GetAddressOf());
        } else {
          context->PSSetShaderResources(replaced.scene_slot, 1, runtime.reader_view.GetAddressOf());
        }
        runtime.reader_view.Reset();
      },
  };
};

}  // namespace internal

// The same draws' on_draw: what they cover is not the HUD's opacity.
inline bool OnOutputEffectDraw(reshade::api::command_list* cmd_list) {
  if (auto* native = internal::ImmediateContext(cmd_list); native != nullptr) {
    frame_generation::KeepAlpha(native);
  }
  return true;
}

// A post-processing draw after the output pass (lens flares, their vignette; their on_drawn): part of frame generation's
// HUD-less image (else they count as UI and their pixels are not generated). Not OnTonemapDrawn: Apply would run again.
inline void OnOutputEffectDrawn(reshade::api::command_list* cmd_list) {
  auto* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr || frame_generation::Format() == DXGI_FORMAT_UNKNOWN) return;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  if (!target_view) return;
  ComPtr<ID3D11Resource> resource;
  target_view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> target;
  if (SUCCEEDED(resource.As(&target))) frame_generation::KeepOutput(native, target.Get());
}

// The main view's output pass drew with the heat haze (its shader's on_drawn, after OnTonemapDrawn, which keeps the HUD-less image).
inline void OnHazeDrawn(reshade::api::command_list* cmd_list) {
  auto* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr || !frame_generation::Wanted()) return;
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  const std::unique_lock lock(internal::runtime.mutex);
  if (D3D11_TEXTURE2D_DESC desc = {}; internal::MainViewTexture(target.Get(), &desc)) {
    frame_generation::KeepHaze(native);
  }
}

// The sun disc's jitter (sun00_0x72799792.vs_4_0.hlsl register(b9)). [OURS] b9: no vertex shader of the game's packs
// (Attila's, TDD's) or of the add-on reads it, and no other add-on code binds a vertex shader buffer there (object_motion.hpp
// has b10 - b12).
constexpr UINT SUN_JITTER_SLOT = 9;

// The sun disc's draw (its replacement's on_draw): Attila's sun.hlsl vs30_main projects with sun_VS's own matrices, so
// the camera's jitter (JitterCamera) never reaches it, though all of the frame's geometry takes it [NV: DLSS SDK
// 310.9.16 doc/DLSS_Programming_Guide_Release.pdf (rev. 310.6.0) §3.7 p21, §3.7.2 p22]. The frame's jitter in clip x / y
// per w, as JitterCamera gives the camera (2 x pixels / the render size), goes to b9; 0 after the scene's end, as there, and
// outside the main view.
// [OURS] The route: the shader adds jitter x w to clip x / y; the sun's g_projection upload is not edited. That is the
// guide's "movement to the camera or viewport" (§3.7.2 p22) as a viewport shift: the same jitter x w JitterCamera adds
// to the camera's view-projection rows, and exact for any projection. §3.7.2's projection edit (M[2][0] / M[2][1] +=
// jitter), done in the shader as o0.xy += jitter x r0.z (view z), gives the same result whenever column 3 is
// (0, 0, 1, 0), a perspective projection as the camera's (test/tw_sun_jitter S3: 0 px).
// [OURS] The main view: the bound viewport at 0, 0 with the render size (OnBindViewports scaled it below 100%), not
// JitterCamera's test (the camera registers' display-size viewport and a perspective projection): this draw binds no
// camera buffer. Half-size and other views have other viewports and get 0, as the camera's half-size views get none.
inline bool OnSunDiscDraw(reshade::api::command_list* cmd_list) {
  auto* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr) return true;
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  native->RSGetViewports(&viewport_count, &viewport);
  auto& runtime = internal::runtime;
  const std::shared_lock lock(runtime.mutex);
  // PrepareDevice's (null before a method's first tone mapper, or when its objects failed, which it logs): then null is
  // bound and b9 reads 0 (the game's position), never a buffer another binder left there.
  ID3D11Buffer* jitter_buffer = runtime.objects.sun_jitter.Get();
  if (jitter_buffer != nullptr) {
    // A viewport bound (else the zero viewport would match a zero render size and divide by it: NaN at b9).
    const bool main_view_viewport = viewport_count != 0 && viewport.TopLeftX == 0.f && viewport.TopLeftY == 0.f
                                    && viewport.Width == static_cast<float>(runtime.render_width)
                                    && viewport.Height == static_cast<float>(runtime.render_height);
    std::array<float, 4> jitter_clip = {};
    if (runtime.scene_end_frame != runtime.frame && main_view_viewport) {
      jitter_clip = {2.f * runtime.jitter[0] / viewport.Width, 2.f * runtime.jitter[1] / viewport.Height, 0.f, 0.f};
    }
    native->UpdateSubresource(jitter_buffer, 0, nullptr, jitter_clip.data(), 0, 0);
  }
  native->VSSetConstantBuffers(SUN_JITTER_SLOT, 1, &jitter_buffer);
  return true;
}

// The tone mapper drew (its replaced shaders' on_drawn): its target anti-aliased when it is the display's size.
inline void OnTonemapDrawn(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.view_3d_frame = runtime.frame;
  auto* native = internal::ImmediateContext(cmd_list);
  if (native == nullptr) return;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  if (!target_view) return;
  // Tone mapper draws into other targets (portholes, the campaign's small views) are not the main view's; Rome II's R11G11B10
  // one is where the upscaler has its place before it (SceneReaders::tone_mapper_format), else the RGBA16 pass after it.
  D3D11_TEXTURE2D_DESC desc = {};
  const ComPtr<ID3D11Texture2D> target = internal::MainViewTexture(target_view.Get(), &desc);
  if (!target) return;
  const bool before_tone_map = internal::before_tone_map.load(std::memory_order_relaxed);
  const bool rgba16 = internal::IsRgba16(desc.Format);
  if (!rgba16 && !(before_tone_map && desc.Format == internal::scene_readers.tone_mapper_format)) {
    if (!runtime.logged_unusable) {
      renodx::utils::log::i("[Total War] Anti-aliasing: a tone mapper draw into format ", static_cast<int>(desc.Format),
                            " (not RGBA16) skipped.");
      runtime.logged_unusable = true;
    }
    return;
  }
  // With Anti-Aliasing off too: the views after it (portholes) are not the main one's (frame_history::MainViewport).
  frame_history::tonemapped.store(true, std::memory_order_relaxed);
  if (runtime.settings.method == Method::OFF) return;
  // The tone mapper's own draw after the upscaler's place before it (EvaluateScene); a later pass of its output otherwise.
  const bool first_draw = runtime.tonemapped_frame != runtime.frame;
  const bool own_draw = runtime.scene_end_frame == runtime.frame && first_draw;
  runtime.tonemapped_frame = runtime.frame;
  runtime.scene_end_frame = runtime.frame;
  // DLSS: the 3D span ends with the tone mapper at the latest (the UI after it at the display's size).
  const bool scaled = internal::scaling.exchange(false);
  internal::main_view.store(false, std::memory_order_relaxed);
  if (scaled) internal::RestoreGameViewportsAndScissors(native);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!internal::PrepareDevice(device.Get())) return;
  if (!internal::PrepareSize(device.Get(), desc.Width, desc.Height, runtime.settings.method)) return;
  // After the frame's anti-aliasing: a later pass of its output (Attila's hdr_to_screen after its tone mapper, with the
  // HDR output), frame generation's HUD-less image from it. Not the tone mapper's own output after the upscaler's place
  // before it (linear, much darker: v90's dark HUD-less image).
  const bool later = (runtime.applied_frame == runtime.frame && !own_draw && rgba16);
  if (before_tone_map) {
    // The upscaler had its place before this draw, with a result or without: none after it.
    frame_trace::Mark(own_draw ? "tone mapper drawn: the upscaler ran before it" : "tone mapper drawn");
    if (own_draw) {
      // This frame's passes noted no points and neither did one before: this tone mapper has none (AutoExposure).
      runtime.no_points = internal::PointsWanted() && !runtime.points[0].Known();
    }
    // Over the tone mapper's output, or the pass after it where that one is not RGBA16: D3D11 drops the copy into R11G11B10.
    // Its warp error reads the kept input of the frame before, so this frame's is kept after it.
    if (rgba16 && runtime.upscaled_frame == runtime.frame && runtime.debug_view_frame != runtime.frame) {
      runtime.debug_view_frame = runtime.frame;
      const uint32_t view = runtime.settings.debug_view;
      if (view != 0 && view != 3) internal::DrawDebugView(native, target.Get());
      internal::KeepWarpHistory(native, dlaa_bridge::bridge.color.texture.Get());
    }
  } else if (first_draw) {
    // Once a frame, at its first draw: the tone mapper's own output, the one Settings::linear_frame speaks of. The next hooked pass
    // (hdr_to_screen) writes the display's encoding: SMAA and CMAA2 would smooth it a second time, taken for light, and so would
    // an upscaler whose helper answers only since the first draw.
    frame_trace::Mark(scaled ? "tone mapper drawn: DLSS (render scale) after it" : "tone mapper drawn: DLAA after it");
    internal::Apply(native, target.Get(), scaled, upscaler_feed::ColorStage::TONE_MAPPED);
    if (scaled && runtime.upscaled_frame != runtime.frame && (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0) {
      // No result this frame (another upscaler's first request, a late answer): its corner stretched, as before the tone mapper.
      const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                         .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
      ComPtr<ID3D11ShaderResourceView> view;
      if (SUCCEEDED(device->CreateShaderResourceView(target.Get(), &view_desc, view.GetAddressOf()))) {
        std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
        ComPtr<ID3D11DepthStencilView> game_depth;
        native->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth.GetAddressOf());
        native->OMSetRenderTargets(0, nullptr, nullptr);
        internal::StretchCorner(native, view.Get());
        native->CopyResource(target.Get(), runtime.objects.result.Get());
        native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth.Get());
        for (auto* game_target : game_targets) {
          if (game_target != nullptr) game_target->Release();
        }
      }
    }
  }
  if (later) {
    // DLSS's result sharpened once a frame, on the picture as the display shows it (Attila's hdr_to_screen: the display's
    // encoding, in HDR PsychoV), before the UI and the HUD-less image [NV: NIS_Scaler.h, Pipeline Placement and Color Space
    // and Ranges: after tone mapping, an SDR picture after its OETF].
    if (auto* const sharpen = internal::sharpener.load(std::memory_order_relaxed);
        sharpen != nullptr && runtime.sharpened_frame != runtime.frame && runtime.upscaled_frame == runtime.frame
        && runtime.settings.method == Method::DLAA && runtime.settings.dlss_sharpness > 0.f && runtime.settings.debug_view == 0u) {
      runtime.sharpened_frame = runtime.frame;
      sharpen(native, target.Get(), runtime.settings.dlss_sharpness);
    }
    frame_generation::KeepOutput(native, target.Get());
  }
  frame_trace::Mark("anti-aliasing done");
}

// The host's sharpening of DLSS's result (Settings::dlss_sharpness, above 0 when it is called): the output of the pass after
// the tone mapper, in place.
inline void InstallSharpener(void (*sharpen)(ID3D11DeviceContext* native, ID3D11Texture2D* frame, float sharpness)) {
  internal::sharpener.store(sharpen, std::memory_order_relaxed);
}

// The display's size at the last present, under every method.
inline std::array<uint32_t, 2> DisplaySize() {
  const uint64_t size = internal::display_size.load(std::memory_order_relaxed);
  return {static_cast<uint32_t>(size >> 32), static_cast<uint32_t>(size)};
}

// At present, after Update: whether the set goes before the next frame draws, for one of another size or with other textures [NV: RTXPT
// v1.9.0 Sample.cpp:2710-2757: at the frame's start]; OnReshadePresent then makes that one, behind frame generation's present, which
// still reads this frame's. Never the first set, nor while the helper starts, opens or has not said NGX's sizes: those as in EvaluateScene.
inline bool SetWillChange(reshade::api::swapchain* swapchain) {
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  auto& objects = runtime.objects;
  auto& bridge = dlaa_bridge::bridge;
  auto* device = reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  ComPtr<ID3D11Device5> device5;
  if (!runtime.settings.render_size_inputs || !Upscales(runtime.settings.method) || !runtime.sizes_known || objects.device.Get() != device
      || device == nullptr || FAILED(device->QueryInterface(IID_PPV_ARGS(device5.GetAddressOf()))) || bridge.device != device5
      || objects.width != runtime.display_width || objects.height != runtime.display_height || bridge.width != objects.width
      || bridge.height != objects.height || !internal::HelperAnswers() || dlaa_bridge::Opening() || !internal::PrepareBridge(device, true)) {
    return false;
  }
  runtime.exchange_frame = runtime.frame;
  objects.water_motion = {};
  return true;
}

// The present's end: the set SetWillChange announced in it. Registered after frame generation's (ReShade calls in that order).
inline void OnReshadePresent(reshade::api::effect_runtime*) {
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  if (std::exchange(runtime.exchange_frame, UINT64_MAX) != runtime.frame || !runtime.objects.device) return;
  internal::PrepareBridge(runtime.objects.device.Get());
}

// Every present: the settings, the display's size, a new frame and its jitter (TAA: Halton (2, 3) over 8 frames, centred;
// SMAA T2x: its two sub-samples) while they run (none after a frame without).
inline void Update(reshade::api::swapchain* swapchain, const Settings& settings) {
  const reshade::api::resource_desc back_buffer = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
  // Under Off too: the AO at the sun draws tells the main view's G-buffer by it (ao_at_sun.hpp).
  internal::display_size.store((uint64_t{back_buffer.texture.width} << 32) | back_buffer.texture.height, std::memory_order_relaxed);
  reshade::api::resource_desc display = {};
  // deviation: from Off's old 0 x 0, Off reads the display's size too while a host wants the focal, because the main
  // view is told by it (view_share::Update gets the real size, unscaled, as under SMAA).
  if (settings.method != Method::OFF || settings.main_focal || settings.camera_cut) {
    display = back_buffer;
  }
  const bool camera_watched = Temporal(settings.method) || settings.main_focal || settings.camera_cut;
  internal::camera_watched.store(camera_watched, std::memory_order_relaxed);
  // Objects' motion: TAA's at once (all in this D3D11 addon; MotionView waits for TAA's first frame), an upscaler's once the
  // helper runs (the menus before a battle draw none of it for nothing).
  const bool object_motion_on = settings.object_motion && (settings.method == Method::TAA || (Upscales(settings.method) && dlaa_bridge::bridge.width != 0));
  object_motion::SetActive(object_motion_on);
  // The in-draw targets' format from the next moving draw on (a change makes them again).
  object_motion::internal::drawn_motion_format.store(internal::MotionFormatsFor(settings).drawn, std::memory_order_relaxed);
  object_motion::SetDepthChange(object_motion::DEPTH_CHANGE_RAYS, settings.ray_tracing && !depth_change_shader.empty());
  object_motion::internal::drawn_depth_format.store((settings.ray_tracing && object_motion::KnowsPast() ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT),
                                                    std::memory_order_relaxed);
  object_motion::SetSurfaceTargets(object_motion_on && Upscales(settings.method) && settings.ray_reconstruction
                                   && !surface_guides_shader.empty());
  object_motion::ClearMotionTargets();
  // Its anti-aliasing gone. Not in SetActive: Shogun 2's DLSS calls that each present.
  if (!object_motion_on) {
    object_motion::FreeObjects();
  }
  frame_generation::Update({
      .multiplier = (Upscales(settings.method) ? settings.frame_generation : 0u),
      .reflex_boost = (settings.reflex == 2),
      .frame_limit = settings.frame_limit,
      .preset = settings.frame_preset,
      .hud_recomposition = settings.hud_recomposition,
      .hud_layer = settings.hud_layer,
      .hud_layer_shown = settings.hud_layer_shown,
      .debug_view = settings.frame_debug_view,
      .sdr_output = settings.sdr_output,
  });
  reflex::Update(swapchain, settings.reflex, settings.frame_limit);
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  runtime.settings = settings;
  if (settings.water_guide != WATER_GUIDE_FADED) runtime.objects.water_motion = {};
  // Not in ReleaseStorage: Apply makes its storage after the frame's water, of which the first frame at a size needs the bed.
  if (!settings.late_guides || !settings.ray_reconstruction || settings.method == Method::OFF) runtime.objects.water_bed = {};
  // Off: its storage back.
  if (settings.method == Method::OFF && runtime.objects.width != 0) {
    internal::ReleaseStorage();
  }
  // Another anti-aliasing took over and frame generation's window is hidden: the shared set and the helper's DLSS back (each
  // present until the set is gone: Release waits for a warm-up's end).
  if (auto& bridge = dlaa_bridge::bridge; !Upscales(settings.method) && bridge.width != 0 && bridge.shared != nullptr && bridge.shared->ready != 0
      && frame_generation::Format() == DXGI_FORMAT_UNKNOWN) {
    dlaa_bridge::Release(true);
  }
  if (runtime.display_width != display.texture.width || runtime.display_height != display.texture.height) {
    object_motion::NoteSceneDepth(nullptr);
  }
  runtime.display_width = display.texture.width;
  runtime.display_height = display.texture.height;
  // It reads Direct3D 11 objects: nothing in Warhammer's and Warhammer II's DirectX 12 mode.
  if (swapchain->get_device()->get_api() == reshade::api::device_api::d3d11) {
    frame_trace::OnPresent(runtime.render_width != 0 && runtime.render_width < runtime.display_width,
                           runtime.view_3d_frame == runtime.frame);
  }
  ++runtime.frame;
  camera_cut::frame_number.store(static_cast<uint32_t>(runtime.frame), std::memory_order_relaxed);
#if defined(RENODX_TW_TRACED_GI_FORM)
  material_id::Update();
#endif
  frame_history::tonemapped.store(false, std::memory_order_relaxed);
  camera_cut::frame_cut.store(false, std::memory_order_relaxed);
  camera_cut::move_limit.store(camera_cut::MOVE_LIMIT / dlaa_bridge::bridge.metres_per_unit, std::memory_order_relaxed);
  runtime.scene_depth.Reset();
  runtime.pass_depth.Reset();
  runtime.water_refraction.Reset();
  // The kept G-buffer over this present only after a frame that kept it (the next frame's AO pass reads it).
  if (runtime.gbuffer_frame + 1 != runtime.frame) {
    runtime.guides_gbuffer = {};
#if defined(RENODX_TW_SKIN_STENCIL)
    material_id::state = {};  // else a resize's old depth texture stays held
#endif
    internal::kept_depth.store(0, std::memory_order_relaxed);
  }
  internal::depth_copy.store(0, std::memory_order_relaxed);
  // What ran last frame: an upscaler once it answered (jitter; after the tone mapper the render scale too), TAA and SMAA
  // T2x once they ran (jitter).
  const bool ran = ((Upscales(settings.method) ? runtime.upscaled_frame : runtime.applied_frame) + 1 == runtime.frame);
  runtime.scene.Reset();
  runtime.scene_replaced = false;
  const bool scene_was_scaled = std::exchange(runtime.scene_scaled, false);
  const bool before_tone_map = internal::BeforeToneMap(settings);
  internal::before_tone_map.store(before_tone_map, std::memory_order_relaxed);
  const bool wants_exposure = before_tone_map && internal::WantsExposure(settings);
  internal::exposure_wanted.store(wants_exposure, std::memory_order_relaxed);
  // Not at the tone mapper's own read (a late draw is in the scene and not in the copy), nor for a preset that does not read
  // it (dlaa_helper rr_d3d12.hpp hands it to NVIDIA for these three alone).
  constexpr std::array<uint32_t, 3> COLOR_BEFORE_PRESETS = {0, 5, 6};  // NVSDK_NGX_RayReconstruction_Hint_Render_Preset Default, E, F
  runtime.color_before_asked = settings.color_before_transparency && settings.ray_reconstruction && before_tone_map
                               && !runtime.objects.late_scene_draws
                               && std::ranges::find(COLOR_BEFORE_PRESETS, settings.ray_reconstruction_preset) != COLOR_BEFORE_PRESETS.end();
  // FSR's masks, once the version that runs says that it takes one (a new set or context: asked again); without the copy at the tone
  // mapper's own read and after it, from the cover alone. RENODX_TW_TEST_FSR_MASKS=0 (a test switch): none.
  static const bool no_masks_test = [] {
    std::array<char, 4> value = {};
    const DWORD length = GetEnvironmentVariableA("RENODX_TW_TEST_FSR_MASKS", value.data(), static_cast<DWORD>(value.size()));
    return std::string_view(value.data(), (length < value.size() ? length : 0)) == "0";
  }();
  const bool masks_wanted = settings.method == Method::FSR && !no_masks_test && dlaa_bridge::bridge.options.fsr_masks && internal::HelperAnswers()
                            && (std::atomic_ref(dlaa_bridge::bridge.shared->fsr_inputs).load(std::memory_order_relaxed)
                                & (dlaa_bridge::FSR_INPUT_REACTIVE | dlaa_bridge::FSR_INPUT_COMPOSITION)) != 0u;
  internal::masks_wanted.store(masks_wanted, std::memory_order_relaxed);
  if (!masks_wanted) {
    runtime.objects.particle_cover = {};
    runtime.objects.mask_exposure = {};
    runtime.objects.cover_blends.clear();
  }
  const bool color_before = (runtime.color_before_asked && !dlaa_bridge::bridge.rr_refused)
                            || (masks_wanted && before_tone_map && !runtime.objects.late_scene_draws);
  internal::color_before_wanted.store(color_before, std::memory_order_relaxed);
  runtime.objects.color_before.source.Reset();
  if (!color_before) {
    runtime.objects.color_before = {};
  } else if (runtime.color_before_asked
             && runtime.objects.color_before.texture != dlaa_bridge::bridge.rr_extra_textures[dlaa_bridge::RR_EXTRA_COLOR_BEFORE].texture) {
    runtime.objects.color_before = {};  // an older set's shared picture: not kept until the next fog
  }
  // middle_grey.hpp reads the points' xy (Attila's order, Thrones' too); Rome II's are y and w: read those before a host like it hands over an
  // exposure_shader.
  const bool wants_grey = before_tone_map && !internal::scene_readers.exposure_shader.empty()
                          && (settings.middle_grey || (settings.ray_reconstruction && !dlaa_bridge::bridge.rr_refused));
  if (internal::grey_wanted.exchange(wants_grey, std::memory_order_relaxed) && !wants_grey) {
    middle_grey::latest.store(0.f, std::memory_order_relaxed);
    runtime.grey_readback = {};
  }
  // An upscaler's render size: the picked share at the display's exact aspect (whole aspect units), DLSS's named modes
  // before the tone mapper NGX's own [NV: DLSS Programming Guide 310.9.16 3.2.1; Ray Reconstruction's: DLSS-RR
  // Integration Guide 3.2].
  const std::array<uint32_t, 2> display_size = {display.texture.width, display.texture.height};
  const float render_scale = std::clamp(settings.render_scale, 0.010000945f, 1.f);
  const bool below_display = Upscales(settings.method) && render_scale < 0.9989469f && display.texture.width != 0;
  auto wanted = (below_display ? frame_history::AspectSize(display.texture.width, display.texture.height, render_scale) : display_size);
  // XeSS's Ultra Performance: a third in whole aspect units, rounded up [Intel: xess.h:265 "Required minimal input resolution"; guide
  // :947-954, at most 3.0x]. Custom below a third stays the player's: it runs (the harness's upscaler_xess_below_min).
  if (below_display && settings.method == Method::XESS && render_scale * 3.f > 0.999f
      && (wanted[0] * 3 < display_size[0] || wanted[1] * 3 < display_size[1])) {
    const uint32_t units = std::gcd(display_size[0], display_size[1]);
    wanted = (units < 40 ? std::array<uint32_t, 2>{(display_size[0] + 2) / 3, (display_size[1] + 2) / 3}
                         : std::array<uint32_t, 2>{display_size[0] / units * ((units + 2) / 3), display_size[1] / units * ((units + 2) / 3)});
  }
  bool sizes_known = true;
  if (below_display && before_tone_map && settings.method == Method::DLAA && settings.dlss_mode) {
    const auto sizes = dlaa_bridge::NgxRenderSizes(internal::NgxSizesFeature(settings), display_size);
    sizes_known = sizes || runtime.size_asks[internal::NgxSizesFeature(settings)] >= internal::NGX_SIZE_ASKS;
    if (sizes && (*sizes)[*settings.dlss_mode].width != 0) {
      wanted = {(*sizes)[*settings.dlss_mode].width, (*sizes)[*settings.dlss_mode].height};
    } else if (const std::array<uint32_t, 3> asked = {static_cast<uint32_t>(*settings.dlss_mode), display_size[0], display_size[1]};
               sizes && settings.dlss_mode != dlaa_bridge::RENDER_SIZES_ULTRA_QUALITY && std::exchange(runtime.no_size_logged, asked) != asked) {
      // [NV: DLSS Programming Guide 310.9.16 3.2.1: a mode without a size is not offered (graphics_page.hpp's row).] [OURS:
      // one saved before stays the player's: said here, and the mode's own share is drawn, never another mode's size. Ultra
      // Quality's is its row's 77 %, ATN 12-20.]
      renodx::utils::log::w(std::format("[Total War] Anti-aliasing: NVIDIA has no size for this DLSS mode at {} x {}: {} x {} is drawn.",
                                        display_size[0], display_size[1], wanted[0], wanted[1]));
    }
  }
  // After the tone mapper: below 100% once the upscaler ran last frame (a frame without it, a menu, ends the scaling:
  // nothing would stretch the 3D image to the display, also where it cannot start). Before it, where a frame without a
  // result is stretched (EvaluateScene): once the helper answers, its set is this display's, the exposure and the size
  // are known and last frame's scene was seen; until then, and where the helper is gone, 100% without an evaluation.
  const bool set_stands = dlaa_bridge::bridge.width == display_size[0] && dlaa_bridge::bridge.height == display_size[1];
  const bool ready = !before_tone_map
                     || (internal::HelperAnswers() && set_stands
                         && (!wants_exposure || runtime.no_points || internal::FramePoints().Known())
                         && (!below_display || (sizes_known && runtime.scene_seen_frame + 1 == runtime.frame)));
  const std::array<uint32_t, 2> input_size = {dlaa_bridge::bridge.input_width, dlaa_bridge::bridge.input_height};
  // Not ready behind a scaled 3D frame: the size before stays, stretched, "without temporarily choosing a fallback resolution"
  // [NV: RTX Remix a437ee8 rtx_context.cpp:297-307], NGX_SIZE_ASKS frames at most.
  const bool held = settings.render_size_inputs && below_display && !ready && set_stands && input_size != display_size && scene_was_scaled
                    && runtime.scene_seen_frame + 1 == runtime.frame && !dlaa_bridge::bridge.failed && !dlaa_bridge::bridge.watchdog.failed.load()
                    && runtime.held_frames < internal::NGX_SIZE_ASKS;
  if (ready) {
    runtime.held_frames = 0;
  } else if (held) {
    ++runtime.held_frames;
  }
  const bool scaled = held || (below_display && (before_tone_map ? ready : ran));
  runtime.scene_waits = before_tone_map && !ready;
  runtime.sizes_known = sizes_known;
  // The inputs' size: the one wanted for the mode, never this frame's own; while something is not ready, the one that stands. After the
  // tone mapper the display's: there a scene's first frame has it, so each would exchange the set.
  if (!settings.render_size_inputs || !below_display || !before_tone_map) {
    runtime.input_size = {display_size[0], display_size[1]};
  } else if (set_stands && !ready) {
    runtime.input_size = {input_size[0], input_size[1]};
  } else {
    runtime.input_size = {wanted[0], wanted[1]};
  }
  const auto render = (held ? std::array<uint32_t, 2>{runtime.render_width, runtime.render_height} : (scaled ? wanted : display_size));
  runtime.render_width = render[0];
  runtime.render_height = render[1];
  internal::scaling.store(scaled);
  frame_history::effect_share.store(((scaled && settings.effects_at_output) ? render_scale : 1.f), std::memory_order_relaxed);
  {
    // The patched shaders' render scale (view_share.hpp): render / display. Not on a D3D12 device (WH1's and WH2's DX12
    // modes): ID3D11Device's GetImmediateContext through its pointer calls ID3D12Device's SetStablePowerState.
    ComPtr<ID3D11DeviceContext> context;
    if (auto* game_device = swapchain->get_device(); game_device->get_api() == reshade::api::device_api::d3d11) {
      auto* device = reinterpret_cast<ID3D11Device*>(game_device->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&device);
      if (device != nullptr) {
        device->GetImmediateContext(context.GetAddressOf());
        if (settings.warm_ahead) {
          // NVIDIA's runtimes for DLSS and for Ray Reconstruction, whichever of the two runs: a switch in a battle then makes the
          // feature alone [NV: RTX Remix a437ee8 rtx_ngx_wrapper.cpp:345-362, every feature's at the device's creation; vk_gltf_renderer
          // ec55fd4 dlss.cpp:163-195, :394-397, Ray Reconstruction's also while it is off; Streamline sl.common commonEntry.cpp:1497-1509,
          // D3D11's and D3D12's one after the other]. Another anti-aliasing: nothing (what waits for its first use goes).
          uint32_t features = 0;
          if (settings.method == Method::DLAA) {
            features = dlaa_bridge::WARM_DLSS | (dlaa_bridge::OnNvidia() ? dlaa_bridge::WARM_RECONSTRUCTION : 0u);
          }
          if (Upscales(settings.method) && settings.ray_tracing) {
            features |= dlaa_bridge::WARM_RAY_TRACING;
          }
          // FSR's and XeSS's make their chain on a thread of their own (main.cpp open_generation): not told.
          if (Upscales(settings.method) && settings.frame_generation != 0u && dlaa_bridge::OnNvidia()
              && (settings.frame_backend == dlaa_bridge::FG_BACKEND_DLSS || settings.frame_backend == dlaa_bridge::FG_BACKEND_AUTO)) {
            features |= dlaa_bridge::WARM_FRAME_GENERATION;
          }
          dlaa_bridge::WarmAhead(device, features, UpscalerOf(settings.method), display_size[0], display_size[1]);
        }
      }
    }
    view_share::Update(context.Get(), scaled, render, display_size);
  }
  frame_history::render_width.store(scaled ? runtime.render_width : 0u);
  frame_history::render_height.store(scaled ? runtime.render_height : 0u);
  if ((settings.method == Method::TAA || Upscales(settings.method)) && ran) {
    // DLAA without Ray Reconstruction takes its 32 phases behind RENODX_TW_TEST_DLAA_PHASES (R-127: the harness's DLAA
    // error at 4K 0.0598 with 32 vs 0.0671 with 8; how it looks in game is ATN's call, R-840), off by default.
    static const bool dlaa_phases_test = GetEnvironmentVariableW(L"RENODX_TW_TEST_DLAA_PHASES", nullptr, 0) != 0;
    const uint32_t phases = frame_history::JitterPhases(display_size, render,
                                                        settings.method == Method::DLAA && (settings.ray_reconstruction || dlaa_phases_test));
    const auto phase = static_cast<uint32_t>(runtime.frame % phases) + 1;
    runtime.jitter = {frame_history::Halton(phase, 2) - 0.5f, frame_history::Halton(phase, 3) - 0.5f};
  } else if (settings.method == Method::SMAA_T2X && ran) {
    runtime.jitter = ((runtime.frame & 1) == 0) ? std::array<float, 2>{0.25f, -0.25f} : std::array<float, 2>{-0.25f, 0.25f};
  } else {
    runtime.jitter = {};
  }
  // Not watched: no camera noted, and no stale focal (MainFocalPixels 0).
  if (!camera_watched) {
    runtime.uploads.clear();
    runtime.focal_projection = 0.f;
  }
  // A buffer that has not held the main view's camera for so long is let go [OURS: the game uploads its camera each frame].
  std::erase_if(runtime.uploads, [&runtime](const internal::Upload& upload) { return upload.frame + internal::UPLOAD_FRAMES < runtime.frame; });
}

// A pass that keeps a history and runs before the sun light draws (ao_pass.hpp: the game's AO draw; object_motion.hpp: the
// frame's first moving draw, with Shaders::past_compute_shader; rt_scene.hpp: the trace), with the camera constants it reads
// (`camera`): where they hold the main view's camera (a watching method), the frame's camera cut is told there
// (camera_cut::frame_cut), so that history can start again this frame too.
inline void NoteMainCamera(ID3D11Buffer* camera) {
  if (!internal::camera_watched.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  if (runtime.camera_frame == runtime.frame) return;
  const auto upload = std::ranges::find(runtime.uploads, camera, &internal::Upload::buffer);
  if (upload == runtime.uploads.end() || !upload->camera.valid) return;
  internal::NoteCamera(upload->camera);
  runtime.camera = upload->camera;
}

// The rows this frame's main view is drawn with, by a draw's camera constants (object_motion.hpp Shaders::drawn_rows): the frame's camera noted
// first, and `camera` its upload of this frame. None else.
inline std::optional<std::array<double, 16>> DrawnRowsFromEye(ID3D11Buffer* camera) {
  NoteMainCamera(camera);
  const std::shared_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  if (!internal::camera_watched.load(std::memory_order_relaxed) || runtime.camera_frame != runtime.frame || !runtime.camera.valid) return std::nullopt;
  const auto upload = std::ranges::find(runtime.uploads, camera, &internal::Upload::buffer);
  if (upload == runtime.uploads.end() || upload->frame != runtime.frame || upload->camera.view_projection != runtime.camera.view_projection
      || upload->camera.position != runtime.camera.position) {
    return std::nullopt;
  }
  return internal::UploadedRowsFromEye(upload->camera);
}

// This frame's camera and the one noted before it (the last frame's where the pass noted one then too: its own to know),
// for places from this frame's eye (frame_history::RowsFromEye; NVIDIA's form, Streamline sl_matrix_helpers.h:135-170):
// both frames' rows without the jitter, the inverse of this frame's rows as uploaded and the last frame's as uploaded (the
// depth and the reflections' history were drawn with them), the last camera's place. Streamline's camera-centred form on
// the matrices the frame was drawn with: the uploaded rows are JitterCamera's float32 sum, inverted as they are [NV:
// Streamline sl_matrix_helpers.h:135-170]; the jitter added again in doubles (CamerasFromEye's rows for TAA's motion, not
// the drawn ones) misses the reflections' history place by up to 0.028 pixels at 1 km, 17.9 % of the near pixels above
// 1e-2 (tw_ao_denoise V16's control, denoise_full_c3b.log). None: this frame's camera not
// seen yet at a pass after NoteMainCamera (not watched, or its upload not found), an eye that is not a number, rows
// without an inverse, or the pass's camera constants (`bound`) that hold no upload of it this frame (the game's matrices
// then, the caller's own).
// (The structs: frame_history.hpp, for light_bounce.hpp, which this file includes.)
using frame_history::HistoryCameras;
using frame_history::HistoryNow;

// The frame, and the camera `bound` (a draw's camera constants) was uploaded with in it; none: not watched, or another view's.
struct DrawnCamera {
  uint64_t frame = 0;
  std::optional<internal::Camera> camera;
};

inline DrawnCamera CameraOf(ID3D11Buffer* bound) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  DrawnCamera drawn = {.frame = runtime.frame};
  const auto upload = std::ranges::find(runtime.uploads, bound, &internal::Upload::buffer);
  if (upload != runtime.uploads.end() && upload->frame == runtime.frame && upload->camera.valid) drawn.camera = upload->camera;
  return drawn;
}

inline HistoryNow HistoryCamerasNow(ID3D11Buffer* bound) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  HistoryNow now = {.jittered = runtime.jitter[0] != 0.f || runtime.jitter[1] != 0.f, .frame = runtime.frame};
  const auto& camera = runtime.camera;
  const auto& previous = runtime.previous_camera;
  if (!internal::camera_watched.load(std::memory_order_relaxed) || runtime.camera_frame != runtime.frame || !camera.valid
      || !previous.valid || !std::ranges::all_of(camera.position, [](float axis) { return std::isfinite(axis); })) {
    return now;
  }
  const auto upload = std::ranges::find(runtime.uploads, bound, &internal::Upload::buffer);
  if (upload == runtime.uploads.end() || upload->frame != runtime.frame || upload->camera.view_projection != camera.view_projection
      || upload->camera.position != camera.position) {
    return now;
  }
  const auto inverse = frame_history::Inverse(internal::UploadedRowsFromEye(camera));
  if (!inverse) return now;
  auto& cameras = now.cameras.emplace(HistoryCameras{
      .view_projection = frame_history::Stored(frame_history::RowsFromEye(camera.view_projection, camera.position)),
      .previous_view_projection = frame_history::Stored(frame_history::RowsFromEye(previous.view_projection, camera.position)),
      .inverse_view_projection = frame_history::Stored(*inverse),
      .previous_uploaded = frame_history::Stored(
          frame_history::RowsFromEye(frame_history::JitteredRows(previous.view_projection, previous.jitter_clip), camera.position)),
      .jitter = camera.jitter_clip,
      .previous_jitter = previous.jitter_clip,
  });
  for (size_t axis = 0; axis < 3; ++axis) {
    cameras.previous_eye[axis] = static_cast<float>(double{previous.position[axis]} - double{camera.position[axis]});
  }
  return now;
}

// The interface's own vertex shaders (sprite.hlsl vertex_gamma, vertex): Attila and Thrones, Rome II, Warhammer, then Warhammer II, Troy
// and Pharaoh.
constexpr std::array<uint32_t, 8> INTERFACE_VERTEX_SHADERS = {0x3274EE35, 0xB3861097, 0x7672DBF7, 0x2EE7D007, 0x7352682F, 0x3D911E41, 0x5EEFB3A9, 0x163A87E1};

// What light_bounce.hpp's history asks at the frame's first sun light draw (`camera`: its camera constants). Without this frame's and the
// last one's camera: nothing moves on its own.
inline frame_history::OwnMotion OwnMotionNow(ID3D11DeviceContext* native, ID3D11Buffer* camera) {
  const HistoryNow now = HistoryCamerasNow(camera);
  if (!now.cameras) return {};
  const object_motion::Targets motion = object_motion::Target(native, now.frame);
  return {.views = {motion.redrawn, motion.drawn_motion, motion.drawn_depth},
          .jitter_change = {now.cameras->previous_jitter[0] - now.cameras->jitter[0], now.cameras->previous_jitter[1] - now.cameras->jitter[1]}};
}

// The camera uploads watched and the sun light draws' depth noted (`draws`: the addon's, kept while installed); the
// moving draws drawn again for DLAA's motion (`motion`: the addon's, kept while installed); the game's passes that read
// render-size textures at the display's size below 100% (`region_reads`, with the half-size passes drawn whole and the
// names their outputs' readers give them: `whole_textures`), the vertex shaders the addon replaces with ones that read
// the render share (`vertex_shares`) and the game's 3D sprites drawn against the scene's depth after the tone mapper
// (`full_depth_shaders`, vertex shaders: the depth stretched for them below 100%; `full_depth_copy`: also against one copy
// of it, Pharaoh's battle). The frame trace's options (`trace`; its 3D view at 100%: the tone mapper drew this frame, with any
// anti-aliasing or none).
inline void Install(std::span<const light_bounce::SunDraw> draws, const ObjectMotion& motion = {},
                    std::span<const view_share::RegionRead> region_reads = {}, std::span<const uint32_t> vertex_shares = {},
                    std::span<const uint32_t> full_depth_shaders = {}, std::span<const char* const> whole_textures = {},
                    const frame_trace::Options& trace = {}, bool full_depth_copy = false) {
  frame_trace::Install(trace);
  view_share::Install(region_reads, vertex_shares, whole_textures);
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.full_depth_copy = full_depth_copy;
  }
  for (const uint32_t hash : full_depth_shaders) {
    renodx::utils::command_action::Register(
        internal::OnFullDepthDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t hash : INTERFACE_VERTEX_SHADERS) {
    renodx::utils::command_action::Register(
        internal::OnInterfaceDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::register_event<reshade::addon_event::bind_viewports>(internal::OnBindViewports);
  reshade::register_event<reshade::addon_event::bind_scissor_rects>(internal::OnBindScissorRects);
  // The texture LOD bias (after the viewport scaling: it knows the main view).
  texture_lod_bias::SetMainView([] { return internal::main_view.load(std::memory_order_relaxed); });
  reshade::register_event<reshade::addon_event::bind_viewports>(texture_lod_bias::OnBindViewports);
  reshade::register_event<reshade::addon_event::init_sampler>(texture_lod_bias::OnInitSampler);
  reshade::register_event<reshade::addon_event::destroy_device>(texture_lod_bias::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_sampler>(texture_lod_bias::OnDestroySampler);
  reshade::register_event<reshade::addon_event::push_descriptors>(texture_lod_bias::OnPushDescriptors);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reflex::Install();
  for (const auto& draw : draws) {
    renodx::utils::command_action::Register(
        internal::OnSunDraw,
        {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  ObjectMotion object_motion_shaders = motion;
  if (!motion.past_compute_shader.empty()) {
    object_motion_shaders.note_camera = NoteMainCamera;
    object_motion_shaders.drawn_rows = DrawnRowsFromEye;
  }
  object_motion::Install(object_motion_shaders, internal::MotionView);
  if (light_bounce::internal::OWN_MOTION_BUILT) {
    light_bounce::SetOwnMotion(OwnMotionNow);
  }
  dlaa_bridge::before_trace.store(internal::WriteTraceMotion);
#if defined(RENODX_NRD_D3D11)
  light_bounce::internal::history_cameras.store(&HistoryCamerasNow);
#endif
}

// The upscaler before the tone mapper (Settings::before_tone_map): the game's readers of the lit scene (kept while
// installed). Callbacks of one shader run in the order they are registered: after every one that still draws into the
// scene at its first reader (particle_layer.hpp puts its layer in there), or the upscaler misses it.
inline void InstallSceneReaders(const SceneReaders& scene_readers) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::scene_readers = scene_readers;
  }
  for (const auto& reader : scene_readers.readers) {
    renodx::utils::command_action::Register(
        internal::OnSceneRead,
        {.shader_hash = reader.shader_hash,
         .command_types = (reader.compute ? renodx::utils::command_action::COMMAND_TYPE_DISPATCH
                                          : renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW)},
        &reader);
  }
  for (const uint32_t hash : scene_readers.points_shaders) {
    renodx::utils::command_action::Register(
        internal::OnPointsDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t& hash : scene_readers.late_draws) {
    renodx::utils::command_action::Register(
        internal::OnLateSceneDraw,
        {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &hash);
  }
}

// Settings::color_before_transparency: the game's fog shaders, the last thing drawn over the lit scene's solid surfaces, and the
// pixel shaders drawn after it that belong to the picture before what is see-through (kept while installed).
inline void InstallColorBefore(std::span<const uint32_t> fog_shaders, std::span<const uint32_t> drawn_again) {
  for (const uint32_t hash : fog_shaders) {
    renodx::utils::command_action::Register(
        internal::OnFogDrawn, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t hash : drawn_again) {
    renodx::utils::command_action::Register(
        internal::OnDrawnBeforeTransparency, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

// FSR's masks for what is see-through (aa_fsr_masks.cs_5_0.hlsl `shader`; `particle_shaders`: the particles' pixel shaders that write
// their cover to SV_Target1), kept while installed. After every hook of those draws that asks for one target (particle_layer.hpp's,
// the smoke's capture), before the device.
inline void InstallFsrMasks(std::span<const uint32_t> particle_shaders, std::span<const uint8_t> shader) {
  fsr_masks_shader = shader;
  masked_particle_shaders = particle_shaders;
  for (const uint32_t hash : particle_shaders) {
    renodx::utils::command_action::Register(
        internal::OnMaskedParticleDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

// particle_layer.hpp's cover_source (called under its lock: its mutex before this one, never the other way): the cover beside `light`,
// the lit scene the layer goes into; null: no masks.
inline ComPtr<ID3D11RenderTargetView> LayerCover(ID3D11DeviceContext* native, ID3D11RenderTargetView* light) {
  if (!internal::masks_wanted.load(std::memory_order_relaxed)) return nullptr;
  const std::unique_lock lock(internal::runtime.mutex);
  D3D11_TEXTURE2D_DESC desc = {};
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!internal::MainViewTexture(light, &desc) || !internal::PrepareDevice(device.Get())) return nullptr;
  return internal::FrameCover(native);
}

// Its particle draw again at the edges: the game's blend with the cover; null: no masks, or a shader that writes no cover.
inline ComPtr<ID3D11BlendState> LayerCoverBlend(ID3D11DeviceContext* native, ID3D11BlendState* game, uint32_t pixel_shader) {
  if (!internal::masks_wanted.load(std::memory_order_relaxed)
      || std::ranges::find(masked_particle_shaders, pixel_shader) == masked_particle_shaders.end()) {
    return nullptr;
  }
  const std::unique_lock lock(internal::runtime.mutex);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  return internal::PrepareDevice(device.Get()) ? internal::CoverBlend(device.Get(), game) : nullptr;
}

inline void Uninstall() {
  view_share::Uninstall();
  renodx::utils::command_action::Unregister(internal::OnFullDepthDraw);
  renodx::utils::command_action::Unregister(internal::OnInterfaceDraw);
  renodx::utils::command_action::Unregister(internal::OnSceneRead);
  renodx::utils::command_action::Unregister(internal::OnPointsDraw);
  renodx::utils::command_action::Unregister(internal::OnLateSceneDraw);
  renodx::utils::command_action::Unregister(internal::OnFogDrawn);
  renodx::utils::command_action::Unregister(internal::OnDrawnBeforeTransparency);
  renodx::utils::command_action::Unregister(internal::OnMaskedParticleDraw);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(internal::OnBindViewports);
  reshade::unregister_event<reshade::addon_event::bind_scissor_rects>(internal::OnBindScissorRects);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(texture_lod_bias::OnBindViewports);
  reshade::unregister_event<reshade::addon_event::init_sampler>(texture_lod_bias::OnInitSampler);
  reshade::unregister_event<reshade::addon_event::destroy_device>(texture_lod_bias::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_sampler>(texture_lod_bias::OnDestroySampler);
  reshade::unregister_event<reshade::addon_event::push_descriptors>(texture_lod_bias::OnPushDescriptors);
  texture_lod_bias::Shutdown();
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reflex::Uninstall();
  renodx::utils::command_action::Unregister(internal::OnSunDraw);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  light_bounce::SetOwnMotion(nullptr);
  object_motion::Uninstall();
  dlaa_bridge::before_trace.store(nullptr);
#if defined(RENODX_NRD_D3D11)
  light_bounce::internal::history_cameras.store(nullptr);
#endif
  frame_trace::Uninstall();
  internal::scaling.store(false);
  internal::before_tone_map.store(false, std::memory_order_relaxed);
  internal::color_before_wanted.store(false, std::memory_order_relaxed);
  internal::masks_wanted.store(false, std::memory_order_relaxed);
  internal::sharpener.store(nullptr, std::memory_order_relaxed);
  const std::unique_lock lock(internal::runtime.mutex);
  internal::scene_readers = {};
  internal::runtime.scene_depth.Reset();
  internal::runtime.pass_depth.Reset();
  internal::runtime.water_refraction.Reset();
  internal::runtime.scene.Reset();
  internal::runtime.objects.color_before = {};
  internal::runtime.objects.particle_cover = {};
  internal::runtime.masked_draw = {};
  internal::runtime.points = {};
  internal::runtime.grey_readback = {};
  internal::runtime.full_depth_copy = false;
  internal::runtime.guides_gbuffer = {};
  internal::kept_depth.store(0, std::memory_order_relaxed);
  internal::depth_copy.store(0, std::memory_order_relaxed);
}

// The main view's camera last uploaded in `buffer` (DLAA, TAA, SMAA T2x or Settings::main_focal: the uploads are
// watched); false: it holds none.
inline bool MainCamera(ID3D11Buffer* buffer, internal::Camera* camera) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto upload = std::ranges::find(internal::runtime.uploads, buffer, &internal::Upload::buffer);
  if (upload == internal::runtime.uploads.end() || !upload->camera.valid) return false;
  *camera = upload->camera;
  return true;
}

// The main view's vertical focal length in display pixels: the display's height / (2 tan(vertical field of view / 2)),
// from its camera's projection _m11 at its last sun light draw. 0: no main view drawn yet, or nobody asked (no temporal
// method and no Settings::main_focal).
inline float MainFocalPixels() {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  return std::max(0.f, static_cast<float>(runtime.display_height) * runtime.focal_projection * 0.5f);
}

// Whether the game's MSAA drew the main view's sun light this frame or the last (a temporal method selected): TAA, SMAA T2x,
// DLAA and DLSS don't run there (OnSunDraw keeps no camera), so a host keeps what needs them off too (ray tracing, frame
// generation). Call before Update (its frame count).
inline bool GameMsaa() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.msaa_frame != UINT64_MAX && internal::runtime.msaa_frame + 1 >= internal::runtime.frame;
}

// The battle fog's numbers stand in the bridge's sun texture, written at this frame's fog draw (rt_scene.hpp OnFogDraw).
inline void NoteFogNumbers() {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.fog_numbers_frame = internal::runtime.frame;
}

// Whether the G-buffer guides (Ray Reconstruction's, also ray tracing's paths') were written this frame.
inline bool GuidesWritten() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.objects.guides_frame == internal::runtime.frame;
}

// The game's depth-stencil that `copy` is its copy of this frame (OnCopyResource: the kept channel 4's; the last copy);
// null: `copy` is none. Compared only, never read through.
inline const ID3D11Resource* DepthCopySource(const ID3D11Resource* copy) {
  if (copy == nullptr || reinterpret_cast<uintptr_t>(copy) != internal::depth_copy.load(std::memory_order_relaxed)) return nullptr;
  return reinterpret_cast<const ID3D11Resource*>(internal::kept_depth.load(std::memory_order_relaxed));
}

// The kept G-buffer's channels 1-3 (normal, colour, constants) where `depth` is of it, as TraceGuides asks below; empty: not.
inline std::array<ComPtr<ID3D11ShaderResourceView>, 3> TraceGbuffer(ID3D11ShaderResourceView* depth) {
  ComPtr<ID3D11Resource> resource;
  depth->GetResource(resource.GetAddressOf());
  const auto depth_texture = reinterpret_cast<uintptr_t>(resource.Get());
  const std::unique_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  const uintptr_t kept = internal::kept_depth.load(std::memory_order_relaxed);
  if (runtime.gbuffer_frame + 1 < runtime.frame || kept == 0
      || (depth_texture != kept && depth_texture != internal::depth_copy.load(std::memory_order_relaxed))) {
    return {};
  }
  return {runtime.guides_gbuffer[0], runtime.guides_gbuffer[1], runtime.guides_gbuffer[2]};
}

// rt_core's Host::trace_guides, before a trace request under Settings::trace_guides: the G-buffer guides from the kept
// G-buffer (OnSunDraw: this frame's or the last's, the same textures) where `depth` (the trace's) is its channel 4 (the
// design's same view: a trace at a sun light draw, before its keep where rt_scene's sun draws are registered first, as
// in Rome 2, Thrones, Troy, Pharaoh and Warhammer I / II; Rome 2's AO pass, whose sun light draws read its depth copy) or
// the game's copy of it this frame (Attila's and Thrones' AO pass; [OURS-KV]: the same-view test never holds there, a
// copy's source is exact). Else none: the helper's depth normal that frame (OURS-5; a resize or an MSAA switch until
// the next sun light draw keeps the new G-buffer). Not after a write from this frame's sun light draws (the same G-buffer).
inline void TraceGuides(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) {
  ComPtr<ID3D11Resource> resource;
  depth->GetResource(resource.GetAddressOf());
  const auto depth_texture = reinterpret_cast<uintptr_t>(resource.Get());
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  auto& objects = runtime.objects;
  auto& bridge = dlaa_bridge::bridge;
  if (!runtime.settings.trace_guides || objects.sun_guides_frame == runtime.frame || !objects.rr_guides || !bridge.guides) return;
  const uintptr_t kept = internal::kept_depth.load(std::memory_order_relaxed);
  // This frame's keep or the last's (Update releases an older one).
  const bool same_view = runtime.gbuffer_frame + 1 >= runtime.frame && depth_texture == kept;
  const bool from_copy = runtime.gbuffer_frame + 1 >= runtime.frame && kept != 0
                         && depth_texture == internal::depth_copy.load(std::memory_order_relaxed);
  if (!same_view && !from_copy) {
    if (!std::exchange(runtime.logged_trace_guides, true)) {
      renodx::utils::log::i("[Total War] Ray tracing: the trace's depth is not the kept G-buffer's: Half Resolution (NVIDIA), "
                            "NRD and the soft sun shadows take the depth's normal until a sun light draw keeps it again.");
    }
    return;
  }
  const std::array<ID3D11Texture2D*, 4> guides = {bridge.diffuse_albedo.texture.Get(), bridge.specular_albedo.texture.Get(),
                                                  bridge.normals.texture.Get(), bridge.roughness.texture.Get()};
  // G-1 needs this frame's keep after the write (a trace after it has nothing between them to check).
  const bool kept_this_frame = runtime.gbuffer_frame == runtime.frame;
  const bool check = runtime.guides_check_armed && !kept_this_frame;
  if (runtime.guides_check_armed && kept_this_frame) {
    renodx::utils::log::i("[Total War] G-1: this frame traced at its sun light draws (no AO pass before them): nothing to check.");
  }
  runtime.guides_check_armed = false;
  dlaa_bridge::BeforeSharedWrites(native);
  if (check) {
    runtime.guides_check_before = internal::GuidesDigests(native, guides);
  }
  if (!internal::WriteGuides(native, {runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get(), runtime.guides_gbuffer[2].Get()})) {
    return;
  }
  runtime.logged_trace_guides = false;
  objects.guides_frame = runtime.frame;
  // Only after this frame's keep: a trace before it may be an AO pass, before the decals the sun light draws' write takes.
  if (same_view && kept_this_frame) {
    objects.sun_guides_frame = runtime.frame;
  }
  if (check) {
    runtime.guides_check_trace = internal::GuidesDigests(native, guides);
    runtime.guides_check_frame = runtime.frame;
  }
}

// G-1's one-frame button (rt_scene's row): the next trace-point write and that frame's first sun light draw compared
// (internal::OnSunDraw's keep), into the log.
inline void ArmGuidesCheck() {
  const std::unique_lock lock(internal::runtime.mutex);
  if (!internal::runtime.settings.trace_guides) {
    renodx::utils::log::i("[Total War] G-1: needs Ray-Traced AO at Half Resolution (NVIDIA), the NRD denoiser or soft sun shadows.");
    return;
  }
  internal::runtime.guides_check_armed = true;
}

// The G-buffer guides again at the reflection pass (its G-buffer channels 1-3 at its pixel shader's first slots, with
// what was drawn into it since the sun light draws: the water), where they were written this frame. Under
// WATER_GUIDE_FADED first the water's motion (the AA pass's, made from the depth-stencil buffer this pass reads at t8, the
// water in it, rt_scene OnReflectionDraw's, and the object motion drawn so far: the ocean's in it) into the guides' own
// target; the sun light draws' guides have no water, so they need none.
inline void RewriteGuidesFrom(ID3D11DeviceContext* native, const std::array<ID3D11ShaderResourceView*, 3>& gbuffer, ID3D11ShaderResourceView* depth_view) {
  if (internal::clean_water_lobe != nullptr) {
    internal::clean_water_lobe(native, gbuffer[1], gbuffer[2]);
  }
  {
    const std::unique_lock lock(internal::runtime.mutex);
    auto& runtime = internal::runtime;
    auto& objects = runtime.objects;
    auto& bridge = dlaa_bridge::bridge;
    ID3D11ShaderResourceView* water_motion_view = nullptr;
    if (objects.guides_frame == runtime.frame && runtime.settings.water_guide == WATER_GUIDE_FADED && depth_view) {
      auto& target = objects.water_motion;
      D3D11_TEXTURE2D_DESC desc = {};
      if (target.texture) target.texture->GetDesc(&desc);
      const DXGI_FORMAT format = internal::MotionFormatsFor(runtime.settings).upscaler;
      const std::array<uint32_t, 3> size = {bridge.input_width, bridge.input_height, static_cast<uint32_t>(format)};
      if (desc.Width != size[0] || desc.Height != size[1] || desc.Format != format) {
        target = {};
        if (objects.water_motion_refused != size) {
          ComPtr<ID3D11Device> device;
          native->GetDevice(device.GetAddressOf());
          const D3D11_TEXTURE2D_DESC motion_desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1,
                                                    .Format = format, .SampleDesc = {.Count = 1},
                                                    .Usage = D3D11_USAGE_DEFAULT,
                                                    .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
          if (FAILED(device->CreateTexture2D(&motion_desc, nullptr, target.texture.GetAddressOf()))
              || FAILED(device->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf()))
              || FAILED(device->CreateUnorderedAccessView(target.texture.Get(), nullptr, target.uav.GetAddressOf()))) {
            renodx::utils::log::w(std::format("[Total War] Anti-aliasing: could not make the water's motion at {}x{}: Faded gives "
                                              "NVIDIA's water guide there, not Constant.",
                                              size[0], size[1]));
            target = {};
            objects.water_motion_refused = size;
          }
        }
      }
      // The pass's depth from its slot: rt_core's held surface_depth is a typed view of this same texture (OnReflectionDraw
      // hands it this slot) and WriteMotion copies the texture; the rewrite_guides hook keeps its one argument for every
      // host that shares it. In the sun light draws' depth's format only (runtime.scene_depth), or CopyDepth would
      // make its copy again twice a frame (here and in Apply): Faded gives NVIDIA's then. No camera cut test here
      // (WriteMotion's): a cut's one frame takes the Constant end on the water while Ray Reconstruction resets.
      if (target.texture && internal::WriteMotionOf(native, depth_view, target.uav.Get())) {
        water_motion_view = target.srv.Get();
      }
    }
    if (objects.guides_frame == runtime.frame) internal::WriteGuides(native, gbuffer, water_motion_view);
  }
}

// RewriteGuidesFrom what the reflection pass has bound.
inline void RewriteGuides(ID3D11DeviceContext* native) {
  std::array<ID3D11ShaderResourceView*, 3> gbuffer = {};
  native->PSGetShaderResources(0, 3, gbuffer.data());
  ComPtr<ID3D11ShaderResourceView> depth_view;
  native->PSGetShaderResources(8, 1, depth_view.GetAddressOf());
  RewriteGuidesFrom(native, gbuffer, depth_view.Get());
  for (auto* view : gbuffer) {
    if (view != nullptr) view->Release();
  }
}

// Before the late surfaces' request (late_light.hpp) under NRD: its guides and, at the request, its motion with them in it (SIGMA
// reads both: NRD-Sample TraceOpaque.cs.hlsl:447, SIGMA_TemporalStabilization.cs.hlsl:136). `guides` false: the motion alone, for a
// solid thing (the G-buffer holds the ground behind it, SIGMA gets its triangle's normal).
inline void WriteLateGuides(ID3D11DeviceContext* native, bool guides) {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
  {
    const std::unique_lock lock(internal::runtime.mutex);
    views = internal::runtime.guides_gbuffer;
    internal::runtime.late_motion = true;
  }
  if (!guides) return;
  RewriteGuidesFrom(native, {views[0].Get(), views[1].Get(), views[2].Get()}, views[3].Get());
}

// This frame's motion at the reflection pass, of the depth-stencil it reads its stencil from (`depth_stencil`: the water is in
// it), in pixels to where each was in the last frame, into `motion` (two channels, the render size). False: not written
// (no upscaler runs, or its camera is not known yet), or 0 everywhere (the frame after one without the upscaler).
inline bool WriteReflectionMotion(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth_stencil, ID3D11UnorderedAccessView* motion) {
  const std::unique_lock lock(internal::runtime.mutex);
  return internal::WriteMotionOf(native, depth_stencil, motion) && internal::runtime.objects.motion_joined;
}

// A draw of a host's shaders that write depth after its reflection pass (Settings::late_guides).
constexpr auto OnLateDepthDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.late_draw_frame = internal::runtime.frame;
  return {};
};

// Before a water draw of the game (water_effects.hpp OnWaterBed), under Ray Reconstruction with Settings::late_guides: what
// the guides need of the bed under the water, once a frame. The game's copy of the depth before its water (the draw's
// t`depth_slot`) is made anew right after its last water draw, its guides may be the water's by then (RewriteGuides), and its
// constants are another draw's: kept here (WaterBed). `refraction_slot`: t of the bed's picture, held as it is. `sea_slot`: b
// of the sea shaders' own constants (0: none).
inline void KeepWaterBed(ID3D11DeviceContext* native, UINT depth_slot, UINT refraction_slot, UINT lighting_slot, UINT sea_slot) {
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  runtime.late_draw_frame = runtime.frame;
  auto& bed = runtime.objects.water_bed;
  const bool first = bed.frame != runtime.frame;
  const bool first_river = sea_slot == 0 && bed.river_frame != runtime.frame;
  const bool first_sea = sea_slot != 0 && bed.sea_frame != runtime.frame;
  if ((!first && !first_river && !first_sea) || !runtime.settings.late_guides || !runtime.settings.ray_reconstruction
      || runtime.settings.water_guide == WATER_GUIDE_WATER_ONLY || runtime.objects.sun_guides_frame != runtime.frame) {
    return;
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  const auto keep_constants = [&](UINT slot, ComPtr<ID3D11Buffer>* kept) {
    ComPtr<ID3D11Buffer> bound;
    native->PSGetConstantBuffers(slot, 1, bound.GetAddressOf());
    if (!bound) return false;
    D3D11_BUFFER_DESC desc = {};
    bound->GetDesc(&desc);
    D3D11_BUFFER_DESC kept_desc = {};
    if (*kept) (*kept)->GetDesc(&kept_desc);
    if (kept_desc.ByteWidth != desc.ByteWidth) {
      const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&copy_desc, nullptr, kept->ReleaseAndGetAddressOf()))) return false;
    }
    native->CopyResource(kept->Get(), bound.Get());
    return true;
  };
  if (first) {
    const auto& bridge = dlaa_bridge::bridge;
    ComPtr<ID3D11ShaderResourceView> depth;
    native->PSGetShaderResources(depth_slot, 1, depth.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 4> sources = {depth.Get(), bridge.diffuse_albedo.srv.Get(), bridge.specular_albedo.srv.Get(),
                                                              bridge.roughness.srv.Get()};
    for (size_t index = 0; index < sources.size(); ++index) {
      if (sources[index] == nullptr) return;
      ComPtr<ID3D11Resource> resource;
      sources[index]->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> source;
      if (FAILED(resource.As(&source))) return;
      D3D11_TEXTURE2D_DESC desc = {};
      source->GetDesc(&desc);
      auto& kept = bed.textures[index];
      D3D11_TEXTURE2D_DESC kept_desc = {};
      if (kept.texture) kept.texture->GetDesc(&kept_desc);
      if (kept_desc.Width != desc.Width || kept_desc.Height != desc.Height || kept_desc.Format != desc.Format) {
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;
        D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
        sources[index]->GetDesc(&view_desc);
        kept = {};
        if (view_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D
            || FAILED(device->CreateTexture2D(&desc, nullptr, kept.texture.GetAddressOf()))
            || FAILED(device->CreateShaderResourceView(kept.texture.Get(), &view_desc, kept.srv.GetAddressOf()))) {
          kept = {};
          return;
        }
      }
      if (index == 0) {
        native->CopyResource(kept.texture.Get(), source.Get());  // D3D11 copies depth formats only whole
      } else {
        const D3D11_BOX rendered = {
            .right = std::min(runtime.render_width, desc.Width), .bottom = std::min(runtime.render_height, desc.Height), .back = 1};
        native->CopySubresourceRegion(kept.texture.Get(), 0, 0, 0, 0, source.Get(), 0, &rendered);
      }
    }
    native->PSGetShaderResources(refraction_slot, 1, runtime.water_refraction.ReleaseAndGetAddressOf());
    bed.frame = runtime.frame;
  }
  if (first_river && keep_constants(lighting_slot, std::addressof(bed.lighting))) {
    bed.river_frame = runtime.frame;
  }
  if (first_sea && keep_constants(sea_slot, std::addressof(bed.sea)) && keep_constants(lighting_slot, std::addressof(bed.sea_lighting))) {
    bed.sea_frame = runtime.frame;
  }
}

// The game's reflection pass is about to draw: the depth it reads (Runtime::pass_depth), for Ray Reconstruction's guides alone.
inline void KeepReflectionDepth(ID3D11ShaderResourceView* depth) {
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.settings.late_guides && internal::runtime.settings.ray_reconstruction) {
    internal::runtime.pass_depth = depth;
  }
}

// The G-buffer guides again from the channels the frame's first sun light draw had, with what was drawn into them since
// (Pharaoh's water, after the sun), where they were written this frame.
inline void RewriteSunGuides(ID3D11DeviceContext* native) {
  const std::unique_lock lock(internal::runtime.mutex);
  auto& runtime = internal::runtime;
  if (runtime.objects.sun_guides_frame != runtime.frame) return;
  // A request without a result leaves the helper reading them.
  dlaa_bridge::BeforeSharedWrites(native);
  internal::WriteGuides(native, {runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get(), runtime.guides_gbuffer[2].Get()});
}

// The same behind the frame's last draw into that G-buffer, for Ray Reconstruction alone: the rays have read theirs by then.
inline void RewriteReconstructionGuides(ID3D11DeviceContext* native) {
  {
    const std::shared_lock lock(internal::runtime.mutex);
    if (!internal::runtime.settings.ray_reconstruction) return;
  }
  RewriteSunGuides(native);
}

// DLAA's render size this frame (DLSS: below the display's).
inline std::array<UINT, 2> RenderSize() {
  const std::shared_lock lock(internal::runtime.mutex);
  return {internal::runtime.render_width, internal::runtime.render_height};
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  object_motion::OnDestroyDevice(native);
  frame_generation::OnDestroyDevice(native);
  reflex::OnDestroyDevice(native);
  view_share::OnDestroyDevice(native);
#if defined(RENODX_TW_TRACED_GI_FORM) || defined(RENODX_TW_SKIN_STENCIL)
  material_id::OnDestroyDevice(native);
#endif
  const std::unique_lock lock(internal::runtime.mutex);
  if (auto* const own = internal::runtime.objects.device.Get(); own != native) {
    if (own == nullptr) {
      // Anti-aliasing made nothing yet, but the camera is watched: what it holds is found again with the next frame.
      internal::runtime.scene_depth.Reset();
      internal::runtime.guides_gbuffer = {};
      internal::kept_depth.store(0, std::memory_order_relaxed);
      internal::depth_copy.store(0, std::memory_order_relaxed);
      internal::runtime.uploads.clear();
    }
    return;
  }
  internal::runtime.objects = {};
  dlaa_bridge::Release();
  internal::runtime.scene_depth.Reset();
  internal::runtime.pass_depth.Reset();
  internal::runtime.water_refraction.Reset();
  internal::runtime.scene.Reset();
  internal::runtime.reader_view.Reset();
  internal::runtime.points = {};
  internal::runtime.grey_readback = {};
  internal::runtime.upscaler_input.reset();
  internal::runtime.guides_gbuffer = {};
  internal::kept_depth.store(0, std::memory_order_relaxed);
  internal::depth_copy.store(0, std::memory_order_relaxed);
  internal::runtime.uploads.clear();
}

}  // namespace twattila::anti_aliasing
