/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <d3d11_1.h>
#include <nvsdk_ngx_defs.h>
#include <wrl/client.h>

#include <embed/shaders.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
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
#include <utility>

#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/data.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/png.hpp"
#include "../../utils/state.hpp"
#include "./attack_patterns.hpp"
#include "./camera_zoom.hpp"
#include "./constant_mirror.hpp"
#include "./dlss_capture.hpp"
#include "./engine_memory.hpp"
#include "./hair_motion.hpp"
#include "./hair_motion_code.hpp"
#include "./particle_counts.hpp"
#include "./performance.hpp"
#include "./pixel_trace.hpp"
#include "./ray_tracing.hpp"
#include "./tiled_lights_488bf732_cs.h"
#include "./tiled_lights_cs.h"
#include "./upscaling.hpp"
#include "../talesofarise_dlss/frame_trace.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/camera_cut.hpp"
#include "../twattila/display_twins.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/reflex.hpp"
#include "../twattila/texture_lod_bias.hpp"
#include "../twattila/upscaler_feed.hpp"

// The anti-aliasing (DLAA / DLSS, FSR or XeSS in place of the game's TAA), frame generation and the game's settings
// above its High, once the separate DLSS add-on (rysesonofrome_dlss): addon.cpp calls Install after its own attach and
// Uninstall before its detach, so every event and command_action callback here runs after the HDR part's, as when the
// two add-ons loaded by name. Its settings stay in ReShade.ini's [Ryse AA] and [Ryse Game Settings]. The upscalers and
// frame generation run in the Total War games' helper (renodx-tw-dlaa64.exe next to the add-on; twattila/dlaa_bridge.hpp,
// upscaling.hpp): NVIDIA's Ray Reconstruction and frame generation from D3D12 there (D3D11's Ray Reconstruction draws
// black frames). Without the helper (the HDR-only download) the game's TAA alone.
namespace rysesonofrome::graphics {

using Microsoft::WRL::ComPtr;
namespace command_action = renodx::utils::command_action;

// CryEngine's TAA (SMAA 1TX style): t2 linear depth, t3 object velocity, t4 color, t5 history, PER_BATCH
// b0 (mViewProjPrev, WorldViewPos, PS_NearFarClipDist, PS_ScreenSize). After the tonemap and SMAA, before post and
// the native upscale; drawn at the Rendering Resolution (below).
constexpr uint32_t TAA_SHADER = 0x121C45E4;
// The game's SMAA right before its TAA (the spatial part of r_PostAAEdgeFilter 3, SMAA 2TX): edge detection, blend
// weights, neighborhood blending (t1: the frame). While DLSS runs, DLSS gets the frame without SMAA's edge blur: the
// first two are skipped, the blend becomes a copy of its color input (0x52594503).
constexpr uint32_t SMAA_EDGES_SHADER = 0x15D2F34D;
constexpr uint32_t SMAA_WEIGHTS_SHADER = 0x5DC96409;
constexpr uint32_t SMAA_BLEND_SHADER = 0xF2D692D1;

// After the TAA: the post pass (sharpening, film grain; lens flares t5 in the second two; t0: the TAA's result) and,
// below 100% Rendering Resolution, the native upscale (t0: the post's result, into the back buffer; the UI follows at
// the display size). DLSS upscaling: the post pass is drawn again at the display size from NVIDIA's result, and the
// native upscale copies that 1:1 instead.
constexpr std::array<uint32_t, 4> POST_SHADERS = {0xD0B247FF, 0xB022AFEA, 0xC3A469C1, 0xCC6DF78E};
constexpr UINT LENS_FLARE_SLOT = 5;  // 0xB022AFEA's and 0xCC6DF78E's
constexpr uint32_t UPSCALE_SHADER = 0xCD8548F6;

// Before the tone mapper (README_DLSS.md): the scene is finished at the velocity pack (motion blur on), else at the first pass
// that reads it; both TAA permutations are left out then.
constexpr uint32_t TAA_1X_SHADER = 0x6A057F66;
constexpr uint32_t VELOCITY_PACK_SHADER = 0x799A5EB8;
constexpr uint32_t SCENE_COPY_SHADER = 0x3BA5B162;
constexpr std::array<uint32_t, 2> TONEMAP_SHADERS = {0xB9B672AA, 0xC3970136};
constexpr std::array<uint32_t, 5> MOTION_BLUR_SHADERS = {0x2EC2DAAE, 0x312BACA4, 0xDB0EAD84, 0xF18861FA, 0xA5ECA1AA};
constexpr uint32_t HALF_SCENE_SHADER = 0x398EE961;     // the depth of field's first pass, and the bloom's second
constexpr uint32_t BLOOM_HALF_SHADER = 0x03B2442D;

// The game's screen-space reflections (r_SSReflections): traced at half resolution (t3 the depth it tests, t4 the
// previous frame's scene), blurred into 4 levels, one picked by gloss^1.5 in the composite (ps 0x437BA5AF), then
// blended over the probes' cubemap in the tiled lighting (cs 0x897232B5, its SSReflectionRT). The Screen-space
// reflections option draws the trace with the addon's shader (0x52594506); the blur stays the game's.
constexpr uint32_t REFLECTION_TRACE_SHADER = 0xE0B7E115;
// The game's tiled lighting (lights, probes, the sun; 255 lights at most): with the light limit raised the addon's copy
// (tiled_lights_cs.h, particle_counts.hpp) is dispatched instead.
constexpr uint32_t TILED_LIGHTING_SHADER = 0x897232B5;
// Its permutations: another sun highlight, and without the screen-space reflections (the setting's Off): that one does
// not read t6, so 0x897232B5's copy takes its place whenever something of ours is bound there (OnLightingDispatch).
constexpr uint32_t TILED_LIGHTING_SUN_SHADER = 0x488BF732;
constexpr uint32_t TILED_LIGHTING_NO_REFLECTIONS_SHADER = 0xCDB59F36;

// The game's Rendering Resolution (its menu: 50-100% in steps of 10; the cvars take any size): r_Width / r_Height with
// Native Upscaling (r_FullscreenNativeRes). The game renders into targets of that size; its native upscale stretches
// the result to the back buffer. The renderer (the object RT_RenderScene's start passes, lea at 20) keeps the cvars
// (ICVar*) at +0xb828 / +0xb830 / +0xf540, r_Fullscreen at +0xb838 and r_FullscreenWindow at +0xf538 (its cvar setup
// at +0x1733A60); its display check (+0x16FAF60) reads them every frame and resizes the targets. It upscales natively
// only with r_FullscreenNativeRes and r_Fullscreen or r_FullscreenWindow: windowed, the back buffer and the window
// are the Rendering Resolution. ICVar: GetIVal vtable +0x10, Set(int) +0x38. (v13-v19 used the game's dynamic
// resolution, osm_*, which renders into a corner of full-size targets: the PC game's motion blur, depth of field and
// particles break with it.)
constexpr std::string_view RENDER_SCENE =
    "48 8B 05 ?? ?? ?? ?? 44 8B F2 48 8B 15 ?? ?? ?? ?? 4C 8B E1 48 8D 0D ?? ?? ?? ?? 4D 8B F9 49 8B F0 FF 90 50 0C 00 00";
constexpr size_t WIDTH_CVAR = 0xb828;
constexpr size_t HEIGHT_CVAR = 0xb830;
constexpr size_t NATIVE_RES_CVAR = 0xf540;
constexpr size_t FULLSCREEN_CVAR = 0xb838;
constexpr size_t FULLSCREEN_WINDOW_CVAR = 0xf538;
constexpr size_t CVAR_GET_INT = 0x10;
constexpr size_t CVAR_SET_INT = 0x38;
// Presents a mode's resolution stays unchanged before it is set (the Custom slider; each change resizes the targets).
constexpr uint32_t SETTLE_PRESENTS = 30;
// The game renders smaller Rendering Resolutions at this size (v20: 228x128 rendered at 512x300).
constexpr uint32_t MIN_RENDER_WIDTH = 512;
constexpr uint32_t MIN_RENDER_HEIGHT = 300;

// Values stay as saved in ReShade.ini; new modes are appended.
enum class AAMode { OFF,
                    DLAA,
                    DLSS_QUALITY,
                    DLSS_BALANCED,
                    DLSS_PERFORMANCE,
                    DLSS_ULTRA_PERFORMANCE,
                    DLSS_ULTRA_QUALITY,
                    DLSS_CUSTOM };

// The render size of each; the helper's upscaler (Upscaler below) upscales any size to the display's.
struct ModeSettings {
  const char* label;
  const char* name;
  float scale;  // render / display; DLSS Custom: its slider
};

constexpr std::array<ModeSettings, 8> AA_MODES = {{
    {.label = "Off (game TAA)", .name = "Off", .scale = 1.f},
    {.label = "Native AA (DLAA, 100%)", .name = "DLAA", .scale = 1.f},
    {.label = "Quality (67%)", .name = "DLSS Quality", .scale = 2.f / 3.f},
    {.label = "Balanced (58%)", .name = "DLSS Balanced", .scale = .58f},
    {.label = "Performance (50%)", .name = "DLSS Performance", .scale = .5f},
    {.label = "Ultra Performance (33%)", .name = "DLSS Ultra Performance", .scale = 1.f / 3.f},
    // [OURS: not modes of NVIDIA's optimal-settings query (Programming Guide 3.2.1): a step between DLAA and Quality and a
    // free one (ATN 12-18: they stay). DLSS takes any input size.]
    {.label = "Ultra Quality (77%)", .name = "DLSS Ultra Quality", .scale = .77f},
    {.label = "Custom (14-100%)", .name = "DLSS Custom", .scale = .5f},
}};

// Menu order; AAMode values stay as saved in ReShade.ini.
constexpr std::array<AAMode, 8> MENU_ORDER = {
    AAMode::OFF, AAMode::DLAA, AAMode::DLSS_ULTRA_QUALITY, AAMode::DLSS_QUALITY, AAMode::DLSS_BALANCED,
    AAMode::DLSS_PERFORMANCE, AAMode::DLSS_ULTRA_PERFORMANCE, AAMode::DLSS_CUSTOM};

struct PresetSettings {
  uint32_t value;
  const char* label;
};

// A saved E gives the default: NVIDIA deprecated it (Programming Guide 3.12).
constexpr std::array<PresetSettings, 3> PRESETS = {{
    {.value = NVSDK_NGX_DLSS_Hint_Render_Preset_K, .label = "K (Transformer 1, faster)"},
    {.value = NVSDK_NGX_DLSS_Hint_Render_Preset_M, .label = "M (Transformer 2, faster than L)"},
    {.value = NVSDK_NGX_DLSS_Hint_Render_Preset_L, .label = "L (Transformer 2, best, default)"},
}};

// The helper's upscalers ([Ryse AA] Upscaler: dlaa_bridge::UPSCALER_*) at the AA mode's render size.
constexpr std::array<const char*, 3> UPSCALERS = {"DLSS (NVIDIA)", "FSR (AMD)", "XeSS (Intel)"};
// Ray Reconstruction ([Ryse AA] RayReconstructionPreset): its choices' NVSDK_NGX_RayReconstruction_Hint_Render_Preset, as
// the Total War games' (Default lets NVIDIA choose; D and E gone: R-2360). RAY_RECONSTRUCTION_OLD: the old key's items
// (RayReconstruction: Off, NVIDIA's, D, E, F), read until the new one is saved.
constexpr std::array<const char*, 3> RAY_RECONSTRUCTION_CHOICES = {"Off", "Default", "F"};
constexpr std::array<uint32_t, 3> RAY_RECONSTRUCTION_PRESETS = {0, 0, 6};
constexpr std::array<int, 5> RAY_RECONSTRUCTION_OLD = {0, 1, 1, 1, 2};
// Frame generation's method ([Ryse AA] FrameGenerationMethod, as the Total War games').
constexpr std::array<const char*, 4> FRAME_METHODS = {"Auto", "DLSS", "FSR", "XeSS"};
constexpr std::array<uint32_t, 4> FRAME_BACKENDS = {twattila::dlaa_bridge::FG_BACKEND_AUTO, twattila::dlaa_bridge::FG_BACKEND_DLSS,
                                                    twattila::dlaa_bridge::FG_BACKEND_FSR, twattila::dlaa_bridge::FG_BACKEND_XESS};

// Must match upscale_settings (b0) in upscale_inputs / upscale_output.
struct UpscaleSettings {
  float square_root = 0.f;
  std::array<float, 2> motion_scale = {1.f, 1.f};
  float unused = 0.f;
  std::array<uint32_t, 2> render_size = {};
  uint32_t debug_view = 0;
  uint32_t unused_view = 0;
};
static_assert(sizeof(UpscaleSettings) == 32);

struct Texture {
  ComPtr<ID3D11Texture2D> resource;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// One mip; shader resource plus `bind_flags` (render target, unordered access), each with its view.
bool CreateTexture(ID3D11Device* device, DXGI_FORMAT format, uint32_t bind_flags, uint32_t width, uint32_t height, Texture* texture) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | bind_flags,
  };
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture->resource.GetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(texture->resource.Get(), nullptr, texture->srv.GetAddressOf()))
         && ((bind_flags & D3D11_BIND_RENDER_TARGET) == 0
             || SUCCEEDED(device->CreateRenderTargetView(texture->resource.Get(), nullptr, texture->rtv.GetAddressOf())))
         && ((bind_flags & D3D11_BIND_UNORDERED_ACCESS) == 0
             || SUCCEEDED(device->CreateUnorderedAccessView(texture->resource.Get(), nullptr, texture->uav.GetAddressOf())));
}

// CryEngine's jitter: the renderer's sub-pixel offset (NDC, at +0xcd0) is added to the projection's m20 / m21 while
// r_PostAAMode > 0 (the game sets 1, 2x, from its settings; the addon writes GAME_JITTER_MODE while DLSS is on). Its
// setup zeroes the offset, then computes one only while the view allows it, r_PostAAEdgeFilter is 3, every
// time-scale channel runs at 1 or more (no slow motion, hit stop or pause) and a frame counter moved (frozen while
// paused). With the addon's own jitter, a jump at the setup's start (0) goes to a stub that keeps the view's flag,
// stores the addon's offset and continues where the game's "no jitter" path does (the je at 19).
constexpr std::string_view JITTER_SETUP =
    "0F B6 8D B0 00 00 00 33 C0 49 89 84 24 D0 0C 00 00 84 C9 0F 84 ?? ?? ?? ?? 39 05 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? "
    "84 DB 0F 84 ?? ?? ?? ??";
constexpr size_t STUB_OFFSET = 64;  // the stub's offset value (two floats), after its code
// Where the game adds the offset to a camera's projection, if r_PostAA is on, the scene allows post processing,
// the recursion level is 1 or lower, it is no render-to-texture / shadow pass, stereo is off, r_PostAAMode > 0 and
// bit 27 of the renderer's per-frame flags (+0x4524) is clear: set while the game is paused. With the addon's own
// jitter while paused (jitter_while_paused) that last check's "and cl, al" (at 84) becomes two nops: the per-camera checks
// stay.
constexpr std::string_view JITTER_APPLY =
    "83 3D ?? ?? ?? ?? 00 74 21 F6 87 88 52 00 00 20 74 18 48 63 87 A0 37 00 00 48 8D 0D ?? ?? ?? ?? 83 3C 81 01 "
    "7F 04 B2 01 EB 02 32 D2 48 63 87 A0 37 00 00 48 8D 0C 40 8B 87 24 45 00 00 48 C1 E1 08 F7 84 39 A8 37 00 00 "
    "00 00 11 00 0F 94 C1 C1 E8 1B F6 D0 22 C8 83 BF B8 5C 00 00 00 0F 94 C0 22 C8 83 3D ?? ?? ?? ?? 00 0F 9F C0 "
    "22 C8 22 CA F6 C1 01 74 30";
constexpr size_t PAUSE_FLAG_CHECK = 84;
constexpr int GAME_JITTER_MODE = 6;  // r_PostAAMode: Halton 8x
// The addon's own jitter: Halton (2, 3), NVIDIA's at least 8 positions per (output / input)^2; DLAA: 8.
constexpr uint32_t JITTER_PHASES = 8;
// src: NVIDIA's DLSS-RR integration guide 3.6 (at least 32 phases under Ray Reconstruction), as
// twattila/anti_aliasing.hpp:183 RR_PHASES.
constexpr uint32_t RR_PHASES = 32;
constexpr uint32_t MAX_JITTER_PHASES = 1 << 16;

// Must match PassConstants (b12) in the private shaders.
struct PassConstants {
  uint32_t color_encoding;  // 0: the view decodes sRGB, 1: stored values are encoded (gamma 2.2 round trip)
  uint32_t has_camera;      // the current camera below (else motion from the TAA's texture coordinates)
  uint32_t depth_reversed;  // its clip z / w falls with distance (reverse-Z)
  uint32_t has_hair;        // the blended hair's motion and depth are bound (hair_motion.hpp)
  // This frame's camera (g_VS_ViewProjMatr) as world -> uv: x, y and w coefficients (world x, y, z, 1), then its clip
  // z (the DLSS depth).
  std::array<std::array<float, 4>, 3> current_uv;
  std::array<float, 4> current_z;
  std::array<float, 2> zoom = {1.f, 1.f};  // camera_zoom.hpp
  std::array<float, 2> padding = {};
};
static_assert(sizeof(PassConstants) == 96);

// Must match ReflectionConstants (b12) in 0x52594506.
struct ReflectionConstants {
  float step_scale;    // trace steps x the game's
  float length_scale;  // ray length x the game's
  std::array<float, 2> padding = {};
};
static_assert(sizeof(ReflectionConstants) == 16);
// Per Screen-space reflections item; the first is the game's (its own shader draws). Steps grow with the length: the
// same 4x the game's steps per metre.
constexpr std::array<ReflectionConstants, 7> REFLECTION_QUALITIES = {{
    {.step_scale = 1.f, .length_scale = 1.f},
    {.step_scale = 4.f, .length_scale = 1.f},
    {.step_scale = 8.f, .length_scale = 2.f},
    {.step_scale = 16.f, .length_scale = 4.f},
    {.step_scale = 32.f, .length_scale = 8.f},
    {.step_scale = 64.f, .length_scale = 16.f},
    {.step_scale = 96.f, .length_scale = 24.f},
}};
std::atomic<int> reflection_quality = 0;  // the option's item, for the render thread
// The addon's reflection trace and its constants, and its tiled lighting, on the game's device (render thread; released
// with the device).
struct GameDrawShaders {
  std::shared_mutex mutex;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11PixelShader> trace;
  ComPtr<ID3D11Buffer> constants;
  int constants_quality = 0;  // the REFLECTION_QUALITIES item in `constants` (0: none yet)
  ComPtr<ID3D11ComputeShader> tiled_lights;
  ComPtr<ID3D11ComputeShader> tiled_lights_sun;  // TILED_LIGHTING_SUN_SHADER's
  // The game's cs, and t6 when taken out, while the addon's is swapped in for its dispatch.
  ComPtr<ID3D11ComputeShader> game_lighting;
  ComPtr<ID3D11ShaderResourceView> game_reflections;
  bool reflections_unbound = false;
  bool failed = false;
} game_draw_shaders;

struct Camera {
  std::array<float, 2> jitter_ndc;
  std::array<float, 3> position;
  std::array<std::array<float, 4>, 4> view_projection;  // rows: clip x, y, z, w
};

struct Runtime {
  // The last unjittered view-projection (frame generation's motion), and whether there was one.
  std::array<float, 16> previous_view_projection = {};
  bool previous_kept = false;
  // The last frame's camera and when it was seen (twattila/camera_cut.hpp).
  twattila::camera_cut::Pose previous_pose;
  std::chrono::steady_clock::time_point previous_time;
  twattila::camera_cut::Tracker cut_tracker;
  // Frame generation's inputs of the frame `generation_frame` (its HUD-less image after the post pass: OnPostDraw).
  twattila::frame_generation::Inputs generation;
  uint64_t generation_frame = UINT64_MAX;
  rysesonofrome::dlss::Performance performance;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11PixelShader> prepare_shader;
  ComPtr<ID3D11PixelShader> copy_shader;
  ComPtr<ID3D11PixelShader> smaa_shader;
  ComPtr<ID3D11VertexShader> fullscreen_shader;
  ComPtr<ID3D11PixelShader> capture_shader;
  ComPtr<ID3D11ComputeShader> upscale_inputs;
  ComPtr<ID3D11ComputeShader> upscale_output;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> capture_constants;
  ComPtr<ID3D11Buffer> upscale_settings;
  Texture depth;
  Texture motion;
  DXGI_FORMAT motion_format = DXGI_FORMAT_UNKNOWN;  // of `motion` (upscaling.hpp BridgeUse's)
  Texture color;
  bool square_root = false;  // the last evaluation's colour was its square root
  bool before_tone_mapping = false;  // where the last evaluation ran
  bool reconstructed = false;        // it was Ray Reconstruction
  // Before the tone mapper.
  ComPtr<ID3D11PixelShader> prepare_pack_shader;  // drawn with the velocity pack
  ComPtr<ID3D11VertexShader> view_ray_shader;     // without it
  ComPtr<ID3D11Buffer> view_rays;
  ComPtr<ID3D11ComputeShader> exposure_shader;
  Texture exposure;  // 1x1: the last tone mapper's factor on the scene
  // What the passes of the last frames read (their textures as the game's; kept over a change of the sizes).
  struct Scene {
    ID3D11Resource* resource = nullptr;  // the tone mapper's
    ID3D11Resource* copy = nullptr;      // the game's copy of it, which the motion blur reads
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11ShaderResourceView> last_depth;  // the TAA's
    ComPtr<ID3D11ShaderResourceView> last_velocity;
    std::optional<Camera> last_camera;
  } scene;
  Texture output;  // the helper's result: render size (DLAA) or the display size (upscaling)
  rysesonofrome::hair_motion::HairMotion hair;
  // Upscaling, at the display size: the helper's result encoded like the game's TAA target (its format and view; the
  // view the post pass reads), and the post pass drawn from it (its target's format) for the native upscale.
  Texture taa_full;
  Texture post_full;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t output_width = 0;
  uint32_t output_height = 0;
  uint64_t last_frame = UINT64_MAX;
};

// Evaluation runs on the render thread, Reset from swap chain events and Present.
std::mutex runtime_mutex;
Runtime runtime;

struct State {
  std::shared_mutex mutex;
  reshade::api::device* device = nullptr;
  uint64_t frame = 0;
  uint64_t claimed_frame = UINT64_MAX;
  uint64_t completed = 0;
  uint32_t render_width = 0;
  uint32_t render_height = 0;
  uint32_t display_width = 0;  // the back buffer
  uint32_t display_height = 0;
  uint32_t output_width = 0;  // the upscaler's output at the last success
  uint32_t output_height = 0;
  AAMode last_mode = AAMode::OFF;
  rysesonofrome::dlss::PerformanceSummary performance;
  std::string status = "Off — original game TAA";
} state;

std::atomic<AAMode> requested_mode = AAMode::OFF;
std::atomic<uint32_t> preset = NVSDK_NGX_DLSS_Hint_Render_Preset_L;  // every game's default (ATN 12-18)
// Where DLSS runs ([Ryse AA] AntiAliasingDlssInput: DLSS_INPUTS' item, as Attila's row). FSR and XeSS: always before.
constexpr std::array<const char*, 3> DLSS_INPUTS = {"Before Tone Mapping", "After, Linear", "After, Square Root"};
constexpr int DLSS_INPUT_BEFORE = 0;
constexpr int DLSS_INPUT_SQUARE_ROOT = 2;
std::atomic<int> dlss_input = DLSS_INPUT_BEFORE;
std::atomic<int> upscaler = twattila::dlaa_bridge::UPSCALER_DLSS;     // UPSCALERS' item
std::atomic<int> ray_reconstruction = 0;                              // RAY_RECONSTRUCTION_CHOICES' item
std::atomic_bool reflection_distance_hint = true;                     // upscaling.hpp BridgeUse's
std::atomic<int> motion_precision = 0;                                // MOTION_PRECISIONS' item, as every add-on's row (R-2396)
constexpr std::array<const char*, 2> MOTION_PRECISIONS = {"32-bit", "16-bit"};
std::atomic<int> upscaling_debug_view = 0;                            // 1: the motion the upscaler gets (upscale_output)

// The upscaler that runs: the item, with FSR in DLSS's place when DLSS could not start on this GPU (the helper's answer,
// latched until the game restarts; not saved, so DLSS comes back once it can: Attila's AaSettings).
inline int ChosenUpscaler() {
  const int chosen = std::clamp(upscaler.load(), 0, static_cast<int>(UPSCALERS.size()) - 1);
  return (chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS) && twattila::dlaa_bridge::DlssRefused())
             ? static_cast<int>(twattila::dlaa_bridge::UPSCALER_FSR)
             : chosen;
}

// Frame generation (Experimental; the helper presents: twattila/frame_generation.hpp) with Tales' keys: FrameGeneration,
// FrameGenerationMultiplier (2-6; 0 Dynamic; 1 off, Reflex only), FrameGenerationFrameLimit (Reflex's or Xe Low
// Latency's; ReflexBoost, before the Reflex row, read once as its On + Boost).
std::atomic_bool frame_generation = false;
std::atomic<uint32_t> frame_multiplier = 2;
// NVIDIA Reflex with any AA mode ([Ryse AA] Reflex: REFLEX_CHOICES' item), always on with frame generation.
constexpr std::array<const char*, 3> REFLEX_CHOICES = {"Off", "On", "On + Boost"};
std::atomic<int> reflex = 1;  // On: NVIDIA's QA checklist (Streamline ProgrammingGuideReflex.md:239)
std::atomic<uint32_t> frame_limit = 0;
std::atomic<int> frame_method = 0;        // FRAME_METHODS' item
std::atomic<int> hud_recomposition = 1;   // off, on
std::atomic<int> frame_preset = 0;        // the driver's, A, B, C
std::atomic<int> frame_debug_view = 0;    // off, the HUD-less image, the UI layer
// The addon's own jitter (JITTER_SETUP, JITTER_APPLY), or the game's (stops in slow motion and pauses).
std::atomic_bool own_jitter = true;
// The own jitter also while the game is paused. Off, the game's choice there: none, so armour's glints smaller than a pixel
// stand still in a paused picture (ATN 12-01).
std::atomic_bool jitter_while_paused = false;
// Percent; below 14 the game renders at its minimum anyway (512x300; 544x306 at 4K in the display's ratio).
constexpr float MIN_CUSTOM_SCALE = 14.f;
std::atomic<float> custom_scale = 50.f;
// The frame whose TAA DLSS upscaled, whose post pass was drawn again at the display size, and whose native upscale
// copied that (shown); a frame upscaled but not shown shows the game's own (soft) frame.
std::atomic<uint64_t> upscaled_frame = UINT64_MAX;
std::atomic<uint64_t> post_drawn_frame = UINT64_MAX;
std::atomic<uint64_t> shown_frame = UINT64_MAX;
std::atomic<uint64_t> unshown_frames = 0;
// The last frame DLSS ran at the game's TAA: SMAA is skipped only while DLSS runs (never before a stock TAA alone).
std::atomic<uint64_t> last_dlss_frame = UINT64_MAX;
// The game's own Rendering Resolution while the addon sets it (ReShade.ini; 0: not set), restored on the next start
// if the game ended with the addon's.
std::array<int, 2> saved_game_size = {};
// The last frame (+ 1; 0: never) the page drew Advanced's diagnostics (the GPU timers, the particle counts), and the AA
// section at all (the jitter's warnings: its pattern measured while they show).
std::atomic<uint64_t> overlay_frame = 0;
std::atomic<uint64_t> aa_page_frame = 0;
std::string saved_image;  // debug: where the game's image was saved (overlay only)
std::string saved_particle_names;  // debug: where the particle effects' names were saved (overlay only)
// Debug: save the enemy attack patterns when the game next starts (attack_patterns.hpp; ReShade.ini, cleared once saved).
std::atomic_bool save_attack_patterns = false;
// Debug (Advanced button): one frame's passes in ReShade.log: fullscreen-sized draws (6 vertices or fewer) before the
// TAA, every draw after it, and copies; with their shaders, first target, viewport and pixel shader inputs t0-t7.
// The frame after the first upscaled one is traced once per session.
std::atomic_bool trace_requested = false;
std::atomic_bool upscale_traced = false;
std::atomic<uint64_t> trace_frame = UINT64_MAX;
std::atomic<uint64_t> taa_frame = UINT64_MAX;  // the last frame whose TAA draw was seen
std::atomic<uint32_t> trace_lines = 0;
// Debug (Advanced button): the stages of the next upscaled frame (DLSS input, motion, output, NVIDIA's result as the
// post pass reads it, the lens flares, the post pass at the display size) and of the frame after it (input, output, lens
// flares, post pass: what changes between two frames), saved as PNGs next to the exe at the second one's Present.
std::atomic_bool capture_requested = false;
std::atomic<uint64_t> capture_frame = UINT64_MAX;
struct Capture {
  std::string name;
  Texture texture;  // 8-bit copy
};
std::vector<Capture> captures;  // under runtime_mutex
std::string capture_result;     // Present thread (overlay)
// The game's console. Its cvar whitelist rejects all but a few cvars from config files ("Unknown command"); the
// others are registered and can be set in code. The console (gEnv->pConsole, null until the game creates it) and
// con_restricted come from con_restricted's registration (CXConsole::Init: mov rcx, [gEnv->pConsole] ... mov r9d,
// [con_restricted] (its default: the current value)). IConsole::GetCVar vtable +0xb0. ICVar: GetIVal +0x10, GetFVal
// +0x20, GetString +0x28, Set(int) +0x38, Set(float) +0x40, GetFlags +0x60.
constexpr std::string_view CONSOLE_REGISTRATION =
    "48 8B 0D ?? ?? ?? ?? 48 85 C9 74 ?? 48 8B 01 44 8B 0D ?? ?? ?? ?? C6 44 24 38 01 48 8D 15 ?? ?? ?? ?? 48 89 7C 24 30 "
    "4C 8D 05 ?? ?? ?? ?? 48 89 54 24 28 48 8D 15 ?? ?? ?? ?? C7 44 24 20 00 00 08 00";
constexpr size_t CONSOLE_GET_CVAR = 0xb0;
constexpr size_t CVAR_GET_FLOAT = 0x20;
constexpr size_t CVAR_GET_STRING = 0x28;
constexpr size_t CVAR_SET_FLOAT = 0x40;
constexpr size_t CVAR_GET_FLAGS = 0x60;
constexpr size_t CVAR_SET_STRING = 0x48;
struct GameConsole {
  bool searched = false;
  void* const* console = nullptr;  // gEnv->pConsole
  const int* restricted = nullptr;
  std::string details;  // where, or why not; for the log
} game_console;  // Present thread (the overlay runs in it)
// Test runs: RENODX_TW_CVARS=<name>=<value>[;<name>=<value>...] (the shell's, or a line of renodx_test_hooks.txt, which
// twattila::test_hooks reads into the environment) sets those console variables once the game draws its world, through
// the console as the quality options do (system.cfg's lines are read before the cvars exist: "Unknown command"); then
// the quality options take them as the game's own. E.g. sys_spec=1 (Low), r_ShadersLogCacheMisses=1.
bool test_cvars_set = false;  // Present thread
// The vegetation groups' sprite distance (StatInstGroup update +0x16EB00) is x the render width / 1024, or x
// e_ForceDetailLevelForScreenRes / 1024 when that is set (0: the current width). DLSS below the display width moved
// trees to their sprites (which cast no shadows) sooner: shadows ended closer at every smaller scale. While the addon
// renders below the display width it pins the cvar to the display width. Written in memory (3D engine cvars +0x3f0,
// read by the code below): its ICVar refuses sets (flags 0x800000, like e_DecalsRange).
constexpr std::string_view VEGETATION_SCREEN_RES =
    "48 8B 15 ?? ?? ?? ?? 48 69 DB 08 03 00 00 8B 82 F0 03 00 00 49 03 D8 85 C0 75 ?? 48 8B 0D ?? ?? ?? ?? 48 8B 01 FF 90 00 02 00 00";
constexpr size_t SCREEN_RES_CVAR = 0x3f0;
struct ScreenResPin {
  bool searched = false;
  uint8_t* const* cvars = nullptr;  // the 3D engine's cvars object
  std::string details;              // where, or why not; for the log
  bool set = false;
  int game_value = 0;
} screen_res_pin;  // Present thread
// Debug (Advanced button): every console variable with its value and flags, in ryse_cvars.txt next to the exe. The
// console's name -> ICVar* map, an MSVC std::map: node _Left +0, _Parent +8, _Right +0x10, key +0x18, ICVar* +0x20,
// _Isnil +0x29; the head's _Left is the first node.
constexpr size_t CONSOLE_VARIABLES = 0xf8;
std::string saved_cvars;  // overlay only

// Game settings above its highest. Its menu offers Low / Medium / High; its 14 sys_spec groups at 4 (very high, also
// in autoexec.cfg) go one level further. The whitelist rejects the other cvars below in config files, so the addon
// sets them through the console. A choice multiplies the in-game value (as its spec set it, read again whenever the
// game sets one itself) or, absolute, replaces it; the first item (the in-game setting) restores it. Applied once the
// game draws its world (its startup spec is set by then). Buttons: Reset (the in-game settings),
// GRAPHICS_PRESETS (Very High, Ultra, Extreme, Insane), MAXED OUT (each option's last item).
struct QualityCvar {
  const char* name;
  bool is_float;
  bool inverse = false;   // a factor divides it (smaller is finer)
  float max_value = 0.f;  // 0: none (D3D11 textures: 16384)
  float min_value = 0.f;  // 0: none
  bool absolute = false;  // `values` per item instead of the option's (the first item: the in-game setting)
  std::array<float, 10> values = {};
  // Non-zero: written in the 3D engine's cvars object at this offset (EngineCvars), for VF_CHEAT cvars whose console
  // sets the game puts back. `cvar` then points at the value.
  size_t engine_offset = 0;
  // Non-zero: written in the CryAnimation console object at this offset (AnimationCvars), for ca_ cvars the console
  // refuses. `cvar` then points at the value.
  size_t animation_offset = 0;
  // True: a VF_CHEAT int the console refuses, written at the static its registration binds (engine_memory::FindStaticCvar).
  bool static_int = false;
  int from_choice = 0;  // the option's items below this one keep the in-game value
  void* cvar = nullptr;  // ICVar*
  bool looked_up = false;
  float game_value = 0.f;  // while set
  float requested = 0.f;
  float set_value = 0.f;  // as read back
  bool set = false;
  int reverts = 0;  // the game put its value back right after a set (VF_CHEAT cvars, every frame)
};
// Reverts after which a cvar is left alone (refused).
constexpr int CVAR_REFUSED_REVERTS = 3;
// The buttons between Reset (the in-game settings) and MAXED OUT (each option's last item).
struct GraphicsPreset {
  const char* name;
  const char* tooltip;
};
constexpr std::array<GraphicsPreset, 4> GRAPHICS_PRESETS = {{
    {.name = "Very High", .tooltip = "The graphics preset at Very High, the other options at about 2x, High reflections, full character animation."},
    {.name = "Ultra", .tooltip = "Distances and details 8x, shadow resolution 2x, shadow pool 2x, 7 sun cascades, water 2x, sharper textures, model streaming 8x, simulation 8x, Very High reflections, full character animation."},
    {.name = "Extreme", .tooltip = "Distances and details 16x, shadow resolution 2x, shadow pool 4x, 7 sun cascades, water 2x, sharper textures, model streaming 16x, simulation 16x, Ultra reflections, full character animation."},
    {.name = "Insane", .tooltip = "Distances and details 32x, shadow resolution 4x, shadow pool 4x, 8 sun cascades, water 2x, sharpest textures, model streaming 32x, simulation 16x, Ultra reflections, full character animation."},
}};
struct QualityOption {
  const char* label;
  const char* key;  // ReShade.ini, section "Ryse Game Settings"
  const char* tooltip;
  const char* choices;  // combo items; the first: the in-game setting; the last: MAXED OUT's
  int choice_count;
  std::array<int, GRAPHICS_PRESETS.size()> preset_choices;  // per GRAPHICS_PRESETS button
  std::array<float, 10> values;  // per item: a factor of the in-game value or, absolute, the value
  bool absolute = false;
  bool experimental = false;  // its own section; the preset buttons leave it alone
  bool audio = false;  // in the Audio section; no preset button changes it
  bool highlighted = false;  // drawn in yellow
  int default_choice = 0;  // the item before one is saved and Reset's
  int atn_choice = 0;  // Experimental: the item "ATN's setting" picks
  int floor_option = -1;  // index of an option whose factor this one's never goes below (-1: none)
  // While true, its absolute cvars at their first values (the effect off): one of ours replaces the game's effect.
  const std::atomic_bool* replaced_by = nullptr;
  std::vector<QualityCvar> cvars;
  int choice = 0;  // Present thread (the overlay runs in it)
};
// The add-on's Light Bounce runs (addon.cpp, each present): the game's indirect light (r_SSII) off in its place.
std::atomic_bool own_light_bounce = false;
// Cvars that read back unchanged are refused (e.g. e_DecalsRange, flags 0x800000; left out). Past the engine's caps
// (the camera's far plane, LOD 0, the tessellation factor 64, every texture resident) higher factors change nothing.
std::array<QualityOption, 33> quality_options = {{
    {.label = "Graphics preset (in-game)",
     .key = "EngineQuality",
     .tooltip = "The game's own graphics preset. Its menu goes up to High; Very High is the engine's highest.",
     .choices = "In-game setting\0" "High (the game's highest)\0" "Very High (above the game's High)\0",
     .choice_count = 3,
     .preset_choices = {2, 2, 2, 2},
     .values = {0.f, 3.f, 4.f},
     .absolute = true,
     .cvars = {{.name = "sys_spec_Shading", .is_float = false}, {.name = "sys_spec_Shadows", .is_float = false},
               {.name = "sys_spec_ObjectDetail", .is_float = false}, {.name = "sys_spec_Particles", .is_float = false},
               {.name = "sys_spec_Texture", .is_float = false}, {.name = "sys_spec_TextureResolution", .is_float = false},
               {.name = "sys_spec_Water", .is_float = false}, {.name = "sys_spec_Light", .is_float = false},
               {.name = "sys_spec_PostProcessing", .is_float = false}, {.name = "sys_spec_VolumetricEffects", .is_float = false},
               {.name = "sys_spec_GameEffects", .is_float = false}, {.name = "sys_spec_Physics", .is_float = false},
               {.name = "sys_spec_Animation", .is_float = false}, {.name = "sys_spec_Sound", .is_float = false}}},
    {.label = "Shadow resolution",
     .key = "ShadowResolution",
     .tooltip = "Resolution of the sun's, lights' and characters' shadows. The heaviest option. 4x is the maximum (8x\n"
                "would not fit the shadow pool).",
     .choices = "In-game setting\0" "2x (4096)\0" "4x (8192, the maximum)\0",
     .choice_count = 3,
     .preset_choices = {1, 1, 1, 2},
     .values = {1.f, 2.f, 4.f},
     // e_ShadowsMaxTexRes also sizes the lights' maps in the pool: at 4x the hall's 39 maps fill 74% of the 16384
     // pool (shadow trace); 8x would need four times that.
     .cvars = {{.name = "e_ShadowsMaxTexRes", .is_float = false, .max_value = 8192.f},
               {.name = "e_ShadowsResScale", .is_float = true},
               // Above 8192 characters showed shadow bands (tester, 4x / 8x): likely self-shadowing, the game's bias
               // tuned for its own sizes with 16-bit shadow depth (r_ShadowTexFormat 5).
               {.name = "e_ShadowsPerObjectTexRes", .is_float = false, .max_value = 8192.f}}},
    // The atlas the lights' shadow maps share. Fewer fit than cast shadows: the engine swaps which get one, frame to
    // frame (flicker). Never below Shadow resolution's factor, so its larger light maps still fit.
    {.label = "Shadow pool",
     .key = "ShadowPool",
     .tooltip = "Room for the shadows of torches, fires and other lights: when it is full, their shadows flicker.\n"
                "Grows with Shadow resolution at least.",
     .choices = "Matches Shadow resolution\0" "2x (8192)\0" "4x (16384, the maximum)\0",
     .choice_count = 3,
     .preset_choices = {0, 1, 2, 2},
     .values = {1.f, 2.f, 4.f},
     .floor_option = 1,
     .cvars = {{.name = "e_ShadowsPoolSize", .is_float = false, .max_value = 16384.f}}},
    {.label = "Shadow cascades",
     .key = "ShadowCascades",
     .tooltip = "Number of sun shadow cascades: more keep distant shadows sharp. All of them are updated every frame,\n"
                "so far shadows follow moving things.",
     .choices = "In-game setting\0" "6\0" "7\0" "8 (the maximum)\0",
     .choice_count = 4,
     .preset_choices = {1, 2, 2, 3},
     .values = {0.f, 6.f, 7.f, 8.f},
     .absolute = true,
     // "Makes first X GSM lods not cached" (its help text): X = the cascades, none cached.
     .cvars = {{.name = "e_GsmLodsNum", .is_float = false}, {.name = "e_GsmCacheLodOffset", .is_float = false}}},
    {.label = "Shadow distance",
     .key = "ShadowDistance",
     .tooltip = "How far objects cast shadows.",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "4x\0" "8x\0" "16x\0" "32x\0" "64x (the maximum)\0",
     .choice_count = 8,
     .preset_choices = {2, 4, 5, 6},
     .values = {1.f, 1.5f, 2.f, 4.f, 8.f, 16.f, 32.f, 64.f},
     .cvars = {{.name = "e_ShadowsCastViewDistRatio", .is_float = true}}},
    {.label = "Draw distance",
     .key = "DrawDistance",
     .tooltip = "How far objects, characters, vegetation, grass and details are drawn, how far grass is loaded, how\n"
                "far reflections show objects, how far plants move in the wind and how far rain makes surfaces wet.\n"
                "Lights stay at the game's distance (farther ones flicker).",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "3x\0" "4x\0" "8x\0" "16x\0" "32x\0" "64x (the maximum)\0",
     .choice_count = 9,
     .preset_choices = {2, 5, 6, 7},
     .values = {1.f, 1.5f, 2.f, 3.f, 4.f, 8.f, 16.f, 32.f, 64.f},
     .cvars = {{.name = "e_ViewDistRatio", .is_float = true}, {.name = "e_ViewDistRatioVegetation", .is_float = true},
               {.name = "e_ViewDistRatioDetail", .is_float = true},
               // "View distance ratio for special marked objects (Players,AI,Vehicles)" (its help text).
               {.name = "e_ViewDistRatioCustom", .is_float = true},
               // Also every light's minimum view distance (CLightEntity::GetMaxViewDist: max(e_ViewDistMin, size x
               // e_ViewDistRatioLights x lod ratio), dump +0x609D1): at 2560 every light in the level was active and
               // lights and their shadows flickered (ATN). Kept at Very High's 20; for objects it only matters for
               // the smallest ones, whose ratio distance is below it.
               {.name = "e_ViewDistMin", .is_float = true, .max_value = 20.f},
               {.name = "e_MergedMeshesViewDistRatio", .is_float = true}, {.name = "e_MergedMeshesInstanceDist", .is_float = true},
               {.name = "e_MergedMeshesPool", .is_float = false, .max_value = 32384.f * 16.f},
               // "Active distance up until merged mesh patches will be streamed in" (250); they fill the pool above.
               {.name = "e_MergedMeshesActiveDist", .is_float = true, .max_value = 250.f * 16.f},
               {.name = "e_VegetationSpritesDistanceRatio", .is_float = true},
               {.name = "e_ProcVegetationMaxViewDistance", .is_float = false},
               {.name = "e_ProcVegetationMaxObjectsInChunk", .is_float = false, .max_value = 512.f * 16.f},
               {.name = "e_ProcVegetationMaxSectorsInCache", .is_float = false, .max_value = 16.f * 16.f},
               // "Set all view distances shorter by factor of X" in reflections; 1 is the full distance.
               {.name = "e_RecursionViewDistRatio", .is_float = true, .max_value = 1.f},
               // Wind activates foliage physics within it (CPU): up to 16x like the pools.
               {.name = "e_FoliageWindActivationDist", .is_float = true, .max_value = 25.f * 16.f},
               // "Sets maximum view distance (in meters) for deferred rain reflection layer".
               {.name = "r_RainMaxViewDist_Deferred", .is_float = true, .max_value = 2000.f}}},
    {.label = "Detail distance (LOD)",
     .key = "DetailDistance",
     .tooltip = "How far the most detailed models and textures are used and how far shields and weapons are drawn.\n"
                "Also sharper far vegetation, up to 32 lights per object, finer terrain further away and armour\n"
                "shapes kept at any distance. From 4x the soldiers' armour, shields and weapons also stay more\n"
                "detailed (64x: always their most detailed model; CPU heavy with many soldiers). Lowering the slider\n"
                "again applies fully after a checkpoint or level load.",
     .choices = "In-game setting\0" "2x\0" "4x\0" "8x\0" "16x\0" "32x\0" "64x (the maximum, armour too)\0",
     .choice_count = 7,
     .preset_choices = {1, 3, 4, 5},
     .values = {1.f, 2.f, 4.f, 8.f, 16.f, 32.f, 64.f},
     .cvars = {{.name = "e_LodRatio", .is_float = true}, {.name = "e_AttachmentLodDistScale", .is_float = true},
               // "ration between size of attachment and distance to camera" (300): attachments smaller on screen
               // are culled.
               {.name = "ca_AttachmentCullingRation", .is_float = true},
               {.name = "e_LodFaceAreaTargetSize", .is_float = true, .inverse = true},
               {.name = "r_DetailDistance", .is_float = true},
               // "Blend Shapes culling threshold" (1): each frame a blend shape whose largest move x weight projects
               // below this many pixels is culled (+0x8e0241: x 1 / (distance x tan) x screen height); the armour
               // then snaps to its smaller base shape (ATN: at 2-3 m, everything maxed).
               {.name = "ca_vaBlendCullingThreshold", .is_float = true, .inverse = true},
               {.name = "r_VegetationSpritesTexRes", .is_float = false, .max_value = 2048.f},
               // The lights sorted by strength, the first min(count, this) set in a 32-bit mask (+0xf9a3).
               {.name = "e_DynamicLightsMaxEntityLights", .is_float = false, .max_value = 32.f},
               // e_LodMax: only attachments (armour, shields, weapons) use it, every frame from the engine's frame LOD
               // info (attachment LOD +0x881950: their LodRatio / LodDistances or their last LOD, clamped to e_LodMin /
               // e_LodMax). Those with neither keep their last LOD, so a higher limit applies only once the game rebuilds
               // the characters. VF_CHEAT: written in memory.
               {.name = "e_LodMax", .is_float = false, .absolute = true, .values = {6.f, 6.f, 4.f, 3.f, 2.f, 1.f, 0.f},
                .engine_offset = 0x41c, .from_choice = 2},
               // A terrain sector's LOD from its distance x this (+0x150fa3).
               {.name = "e_TerrainLodRatio", .is_float = true, .inverse = true, .min_value = 0.125f},
               // VF_CHEAT (+0x151bfe): in memory.
               {.name = "e_TerrainDetailMaterialsViewDistZ", .is_float = true, .max_value = 2048.f, .engine_offset = 0x5c8},
               {.name = "e_TerrainDetailMaterialsViewDistXY", .is_float = true, .max_value = 16384.f, .engine_offset = 0x324}}},
    {.label = "Tessellation",
     .key = "Tessellation",
     .tooltip = "Tessellation distance and density; above 4x it costs little more. From 2x also bumpy outlines on\n"
                "stone and brick (silhouette parallax).",
     .choices = "In-game setting\0" "2x\0" "4x\0" "8x\0" "16x\0" "32x\0" "64x (the maximum)\0",
     .choice_count = 7,
     .preset_choices = {1, 3, 4, 5},
     .values = {1.f, 2.f, 4.f, 8.f, 16.f, 32.f, 64.f},
     .cvars = {{.name = "e_TessellationMaxDistance", .is_float = true},
               {.name = "r_TessellationTriangleSize", .is_float = true, .inverse = true},
               {.name = "r_SilhouettePOM", .is_float = false, .absolute = true, .values = {0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f},
                .from_choice = 1}}},
    {.label = "Particles",
     .key = "Particles",
     .tooltip = "How much of the screen particles may cover, the smallest particles drawn, their tessellation and the\n"
                "quality of light beams.",
     .choices = "In-game setting\0" "2x\0" "4x\0" "8x\0" "16x\0" "32x\0" "64x (the maximum)\0",
     .choice_count = 7,
     .preset_choices = {1, 3, 4, 5},
     .values = {1.f, 2.f, 4.f, 8.f, 16.f, 32.f, 64.f},
     .cvars = {{.name = "e_ParticlesMaxScreenFill", .is_float = true},
               {.name = "e_ParticlesMinDrawPixels", .is_float = true, .inverse = true},
               {.name = "r_ParticlesTessellationTriSize", .is_float = false, .inverse = true, .min_value = 1.f},
               {.name = "r_BeamsMaxSlices", .is_float = false, .max_value = 300.f}}},
    {.label = "Water",
     .key = "Water",
     .tooltip = "Water surface detail, ripple and caustics resolution, caustics distance and caustics in water\n"
                "volumes. 2x is the maximum (higher looks bad and can crash).",
     .choices = "In-game setting\0" "2x (the maximum)\0",
     .choice_count = 2,
     // The render thread copies the sea's grid, (X - 1) x (Y - 1) vertices of 12 bytes, into a 4 MB buffer (ATN's
     // chapter 3 crash dumps: memcpy of 5532492 bytes at 8x, 22162572 at 16x, from e_WaterTessellationAmountX / Y
     // 85 at Very High). 4x looked bad on the sea, 6x (3.1 MB) crashed ATN's PC.
     .preset_choices = {1, 1, 1, 1},
     .values = {1.f, 2.f},
     .cvars = {{.name = "e_WaterTessellationAmount", .is_float = false},
               {.name = "e_WaterTessellationAmountX", .is_float = false},
               {.name = "e_WaterTessellationAmountY", .is_float = false},
               {.name = "r_WaterRipplesResolution", .is_float = false, .max_value = 4096.f},
               {.name = "r_WaterVolumeCausticsRes", .is_float = false, .max_value = 4096.f},
               {.name = "r_WaterCausticsDistance", .is_float = true},
               {.name = "r_WaterVolumeCausticsMaxDist", .is_float = true},
               // "Toggles advanced water caustics for watervolumes" (0): without it the two above have no caustics.
               {.name = "r_WaterVolumeCaustics", .is_float = false, .absolute = true, .values = {0.f, 1.f}, .from_choice = 1}}},
    {.label = "Texture streaming",
     .key = "TexturePool",
     .tooltip = "Video memory for streamed textures: fewer blurry textures. May need a level load. 2 GB is the game's\n"
                "maximum. Sharper / Sharpest load the sharper texture levels from farther away.",
     .choices = "In-game setting\0" "2 GB (the maximum)\0" "2 GB, sharper sooner\0" "2 GB, sharpest sooner\0",
     .choice_count = 4,
     .preset_choices = {1, 2, 2, 3},
     .values = {1.f, 16.f, 16.f, 16.f},
     .cvars = {{.name = "r_TexturesStreamPoolSize", .is_float = false, .max_value = 2047.f},
               {.name = "r_TexturesStreamingMipBias", .is_float = true, .absolute = true, .values = {0.f, 0.f, -1.f, -2.f}}}},
    {.label = "Model streaming",
     .key = "ModelStreaming",
     .tooltip = "Memory for detailed models (the game keeps 80 MB: a higher Detail distance needs more) and faster\n"
                "texture loading. 2 GB is the game's maximum.",
     .choices = "In-game setting\0" "2x\0" "4x\0" "8x\0" "16x\0" "32x (2 GB of models, the maximum)\0",
     .choice_count = 6,
     .preset_choices = {1, 3, 4, 5},
     .values = {1.f, 2.f, 4.f, 8.f, 16.f, 32.f},
     // The cache: MB << 20 in a signed 32-bit compare (+0x17630a, +0x176457). The texture limits are compared with
     // counters, not array sizes. e_StreamCgfMaxTasksInProgress / MaxNewTasksPerUpdate are VF_CHEAT: the game puts
     // them back every frame ("is marked [VF_CHEAT]" in its console, ATN v59), left out.
     .cvars = {{.name = "e_StreamCgfPoolSize", .is_float = false, .max_value = 2047.f},
               {.name = "r_TexturesStreamingMaxRequestedMB", .is_float = true, .max_value = 64.f},
               {.name = "r_TexturesStreamingMaxRequestedJobs", .is_float = false, .max_value = 256.f}}},
    {.label = "Decals and debris",
     .key = "Decals",
     .tooltip = "How long blood and impact marks, debris and broken pieces stay, how many marks appear per frame and\n"
                "how many breakage particles there may be.",
     .choices = "In-game setting\0" "2x\0" "4x\0" "8x\0" "16x\0" "32x\0" "64x (the maximum)\0",
     .choice_count = 7,
     .preset_choices = {1, 3, 4, 5},
     .values = {1.f, 2.f, 4.f, 8.f, 16.f, 32.f, 64.f},
     .cvars = {{.name = "e_DecalsLifeTimeScale", .is_float = true},
               // "If not zero - new decals will force old decals to fade in X seconds".
               {.name = "e_DecalsNeighborMaxLifeTime", .is_float = true},
               // "Maximum number of static decal render mesh updates per frame".
               {.name = "e_DecalsMaxUpdatesPerFrame", .is_float = false, .max_value = 256.f},
               {.name = "es_DebrisLifetimeScale", .is_float = true},
               {.name = "g_breakageFadeDelay", .is_float = true},
               {.name = "g_breakage_particles_limit", .is_float = false, .max_value = 2560.f}}},
    {.label = "Simulation distance",
     .key = "SimulationDistance",
     .tooltip = "How far the world keeps moving (CPU work): physics, cloth, soldiers' feet and bodies on the ground,\n"
                "wind on plants, water splashes and grass bending around characters. Far physics and touched branches\n"
                "also keep moving longer, and the sky updates fully every frame.",
     .choices = "In-game setting\0" "2x\0" "4x\0" "8x\0" "16x (the maximum)\0",
     .choice_count = 5,
     .preset_choices = {1, 3, 4, 4},
     .values = {1.f, 2.f, 4.f, 8.f, 16.f},
     .cvars = {// "Physical entities farther from the camera than this are forcefully deactivated".
               {.name = "es_MaxPhysDist", .is_float = true},
               {.name = "es_MaxPhysDistInvisible", .is_float = true},
               {.name = "es_MaxPhysDistCloth", .is_float = true},
               // "Distance at which to disable ground alignment IKs raycasts".
               {.name = "g_distanceForceNoLegRaycasts", .is_float = true},
               // Squared metres (400: 20 m): the factor squared.
               {.name = "g_avatar_ground_alignment_enable_max_distSqr", .is_float = true, .absolute = true,
                .values = {0.f, 1600.f, 6400.f, 25600.f, 102400.f}},
               // A plant bends while 1 - distance / (its draw distance x this) > 0 (+0x183276). VF_CHEAT: in memory.
               {.name = "e_WindBendingDistRatio", .is_float = true, .max_value = 2.f, .engine_offset = 0x26c},
               {.name = "p_splash_dist0", .is_float = true},
               {.name = "p_splash_dist1", .is_float = true},
               // "distance modifier applied to view dist ratios after which deformables stop updating".
               {.name = "e_MergedMeshesDeformViewDistMod", .is_float = true, .max_value = 1.f},
               // "Timeout for faraway physics forceful deactivation".
               {.name = "es_FarPhysTimeout", .is_float = true},
               // "Maximum lifetime of branch ropes (if there are no collisions)".
               {.name = "e_FoliageBranchesTimeout", .is_float = true},
               // Left out: g_crowdEmotionUpdateTimer. The level's crowd (CCrowdReaction, +0x147a2a0) registers it and
               // a chapter change deletes it: its kept ICVar* crashed the next frame (ATN, v74 dump).
               // "Percentage of a full dynamic sky update calculated per frame (0..100]".
               {.name = "e_SkyUpdateRate", .is_float = true, .absolute = true, .values = {0.f, 100.f, 100.f, 100.f, 100.f}},
               // "Activates physics quality degradation and forceful sleeping for invisible and faraway entities".
               {.name = "es_UsePhysVisibilityChecks", .is_float = false, .absolute = true, .values = {},
                .from_choice = 4}}},
    // No cvars: OnReflectionDraw follows its choice (reflection_quality, REFLECTION_QUALITIES).
    {.label = "Screen-space reflections",
     .key = "Reflections",
     .tooltip = "Reflections of what is on screen (armour, wet ground, water), traced by the addon: each hit is found\n"
                "on the surface, with 4x the game's steps along longer rays (High 1x, Very High 2x, Ultra 4x, Extreme\n"
                "8x, the two Experimental 16x and 24x as long; GPU cost grows with it). Rough surfaces stay blurred,\n"
                "as in the game.",
     .choices = "In-game setting\0" "High\0" "Very High\0" "Ultra\0" "Extreme\0" "Extreme, 2x range (Experimental)\0"
                "Extreme, 3x range (Experimental)\0",
     .choice_count = 7,
     .preset_choices = {1, 2, 3, 3},
     .values = {0.f, 1.f, 2.f, 3.f, 4.f, 5.f, 6.f},
     .absolute = true},
    {.label = "Sword slashes cut banners and ropes",
     .key = "ClothCutting",
     .tooltip = "Sword slashes cut physics cloth and ropes (banners, curtains, ropes) where a level has them. Not the\n"
                "soldiers' clothes.",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     .cvars = {{.name = "g_avatar_cut_cloth", .is_float = false, .absolute = true, .values = {0.f, 1.f}, .from_choice = 1}}},
    // Other features the game has switched off whose code still runs (each has a reader in the exe).
    // Left out: g_avatar_legs_colliders_dist (legs' physics colliders, +0x14e24c0): ATN, v73: characters fly.
    {.label = "Physical hit reactions",
     .key = "PhysicalHitReactions",
     .tooltip = "Characters' bodies react physically to hits and explosions on top of their animation.",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     .cvars = {{.name = "ca_physicsProcessImpact", .is_float = false, .absolute = true, .values = {0.f, 1.f},
                .animation_offset = 0x16c, .from_choice = 1}}},
    {.label = "Explosion craters",
     .key = "ExplosionCraters",
     .tooltip = "Explosions may dent the ground.",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     // VF_CHEAT: in memory (+0x146ea0).
     .cvars = {{.name = "e_TerrainDeformations", .is_float = false, .absolute = true, .values = {0.f, 1.f},
                .engine_offset = 0x30c, .from_choice = 1}}},
    {.label = "Deformable objects",
     .key = "DeformableObjects",
     .tooltip = "Objects made to bend or dent when hit or touched, where a level has them.",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     // VF_CHEAT: in memory (+0xa6ecc).
     .cvars = {{.name = "e_DeformableObjects", .is_float = false, .absolute = true, .values = {0.f, 1.f},
                .engine_offset = 0x238, .from_choice = 1}}},
    {.label = "Depth of field quality",
     .key = "BokehQuality",
     .tooltip = "The game's high quality mode for depth of field blur (cutscenes, executions). Small GPU cost.",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     // "Sets depth of field bokeh quality (samples multiplier)": 0 in-game quality, 1 high quality.
     .cvars = {{.name = "r_DepthOfFieldBokehQuality", .is_float = false, .absolute = true, .values = {0.f, 1.f}, .from_choice = 1}}},
    {.label = "Indirect light",
     .key = "IndirectLight",
     .tooltip = "Screen-space indirect illumination: light bounces between surfaces on screen. Off in the game;\n"
                "may not work. Off while the Light Bounce is on (it replaces it).",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     .replaced_by = &own_light_bounce,
     // "Screen space indirect illumination: 0 turns it off, otherwise it scales the contribution of SSII."
     .cvars = {{.name = "r_SSII", .is_float = false, .absolute = true, .values = {0.f, 1.f}, .from_choice = 1}}},
    {.label = "Grass tessellation",
     .key = "GrassTessellation",
     .tooltip = "Tessellation on grass and small plants. May need a level load; may not work or crash.",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1,
     // "Enable or disable support for tesselation on mergedmeshes".
     .cvars = {{.name = "e_MergedMeshesTesselationSupport", .is_float = false, .absolute = true, .values = {0.f, 1.f},
                .from_choice = 1}}},
    {.label = "Enemies skip their taunt",
     .key = "SkipTaunts",
     .tooltip = "Enemies attack without taunting first: more aggressive (they still attack one after another).",
     .choices = "In-game setting (off)\0" "On\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     // "Use to indicate if we need to taunt before attacks": read before each attack (+0x146a571: not 0, no taunt).
     // VF_CHEAT: written at its static.
     .cvars = {{.name = "agent_skipTauntBeforeAttack", .is_float = false, .absolute = true, .values = {0.f, 1.f},
                .static_int = true, .from_choice = 1}}},
    // No cvars: particle_counts follows these (SetParticleMemory, PARTICLE_OPTIONS).
    {.label = "Particle memory",
     .key = "ParticleMemory",
     .tooltip = "Room for live particles: the game holds about 49,000; when full, new ones do not appear. 16x: 16\n"
                "times as many (192 MB, kept until the game restarts). Needed for the particle sliders below; Off\n"
                "sets them back to the in-game setting.",
     .choices = "Off (the game's)\0" "16x\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {1.f, 16.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1},
    {.label = "Fire particles",
     .key = "FireParticles",
     .tooltip = "More flames (fire arrows, torches, braziers). A torch's smoke follows Smoke and dust, its embers\n"
                "Sparks. No extra light. CPU and GPU cost.",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "3x\0" "4x (the maximum)\0",
     .choice_count = 5,
     .preset_choices = {0, 0, 0, 0},
     .values = {1.f, 1.5f, 2.f, 3.f, 4.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 2},
    {.label = "Spark particles",
     .key = "SparkParticles",
     .tooltip = "More sparks and embers.",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "3x\0" "4x\0" "6x\0" "8x\0",
     .choice_count = 7,
     .preset_choices = {0, 0, 0, 0},
     .values = {1.f, 1.5f, 2.f, 3.f, 4.f, 6.f, 8.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 6},
    {.label = "Smoke and dust particles",
     .key = "SmokeParticles",
     .tooltip = "More smoke, steam, fog, mist, dust and ash.",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "3x\0" "4x (the maximum)\0",
     .choice_count = 5,
     .preset_choices = {0, 0, 0, 0},
     .values = {1.f, 1.5f, 2.f, 3.f, 4.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1},
    {.label = "Blood particles",
     .key = "BloodParticles",
     .tooltip = "More blood (hits, executions).",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "3x\0" "4x\0" "6x\0" "8x\0",
     .choice_count = 7,
     .preset_choices = {0, 0, 0, 0},
     .values = {1.f, 1.5f, 2.f, 3.f, 4.f, 6.f, 8.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 3},
    {.label = "Other particles",
     .key = "OtherParticles",
     .tooltip = "More particles in every other effect (water splashes, impacts, debris, arrow trails).",
     .choices = "In-game setting\0" "1.5x\0" "2x\0" "3x\0" "4x (the maximum)\0",
     .choice_count = 5,
     .preset_choices = {0, 0, 0, 0},
     .values = {1.f, 1.5f, 2.f, 3.f, 4.f},
     .absolute = true,
     .experimental = true,
     .atn_choice = 1},
    // "Enables (1) or disables (0) rendering of particles in half resolution" (0 at Very High, flags 0x30080: the console
    // takes it); r_ParticlesHalfResForce (every effect) is one of the refused 0x800000 cvars.
    {.label = "Half-resolution particles",
     .key = "ParticlesHalfRes",
     .tooltip = "The effects the game made for it (smoke, dust, fog) drawn at half resolution: faster where they fill the\n"
                "screen, softer. Not proven in game; may change nothing.",
     .choices = "In-game setting (full resolution)\0" "Half\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .experimental = true,
     .cvars = {{.name = "r_ParticlesHalfRes", .is_float = false, .absolute = true, .values = {0.f, 1.f}, .from_choice = 1}}},
    // No cvars: particle_counts.hpp sets the limit (SetLightLimit), OnLightingDispatch swaps the lighting shader.
    {.label = "Light limit",
     .key = "LightLimit",
     .tooltip = "The game lights at most 255 lights per frame (level lights, torches, fires, the sun last). Busy scenes\n"
                "go over it and the extra lights go out, others each frame: they blink. A higher limit keeps them lit;\n"
                "each 8x8 pixel block still takes at most 255. GPU cost grows only with the lights in view; video\n"
                "memory about 1.4 MB more at 4096.",
     .choices = "In-game setting (255)\0" "350\0" "512 (default)\0" "1024\0" "4096 (the maximum)\0",
     .choice_count = 5,
     .preset_choices = {0, 0, 0, 0},
     .values = {255.f, 350.f, 512.f, 1024.f, 4096.f},
     .absolute = true,
     .experimental = true,
     .highlighted = true,
     .default_choice = 2,
     .atn_choice = 2},
    // CryEngine's HDR sound: the loudest sound playing sets the mix, quieter ones (voices too) are lowered within
    // s_HDRRange (0.3) below it and come back at s_HDRFalloff: heard as compression (ATN: the German dub).
    {.label = "Dynamic sound mixing",
     .key = "HdrSound",
     .tooltip = "The game turns quieter sounds (voices too) down while loud ones play, like a compressor.\n"
                "Off: every sound at its own volume.",
     .choices = "In-game setting (on)\0" "Off\0",
     .choice_count = 2,
     .preset_choices = {0, 0, 0, 0},
     .values = {0.f, 1.f},
     .absolute = true,
     .audio = true,
     .cvars = {{.name = "s_HDR", .is_float = false, .absolute = true, .values = {1.f, 0.f}, .from_choice = 1}}},
    // Last: character_animation's code patch follows its choice (quality_options.back()).
    {.label = "Character animation",
     .key = "CharacterAnimation",
     .tooltip = "Full: every joint animated at any distance (further away the game simplifies soldiers, so their\n"
                "armour does not sit on the arm), skeletons always updated, cloth on 100 characters instead of 10 and\n"
                "faces animated at any distance at up to 240 fps. CPU work.",
     .choices = "In-game setting\0" "Full at any distance (the maximum)\0",
     .choice_count = 2,
     .preset_choices = {1, 1, 1, 1},
     .values = {0.f, 1.f},
     .absolute = true,
     .cvars = {// "Always update all skeletons, even if not visible."
               {.name = "ca_ForceUpdateSkeletons", .is_float = false, .absolute = true, .values = {0.f, 1.f},
                .animation_offset = 0xb8, .from_choice = 1},
               // "Use Joint Masking to speed up motion decoding."
               {.name = "ca_UseJointMasking", .is_float = false, .absolute = true, .values = {1.f, 0.f},
                .animation_offset = 0x144, .from_choice = 1},
               // "max characters with cloth on screen" (10).
               {.name = "ca_ClothMaxChars", .is_float = false, .absolute = true, .values = {10.f, 100.f},
                .animation_offset = 0x1cc, .from_choice = 1},
               // "Maximum distance at which facial animations are updated" (30).
               {.name = "ca_FacialAnimationRadius", .is_float = true, .absolute = true, .values = {30.f, 1000.f},
                .animation_offset = 0x194, .from_choice = 1},
               // "Update facial system at a maximum framerate of n. This framerate falls off linearly to zero with
               // the distance." (20)
               {.name = "ca_FacialAnimationFramerate", .is_float = false, .absolute = true, .values = {20.f, 240.f},
                .animation_offset = 0x128, .from_choice = 1}}},
}};

// Voice and text language apart: the game sets g_language / g_languageAudio from the platform's language only while
// they are empty (+0xee69fa / +0xee6aa5), and their change callbacks reopen the language packs at run time
// (Localization/<language>.pak for voices +0xede6a0, <language>_xml.pak for texts +0xede5e0). Set (const char*) is
// ICVar +0x48 (the same start code). The first item keeps the game's; the game's value comes back when picked again.
constexpr std::array<const char*, 7> LANGUAGE_NAMES = {"", "english", "german", "french", "italian", "spanish", "russian"};
constexpr const char* LANGUAGE_LABELS[] = {"In-game setting", "English", "German", "French", "Italian", "Spanish", "Russian"};
struct LanguageChoice {
  const char* cvar;
  const char* key;    // ReShade.ini, section "Ryse Game Settings"
  const char* label;
  const char* tooltip;
  int choice = 0;     // Present thread (the overlay runs in it)
  bool applied = true;  // the cvar matches `choice` (or the game's value is back)
  std::string game_value;  // before the first change
};
std::array<LanguageChoice, 2> language_choices = {{
    {.cvar = "g_languageAudio",
     .key = "VoiceLanguage",
     .label = "Voice language",
     .tooltip = "The spoken language, apart from the texts. Applies from the next scene or loading."},
    {.cvar = "g_language",
     .key = "TextLanguage",
     .label = "Text language",
     .tooltip = "Subtitles and menus, apart from the voices. Applies from the next scene or loading."},
}};

// The Particle memory option's item (0: off, the particle options at the in-game setting).
int ParticleMemoryChoice() {
  for (const auto& option : quality_options) {
    if (std::string_view(option.key) == "ParticleMemory") return option.choice;
  }
  return 0;
}

// The particle options' keys and the kinds they set (particle_counts.hpp).
struct ParticleOption {
  std::string_view key;
  rysesonofrome::particle_counts::Kind kind;
};
constexpr std::array<ParticleOption, rysesonofrome::particle_counts::KIND_COUNT> PARTICLE_OPTIONS = {{
    {.key = "FireParticles", .kind = rysesonofrome::particle_counts::FIRE},
    {.key = "SparkParticles", .kind = rysesonofrome::particle_counts::SPARKS},
    {.key = "SmokeParticles", .kind = rysesonofrome::particle_counts::SMOKE},
    {.key = "BloodParticles", .kind = rysesonofrome::particle_counts::BLOOD},
    {.key = "OtherParticles", .kind = rysesonofrome::particle_counts::OTHER},
}};

// Character animation (the last quality option). The ca_ cvars the console refuses live in the CryAnimation console
// object, found from ca_ForceUpdateSkeletons' reader (FORCE_SKELETON_UPDATE: cmp [rip + field], 0 / or
// [character + 0xb28], 2). Further away the game animates only the joints in the model's chrparams <Lod><JointList>
// for the character's animation LOD (sampling state +0x34; soldiers 2-19 beyond a few metres): the controller lookup
// of every sampling command (+0x934a70) gives controllers only to the listed joints, the others keep their default
// pose. No list keeps the soldiers' L/R_UpArmTwist1 (54, 97) with their LGNR_*_lorica_shoulder01-04_HLP armour plates,
// the forearm / thigh twists, slave_02 (ATN's v69 log, debugForClaude27). LOD_LIST_TEST's je ("LOD above 0: take its
// list", +0x934ba0) becomes a jmp to "no list": every joint is animated at any distance (ATN: the armour sits).
constexpr std::string_view FORCE_SKELETON_UPDATE = "83 3D ?? ?? ?? ?? 00 74 07 80 8B 28 0B 00 00 02";
constexpr size_t FORCE_SKELETON_UPDATE_FIELD = 0xb8;  // ca_ForceUpdateSkeletons in the CryAnimation console object
// mov ecx, [rdi + 0x34] (the LOD); ... test ecx, ecx; je (no list): 74 at +26.
constexpr std::string_view LOD_LIST_TEST =
    "8B 4F 34 48 89 6C 24 70 4C 89 64 24 78 4C 89 B4 24 80 00 00 00 44 8B F6 85 C9 74 ??";
constexpr size_t LOD_LIST_JUMP = 26;
struct CharacterAnimation {
  bool searched = false;
  uint8_t* animation_cvars = nullptr;  // the CryAnimation console object
  rysesonofrome::engine_memory::CodePatch lod_lists;
  std::string details;  // where they were found, or why not
} character_animation;  // Present thread
std::array<float, 2> traced_pixel = {50.f, 50.f};  // overlay: % of the screen's width and height (pixel_trace.hpp)

// An option's `choice`th item.
const char* ChoiceName(const QualityOption& option, int choice) {
  const char* name = option.choices;
  for (int index = 0; index < choice; ++index) name += std::strlen(name) + 1;
  return name;
}

// Texture LOD bias below 100% (DLSS section; twattila/texture_lod_bias.hpp, as the Total War games' and Shogun 2's): the
// game picks texture levels for the size it renders at. Its anisotropic samplers (its material textures; post passes
// filter linear or point, shadow maps compare) are bound as clones with MipLODBias + log2(render / display width), minus
// 1 (Sharper) or 2 (Sharpest), in the main view only: the shadow maps keep the game's levels (their alpha-tested leaves
// would cut sharper holes, Shogun 2 v7-v9). The render size: the AA mode's Rendering Resolution or, with AA mode Off,
// the game's own below the display (Native Upscaling, fullscreen).
// Texture LOD Bias on All Textures (the page's AntiAliasingTextureLodBiasTrilinear row, on by default as Attila's): the
// game's wrapping trilinear samplers biased too. 1: on.
float lod_bias_all_textures = 1.f;
int texture_lod_bias_choice = 2;  // Present thread (the overlay runs in it): 0 off, 1 matched, 2 sharper, 3 sharpest
// While biased: the main view's size (width << 32 | height; 0: no bias) and whether the immediate context's viewport is
// the main view's now (OnBindViewports).
std::atomic<uint64_t> main_view_size = 0;
std::atomic_bool main_view_bound = false;
// While DLSS / DLAA runs (AA mode not Off), renderer statics written directly (FindStaticCvar; the game's values come
// back with Off and at unload). r_TexNoAnisoAlphaTest 0: anisotropic filtering also on alpha-tested textures (foliage,
// fences, cloth; read while drawing, +0x18338EB; its ICVar refuses sets, flags 0x800100). r_DeferredShadingFilterGBuffer
// 0: no smoothing of normals and gloss against sparkling highlights (DLSS / DLAA calm them; fine surface detail stays;
// ATN: armour still shimmers a little with DLAA, the same without the HDR addon: the game's specular aliasing; the
// filter's smoothing was an option in v56, removed: off gives much better highlights; v108: the game's on request,
// gbuffer_filter). r_MotionBlurMaxViewDist without a limit: the game gives an object its own motion only nearer than this
// (32 m; read at +0x1819A33 and +0x181D4B4 alone, both to set the object's motion flags), so the upscalers, Ray
// Reconstruction and frame generation took everything farther as still. NVIDIA: "Motion vectors for all scenes, materials
// and objects are accurate" (DLSS Programming Guide 3.6). The game's own motion blur keeps its limit: mb00 takes the
// camera's motion past motion_blur_range, as the game does. Frame generation needs an AA mode, so it is covered.
// r_MotionBlurThreshold 0 (the game's: 0.0001): an object whose matrix changed by no more than this in a frame gets no motion
// of its own, 6 mm/s at 60 frames a second, 24 at 240. A helmet's plume on a breathing soldier then changed between its own
// motion and that of what is behind it from frame to frame (hair_motion.hpp). At 0 all that moves has its own (the same rule
// of NVIDIA's); what stands still keeps the camera's exact motion. Neither is an option of the game's menu.
std::atomic<float> motion_blur_range = 0.f;  // the game's limit in metres while it is raised, else 0 (addon.cpp, mb00)
std::atomic_bool gbuffer_filter = false;  // the game's G-buffer filter kept with DLSS / DLAA (ReShade.ini)
struct RendererPin {
  const char* name;
  int value;  // while DLSS / DLAA runs (`game_float`: a float's bits)
  const std::atomic_bool* keep_game = nullptr;  // while it holds true, the game's value stays
  std::atomic<float>* game_float = nullptr;     // a float cvar: its game's value while pinned, else 0
  bool searched = false;
  int* address = nullptr;
  std::string details;  // where, or why not; for the log
  bool set = false;
  int game_value = 0;
};
std::atomic<float> motion_blur_threshold = 0.f;  // the game's while ours is set, else 0 (its pin's `game_float`)
std::array<RendererPin, 4> renderer_pins = {{
    {.name = "r_TexNoAnisoAlphaTest", .value = 0},
    {.name = "r_DeferredShadingFilterGBuffer", .value = 0, .keep_game = &gbuffer_filter},
    {.name = "r_MotionBlurMaxViewDist", .value = std::bit_cast<int>(100000.f), .game_float = &motion_blur_range},
    {.name = "r_MotionBlurThreshold", .value = std::bit_cast<int>(0.f), .game_float = &motion_blur_threshold},
}};  // Present thread
// The motion draws of the game's blended hair at every Motion Blur setting (hair_motion_code.hpp), while an AA mode is on.
rysesonofrome::hair_motion::GameCode hair_motion_code;  // Present thread
std::atomic<int*> motion_blur_setting = nullptr;  // the player's r_MotionBlur (GameCode::motion_blur); null: not found
bool attached = false;

// The game's projection jitter (r_PostAAMode): whether it was found, pattern length (frames until the first offset
// repeats; NVIDIA wants at least 8 * (output / input)^2), first frames logged. The pattern and the uploads are
// measured only while Advanced shows them.
struct Diagnostics {
  std::atomic_bool jitter_found = false;
  std::array<float, 2> first_jitter = {};
  uint32_t jitter_frames = 0;
  std::atomic<uint32_t> jitter_phases = 0;
  uint32_t logged = 0;
  // At the last TAA: camera uploads this frame, the main camera's jittered ones, and whether one of those
  // was used (the bound upload was unjittered).
  std::atomic<uint32_t> camera_uploads = 0;
  std::atomic<uint32_t> jittered_uploads = 0;
  std::atomic_bool from_upload = false;
  // Any TAA measured (also while the AA mode is Off); jitter on at the last one (logged when it changes).
  std::atomic_bool measured = false;
  bool jittering = false;
  std::atomic<uint64_t> restarts = 0;
  std::atomic<uint64_t> skipped_frames = 0;
} diagnostics;

// A camera in VS PER_FRAME (c0-c3 g_VS_ViewProjMatr, column vectors: clip = M * p; c6 g_VS_WorldViewPos):
// the projection adds jitter x row 3 to rows 0 and 1, and row 3 (view forward) is orthogonal to the
// right / up axes.
std::optional<Camera> ReadCamera(std::span<const std::byte> bytes) {
  std::array<std::array<float, 4>, 7> rows;
  if (bytes.size() < sizeof(rows)) return std::nullopt;
  std::memcpy(rows.data(), bytes.data(), sizeof(rows));
  const auto dot3 = [](const std::array<float, 4>& a, const std::array<float, 4>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  };
  const float forward_length2 = dot3(rows[3], rows[3]);
  if (!(forward_length2 > 0.f) || !std::isfinite(forward_length2)) return std::nullopt;
  const Camera camera = {
      .jitter_ndc = {dot3(rows[0], rows[3]) / forward_length2, dot3(rows[1], rows[3]) / forward_length2},
      .position = {rows[6][0], rows[6][1], rows[6][2]},
      .view_projection = {rows[0], rows[1], rows[2], rows[3]},
  };
  // Jitter is a fraction of a pixel: anything larger is other data or an off-center projection.
  if (!(std::abs(camera.jitter_ndc[0]) < 0.009999658f && std::abs(camera.jitter_ndc[1]) < .01f)
      || !std::isfinite(camera.position[0]) || !std::isfinite(camera.position[1]) || !std::isfinite(camera.position[2])) {
    return std::nullopt;
  }
  return camera;
}

// Every camera the game uploads into PER_FRAME-sized buffers during a frame (shadow, reflection and post
// passes too): the upload bound at the TAA can be a later, unjittered one of the main camera.
struct CameraUploads {
  std::mutex mutex;
  uint64_t frame = UINT64_MAX;
  std::array<Camera, 16> latest;  // ring
  uint32_t count = 0;             // this frame
} camera_uploads;
std::atomic<uint64_t> present_frame = 0;
// r_PostAAMode as last seen or written on Present, for the render thread's log; -1: not found.
std::atomic<int> postaamode = -1;

void OnCameraUpload(std::span<const std::byte> bytes) {
  const auto camera = ReadCamera(bytes);
  if (!camera) return;
  const uint64_t frame = present_frame.load(std::memory_order_relaxed);
  const std::lock_guard lock(camera_uploads.mutex);
  if (camera_uploads.frame != frame) {
    camera_uploads.frame = frame;
    camera_uploads.count = 0;
  }
  camera_uploads.latest[camera_uploads.count % camera_uploads.latest.size()] = *camera;
  ++camera_uploads.count;
}

std::string DescribeTexture(ID3D11Resource* resource) {
  if (resource == nullptr) return "-";
  D3D11_TEXTURE2D_DESC desc = {};
  if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) {
    texture->GetDesc(&desc);
  }
  return std::format("{} {}x{} f{}", static_cast<const void*>(resource), desc.Width, desc.Height, static_cast<int>(desc.Format));
}

// A draw of the traced frame (see trace_requested).
void TraceDraw(reshade::api::command_list* cmd_list, std::string_view kind, uint32_t count) {
  const uint64_t frame = present_frame.load(std::memory_order_relaxed);
  if (frame != trace_frame.load(std::memory_order_relaxed)) return;
  const bool after_taa = taa_frame.load(std::memory_order_relaxed) == frame;
  if ((!after_taa && count > 6) || trace_lines.fetch_add(1) >= 2000) return;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (context == nullptr) return;
  ComPtr<ID3D11RenderTargetView> target;
  context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  ComPtr<ID3D11Resource> target_resource;
  if (target) {
    target->GetResource(target_resource.GetAddressOf());
  }
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  context->RSGetViewports(&viewport_count, &viewport);
  std::array<ID3D11ShaderResourceView*, 8> views = {};
  context->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::string inputs;
  for (uint32_t slot = 0; slot < views.size(); ++slot) {
    if (views[slot] == nullptr) continue;
    ComPtr<ID3D11Resource> resource;
    views[slot]->GetResource(resource.GetAddressOf());
    views[slot]->Release();
    inputs += std::format(" t{} {}", slot, DescribeTexture(resource.Get()));
  }
  renodx::utils::log::i(std::format(
      "[Ryse DLSS trace] {} {} {} ps {:08X} vs {:08X} rt {} vp {}x{} at {},{}{}", (after_taa ? "after TAA" : "before TAA"),
      kind, count, renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::pixel_shader),
      renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::vertex_shader),
      DescribeTexture(target_resource.Get()), viewport.Width, viewport.Height, viewport.TopLeftX, viewport.TopLeftY, inputs));
}

// Debug (Advanced button): the game's shadow maps for SHADOW_TRACE_FRAMES frames, in ryse_shadow_trace.txt next to the
// exe. Per frame, every depth target drawn without a color target (the sun's cascades, the lights' pool, per-object
// shadows) with each viewport drawn into it (a shadow map or a cube face) and its draws. Maps that come and go from
// frame to frame while the camera stands still are the flicker. The header lists each graphics cvar: the game's
// value, the addon's and what the game kept.
constexpr uint32_t SHADOW_TRACE_FRAMES = 300;
struct ShadowTarget {
  std::string description;
  uint32_t width = 0;
  uint32_t height = 0;
  std::map<std::array<int, 4>, uint32_t> draws_per_viewport;  // x, y, width, height
};
struct ShadowTrace {
  std::mutex mutex;
  std::ofstream file;
  uint64_t frame = 0;
  std::map<std::pair<uintptr_t, uint32_t>, ShadowTarget> targets;  // this frame; resource and array slice
} shadow_trace;
std::atomic<uint32_t> shadow_trace_frames = 0;  // frames left; 0: off
std::string shadow_trace_result;                // overlay only

// Debug (Advanced button): each option's choices in turn, the player standing still (not the graphics preset and the
// texture pool: those reload). Per choice, after MEASURE_SETTLE_FRAMES frames, the averages over MEASURE_FRAMES frames
// of the draws and indices into color targets (the scene) and into depth-only targets (shadow maps), and of the frame
// time, in ryse_options_measure.txt next to the exe. Where they stop changing, a higher choice draws nothing more
// (tessellation and shadow resolution show in the frame time only).
constexpr uint32_t MEASURE_SETTLE_FRAMES = 60;
constexpr uint32_t MEASURE_FRAMES = 60;
struct DrawCounts {
  std::atomic<uint64_t> scene_draws = 0;
  std::atomic<uint64_t> scene_indices = 0;
  std::atomic<uint64_t> shadow_draws = 0;
  std::atomic<uint64_t> shadow_indices = 0;
} draw_counts;  // added on the render thread, taken at Present
std::atomic_bool counting_draws = false;
struct OptionsMeasure {
  bool active = false;
  size_t option = 0;
  int choice = 0;
  uint32_t frame = 0;  // since the choice was applied
  std::array<int, std::tuple_size_v<decltype(quality_options)>> saved_choices = {};
  std::array<double, 5> sums = {};  // scene draws, scene indices, shadow draws, shadow indices, frame ms
  std::chrono::steady_clock::time_point last_present;
  std::ofstream file;
  std::string result;  // overlay
} options_measure;     // Present thread (the overlay runs in it)

void CountDraw(reshade::api::command_list* cmd_list, uint32_t count) {
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (context == nullptr) return;
  ComPtr<ID3D11RenderTargetView> color;
  ComPtr<ID3D11DepthStencilView> depth;
  context->OMGetRenderTargets(1, color.GetAddressOf(), depth.GetAddressOf());
  if (!color && depth) {
    draw_counts.shadow_draws.fetch_add(1, std::memory_order_relaxed);
    draw_counts.shadow_indices.fetch_add(count, std::memory_order_relaxed);
  } else {
    draw_counts.scene_draws.fetch_add(1, std::memory_order_relaxed);
    draw_counts.scene_indices.fetch_add(count, std::memory_order_relaxed);
  }
}

void TraceShadowDraw(reshade::api::command_list* cmd_list) {
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (context == nullptr) return;
  ComPtr<ID3D11RenderTargetView> color;
  ComPtr<ID3D11DepthStencilView> depth;
  context->OMGetRenderTargets(1, color.GetAddressOf(), depth.GetAddressOf());
  if (color || !depth) return;
  ComPtr<ID3D11Resource> resource;
  depth->GetResource(resource.GetAddressOf());
  D3D11_DEPTH_STENCIL_VIEW_DESC view = {};
  depth->GetDesc(&view);
  const uint32_t slice = (view.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DARRAY ? view.Texture2DArray.FirstArraySlice : 0u);
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  context->RSGetViewports(&viewport_count, &viewport);
  const std::lock_guard lock(shadow_trace.mutex);
  auto& target = shadow_trace.targets[{reinterpret_cast<uintptr_t>(resource.Get()), slice}];
  if (target.description.empty()) {
    D3D11_TEXTURE2D_DESC desc = {};
    if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(resource.As(&texture))) {
      texture->GetDesc(&desc);
    }
    target.description = std::format("{} slice {} of {}", DescribeTexture(resource.Get()), slice, desc.ArraySize);
    target.width = desc.Width;
    target.height = desc.Height;
  }
  ++target.draws_per_viewport[{static_cast<int>(viewport.TopLeftX), static_cast<int>(viewport.TopLeftY),
                               static_cast<int>(viewport.Width), static_cast<int>(viewport.Height)}];
}

// OnDraw / OnDrawIndexed / OnTraceCopy / OnTraceCopyRegion are registered only while the frame trace, the shadow trace
// or the options measurement runs (OnPresent): otherwise every draw and copy of the game went through them.
bool debug_events = false;  // Present thread

bool OnDraw(reshade::api::command_list* cmd_list, uint32_t vertex_count, uint32_t, uint32_t, uint32_t) {
  TraceDraw(cmd_list, "draw", vertex_count);
  if (shadow_trace_frames.load(std::memory_order_relaxed) != 0) TraceShadowDraw(cmd_list);
  if (counting_draws.load(std::memory_order_relaxed)) CountDraw(cmd_list, vertex_count);
  return false;
}

bool OnDrawIndexed(reshade::api::command_list* cmd_list, uint32_t index_count, uint32_t, uint32_t, int32_t, uint32_t) {
  TraceDraw(cmd_list, "indexed", index_count);
  if (shadow_trace_frames.load(std::memory_order_relaxed) != 0) TraceShadowDraw(cmd_list);
  if (counting_draws.load(std::memory_order_relaxed)) CountDraw(cmd_list, index_count);
  return false;
}

// Texture LOD bias (twattila::texture_lod_bias, after this): whether the viewport the immediate context binds now is the
// main view's (the whole render size at 0, 0; the shadow maps, the light pool's tiles, the probes and the reduced passes
// draw at other sizes).
void OnBindViewports(reshade::api::command_list* cmd_list, uint32_t first, uint32_t count, const reshade::api::viewport* viewports) {
  const uint64_t size = main_view_size.load(std::memory_order_relaxed);
  if (size == 0u || first != 0u || count == 0u || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11
      || reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native())->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    return;
  }
  const auto& viewport = viewports[0];
  main_view_bound.store(viewport.x == 0.f && viewport.y == 0.f && viewport.width == static_cast<float>(size >> 32)
                            && viewport.height == static_cast<float>(size & 0xFFFFFFFFu),
                        std::memory_order_relaxed);
}

// A copy of the traced frame.
void TraceCopy(std::string_view kind, reshade::api::resource source, reshade::api::resource dest) {
  if (present_frame.load(std::memory_order_relaxed) != trace_frame.load(std::memory_order_relaxed)) return;
  renodx::utils::log::i("[Ryse DLSS trace] ", kind, " ", DescribeTexture(reinterpret_cast<ID3D11Resource*>(source.handle)), " -> ",
                        DescribeTexture(reinterpret_cast<ID3D11Resource*>(dest.handle)));
}

bool OnTraceCopy(reshade::api::command_list*, reshade::api::resource source, reshade::api::resource dest) {
  TraceCopy("copy", source, dest);
  return false;
}

bool OnTraceCopyRegion(reshade::api::command_list*, reshade::api::resource source, uint32_t, const reshade::api::subresource_box*,
                       reshade::api::resource dest, uint32_t, const reshade::api::subresource_box*, reshade::api::filter_mode) {
  TraceCopy("copy region", source, dest);
  return false;
}

// r_PostAAMode in the game's memory (engine_memory.hpp); Present thread only.
struct JitterControl {
  bool searched = false;
  int* value = nullptr;
  std::string details;
  bool controlling = false;
  int game_value = 0;
  int last_seen = -1;
  uint32_t logged_changes = 0;
  uint64_t rewrites = 0;  // the game set its own again while controlled
  bool setup_searched = false;
  rysesonofrome::engine_memory::CodePatch jitter_setup;  // the jump to the stub
  uint8_t* stub = nullptr;
  uint32_t phase = 0;
  rysesonofrome::engine_memory::CodePatch pause_flag_check;
} jitter_control;

// The Rendering Resolution while DLSS sets it (Present thread); the game's own comes back with DLSS off.
struct RenderResolution {
  bool searched = false;
  void* width = nullptr;  // the game's ICVar* (RENDER_SCENE)
  void* height = nullptr;
  void* native_res = nullptr;
  void* fullscreen = nullptr;
  void* fullscreen_window = nullptr;
  bool controlling = false;
  std::array<int, 2> game_size = {};  // the game's own (its menu)
  std::array<int, 2> target = {};     // set by the addon, as the game took it
  std::array<int, 2> pending = {};    // the mode's, set once unchanged for SETTLE_PRESENTS
  std::array<int, 2> last_seen = {};  // the cvars at the last present (a change not the addon's is the game's)
  uint32_t pending_presents = 0;
  uint32_t writes = 0;  // the game's own sets in the current window
  uint32_t window = 0;  // presents in the current window
  bool native_off = false;  // the mode's is below the display size, but Native Upscaling is off
  bool windowed = false;    // the game's windowed mode: no native upscale, the window is the Rendering Resolution
  std::string problem;      // stopped (not found, or the game keeps setting its own)
} resolution;

// The game's ICVar (int).
int GetCvar(void* cvar) {
  return (*reinterpret_cast<int (***)(void*)>(cvar))[CVAR_GET_INT / sizeof(void*)](cvar);
}

void SetCvar(void* cvar, int value) {
  (*reinterpret_cast<void (***)(void*, int)>(cvar))[CVAR_SET_INT / sizeof(void*)](cvar, value);
}

// The game's IConsole*, or null (not found, or not created yet). Searched once: call from a present (the exe's code
// is readable once the game runs).
void* FindGameConsole() {
  auto& found = game_console;
  if (!found.searched) {
    found.searched = true;
    // rip-relative operand: the displacement at `at`, relative to the instruction's end 4 bytes later.
    const auto rip_target = [](const uint8_t* at) {
      int32_t displacement;
      std::memcpy(&displacement, at, sizeof(displacement));
      return at + 4 + displacement;
    };
    if (const uint8_t* site = rysesonofrome::engine_memory::FindPattern(CONSOLE_REGISTRATION, &found.details); site != nullptr) {
      found.console = reinterpret_cast<void* const*>(rip_target(site + 3));
      found.restricted = reinterpret_cast<const int*>(rip_target(site + 18));
    }
    renodx::utils::log::i("[Ryse DLSS] The game's console: ", found.details);
  }
  return (found.console != nullptr ? *found.console : nullptr);
}

// The 3D engine's cvars object (VEGETATION_SCREEN_RES's code loads it), or null (not found, or not created yet).
// Searched once: call from a present (the exe's code is only readable once the game runs).
uint8_t* EngineCvars() {
  auto& pin = screen_res_pin;
  if (!pin.searched) {
    pin.searched = true;
    if (const uint8_t* site = rysesonofrome::engine_memory::FindPattern(VEGETATION_SCREEN_RES, &pin.details); site != nullptr) {
      int32_t displacement;
      std::memcpy(&displacement, site + 3, sizeof(displacement));
      pin.cvars = reinterpret_cast<uint8_t* const*>(site + 7 + displacement);
    }
    renodx::utils::log::i("[Ryse DLSS] The 3D engine's cvars (e_ForceDetailLevelForScreenRes code): ", pin.details);
  }
  return (pin.cvars != nullptr ? *pin.cvars : nullptr);
}

// The CryAnimation console object and the animation LOD list jump (character_animation), or null (not found).
// Searched once: call from a present (the exe's code is only readable once the game runs).
uint8_t* AnimationCvars() {
  auto& animation = character_animation;
  if (!animation.searched) {
    animation.searched = true;
    std::string skeleton_update_at;
    if (const uint8_t* site = rysesonofrome::engine_memory::FindPattern(FORCE_SKELETON_UPDATE, &skeleton_update_at); site != nullptr) {
      int32_t displacement;
      std::memcpy(&displacement, site + 2, sizeof(displacement));
      animation.animation_cvars = const_cast<uint8_t*>(site) + 7 + displacement - FORCE_SKELETON_UPDATE_FIELD;
    }
    std::string list_test_at;
    if (uint8_t* test = rysesonofrome::engine_memory::FindPattern(LOD_LIST_TEST, &list_test_at); test != nullptr) {
      uint8_t* jump = test + LOD_LIST_JUMP;
      animation.lod_lists = {
          .address = jump,
          .original = {jump[0]},
          .replacement = {0xEB},  // je -> jmp: one byte, written at once
          .details = list_test_at,
      };
    }
    animation.details = std::format("CryAnimation console object (ca_ForceUpdateSkeletons code) {}, animation LOD list jump {}",
                                    skeleton_update_at, list_test_at);
    renodx::utils::log::i("[Ryse DLSS] ", animation.details);
  }
  return animation.animation_cvars;
}

// IConsole::GetCVar: the ICVar*, or null (no such cvar).
void* GetGameCvar(void* console, const char* name) {
  return (*reinterpret_cast<void* (***)(void*, const char*)>(console))[CONSOLE_GET_CVAR / sizeof(void*)](console, name);
}

// Render / display scale of the selected mode.
float ModeScale(AAMode mode) {
  return (mode == AAMode::DLSS_CUSTOM ? std::clamp(custom_scale.load(), MIN_CUSTOM_SCALE, 100.f) / 100.f
                                      : AA_MODES[static_cast<size_t>(mode)].scale);
}

// `texture` as a render target of the given size and formats (texture, target view), created again when they differ.
bool EnsureTexture(ID3D11Device* device, DXGI_FORMAT format, uint32_t width, uint32_t height, DXGI_FORMAT view_format,
                   Texture* texture) {
  if (texture->resource && texture->rtv) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->resource->GetDesc(&desc);
    D3D11_RENDER_TARGET_VIEW_DESC view = {};
    texture->rtv->GetDesc(&view);
    if (desc.Format == format && desc.Width == width && desc.Height == height && view.Format == view_format) return true;
  }
  *texture = {};
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
  };
  const D3D11_RENDER_TARGET_VIEW_DESC view = {.Format = view_format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture->resource.GetAddressOf()))
         && SUCCEEDED(device->CreateRenderTargetView(texture->resource.Get(), &view, texture->rtv.GetAddressOf()));
}

// `texture`'s shader view in `format`, created again when it differs.
bool EnsureView(ID3D11Device* device, DXGI_FORMAT format, Texture* texture) {
  if (texture->srv) {
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
    texture->srv->GetDesc(&view);
    if (view.Format == format) return true;
  }
  texture->srv.Reset();
  const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
      .Format = format,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MipLevels = 1},
  };
  return SUCCEEDED(device->CreateShaderResourceView(texture->resource.Get(), &view, texture->srv.GetAddressOf()));
}

// Debug: an 8-bit copy of `resource` seen as `format` (values x scale + bias, saturated, ^gamma), saved at Present.
// Render thread, under runtime_mutex, in the frame capture_frame.
void CaptureTexture(ID3D11DeviceContext1* context, ID3D11Resource* resource, DXGI_FORMAT format, std::string_view name,
                    float scale, float bias, float gamma) {
  ComPtr<ID3D11Texture2D> texture;
  if (resource == nullptr || !runtime.capture_shader || FAILED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
      .Format = format,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MipLevels = 1},
  };
  ComPtr<ID3D11ShaderResourceView> view;
  Capture capture = {.name = std::format("{}_{}", captures.size() + 1, name)};
  if (FAILED(runtime.device->CreateShaderResourceView(resource, &view_desc, view.GetAddressOf()))
      || !CreateTexture(runtime.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, desc.Width, desc.Height,
                        &capture.texture)) {
    return;
  }
  // An sRGB view decodes: linear.
  const bool srgb = format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  const std::array<float, sizeof(PassConstants) / sizeof(float)> values = {scale, bias, (srgb ? 1.f / 2.2f : gamma)};  // the buffer's size
  context->UpdateSubresource(runtime.capture_constants.Get(), 0, nullptr, values.data(), 0, 0);
  const talesofarise::dlss::ContextStateScope scope(context, runtime.private_state.Get());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(desc.Width), .Height = static_cast<float>(desc.Height), .MaxDepth = 1.f};
  ID3D11ShaderResourceView* sources[] = {view.Get()};
  ID3D11Buffer* buffers[] = {runtime.capture_constants.Get()};
  ID3D11RenderTargetView* outputs[] = {capture.texture.rtv.Get()};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(runtime.fullscreen_shader.Get(), nullptr, 0);
  context->PSSetShader(runtime.capture_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, sources);
  context->PSSetConstantBuffers(12, 1, buffers);
  context->OMSetRenderTargets(1, outputs, nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  context->RSSetState(nullptr);
  context->RSSetViewports(1, &viewport);
  context->Draw(3, 0);
  captures.push_back(std::move(capture));
}

// Draws again what the game's command drew, with what is bound now.
template <typename Arguments>
void DrawAgain(ID3D11DeviceContext* context, const Arguments& arguments) {
  if constexpr (std::is_same_v<Arguments, command_action::DrawArguments>) {
    context->DrawInstanced(arguments.vertex_count, arguments.instance_count, arguments.first_vertex, arguments.first_instance);
  } else {
    context->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset,
                                  arguments.first_instance);
  }
}

void SetStatus(std::string_view message) {
  bool changed;
  {
    const std::unique_lock lock(state.mutex);
    changed = state.status != message;
    if (changed) state.status.assign(message);
  }
  if (changed) {
    renodx::utils::log::i("[Ryse DLSS] ", message);
  }
}

// The native immediate context of a command, or null.
ComPtr<ID3D11DeviceContext1> ImmediateContext(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  ComPtr<ID3D11DeviceContext1> context;
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE
      || FAILED(native->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))) {
    return nullptr;
  }
  return context;
}

// The one-frame trace (ryse_frame_trace.txt): tonemap00's PER_BATCH (b0, 9 float4: HDRParams1, HDRColorBalance,
// SunShafts_SunCol, HDREyeAdaptation, HDRFilmCurve, HDRParams0, HDRBloomColor, HDRParams2, PS_ScreenSize), the level's
// time-of-day values that test/tw_ryse_tonemap's PerBatch assumes (the PsychoV35 fit). Read back through a staging
// copy, only in the traced frame.
inline void TraceTonemapConstants(reshade::api::command_list* cmd_list) {
  if (!talesofarise::frame_trace::Tracing()) return;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return;
  ComPtr<ID3D11Buffer> buffer;
  UINT first = 0;
  UINT count = 0;
  context->PSGetConstantBuffers1(0, 1, buffer.GetAddressOf(), &first, &count);
  if (!buffer) return;
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  constexpr UINT BYTES = 9 * 16;
  if (desc.ByteWidth < (first * 16) + BYTES) return;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  if (FAILED(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf()))) return;
  const D3D11_BOX box = {.left = first * 16, .top = 0, .front = 0, .right = (first * 16) + BYTES, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer.Get(), 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
  const auto* values = static_cast<const float*>(mapped.pData);
  std::string line = std::format("tonemap00 PER_BATCH (b0 at c{}):", first);
  for (UINT constant = 0; constant < 9; ++constant) {
    line += std::format(" c{} {:.6g} {:.6g} {:.6g} {:.6g} |", constant, values[constant * 4], values[(constant * 4) + 1],
                        values[(constant * 4) + 2], values[(constant * 4) + 3]);
  }
  context->Unmap(staging.Get(), 0);
  talesofarise::frame_trace::Note(std::move(line));
}

constexpr UINT HAIR_SLOT = 8;  // 0x52594501's t8, t9

// Where the upscaler's inputs come from: the game's TAA, its velocity pack before the motion blur, or without that pass the
// first pass that reads the finished scene.
enum class Place { TAA, VELOCITY_PACK, SCENE };

// The game's pixel-stage and output state the preparation changes, restored on every exit (CryEngine caches its bindings).
struct SavedState {
  ID3D11DeviceContext1* context = nullptr;
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11ShaderResourceView> srv;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> scene_srvs;  // t2-t4
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> hair_srvs;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  ComPtr<ID3D11DepthStencilView> depth_stencil;

  SavedState() = default;
  SavedState(const SavedState&) = delete;
  SavedState& operator=(const SavedState&) = delete;

  ~SavedState() {
    if (context == nullptr) return;
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> pointers = {};
    for (uint32_t index = 0; index < pointers.size(); ++index) pointers[index] = targets[index].Get();
    context->OMSetRenderTargets(static_cast<UINT>(pointers.size()), pointers.data(), depth_stencil.Get());
    context->OMSetBlendState(blend.Get(), blend_factor.data(), sample_mask);
    context->PSSetShader(shader.Get(), nullptr, 0);
    ID3D11ShaderResourceView* srvs[] = {srv.Get()};
    context->PSSetShaderResources(0, 1, srvs);
    const std::array<ID3D11ShaderResourceView*, 3> scene_pointers = {scene_srvs[0].Get(), scene_srvs[1].Get(), scene_srvs[2].Get()};
    context->PSSetShaderResources(2, static_cast<UINT>(scene_pointers.size()), scene_pointers.data());
    const std::array<ID3D11ShaderResourceView*, 2> hair_pointers = {hair_srvs[0].Get(), hair_srvs[1].Get()};
    context->PSSetShaderResources(HAIR_SLOT, static_cast<UINT>(hair_pointers.size()), hair_pointers.data());
    ID3D11Buffer* buffers[] = {constants.Get()};
    context->PSSetConstantBuffers(12, 1, buffers);
  }
};

// A frame between its preparation (depth and motion written) and its evaluation.
struct FrameInputs {
  ComPtr<ID3D11DeviceContext1> context;
  ComPtr<ID3D11Device> device;
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  DXGI_FORMAT target_format = DXGI_FORMAT_UNKNOWN;
  D3D11_VIEWPORT viewport = {};
  std::unique_ptr<SavedState> saved;  // the game's state, put back when this goes
  ComPtr<ID3D11ShaderResourceView> depth;     // what it was made from
  ComPtr<ID3D11ShaderResourceView> velocity;
  std::optional<Camera> current_camera;
  // Without the jitter, row by row (PrepareFrame).
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::array<float, 16> view_projection = {};
  float near_plane = 0.f;
  float far_plane = 0.f;
  float jitter_x = 0.f;
  float jitter_y = 0.f;
  bool jitter_found = false;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t output_width = 0;
  uint32_t output_height = 0;
  int chosen = 0;  // the upscaler
  bool measuring = false;
  uint64_t frame = UINT64_MAX;
};

// Must match ViewRays (b0) in 0x5259450C; its start is the preparation's PER_BATCH.
struct ViewRays {
  std::array<std::array<float, 4>, 4> previous_view_projection = {};  // world -> last frame's uv, as the game's mViewProjPrev
  std::array<float, 4> eye = {};
  std::array<float, 4> near_far = {};
  std::array<float, 4> corner = {};
  std::array<float, 4> across = {};
  std::array<float, 4> down = {};
};
static_assert(sizeof(ViewRays) == 144);

// The view rays of `camera` (to the far plane, the linear depth's 1) and `previous`' matrix, from the two cameras' matrices.
ViewRays MakeViewRays(const Camera& camera, const std::optional<Camera>& previous) {
  ViewRays rays = {.eye = {camera.position[0], camera.position[1], camera.position[2], 0.f}};
  if (previous) {
    const auto& rows = previous->view_projection;
    for (size_t axis = 0; axis < 4; ++axis) {
      rays.previous_view_projection[axis] = {
          static_cast<float>((.5 * rows[0][axis]) + (.5 * rows[3][axis])),
          static_cast<float>((-.5 * rows[1][axis]) + (.5 * rows[3][axis])),
          rows[2][axis],
          rows[3][axis],
      };
    }
  }
  // uv x w, uv y w and w of a camera-relative position; its inverse gives the ray of a uv.
  using Row = std::array<double, 3>;
  std::array<Row, 3> matrix;
  for (size_t axis = 0; axis < 3; ++axis) {
    const double w = camera.view_projection[3][axis];
    matrix[0][axis] = (.5 * camera.view_projection[0][axis]) + (.5 * w);
    matrix[1][axis] = (-.5 * camera.view_projection[1][axis]) + (.5 * w);
    matrix[2][axis] = w;
  }
  const auto cross = [](const Row& a, const Row& b) {
    return Row{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  };
  const auto dot = [](const Row& a, const Row& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  const Row for_x = cross(matrix[1], matrix[2]);
  const Row for_y = cross(matrix[2], matrix[0]);
  const Row for_w = cross(matrix[0], matrix[1]);
  const double determinant = dot(matrix[0], for_x);
  // The far plane, from the matrix's depth: z / w is 0 or 1 there.
  const double forward = std::sqrt(dot(matrix[2], matrix[2]));
  const Row depth_row = {camera.view_projection[2][0], camera.view_projection[2][1], camera.view_projection[2][2]};
  const double z_scale = dot(depth_row, matrix[2]) / (forward * forward);
  const Row eye = {camera.position[0], camera.position[1], camera.position[2]};
  const double z_offset = (dot(depth_row, eye) + camera.view_projection[2][3]) - (z_scale * (dot(matrix[2], eye) + camera.view_projection[3][3]));
  const double at_zero = -z_offset / z_scale;
  const double at_one = z_offset / (1. - z_scale);
  const double far_w = std::max(std::abs(at_zero), std::abs(at_one));
  const double scale = far_w / determinant;
  for (size_t axis = 0; axis < 3; ++axis) {
    rays.across[axis] = static_cast<float>(for_x[axis] * scale);
    rays.down[axis] = static_cast<float>(for_y[axis] * scale);
    rays.corner[axis] = static_cast<float>(for_w[axis] * scale);
  }
  rays.near_far = {static_cast<float>(std::min(std::abs(at_zero), std::abs(at_one)) / forward), static_cast<float>(far_w / forward), 0.f, 0.f};
  return rays;
}

// Whether the upscaler runs before the tone mapper [NV: DLSS Programming Guide 310.9.16 3.1, DLSS-RR Integration Guide 3.1].
bool PlacedBefore() {
  return requested_mode.load() != AAMode::OFF
         && (dlss_input.load() == DLSS_INPUT_BEFORE || ChosenUpscaler() != static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS));
}

// The passes behind the place at the display's size (display_twins.hpp): what the machine code of each declares and which rows
// of its constants hold a step of texels or a size.
namespace display {

using twattila::display_twins::Constant;
using twattila::display_twins::Pass;
using twattila::display_twins::Scale;

constexpr std::array<Scale, 4> STEPS = {Scale::STEP, Scale::STEP, Scale::STEP, Scale::STEP};
constexpr std::array<Scale, 4> STEP_XY = {Scale::STEP, Scale::STEP, Scale::KEEP, Scale::KEEP};
constexpr std::array<Scale, 4> STEP_ZW = {Scale::KEEP, Scale::KEEP, Scale::STEP, Scale::STEP};
constexpr std::array<Scale, 4> SIZE = {Scale::PIXELS, Scale::PIXELS, Scale::STEP, Scale::STEP};
constexpr std::array<Constant, 2> TWO_STEP_ROWS = {{{.row = 0, .components = STEPS}, {.row = 1, .components = STEPS}}};
constexpr std::array<Constant, 1> BLOOM_STEP = {{{.row = 0, .components = STEP_XY}}};
constexpr std::array<Constant, 1> FIELD_SIZE = {{{.row = 3, .components = SIZE}}};
constexpr std::array<Constant, 1> ABERRATION_SIZE = {{{.row = 16, .components = SIZE}}};
// The camera's g_VS_ScreenSize (PER_FRAME c7), which these vertex shaders read: the noise's coordinates (the tone mapper's and
// the post pass's), the depth of field's grid of sprites.
constexpr std::array<Constant, 1> SCREEN_SIZE = {{{.vertex = true, .slot = 2, .row = 7, .components = SIZE}}};
constexpr std::array<uint32_t, 3> SCREEN_SIZE_VERTEX_SHADERS = {0x19CFE301, 0xC49EAE0B, 0x1AA346D8};

constexpr auto PASSES = std::to_array<Pass>({
    {.shader = SCENE_COPY_SHADER},
    {.shader = MOTION_BLUR_SHADERS[0], .guides = 1u << 1},
    {.shader = MOTION_BLUR_SHADERS[1], .guides = 1u << 1},
    {.shader = MOTION_BLUR_SHADERS[2], .guides = 1u << 1},
    {.shader = MOTION_BLUR_SHADERS[3], .guides = 1u << 1},
    {.shader = MOTION_BLUR_SHADERS[4], .guides = 1u << 1},
    {.shader = 0x3CB3A474, .guides = 1u << 1},
    // The depth of field: the scene at a quarter, a sprite for each of its texels into two layers, both over the scene.
    {.shader = HALF_SCENE_SHADER, .constants = TWO_STEP_ROWS},
    {.shader = 0xF28B6994, .covers = false, .sprites_per_pixel = true},
    {.shader = 0x910E0E0C, .guides = 1u << 3, .constants = FIELD_SIZE},
    // The bloom, the measured light and the sun shafts.
    {.shader = BLOOM_HALF_SHADER, .constants = TWO_STEP_ROWS},
    {.shader = 0xEDAD119F, .constants = TWO_STEP_ROWS},
    {.shader = 0x180DD99F, .constants = BLOOM_STEP},
    {.shader = 0x584AA935, .constants = BLOOM_STEP},
    {.shader = 0x4DFAE399},
    {.shader = 0xF1FCED4E},
    {.shader = TONEMAP_SHADERS[0], .guides = 1u << 3},
    {.shader = TONEMAP_SHADERS[1], .guides = 1u << 3},
    // Drawn or left out by their own hooks below.
    {.shader = SMAA_EDGES_SHADER, .own_hook = true},
    {.shader = SMAA_WEIGHTS_SHADER, .own_hook = true},
    {.shader = SMAA_BLEND_SHADER, .own_hook = true},
    {.shader = TAA_SHADER, .own_hook = true},
    {.shader = TAA_1X_SHADER, .own_hook = true},
    {.shader = POST_SHADERS[0], .own_hook = true},
    {.shader = POST_SHADERS[1], .own_hook = true},
    {.shader = POST_SHADERS[2], .own_hook = true},
    {.shader = POST_SHADERS[3], .own_hook = true},
    {.shader = UPSCALE_SHADER},
    {.shader = 0xC53CE326, .constants = ABERRATION_SIZE},  // chromatic aberration
    {.shader = 0x44D3DE7F, .covers = false},               // a colour over the whole picture
});
// The post pass at 100 %: the game's own draw, its input alone swapped.
constexpr Pass POST_AT_FULL_SIZE = {};

twattila::display_twins::Twins twins;  // under runtime_mutex
std::atomic_bool watching = false;     // the place is to come this frame, or the twins are in use
std::atomic<uint64_t> result_frame = UINT64_MAX;  // the last frame with a result before the tone mapper
std::unique_ptr<FrameInputs> prepared;            // this frame's, until the place; under runtime_mutex
uint64_t tried_frame = UINT64_MAX;                // the frame whose place was reached; under runtime_mutex

ID3D11Resource* GameResource(ID3D11Resource* resource) {
  reshade::api::resource game = {0u};
  renodx::utils::resource::GetResourceInfo({reinterpret_cast<uint64_t>(resource)}, [&](const renodx::utils::resource::ResourceInfo& info) {
    if (info.is_clone) game = info.fallback;
  });
  return (game.handle != 0u) ? reinterpret_cast<ID3D11Resource*>(game.handle) : resource;
}

ID3D11Resource* CurrentResource(ID3D11Resource* resource) {
  reshade::api::resource clone = {0u};
  renodx::utils::resource::GetResourceInfo({reinterpret_cast<uint64_t>(resource)}, [&](const renodx::utils::resource::ResourceInfo& info) {
    if (info.clone_enabled) clone = info.clone;
  });
  return (clone.handle != 0u) ? reinterpret_cast<ID3D11Resource*>(clone.handle) : resource;
}

// The test's own: a game's texture is never a clone there.
twattila::display_twins::Twins::Lookup game_resource = GameResource;
twattila::display_twins::Twins::Lookup current_resource = CurrentResource;

ID3D11Resource* GameTexture(ID3D11View* view) {
  if (view == nullptr) return nullptr;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  return game_resource(resource.Get());
}

// Whether the twins carry this frame (its game targets hold nothing from the place on).
bool Open() { return result_frame.load(std::memory_order_relaxed) == present_frame.load(std::memory_order_relaxed); }

}  // namespace display

// The upscaler's depth and motion of a frame, drawn with the game's pass bound (Place), and the camera it was drawn with; none:
// no upscaler this frame (the status says why). At the TAA its colour too. Hold runtime_mutex. `active`: false measures the
// game's jitter alone.
template <Place PLACE, typename Context>
std::optional<FrameInputs> PrepareFrame(const Context& command, uint64_t frame, bool active, bool diagnostics_shown) {
  const auto fail = [active](std::string_view message) -> std::optional<FrameInputs> {
    if (active) SetStatus(message);
    return std::nullopt;
  };
  FrameInputs inputs_of_frame;
  const auto context = ImmediateContext(command.cmd_list);
  if (!context) return fail("Game TAA: drawn on a deferred context");
  {
    ComPtr<ID3D11Predicate> predicate;
    context->GetPredication(predicate.GetAddressOf(), nullptr);
    if (predicate) return fail("Game TAA: predicated draw unsupported");
  }

  // The game's bindings: inputs t2-t4, its target, PER_BATCH and the per-frame camera (VS b2). Before the tone mapper: the
  // velocity pack's (its depth t0 and velocity t2), or without that pass this frame those the last TAA read; the scene.
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> inputs;
  if constexpr (PLACE == Place::TAA) {
    std::array<ID3D11ShaderResourceView*, 3> pointers = {};
    context->PSGetShaderResources(2, 3, pointers.data());
    for (uint32_t index = 0; index < inputs.size(); ++index) inputs[index].Attach(pointers[index]);
  } else if constexpr (PLACE == Place::VELOCITY_PACK) {
    context->PSGetShaderResources(0, 1, inputs[0].GetAddressOf());
    context->PSGetShaderResources(2, 1, inputs[1].GetAddressOf());
    inputs[2] = runtime.scene.view;
  } else {
    inputs = {runtime.scene.last_depth, runtime.scene.last_velocity, runtime.scene.view};
  }
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  ComPtr<ID3D11DepthStencilView> depth_stencil;
  {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> pointers = {};
    context->OMGetRenderTargets(static_cast<UINT>(pointers.size()), pointers.data(), depth_stencil.GetAddressOf());
    for (uint32_t index = 0; index < targets.size(); ++index) targets[index].Attach(pointers[index]);
  }
  if (!inputs[0] || !inputs[1] || !inputs[2] || !targets[0]) return fail("Game TAA: unexpected bindings");
  D3D11_SHADER_RESOURCE_VIEW_DESC color_view = {};
  inputs[2]->GetDesc(&color_view);
  ComPtr<ID3D11Resource> color_resource;
  inputs[2]->GetResource(color_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> color_texture;
  ComPtr<ID3D11Resource> target_resource;
  targets[0]->GetResource(target_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> target_texture;
  if (color_view.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || FAILED(color_resource.As(&color_texture))
      || FAILED(target_resource.As(&target_texture))) {
    return fail("Game TAA: unexpected texture layout");
  }
  D3D11_TEXTURE2D_DESC color_desc = {};
  color_texture->GetDesc(&color_desc);
  D3D11_TEXTURE2D_DESC target_desc = {};
  target_texture->GetDesc(&target_desc);
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  context->RSGetViewports(&viewport_count, &viewport);
  // The render size: the textures' (Rendering Resolution). A viewport inside them is the game's dynamic resolution
  // (osm_*), which its own passes do not handle on PC.
  const uint32_t width = color_desc.Width;
  const uint32_t height = color_desc.Height;
  if constexpr (PLACE == Place::SCENE) {
    viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  } else if (target_desc.Width != width || target_desc.Height != height || viewport_count != 1 || viewport.TopLeftX != 0
      || viewport.TopLeftY != 0 || viewport.Width != static_cast<float>(width) || viewport.Height != static_cast<float>(height)) {
    return fail(std::format("Game TAA: unexpected size (input {}x{}, output {}x{}, viewport {}x{}; the game's dynamic "
                            "resolution is not supported)",
                            width, height, target_desc.Width, target_desc.Height, viewport.Width, viewport.Height));
  }

  // This frame's jitter: the main camera bound at the TAA (VS PER_FRAME), or its latest jittered upload of
  // this frame when the bound one is not jittered.
  float jitter_ndc_x = 0.f;
  float jitter_ndc_y = 0.f;
  bool jitter_found = false;
  std::optional<Camera> current_camera;  // for the motion vectors
  {
    ComPtr<ID3D11Buffer> per_frame;
    UINT first_constant = 0;
    UINT constant_count = 0;
    context->VSGetConstantBuffers1(2, 1, per_frame.GetAddressOf(), &first_constant, &constant_count);
    std::optional<Camera> bound;
    if (per_frame && constant_count >= 7) {
      const uint64_t offset = uint64_t{first_constant} * 16;
      rysesonofrome::dlss::constants::Watch(per_frame.Get(), static_cast<uint32_t>(offset + 7 * 16));
      std::array<std::byte, 7 * 16> bytes;
      if (rysesonofrome::dlss::constants::Read(per_frame.Get(), offset, bytes)) bound = ReadCamera(bytes);
    }
    // Below 1/200 pixel: float noise of an unjittered matrix.
    const auto is_jittered = [&](const Camera& camera) {
      return std::abs(camera.jitter_ndc[0]) * width > .01f || std::abs(camera.jitter_ndc[1]) * height > .01f;
    };
    uint32_t uploads = 0;
    uint32_t jittered = 0;
    std::optional<Camera> uploaded;
    if (bound) {
      const auto same_position = [&](const Camera& camera) {
        float distance2 = 0.f;
        float length2 = 1.f;
        for (uint32_t axis = 0; axis < 3; ++axis) {
          const float difference = camera.position[axis] - bound->position[axis];
          distance2 += difference * difference;
          length2 += bound->position[axis] * bound->position[axis];
        }
        return distance2 <= 1.0000596e-8f * length2;
      };
      const std::lock_guard lock(camera_uploads.mutex);
      if (camera_uploads.frame == frame) {
        uploads = camera_uploads.count;
        const auto kept = std::min<uint32_t>(uploads, static_cast<uint32_t>(camera_uploads.latest.size()));
        for (uint32_t back = 1; back <= kept; ++back) {
          const auto& camera = camera_uploads.latest[(uploads - back) % camera_uploads.latest.size()];
          if (!same_position(camera) || !is_jittered(camera)) continue;
          ++jittered;
          if (!uploaded) uploaded = camera;
        }
      }
    }
    const bool use_upload = bound && !is_jittered(*bound) && uploaded;
    current_camera = (use_upload ? uploaded : bound);
    if (current_camera) {
      jitter_ndc_x = current_camera->jitter_ndc[0];
      jitter_ndc_y = current_camera->jitter_ndc[1];
      // Half a pixel at most (DLSS Programming Guide 3.7.3), 2% over for the matrix's float noise.
      jitter_found = std::abs(jitter_ndc_x) * width <= 1.02f && std::abs(jitter_ndc_y) * height <= 1.02f;
    }
    if (!jitter_found) {
      jitter_ndc_x = 0.f;
      jitter_ndc_y = 0.f;
    }
    if (diagnostics_shown) {
      diagnostics.camera_uploads.store(uploads);
      diagnostics.jittered_uploads.store(jittered);
      diagnostics.from_upload.store(use_upload);
    }
  }
  // NDC up, pixels down. DLSS: the sample offset in render pixels.
  const float jitter_x = jitter_ndc_x * 0.5f * width;
  const float jitter_y = -jitter_ndc_y * 0.5f * height;
  diagnostics.jitter_found.store(jitter_found);
  if (diagnostics_shown) {
    // Positions until the first one repeats; more than 1024: no repeat (random). Below 1/200 pixel (float
    // noise of an unjittered matrix): not jittering.
    diagnostics.measured.store(true);
    const bool jittering = std::abs(jitter_x) > .005f || std::abs(jitter_y) > .005f;
    if (!jittering) {
      diagnostics.jitter_phases.store(1);
      diagnostics.jitter_frames = 0;
    } else if (diagnostics.jitter_frames != 0 && std::abs(jitter_x - diagnostics.first_jitter[0]) < .01f
               && std::abs(jitter_y - diagnostics.first_jitter[1]) < .01f) {
      diagnostics.jitter_phases.store(diagnostics.jitter_frames);
      diagnostics.jitter_frames = 1;
    } else if (diagnostics.jitter_frames == 0 || diagnostics.jitter_frames > 1024) {
      if (diagnostics.jitter_frames > 1024) diagnostics.jitter_phases.store(diagnostics.jitter_frames);
      diagnostics.first_jitter = {jitter_x, jitter_y};
      diagnostics.jitter_frames = 1;
    } else {
      ++diagnostics.jitter_frames;
    }
    if (jittering != diagnostics.jittering) {
      diagnostics.jittering = jittering;
      renodx::utils::log::i("[Ryse DLSS] frame ", frame, ": the game's jitter ", (jittering ? "started" : "stopped"), " (r_PostAAMode ",
                            postaamode.load(), ", DLAA ", (active ? "on" : "off"), ", camera uploads ", diagnostics.camera_uploads.load(),
                            ", jittered main camera ", diagnostics.jittered_uploads.load(), ")");
    }
  }
  // The first frames' jitter, once a session (the log's proof that it was found).
  if (diagnostics.logged < 32) {
    ++diagnostics.logged;
    renodx::utils::log::i("[Ryse DLSS] frame ", frame, " jitter ", (jitter_found ? "" : "(not found) "), "ndc (", jitter_ndc_x,
                          ", ", jitter_ndc_y, ") pixels (", jitter_x, ", ", jitter_y, ")");
  }
  if (!active) return {};

  uint32_t display_width;
  uint32_t display_height;
  {
    const std::shared_lock lock(state.mutex);
    display_width = (state.display_width != 0 ? state.display_width : width);
    display_height = (state.display_height != 0 ? state.display_height : height);
  }
  if (width > display_width || height > display_height) {
    SetStatus("Game TAA: the render size is above the display size (supersampling): the upscaler needs it at or below");
    return {};
  }
  // Below the display size (the native upscale follows) the helper upscales to it (any size: the mode's, or another
  // in the frames before the mode's resolution is set). Otherwise DLAA (or FSR's / XeSS's native anti-aliasing).
  const bool upscaling = width < display_width || height < display_height;
  const uint32_t output_width = (upscaling ? display_width : width);
  const uint32_t output_height = (upscaling ? display_height : height);

  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const DXGI_FORMAT motion_format = upscaling::CurrentUse().motion_format;
  if (runtime.device != device || runtime.width != width || runtime.height != height || runtime.output_width != output_width
      || runtime.output_height != output_height || runtime.motion_format != motion_format) {
    renodx::utils::log::i("[Ryse DLSS] TAA input ", width, "x", height, ", output ", output_width, "x", output_height, ", color view format ",
                          static_cast<uint32_t>(color_view.Format), ", target format ", static_cast<uint32_t>(target_desc.Format), ", motion ",
                          (motion_format == DXGI_FORMAT_R32G32_FLOAT ? "32-bit" : "16-bit"));
    auto performance = std::move(runtime.performance);
    auto scene = std::move(runtime.scene);
    runtime = {};
    runtime.performance = std::move(performance);
    runtime.scene = std::move(scene);
    if (!talesofarise::dlss::MakeContextState(device.Get(), &runtime.private_state)) {
      SetStatus("Game TAA: D3D11.1 context-state support unavailable");
      return {};
    }
    const D3D11_BUFFER_DESC buffer_desc = {
        .ByteWidth = sizeof(PassConstants),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    const D3D11_BUFFER_DESC settings_desc = {
        .ByteWidth = sizeof(UpscaleSettings),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    const D3D11_BUFFER_DESC view_ray_desc = {
        .ByteWidth = sizeof(ViewRays),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    if (FAILED(device->CreatePixelShader(__0x52594501.data(), __0x52594501.size(), nullptr, runtime.prepare_shader.GetAddressOf()))
        || FAILED(device->CreatePixelShader(__0x5259450B.data(), __0x5259450B.size(), nullptr, runtime.prepare_pack_shader.GetAddressOf()))
        || FAILED(device->CreateVertexShader(__0x5259450C.data(), __0x5259450C.size(), nullptr, runtime.view_ray_shader.GetAddressOf()))
        || FAILED(device->CreateComputeShader(__0x5259450A.data(), __0x5259450A.size(), nullptr, runtime.exposure_shader.GetAddressOf()))
        || FAILED(device->CreateBuffer(&view_ray_desc, nullptr, runtime.view_rays.GetAddressOf()))
        || !CreateTexture(device.Get(), DXGI_FORMAT_R16_FLOAT, D3D11_BIND_UNORDERED_ACCESS, 1, 1, &runtime.exposure)
        || FAILED(device->CreatePixelShader(__0x52594502.data(), __0x52594502.size(), nullptr, runtime.copy_shader.GetAddressOf()))
        || FAILED(device->CreatePixelShader(__0x52594503.data(), __0x52594503.size(), nullptr, runtime.smaa_shader.GetAddressOf()))
        || FAILED(device->CreateVertexShader(__0x52594504.data(), __0x52594504.size(), nullptr, runtime.fullscreen_shader.GetAddressOf()))
        || FAILED(device->CreatePixelShader(__0x52594505.data(), __0x52594505.size(), nullptr, runtime.capture_shader.GetAddressOf()))
        || FAILED(device->CreateComputeShader(__upscale_inputs.data(), __upscale_inputs.size(), nullptr, runtime.upscale_inputs.GetAddressOf()))
        || FAILED(device->CreateComputeShader(__upscale_output.data(), __upscale_output.size(), nullptr, runtime.upscale_output.GetAddressOf()))
        || FAILED(device->CreateBuffer(&buffer_desc, nullptr, runtime.constants.GetAddressOf()))
        || FAILED(device->CreateBuffer(&buffer_desc, nullptr, runtime.capture_constants.GetAddressOf()))
        || FAILED(device->CreateBuffer(&settings_desc, nullptr, runtime.upscale_settings.GetAddressOf()))
        || !CreateTexture(device.Get(), DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET, width, height, &runtime.depth)
        || !CreateTexture(device.Get(), motion_format, D3D11_BIND_RENDER_TARGET, width, height, &runtime.motion)
        || !CreateTexture(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET, width, height, &runtime.color)
        || !CreateTexture(device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS, output_width, output_height,
                          &runtime.output)) {
      runtime = {};
      SetStatus("Game TAA: private resource creation failed");
      return {};
    }
    runtime.device = device;
    runtime.width = width;
    runtime.height = height;
    runtime.output_width = output_width;
    runtime.output_height = output_height;
    runtime.motion_format = motion_format;
    // The exposure is 1 before the first [NV: RTX Remix, rtx_auto_exposure.cpp:226-236].
    constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
    context->ClearUnorderedAccessViewFloat(runtime.exposure.uav.Get(), ONE.data());
  }
  upscaling::SetOutputSize(output_width, output_height);
  auto& bridge = twattila::dlaa_bridge::bridge;
  if (!upscaling::PrepareBridge(device.Get(), output_width, output_height)) {
    SetStatus("Game TAA: the RenoDX helper is not available (" + bridge.status + ")");
    return {};
  }

  // The sRGB view decodes; other views (8-bit UNORM, or FP16 from the HDR addon) hold encoded values.
  const bool srgb_view = color_view.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || color_view.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  const bool has_hair = runtime.hair.frame == frame && runtime.hair.device == device && runtime.hair.width == width && runtime.hair.height == height;
  // Said once when no such hair came at first (OnHairMotionDraw says when it comes).
  static uint32_t frames_without_hair = 0;
  constexpr uint32_t FRAMES_WITHOUT_HAIR = 600;
  if (has_hair) {
    frames_without_hair = FRAMES_WITHOUT_HAIR + 1;
  } else if (frames_without_hair <= FRAMES_WITHOUT_HAIR && ++frames_without_hair == FRAMES_WITHOUT_HAIR) {
    renodx::utils::log::i("[Ryse DLSS] frame ", frame, ": no motion of blended hair in the first ", FRAMES_WITHOUT_HAIR,
                          " frames: none was near, or the game does not draw it.");
  }
  PassConstants constants = {
      .color_encoding = ((srgb_view || PLACE != Place::TAA) ? 0u : 1u),
      .has_camera = (current_camera ? 1u : 0u),
      .has_hair = (has_hair ? 1u : 0u),
  };
  if (current_camera) {
    // uv = (0.5 x + 0.5 w, -0.5 y + 0.5 w) / w, as the game's mViewProjPrev.
    const auto& rows = current_camera->view_projection;
    for (uint32_t index = 0; index < 4; ++index) {
      constants.current_uv[0][index] = .5f * rows[0][index] + .5f * rows[3][index];
      constants.current_uv[1][index] = -.5f * rows[1][index] + .5f * rows[3][index];
      constants.current_uv[2][index] = rows[3][index];
    }
    constants.current_z = rows[2];
    // z / w 1 and 1000 units ahead of the camera.
    const float forward_length = std::sqrt(rows[3][0] * rows[3][0] + rows[3][1] * rows[3][1] + rows[3][2] * rows[3][2]);
    const auto depth_at = [&](float distance) {
      float z = rows[2][3];
      float w = rows[3][3];
      for (uint32_t axis = 0; axis < 3; ++axis) {
        const float point = current_camera->position[axis] + (rows[3][axis] / forward_length) * distance;
        z += rows[2][axis] * point;
        w += rows[3][axis] * point;
      }
      return z / w;
    };
    constants.depth_reversed = (depth_at(1.f) > depth_at(1000.f) ? 1u : 0u);
  }

  // The camera without its jitter (Ray Reconstruction's, FSR's, XeSS's and frame generation's; column vectors, row by
  // row, scaled so that row 3, view forward, has unit length; a symmetric projection): the view (its rows the axes
  // right, up, forward), the projection and the view-projection in the bridge's depth (0 near: a reversed one's z row
  // turned to w - z), its near and far planes (none: 10 km).
  const int chosen = ChosenUpscaler();
  const bool nvidia_model = chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS);
  if (!nvidia_model && !current_camera) return fail("Game TAA: FSR and XeSS need the game's camera (not found this frame)");
  if (PLACE == Place::SCENE && (!current_camera || !runtime.scene.last_camera)) return fail("Before the tone mapper: the game's camera was not found this frame");
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::array<float, 16> view_projection = {};
  float near_plane = 0.f;
  float far_plane = 0.f;
  if (current_camera) {
    auto rows = current_camera->view_projection;
    for (uint32_t axis = 0; axis < 4; ++axis) {
      rows[0][axis] -= current_camera->jitter_ndc[0] * rows[3][axis];
      rows[1][axis] -= current_camera->jitter_ndc[1] * rows[3][axis];
    }
    const auto length = [](const std::array<float, 4>& row) { return std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]); };
    const float scale = 1.f / length(rows[3]);
    for (auto& row : rows) {
      for (float& value : row) value *= scale;
    }
    if (constants.depth_reversed != 0) {
      for (uint32_t axis = 0; axis < 4; ++axis) rows[2][axis] = rows[3][axis] - rows[2][axis];
    }
    const std::array<float, 3> axis_scales = {length(rows[0]), length(rows[1]), 1.f};
    const float z_scale = rows[2][0] * rows[3][0] + rows[2][1] * rows[3][1] + rows[2][2] * rows[3][2];
    const float z_offset = rows[2][3] - z_scale * rows[3][3];
    projection = {axis_scales[0], 0.f, 0.f, 0.f, 0.f, axis_scales[1], 0.f, 0.f, 0.f, 0.f, z_scale, z_offset, 0.f, 0.f, 1.f, 0.f};
    for (uint32_t axis = 0; axis < 3; ++axis) {
      const auto& row = rows[(axis == 2) ? 3 : axis];
      float translation = 0.f;
      for (uint32_t k = 0; k < 3; ++k) {
        view[(axis * 4) + k] = row[k] / axis_scales[axis];
        translation -= view[(axis * 4) + k] * current_camera->position[k];
      }
      view[(axis * 4) + 3] = translation;
    }
    view[15] = 1.f;
    for (uint32_t row = 0; row < 4; ++row) std::copy_n(rows[row].begin(), 4, view_projection.begin() + (row * 4));
    near_plane = -z_offset / z_scale;
    far_plane = (std::abs(1.f - z_scale) > 1e-6f) ? z_offset / (1.f - z_scale) : 10001.542f;
    if (runtime.previous_kept && runtime.last_frame != UINT64_MAX && frame == runtime.last_frame + 1) {
      constants.zoom = rysesonofrome::CameraZoom(runtime.previous_view_projection, view_projection);
      // Once: the first zoom (over a tenth of a pixel at 4K's edge), the log's proof.
      static bool logged_zoom = false;
      if (std::abs(constants.zoom[0] - 1.f) > 5e-5f && !std::exchange(logged_zoom, true)) {
        renodx::utils::log::i("[Ryse DLSS] frame ", frame, ": the camera zooms, and its motion is in the upscaler's (last frame's scale ",
                              constants.zoom[0], " of this one's).");
      }
    }
  }
  context->UpdateSubresource(runtime.constants.Get(), 0, nullptr, &constants, 0, 0);

  inputs_of_frame.saved = std::make_unique<SavedState>();
  SavedState& saved = *inputs_of_frame.saved;
  saved.context = context.Get();
  saved.targets = targets;
  saved.depth_stencil = depth_stencil;
  context->PSGetShader(saved.shader.GetAddressOf(), nullptr, nullptr);
  context->PSGetShaderResources(0, 1, saved.srv.GetAddressOf());
  for (UINT index = 0; index < saved.scene_srvs.size(); ++index) {
    context->PSGetShaderResources(2 + index, 1, saved.scene_srvs[index].GetAddressOf());
  }
  for (UINT index = 0; index < saved.hair_srvs.size(); ++index) {
    context->PSGetShaderResources(HAIR_SLOT + index, 1, saved.hair_srvs[index].GetAddressOf());
  }
  context->PSGetConstantBuffers(12, 1, saved.constants.GetAddressOf());
  context->OMGetBlendState(saved.blend.GetAddressOf(), saved.blend_factor.data(), &saved.sample_mask);

  const uint64_t overlay = overlay_frame.load();
  const bool measuring = overlay != 0 && frame + 1 - overlay < 120 && runtime.last_frame != UINT64_MAX;
  if (measuring) {
    runtime.performance.Poll(context.Get());
    runtime.performance.Begin(context.Get());
    runtime.performance.Mark(context.Get());  // no stock TAA
  }

  // Preparation: depth, motion and linear color, drawn with the game's TAA vertex stage and inputs.
  runtime.performance.Mark(context.Get());
  {
    ID3D11Buffer* buffers[] = {runtime.constants.Get()};
    ID3D11RenderTargetView* outputs[] = {runtime.depth.rtv.Get(), runtime.motion.rtv.Get(), runtime.color.rtv.Get()};
    if constexpr (PLACE == Place::TAA) {
      context->PSSetShader(runtime.prepare_shader.Get(), nullptr, 0);
    } else {
      // The colour is taken at the place.
      outputs[2] = nullptr;
      const std::array<ID3D11ShaderResourceView*, 3> scene_inputs = {inputs[0].Get(), inputs[1].Get(), inputs[2].Get()};
      context->PSSetShaderResources(2, static_cast<UINT>(scene_inputs.size()), scene_inputs.data());
      context->PSSetShader((PLACE == Place::VELOCITY_PACK) ? runtime.prepare_pack_shader.Get() : runtime.prepare_shader.Get(), nullptr, 0);
    }
    context->PSSetConstantBuffers(12, 1, buffers);
    // Also without hair (then not used): the shader reads them, and a view of the game's may be of another kind.
    const std::array<ID3D11ShaderResourceView*, 2> hair = {runtime.hair.motion.srv.Get(), runtime.hair.depth.srv.Get()};
    context->PSSetShaderResources(HAIR_SLOT, static_cast<UINT>(hair.size()), hair.data());
    context->OMSetRenderTargets(3, outputs, nullptr);
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    if constexpr (PLACE == Place::SCENE) {
      // Without the velocity pass (the game's motion blur off): the view rays and last frame's camera of our own.
      const ViewRays rays = MakeViewRays(*current_camera, runtime.scene.last_camera);
      context->UpdateSubresource(runtime.view_rays.Get(), 0, nullptr, &rays, 0, 0);
      const talesofarise::dlss::ContextStateScope scope(context.Get(), runtime.private_state.Get());
      const std::array<ID3D11ShaderResourceView*, 3> scene_inputs = {inputs[0].Get(), inputs[1].Get(), inputs[2].Get()};
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(runtime.view_ray_shader.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, runtime.view_rays.GetAddressOf());
      context->PSSetShader(runtime.prepare_shader.Get(), nullptr, 0);
      context->PSSetConstantBuffers(0, 1, runtime.view_rays.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, buffers);
      context->PSSetShaderResources(2, static_cast<UINT>(scene_inputs.size()), scene_inputs.data());
      context->PSSetShaderResources(HAIR_SLOT, static_cast<UINT>(hair.size()), hair.data());
      context->OMSetRenderTargets(2, outputs, nullptr);
      context->RSSetViewports(1, &viewport);
      context->Draw(3, 0);
    } else {
      DrawAgain(context.Get(), command.arguments);
    }
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
    for (uint32_t index = 0; index < game_targets.size(); ++index) game_targets[index] = targets[index].Get();
    context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_stencil.Get());
  }
  runtime.performance.Mark(context.Get());

  inputs_of_frame.context = context;
  inputs_of_frame.device = device;
  inputs_of_frame.targets = targets;
  inputs_of_frame.target_format = target_desc.Format;
  inputs_of_frame.viewport = viewport;
  inputs_of_frame.depth = inputs[0];
  inputs_of_frame.velocity = inputs[1];
  inputs_of_frame.current_camera = current_camera;
  inputs_of_frame.view = view;
  inputs_of_frame.projection = projection;
  inputs_of_frame.view_projection = view_projection;
  inputs_of_frame.near_plane = near_plane;
  inputs_of_frame.far_plane = far_plane;
  inputs_of_frame.jitter_x = jitter_x;
  inputs_of_frame.jitter_y = jitter_y;
  inputs_of_frame.jitter_found = jitter_found;
  inputs_of_frame.width = width;
  inputs_of_frame.height = height;
  inputs_of_frame.output_width = output_width;
  inputs_of_frame.output_height = output_height;
  inputs_of_frame.chosen = chosen;
  inputs_of_frame.measuring = measuring;
  inputs_of_frame.frame = frame;
  return inputs_of_frame;
}

// The helper's evaluation of a prepared frame, its result in runtime.output (linear); `before`: the tone mapper. Hold
// runtime_mutex.
bool EvaluateFrame(const FrameInputs& inputs, bool before) {
  const auto& context = inputs.context;
  const auto& current_camera = inputs.current_camera;
  const uint32_t width = inputs.width;
  const uint32_t height = inputs.height;
  const uint32_t output_width = inputs.output_width;
  const uint32_t output_height = inputs.output_height;
  const uint64_t frame = inputs.frame;
  const bool measuring = inputs.measuring;
  const auto& view = inputs.view;
  const auto& projection = inputs.projection;
  const auto& view_projection = inputs.view_projection;
  const float near_plane = inputs.near_plane;
  const float far_plane = inputs.far_plane;
  const float jitter_x = inputs.jitter_x;
  const float jitter_y = inputs.jitter_y;
  const bool nvidia_model = inputs.chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS);
  auto& bridge = twattila::dlaa_bridge::bridge;
  const bool restart = runtime.last_frame == UINT64_MAX;
  const bool skipped = !restart && frame != runtime.last_frame + 1;
  if (restart) ++diagnostics.restarts;
  if (skipped) ++diagnostics.skipped_frames;
  // A cut to another shot (executions, cutscenes): the last frames' history is another picture's [NV: DLSS Programming
  // Guide 3.13; DLSS-FG's Reset]. The engine's own signal is not known, so told from the two cameras as in the Total War
  // games (world units are metres here too).
  const auto now = std::chrono::steady_clock::now();
  bool cut = false;
  twattila::camera_cut::Pose pose = {};
  if (current_camera) {
    pose.position = {current_camera->position[0], current_camera->position[1], current_camera->position[2]};
    for (size_t axis = 0; axis < pose.axes.size(); ++axis) std::copy_n(view.begin() + (axis * 4), 3, pose.axes[axis].begin());
  }
  if (restart || skipped || !current_camera || !runtime.previous_kept) {
    runtime.cut_tracker = {};
  } else {
    // 3 m [NV: RTX Remix, RtCamera::isCameraCut (rtx_camera.cpp:126) with rtx.uniqueObjectDistance, 300 units of 1 cm]: this
    // game's cuts are a few metres.
    const auto measure = twattila::camera_cut::Test(runtime.previous_pose, pose, std::chrono::duration<float>(now - runtime.previous_time).count(),
                                                    3.f, &runtime.cut_tracker);
    cut = measure.cut;
    static bool logged_cut = false;
    if (cut && !std::exchange(logged_cut, true)) {
      renodx::utils::log::i("[Ryse DLSS] frame ", frame, ": the first camera cut (moved ", measure.move, " m, turned ", measure.turn_degrees,
                            " degrees): the history of the anti-aliasing and of frame generation starts again at each.");
    }
  }
  runtime.previous_pose = pose;
  runtime.previous_time = now;
  const bool reset = restart || skipped || cut;
  // Ray Reconstruction with this frame's guides (the ray tracing's, while a ray-traced effect is on) and the camera.
  // Every upscaler takes the light as it is [NV: DLSS Programming Guide 310.9.16 3.1.2]; DLSS Square Root: the shared rule's
  // root for L, M and Ray Reconstruction (twattila/upscaler_feed.hpp SquareRootFeed; upscale_output squares it back).
  const auto use = upscaling::CurrentUse();
  const bool reconstruct = nvidia_model && use.ray_reconstruction != 0 && current_camera && bridge.guides
                           && rysesonofrome::ray_tracing::HOST.guides_written();
  runtime.reconstructed = reconstruct;
  const uint32_t chosen_preset = preset.load();
  const auto stage = before ? twattila::upscaler_feed::ColorStage::SCENE_LINEAR : twattila::upscaler_feed::ColorStage::TONE_MAPPED;
  const bool square_root = twattila::upscaler_feed::SquareRootFeed(stage, chosen_preset, reconstruct, nvidia_model, dlss_input.load() == DLSS_INPUT_SQUARE_ROOT);
  bridge.color_square_root = square_root;
  // A colour fed another way than last frame starts the upscaler's history again: it holds the old one. Not told from the
  // bridge's: the rays' copy of last frame's light (ray_tracing.hpp) changes that one within the frame.
  const bool new_root = std::exchange(runtime.square_root, square_root) != square_root;
  const bool new_place = std::exchange(runtime.before_tone_mapping, before) != before;
  const bool new_encoding = new_root || new_place;
  const UpscaleSettings settings = {
      .square_root = square_root ? 1.f : 0.f,
      .render_size = {width, height},
      .debug_view = static_cast<uint32_t>(std::clamp(upscaling_debug_view.load(), 0, 1)),
  };
  twattila::dlaa_bridge::RayReconstruction reconstruction = {.preset = (use.ray_reconstruction != 0) ? use.ray_reconstruction - 1 : 0u};
  for (uint32_t row = 0; row < 4; ++row) {
    for (uint32_t column = 0; column < 4; ++column) {
      reconstruction.world_to_view[(column * 4) + row] = view[(row * 4) + column];
      reconstruction.view_to_clip[(column * 4) + row] = projection[(row * 4) + column];
    }
  }
  // The inputs into the bridge (its textures' top-left), the helper's evaluation, its result into the output.
  bool evaluated;
  runtime.performance.Mark(context.Get());
  twattila::dlaa_bridge::BeforeSharedWrites(context.Get());
  {
    const talesofarise::dlss::ContextStateScope restore(context.Get(), runtime.private_state.Get());
    ID3D11Buffer* upscale_settings = runtime.upscale_settings.Get();
    context->UpdateSubresource(upscale_settings, 0, nullptr, &settings, 0, 0);
    const std::array<ID3D11ShaderResourceView*, 3> sources = {runtime.color.srv.Get(), runtime.depth.srv.Get(), runtime.motion.srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 3> destinations = {bridge.color.uav.Get(), bridge.depth.uav.Get(), bridge.motion.uav.Get()};
    context->CSSetShader(runtime.upscale_inputs.Get(), nullptr, 0);
    context->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(destinations.size()), destinations.data(), nullptr);
    context->CSSetConstantBuffers(0, 1, &upscale_settings);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    context->ClearState();
    // Last frame's exposure of the scene, with every evaluation that reads one (K and XeSS) [NV: DLSS Programming
    // Guide 310.9.16 3.9, only J and K read it; RTX Remix, rtx_context.cpp:790-830, last frame's].
    const bool scene_exposure = before && upscaling::CurrentUse().scene_exposure;
    if (scene_exposure) context->CopyResource(bridge.dlss_exposure_texture.texture.Get(), runtime.exposure.resource.Get());
    evaluated = twattila::dlaa_bridge::Evaluate(context.Get(), width, height, jitter_x, jitter_y, reset || new_encoding, chosen_preset,
                                                reconstruct ? &reconstruction : nullptr,
                                                nvidia_model ? nullptr : &reconstruction.view_to_clip,
                                                // The picture is display-referred: exposure 1, but none for L, M and Ray
                                                // Reconstruction, which expose by themselves [NV: ibid. 3.9: only J and K read it].
                                                {.exposure = (before || reconstruct || (nvidia_model && chosen_preset != NVSDK_NGX_DLSS_Hint_Render_Preset_K)) ? 0.f : 1.f,
                                                 .exposure_texture = scene_exposure});
    if (evaluated) {
      const std::array<ID3D11ShaderResourceView*, 3> results = {bridge.output.srv.Get(), bridge.motion.srv.Get(), bridge.color.srv.Get()};
      ID3D11UnorderedAccessView* output = runtime.output.uav.Get();
      context->CSSetShader(runtime.upscale_output.Get(), nullptr, 0);
      context->CSSetShaderResources(0, static_cast<UINT>(results.size()), results.data());
      context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
      context->CSSetConstantBuffers(0, 1, &upscale_settings);
      context->Dispatch((output_width + 7) / 8, (output_height + 7) / 8, 1);
    }
  }
  runtime.performance.Mark(context.Get());
  if (!evaluated) {
    runtime.last_frame = UINT64_MAX;
    if (measuring) runtime.performance.End(nullptr);
    SetStatus("Game TAA: no answer from the RenoDX helper (" + bridge.status + ")");
    return false;
  }
  rysesonofrome::dlss_capture::OnEvaluate(context.Get(), runtime.color.resource.Get(), runtime.motion.resource.Get(),
                                          runtime.depth.resource.Get(), width, height, jitter_x, jitter_y, reset);
  // Frame generation's inputs (the bridge's depth and motion; its HUD-less image after the post pass: OnPostDraw).
  if (current_camera) {
    if (twattila::frame_generation::Wanted()) {
      runtime.generation = {
          .width = width,
          .height = height,
          .jitter_x = jitter_x,
          .jitter_y = jitter_y,
          .reset = reset,
          .near_plane = near_plane,
          .far_plane = far_plane,
      };
      twattila::frame_generation::SetCamera(&runtime.generation, projection, view, view_projection,
                                            (reset || !runtime.previous_kept) ? view_projection : runtime.previous_view_projection,
                                            current_camera->position);
      runtime.generation_frame = frame;
    }
    runtime.previous_view_projection = view_projection;
  }
  runtime.previous_kept = current_camera.has_value();

  return true;
}

// Debug: the stages of an upscaled frame (capture_requested).
void CaptureFrame(const FrameInputs& inputs) {
  const auto& context = inputs.context;
  const uint64_t frame = inputs.frame;
  if (capture_requested.exchange(false)) capture_frame.store(frame);
  if (const uint64_t captured = capture_frame.load(); captured == frame || captured + 1 == frame) {
    const std::string_view next = (captured == frame ? "" : "_next");
    CaptureTexture(context.Get(), runtime.color.resource.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, std::format("dlss_input{}", next),
                   1.f, 0.f, 1.f / 2.2f);
    if (captured == frame) {
      // Pixels / 32 around gray, and fine: -0.5 to 0.5 pixels (still camera: gray).
      CaptureTexture(context.Get(), runtime.motion.resource.Get(), runtime.motion_format, "dlss_motion", 1.f / 32.f, .5f, 1.f);
      CaptureTexture(context.Get(), runtime.motion.resource.Get(), runtime.motion_format, "dlss_motion_fine", 1.f, .5f, 1.f);
    }
    CaptureTexture(context.Get(), runtime.output.resource.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, std::format("dlss_output{}", next),
                   1.f, 0.f, 1.f / 2.2f);
    renodx::utils::log::i("[Ryse DLSS] Captured frame ", frame, ": jitter (", inputs.jitter_x, ", ", inputs.jitter_y, ") pixels, camera ",
                          (inputs.current_camera ? "found" : "not found"));
  }
}

// What a frame with the upscaler leaves for the next one and for the page. Hold runtime_mutex.
void FinishFrame(const FrameInputs& inputs) {
  const auto& context = inputs.context;
  const uint32_t width = inputs.width;
  const uint32_t height = inputs.height;
  const uint32_t output_width = inputs.output_width;
  const uint32_t output_height = inputs.output_height;
  const uint64_t frame = inputs.frame;
  const bool measuring = inputs.measuring;
  const bool upscaling = width < output_width || height < output_height;
  const int chosen = inputs.chosen;
  const bool nvidia_model = chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS);
  const bool jitter_found = inputs.jitter_found;
  const bool reconstruct = runtime.reconstructed;
  if (measuring) runtime.performance.End(context.Get());
  runtime.last_frame = frame;
  last_dlss_frame.store(frame);
  {
    const std::unique_lock lock(state.mutex);
    state.claimed_frame = frame;
    ++state.completed;
    state.render_width = width;
    state.render_height = height;
    state.output_width = output_width;
    state.output_height = output_height;
    state.performance = runtime.performance.Snapshot();
  }
  std::string status = nvidia_model ? std::string(upscaling ? AA_MODES[static_cast<size_t>(requested_mode.load())].name : "DLAA")
                                    : std::format("{} at {:.0f}%", UPSCALERS[chosen], 100.f * static_cast<float>(width) / static_cast<float>(output_width));
  status += reconstruct ? " active, Ray Reconstruction on" : " active";
  if (!jitter_found) status += ", but the game's jitter was not found (see below)";
  SetStatus(status);
}

constexpr auto OnTaaDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    if (PlacedBefore()) return {};
    // Off: the stock TAA runs (the game's jitter measured for Advanced's diagnostics alone, below).
    const AAMode mode = requested_mode.load();
    const bool active = mode != AAMode::OFF;
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device() || (active && state.claimed_frame == state.frame)) return {};
      frame = state.frame;
    }
    taa_frame.store(frame, std::memory_order_relaxed);
    // The jitter's diagnostics (its positions, the camera uploads, their log line) only while the page shows them (it drew
    // the AA section within 120 frames). Off: then no work at all a frame.
    const uint64_t page = aa_page_frame.load(std::memory_order_relaxed);
    const bool diagnostics_shown = page != 0 && frame + 1 - page < 120;
    if (!active && !diagnostics_shown) return {};
    const std::lock_guard runtime_lock(runtime_mutex);
    const std::optional<FrameInputs> prepared = PrepareFrame<Place::TAA>(command, frame, active, diagnostics_shown);
    if (!prepared || !EvaluateFrame(*prepared, false)) return {};
    const FrameInputs& inputs = *prepared;
    const auto& context = inputs.context;
    const uint32_t output_width = inputs.output_width;
    const uint32_t output_height = inputs.output_height;
    const bool measuring = inputs.measuring;
    const auto& device = inputs.device;
    const auto& targets = inputs.targets;
    const SavedState& saved = *inputs.saved;
    const bool upscaling = inputs.width < output_width || inputs.height < output_height;
    // The helper's result encoded like the game's TAA output with its blend state. DLAA: into its TAA target, the stock
    // draw skipped. Upscaling: into the addon's copy of that target at the display size (taa_full) for the post pass
    // drawn again there; the stock TAA still fills the game's target (the frame the native upscale shows otherwise).
    runtime.performance.Mark(context.Get());
    {
      ID3D11ShaderResourceView* srvs[] = {runtime.output.srv.Get()};
      context->PSSetShader(runtime.copy_shader.Get(), nullptr, 0);
      context->PSSetShaderResources(0, 1, srvs);
      context->OMSetBlendState(saved.blend.Get(), saved.blend_factor.data(), saved.sample_mask);
      if (upscaling) {
        D3D11_RENDER_TARGET_VIEW_DESC target_view = {};
        targets[0]->GetDesc(&target_view);
        if (!EnsureTexture(device.Get(), inputs.target_format, output_width, output_height, target_view.Format, &runtime.taa_full)) {
          runtime.last_frame = UINT64_MAX;
          if (measuring) runtime.performance.End(nullptr);
          SetStatus("Game TAA: private resource creation failed");
          return {};
        }
        const D3D11_VIEWPORT whole_viewport = {
            .Width = static_cast<float>(output_width),
            .Height = static_cast<float>(output_height),
            .MaxDepth = 1.f,
        };
        const D3D11_RECT whole_scissor = {.right = static_cast<LONG>(output_width), .bottom = static_cast<LONG>(output_height)};
        std::array<D3D11_RECT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_scissors = {};
        UINT game_scissor_count = static_cast<UINT>(game_scissors.size());
        context->RSGetScissorRects(&game_scissor_count, game_scissors.data());
        ID3D11RenderTargetView* outputs[] = {runtime.taa_full.rtv.Get()};
        context->OMSetRenderTargets(1, outputs, nullptr);
        context->RSSetViewports(1, &whole_viewport);
        context->RSSetScissorRects(1, &whole_scissor);
        DrawAgain(context.Get(), command.arguments);
        context->RSSetViewports(1, &inputs.viewport);
        context->RSSetScissorRects(game_scissor_count, game_scissors.data());
        upscaled_frame.store(frame);
        if (!upscale_traced.exchange(true)) {
          trace_requested.store(true);
        }
        CaptureFrame(inputs);
      } else {
        DrawAgain(context.Get(), command.arguments);
      }
    }
    FinishFrame(inputs);
    return {.bypass = !upscaling};
  }
};

void Reset() {
  const std::lock_guard lock(runtime_mutex);
  display::watching.store(false);
  display::twins = {};
  display::prepared.reset();
  runtime = {};
  diagnostics.jitter_frames = 0;
  diagnostics.jitter_phases.store(0);
  diagnostics.logged = 0;
  diagnostics.restarts.store(0);
  diagnostics.skipped_frames.store(0);
  last_dlss_frame.store(UINT64_MAX);
  const std::unique_lock state_lock(state.mutex);
  state.claimed_frame = UINT64_MAX;
  state.completed = 0;
  state.performance = {};
}

// The upscaler at the place: `scene` as the pass there reads it. Hold runtime_mutex.
void UpscaleScene(ID3D11DeviceContext1* context, const FrameInputs& inputs, ID3D11ShaderResourceView* scene) {
  using namespace display;
  tried_frame = inputs.frame;
  const twattila::display_twins::Size render = {inputs.width, inputs.height};
  const twattila::display_twins::Size output = {inputs.output_width, inputs.output_height};
  const auto give_up = [&] {
    watching.store(false);
    if (inputs.measuring) runtime.performance.End(nullptr);
  };
  if (!twins.Begin(inputs.device.Get(), {.full_screen = __0x52594504, .copy = __0x52594509, .depth = __0x5259450D, .constants = __0x5259450E}, render,
                   output, game_resource, current_resource)) {
    SetStatus("Before the tone mapper: private resource creation failed");
    return give_up();
  }
  const std::array<ID3D11Resource*, 2> holders = {runtime.scene.resource, runtime.scene.copy};
  if (!twins.Learnt()) {
    // This frame stays the game's: its passes only show which textures they need.
    twins.Open(holders, runtime.output.resource.Get(), true);
    if (inputs.measuring) runtime.performance.End(nullptr);
    return;
  }
  twins.CopyFinite(context, scene, runtime.color.rtv.Get(), render);
  if (!EvaluateFrame(inputs, true)) {
    watching.store(false);
    return;
  }
  runtime.performance.Mark(context);
  twins.Open(holders, runtime.output.resource.Get(), false);
  result_frame.store(inputs.frame);
  // For the TAA, which would have read the same.
  runtime.scene.last_depth = inputs.depth;
  runtime.scene.last_velocity = inputs.velocity;
  runtime.scene.last_camera = inputs.current_camera;
  if (output != render) {
    upscaled_frame.store(inputs.frame);
    CaptureFrame(inputs);
  }
  FinishFrame(inputs);
}

// A command from the place on: true when its inputs and targets are swapped (display::twins' Restore after it).
bool FollowScene(ID3D11DeviceContext1* context, twattila::display_twins::Command* command) {
  using namespace display;
  const std::lock_guard runtime_lock(runtime_mutex);
  if (!twins.IsOpen()) {
    if (prepared == nullptr || command->compute || command->shader == SCENE_COPY_SHADER) return false;
    ComPtr<ID3D11ShaderResourceView> scene;
    for (UINT slot = 0; slot < command->pixel.inputs.size() && scene == nullptr; ++slot) {
      if (!command->pixel.inputs.test(slot)) continue;
      ComPtr<ID3D11ShaderResourceView> view;
      context->PSGetShaderResources(slot, 1, view.GetAddressOf());
      if (ID3D11Resource* const texture = GameTexture(view.Get());
          texture != nullptr && (texture == runtime.scene.resource || texture == runtime.scene.copy)) {
        scene = view;
      }
    }
    if (scene == nullptr) return false;
    const std::unique_ptr<FrameInputs> inputs = std::move(prepared);
    UpscaleScene(context, *inputs, scene.Get());
    if (!twins.IsOpen()) return false;
  }
  const auto known = std::ranges::find(PASSES, command->shader, &Pass::shader);
  command->pass = (known != PASSES.end()) ? &*known : nullptr;
  if (!twins.Scaled() && std::ranges::find(POST_SHADERS, command->shader) != POST_SHADERS.end()) command->pass = &POST_AT_FULL_SIZE;
  return twins.Swap(context, *command);
}

// The bound shaders of a command, for FollowScene.
template <typename Context>
bool FollowCommand(Context& command) {
  using Arguments = typename Context::ArgumentType;
  constexpr bool COMPUTE = std::is_same_v<Arguments, command_action::DispatchArguments>;
  const auto context = ImmediateContext(command.cmd_list);
  if (!context) return false;
  const auto pipeline = [&](reshade::api::pipeline_stage stage) {
    return renodx::utils::state::GetBoundShaderPipeline(command.cmd_list, stage, &command.bound_state_cache).handle;
  };
  const auto hash = [&](reshade::api::pipeline_stage stage) {
    const auto* info = renodx::utils::state::GetBoundPipelineInfo(command.cmd_list, stage, &command.bound_state_cache);
    if (info == nullptr) return 0u;
    for (const auto& details : info->shader_details) {
      if (details.stage == stage) return details.shader_hash;
    }
    return 0u;
  };
  constexpr auto MAIN_STAGE = COMPUTE ? reshade::api::pipeline_stage::compute_shader : reshade::api::pipeline_stage::pixel_shader;
  twattila::display_twins::Command followed = {
      .shader = hash(MAIN_STAGE),
      .pixel = twattila::display_twins::DeclaredBy(pipeline(MAIN_STAGE)),
      .compute = COMPUTE,
  };
  if constexpr (COMPUTE) {
    followed.groups = {&command.arguments.group_count_x, &command.arguments.group_count_y, &command.arguments.group_count_z};
  } else {
    followed.vertex = twattila::display_twins::DeclaredBy(pipeline(reshade::api::pipeline_stage::vertex_shader));
    if (std::ranges::find(display::SCREEN_SIZE_VERTEX_SHADERS, hash(reshade::api::pipeline_stage::vertex_shader)) != display::SCREEN_SIZE_VERTEX_SHADERS.end()) {
      followed.vertex_constants = display::SCREEN_SIZE;
    }
    if constexpr (std::is_same_v<Arguments, command_action::DrawArguments>) followed.vertex_count = &command.arguments.vertex_count;
  }
  return FollowScene(context.Get(), &followed);
}

template <typename Context>
void RestoreFollowed(Context& drawn, const void*) {
  const auto context = ImmediateContext(drawn.cmd_list);
  if (!context) return;
  const std::lock_guard runtime_lock(runtime_mutex);
  display::twins.Restore(context.Get());
}

// Every command from the velocity pack to the end of the frame, before the callbacks of its own shader: the first that reads the
// finished scene is the place, those after it follow the upscaler's result.
constexpr auto OnSceneCommand = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>
                && !std::is_same_v<Arguments, command_action::DispatchArguments>) {
    return {};
  } else {
    if (!display::watching.load(std::memory_order_relaxed)
        || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11 || !FollowCommand(command)) {
      return {};
    }
    return {.replay = true, .finalize_callback = RestoreFollowed<Context>};
  }
};

// The game's velocity pack, before its motion blur: the upscaler's depth and motion with its vertex stage and constants, which
// are the TAA's.
constexpr auto OnVelocityPackDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (std::is_same_v<Arguments, command_action::DrawArguments> || std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    if (!PlacedBefore() || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device()) return {};
      frame = state.frame;
    }
    const std::lock_guard runtime_lock(runtime_mutex);
    if (display::tried_frame == frame || runtime.scene.view == nullptr) return {};
    std::optional<FrameInputs> inputs = PrepareFrame<Place::VELOCITY_PACK>(command, frame, true, false);
    if (!inputs) return {};
    inputs->saved.reset();
    display::prepared = std::make_unique<FrameInputs>(std::move(*inputs));
    display::watching.store(true);
  }
  return {};
};

// The first passes that can read the finished scene, in a frame without the velocity pack.
constexpr auto OnFirstSceneReader = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (display::watching.load(std::memory_order_relaxed) || !PlacedBefore()
        || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) {
      return {};
    }
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device()) return {};
      frame = state.frame;
    }
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    {
      const std::lock_guard runtime_lock(runtime_mutex);
      if (display::tried_frame == frame || runtime.scene.view == nullptr) return {};
      ComPtr<ID3D11ShaderResourceView> view;
      context->PSGetShaderResources(0, 1, view.GetAddressOf());
      if (ID3D11Resource* const texture = display::GameTexture(view.Get());
          texture == nullptr || (texture != runtime.scene.resource && texture != runtime.scene.copy)) {
        return {};
      }
      std::optional<FrameInputs> inputs = PrepareFrame<Place::SCENE>(command, frame, true, false);
      display::tried_frame = frame;
      if (!inputs) return {};
      inputs->saved.reset();
      display::prepared = std::make_unique<FrameInputs>(std::move(*inputs));
      display::watching.store(true);
    }
    if (!FollowCommand(command)) return {};
    return {.replay = true, .finalize_callback = RestoreFollowed<Context>};
  }
};

// Which texture the finished scene is, from the tone mapper that reads it, for the next frame; its exposure after it.
constexpr auto OnTonemapDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  if (!PlacedBefore() || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  const auto context = ImmediateContext(command.cmd_list);
  if (!context) return {};
  ComPtr<ID3D11ShaderResourceView> scene;
  context->PSGetShaderResources(0, 1, scene.GetAddressOf());
  if (scene == nullptr) return {};
  {
    const std::lock_guard runtime_lock(runtime_mutex);
    ComPtr<ID3D11Resource> texture;
    scene->GetResource(texture.GetAddressOf());
    if (!display::Open() || !display::twins.Owns(texture.Get())) {
      runtime.scene.resource = display::GameTexture(scene.Get());
      runtime.scene.view = scene;
    }
  }
  if (!upscaling::CurrentUse().scene_exposure) return {};
  return {.post_callback = [](Context& drawn, const void*) {
    const auto context = ImmediateContext(drawn.cmd_list);
    if (!context) return;
    const std::lock_guard runtime_lock(runtime_mutex);
    if (runtime.exposure_shader == nullptr) return;
    ComPtr<ID3D11ShaderResourceView> luminance;
    context->PSGetShaderResources(1, 1, luminance.GetAddressOf());
    talesofarise::dlss::ConstantBinding batch;
    context->PSGetConstantBuffers1(0, 1, batch.buffer.GetAddressOf(), &batch.first, &batch.count);
    if (luminance == nullptr || batch.buffer == nullptr) return;
    D3D11_BUFFER_DESC desc = {};
    batch.buffer->GetDesc(&desc);
    const bool whole = batch.first == 0 && batch.count * 16 >= desc.ByteWidth;
    const talesofarise::dlss::ContextStateScope scope(context.Get(), runtime.private_state.Get());
    context->CSSetShader(runtime.exposure_shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers1(0, 1, batch.buffer.GetAddressOf(), (whole ? nullptr : &batch.first), (whole ? nullptr : &batch.count));
    context->CSSetShaderResources(1, 1, luminance.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, runtime.exposure.uav.GetAddressOf(), nullptr);
    context->Dispatch(1, 1, 1);
  }};
};

// The game's copy of the scene, which its motion blur reads (other copies too: its source tells).
constexpr auto OnSceneCopyDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  if (!PlacedBefore() || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11 || display::Open()) return {};
  const auto context = ImmediateContext(command.cmd_list);
  if (!context) return {};
  ComPtr<ID3D11ShaderResourceView> source;
  context->PSGetShaderResources(0, 1, source.GetAddressOf());
  ComPtr<ID3D11RenderTargetView> target;
  context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  const std::lock_guard runtime_lock(runtime_mutex);
  if (source != nullptr && target != nullptr && display::GameTexture(source.Get()) == runtime.scene.resource) {
    runtime.scene.copy = display::GameTexture(target.Get());
  }
  return {};
};

// The game's TAA (both permutations) of a frame the upscaler ran before the tone mapper: left out, its target holds the picture
// it would have read. The first frame without a result after one with: its history was not written, so its colour is copied.
constexpr auto OnTaaBehindUpscaler = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (!PlacedBefore() || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device()) return {};
      frame = state.frame;
    }
    taa_frame.store(frame, std::memory_order_relaxed);
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    ComPtr<ID3D11ShaderResourceView> color;
    context->PSGetShaderResources((command.matched_shader_hash == TAA_SHADER) ? 4 : 0, 1, color.GetAddressOf());
    ComPtr<ID3D11ShaderResourceView> depth;
    context->PSGetShaderResources(2, 1, depth.GetAddressOf());
    ComPtr<ID3D11ShaderResourceView> velocity;
    context->PSGetShaderResources(3, 1, velocity.GetAddressOf());
    ComPtr<ID3D11RenderTargetView> target;
    context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
    std::optional<Camera> bound;
    {
      ComPtr<ID3D11Buffer> per_frame;
      UINT first = 0;
      UINT count = 0;
      context->VSGetConstantBuffers1(2, 1, per_frame.GetAddressOf(), &first, &count);
      if (std::array<std::byte, 7 * 16> bytes; per_frame != nullptr && count >= 7) {
        rysesonofrome::dlss::constants::Watch(per_frame.Get(), (first + 7) * 16);
        if (rysesonofrome::dlss::constants::Read(per_frame.Get(), uint64_t{first} * 16, bytes)) bound = ReadCamera(bytes);
      }
    }
    const std::lock_guard runtime_lock(runtime_mutex);
    auto& scene = runtime.scene;
    const bool result = display::result_frame.load() == frame;
    if (result && scene.last_depth != nullptr
        && (display::GameTexture(scene.last_depth.Get()) != display::GameTexture(depth.Get())
            || display::GameTexture(scene.last_velocity.Get()) != display::GameTexture(velocity.Get())
            || (bound && scene.last_camera && bound->position != scene.last_camera->position))) {
      // Not what the upscaler took: its history starts again.
      runtime.last_frame = UINT64_MAX;
    }
    scene.last_depth = depth;
    scene.last_velocity = velocity;
    if (!result && bound) scene.last_camera = bound;
    if (color == nullptr || target == nullptr) return {};
    if (result) {
      ComPtr<ID3D11Resource> target_resource;
      target->GetResource(target_resource.GetAddressOf());
      ComPtr<ID3D11Resource> color_resource;
      color->GetResource(color_resource.GetAddressOf());
      display::twins.Alias(target_resource.Get(), color_resource.Get());
      return {.bypass = true};
    }
    if (frame == 0 || last_dlss_frame.load() != frame - 1 || runtime.smaa_shader == nullptr) return {};
    ComPtr<ID3D11PixelShader> game_shader;
    context->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    ComPtr<ID3D11ShaderResourceView> game_input;
    context->PSGetShaderResources(1, 1, game_input.GetAddressOf());
    context->PSSetShader(runtime.smaa_shader.Get(), nullptr, 0);
    context->PSSetShaderResources(1, 1, color.GetAddressOf());
    DrawAgain(context.Get(), command.arguments);
    context->PSSetShaderResources(1, 1, game_input.GetAddressOf());
    context->PSSetShader(game_shader.Get(), nullptr, 0);
    return {.bypass = true};
  }
};

// Clears and copies of game textures from the place on, before the resource upgrades take them (their clones).
bool OnClearTarget(reshade::api::command_list* cmd_list, reshade::api::resource_view view, const float color[4], uint32_t rect_count,
                   const reshade::api::rect* rects) {
  if (!display::watching.load(std::memory_order_relaxed)) return false;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return false;
  std::vector<D3D11_RECT> boxes;
  for (const auto& rect : std::span(rects, rects != nullptr ? rect_count : 0u)) boxes.push_back({rect.left, rect.top, rect.right, rect.bottom});
  const std::lock_guard runtime_lock(runtime_mutex);
  display::twins.OnClear(context.Get(), reinterpret_cast<ID3D11RenderTargetView*>(view.handle), color, boxes);
  return false;
}

bool OnCopyTexture(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource target) {
  if (!display::watching.load(std::memory_order_relaxed)) return false;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return false;
  const std::lock_guard runtime_lock(runtime_mutex);
  return display::twins.OnCopy(context.Get(), reinterpret_cast<ID3D11Resource*>(source.handle), reinterpret_cast<ID3D11Resource*>(target.handle), nullptr, 0, 0);
}

bool OnCopyTextureBox(reshade::api::command_list* cmd_list, reshade::api::resource source, uint32_t source_subresource,
                      const reshade::api::subresource_box* source_box, reshade::api::resource target, uint32_t target_subresource,
                      const reshade::api::subresource_box* target_box, reshade::api::filter_mode) {
  if (!display::watching.load(std::memory_order_relaxed) || source_subresource != 0 || target_subresource != 0) return false;
  const auto context = ImmediateContext(cmd_list);
  if (!context) return false;
  D3D11_BOX box = {.back = 1};
  if (source_box != nullptr) {
    box = {static_cast<UINT>(source_box->left), static_cast<UINT>(source_box->top), 0, static_cast<UINT>(source_box->right), static_cast<UINT>(source_box->bottom), 1};
  }
  const std::lock_guard runtime_lock(runtime_mutex);
  return display::twins.OnCopy(context.Get(), reinterpret_cast<ID3D11Resource*>(source.handle), reinterpret_cast<ID3D11Resource*>(target.handle),
                               (source_box != nullptr ? &box : nullptr), (target_box != nullptr ? static_cast<UINT>(target_box->left) : 0u),
                               (target_box != nullptr ? static_cast<UINT>(target_box->top) : 0u));
}

// The game's motion draws of its blended objects, before its TAA: the hair's first into the upscalers' motion
// (hair_motion.hpp). The draw itself is for the game's motion blur of objects: left out while the player has that off.
constexpr auto OnHairMotionDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    using rysesonofrome::hair_motion::SHADERS;
    int* const setting = motion_blur_setting.load();
    const command_action::CallbackResult<Context> result = {
        .bypass = setting != nullptr
                  && std::atomic_ref<int>(*setting).load(std::memory_order_relaxed) < rysesonofrome::hair_motion::MOTION_BLUR_OBJECTS,
    };
    const auto shader = std::ranges::find(SHADERS, command.matched_shader_hash);
    if (shader == SHADERS.end() || requested_mode.load() == AAMode::OFF
        || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) {
      return result;
    }
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device()) return result;
      frame = state.frame;
    }
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return result;
    const std::lock_guard runtime_lock(runtime_mutex);
    const std::string_view missed = rysesonofrome::hair_motion::DrawHair(
        context.Get(), &runtime.hair, {__0x52594507, __0x52594508}, static_cast<size_t>(shader - SHADERS.begin()), frame,
        [&] { DrawAgain(context.Get(), command.arguments); });
    static std::vector<std::string_view> logged;  // each answer once
    if (std::ranges::find(logged, missed) == logged.end()) {
      logged.push_back(missed);
      renodx::utils::log::i("[Ryse DLSS] frame ", frame, ": the blended hair's motion ",
                            (missed.empty() ? "goes to the upscaler" : "is left out: "), missed);
    }
    return result;
  }
};

constexpr auto OnSmaaDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (requested_mode.load() == AAMode::OFF
        || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device()) return {};
      frame = state.frame;
    }
    if (PlacedBefore()) {
      // The upscaler ran before the tone mapper this frame: its target holds the tone mapper's picture.
      if (display::result_frame.load() != frame) return {};
      if (command.matched_shader_hash != SMAA_BLEND_SHADER) return {.bypass = true};
      const auto context = ImmediateContext(command.cmd_list);
      if (!context) return {};
      ComPtr<ID3D11ShaderResourceView> color;
      context->PSGetShaderResources(1, 1, color.GetAddressOf());
      ComPtr<ID3D11RenderTargetView> target;
      context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
      if (color == nullptr || target == nullptr) return {};
      ComPtr<ID3D11Resource> color_resource;
      color->GetResource(color_resource.GetAddressOf());
      ComPtr<ID3D11Resource> target_resource;
      target->GetResource(target_resource.GetAddressOf());
      const std::lock_guard runtime_lock(runtime_mutex);
      display::twins.Alias(target_resource.Get(), color_resource.Get());
      return {.bypass = true};
    }
    // DLSS replaced this frame's or the last frame's TAA.
    if (const uint64_t last = last_dlss_frame.load(); last == UINT64_MAX || frame > last + 1) return {};
    if (command.matched_shader_hash != SMAA_BLEND_SHADER) return {.bypass = true};

    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    ComPtr<ID3D11ShaderResourceView> color;
    context->PSGetShaderResources(1, 1, color.GetAddressOf());
    if (!color) return {};
    const std::lock_guard runtime_lock(runtime_mutex);
    if (!runtime.smaa_shader) return {};
    ComPtr<ID3D11PixelShader> game_shader;
    context->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    context->PSSetShader(runtime.smaa_shader.Get(), nullptr, 0);
    DrawAgain(context.Get(), command.arguments);
    context->PSSetShader(game_shader.Get(), nullptr, 0);
    return {.bypass = true};
  }
};

void ReleaseGameDrawShaders() {
  const std::unique_lock lock(game_draw_shaders.mutex);
  game_draw_shaders.trace.Reset();
  game_draw_shaders.constants.Reset();
  game_draw_shaders.tiled_lights.Reset();
  game_draw_shaders.tiled_lights_sun.Reset();
  game_draw_shaders.game_lighting.Reset();
  game_draw_shaders.game_reflections.Reset();
  game_draw_shaders.reflections_unbound = false;
  game_draw_shaders.device.Reset();
}

// game_draw_shaders on the context's device, made again when the device changes; false if they could not be made.
// Hold game_draw_shaders.mutex.
bool PrepareGameDrawShaders(ID3D11DeviceContext* context) {
  auto& shaders = game_draw_shaders;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (shaders.device != device) {
    shaders.device = device;
    const D3D11_BUFFER_DESC desc = {
        .ByteWidth = sizeof(ReflectionConstants),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    const auto& tiled_lights = rysesonofrome::tiled_lights_cs::CODE;
    const auto& tiled_lights_sun = rysesonofrome::tiled_lights_488bf732_cs::CODE;
    shaders.failed =
        FAILED(device->CreatePixelShader(__0x52594506.data(), __0x52594506.size(), nullptr, shaders.trace.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&desc, nullptr, shaders.constants.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateComputeShader(tiled_lights.data(), tiled_lights.size(), nullptr, shaders.tiled_lights.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateComputeShader(tiled_lights_sun.data(), tiled_lights_sun.size(), nullptr,
                                              shaders.tiled_lights_sun.ReleaseAndGetAddressOf()));
    shaders.constants_quality = 0;
    if (shaders.failed) {
      renodx::utils::log::w("[Ryse DLSS] Could not create the addon's reflection / lighting shaders: the game's draws.");
    }
  }
  return !shaders.failed;
}

// Screen-space reflections above the in-game item: the game's trace drawn with the addon's shader, the game's other
// bindings and the item's constants in b12 (the game's shader and b12 put back after).
constexpr auto OnReflectionDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    const int quality = reflection_quality.load(std::memory_order_relaxed);
    if (quality == 0 || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    auto& shaders = game_draw_shaders;
    const std::unique_lock lock(shaders.mutex);
    if (!PrepareGameDrawShaders(context.Get())) return {};
    if (shaders.constants_quality != quality) {
      context->UpdateSubresource(shaders.constants.Get(), 0, nullptr, &REFLECTION_QUALITIES[quality], 0, 0);
      shaders.constants_quality = quality;
    }
    ComPtr<ID3D11PixelShader> game_shader;
    context->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    ComPtr<ID3D11Buffer> game_constants;
    context->PSGetConstantBuffers(12, 1, game_constants.GetAddressOf());
    ID3D11Buffer* constants[] = {shaders.constants.Get()};
    context->PSSetShader(shaders.trace.Get(), nullptr, 0);
    context->PSSetConstantBuffers(12, 1, constants);
    DrawAgain(context.Get(), command.arguments);
    ID3D11Buffer* restored[] = {game_constants.Get()};
    context->PSSetConstantBuffers(12, 1, restored);
    context->PSSetShader(game_shader.Get(), nullptr, 0);
    return {.bypass = true};
  }
};

// The raised light limit (while particle_counts applies it): the game's tiled lighting dispatched with the addon's cs,
// with the game's bindings: the cs swapped in and the dispatch replayed (the HDR addon's passes before and after it
// still run), the game's cs put back after. Without the game's screen-space reflections (its cs has no t6) also while the
// traced reflections or the specular occlusion are bound there (ray_tracing.hpp BindLightingInputs, before this
// callback); without them t6 is unbound for the dispatch: a sample of nothing is 0, its share of the light too, so the
// probes' reflections stay as the game's cs has them (test/tw_ryse_tiled_lights).
constexpr auto OnLightingDispatch = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DispatchArguments>) {
    return {};
  } else {
    const uint32_t shader_hash = command.matched_shader_hash;
    const bool no_reflections = shader_hash == TILED_LIGHTING_NO_REFLECTIONS_SHADER;
    const bool reflections_bound = no_reflections && rysesonofrome::ray_tracing::LightingReflectionsBound();
    if (!(rysesonofrome::particle_counts::RaisedLightsActive() || reflections_bound)
        || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) {
      return {};
    }
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    const std::unique_lock lock(game_draw_shaders.mutex);
    if (!PrepareGameDrawShaders(context.Get())) return {};
    game_draw_shaders.game_lighting.Reset();
    context->CSGetShader(game_draw_shaders.game_lighting.GetAddressOf(), nullptr, nullptr);
    const auto& lighting = ((shader_hash == TILED_LIGHTING_SUN_SHADER) ? game_draw_shaders.tiled_lights_sun : game_draw_shaders.tiled_lights);
    context->CSSetShader(lighting.Get(), nullptr, 0);
    game_draw_shaders.reflections_unbound = no_reflections && !reflections_bound;
    if (game_draw_shaders.reflections_unbound) {
      game_draw_shaders.game_reflections.Reset();
      context->CSGetShaderResources(6, 1, game_draw_shaders.game_reflections.GetAddressOf());
      ID3D11ShaderResourceView* none = nullptr;
      context->CSSetShaderResources(6, 1, &none);
    }
    return {
        .post_callback = [](Context& dispatched, const void*) {
          const auto context = ImmediateContext(dispatched.cmd_list);
          if (!context) return;
          const std::unique_lock lock(game_draw_shaders.mutex);
          context->CSSetShader(game_draw_shaders.game_lighting.Get(), nullptr, 0);
          game_draw_shaders.game_lighting.Reset();
          if (!game_draw_shaders.reflections_unbound) return;
          ID3D11ShaderResourceView* reflections = game_draw_shaders.game_reflections.Get();
          context->CSSetShaderResources(6, 1, &reflections);
          game_draw_shaders.game_reflections.Reset();
          game_draw_shaders.reflections_unbound = false;
        },
        .replay = true,
    };
  }
};

// The post pass of a frame DLSS upscaled (POST_SHADERS): drawn first at the display size into the addon's post_full,
// with NVIDIA's result (taa_full, in the view the game's t0 has), the addon's full-screen triangle (texture coordinates
// 0-1) and the game's pixel shader and other bindings (its lens flares t5, at the render size, are filtered up). Then
// the game's own draw at the render size.
constexpr auto OnPostDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    uint64_t frame;
    bool upscaled;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device()) return {};
      upscaled = upscaled_frame.load() == state.frame;
      frame = state.frame;
    }
    // Native size: frame generation's HUD-less image from the game's post pass, after it.
    if (!upscaled) {
      if (!twattila::frame_generation::Wanted()) return {};
      return {.post_callback = [](Context& drawn, const void*) {
        const auto context = ImmediateContext(drawn.cmd_list);
        if (!context) return;
        ComPtr<ID3D11RenderTargetView> target;
        context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
        if (!target) return;
        ComPtr<ID3D11Resource> resource;
        target->GetResource(resource.GetAddressOf());
        ComPtr<ID3D11Texture2D> texture;
        uint64_t frame;
        {
          const std::shared_lock lock(state.mutex);
          frame = state.frame;
        }
        const std::lock_guard runtime_lock(runtime_mutex);
        if (runtime.generation_frame == frame && SUCCEEDED(resource.As(&texture))) {
          twattila::frame_generation::KeepFrame(context.Get(), texture.Get(), runtime.generation);
        }
      }};
    }
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
    ComPtr<ID3D11DepthStencilView> game_depth;
    {
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> pointers = {};
      context->OMGetRenderTargets(static_cast<UINT>(pointers.size()), pointers.data(), game_depth.GetAddressOf());
      for (uint32_t index = 0; index < game_targets.size(); ++index) game_targets[index].Attach(pointers[index]);
    }
    ComPtr<ID3D11ShaderResourceView> game_input;
    context->PSGetShaderResources(0, 1, game_input.GetAddressOf());
    if (!game_targets[0] || !game_input) return {};
    ComPtr<ID3D11Resource> target_resource;
    game_targets[0]->GetResource(target_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> target_texture;
    if (FAILED(target_resource.As(&target_texture))) return {};
    D3D11_TEXTURE2D_DESC target_desc = {};
    target_texture->GetDesc(&target_desc);
    D3D11_RENDER_TARGET_VIEW_DESC target_view = {};
    game_targets[0]->GetDesc(&target_view);
    D3D11_SHADER_RESOURCE_VIEW_DESC input_view = {};
    game_input->GetDesc(&input_view);

    const std::lock_guard runtime_lock(runtime_mutex);
    // Before the tone mapper: its picture at the display's size, and the lens flares' (t5), whose game textures hold nothing now.
    const bool before = display::result_frame.load() == frame;
    ComPtr<ID3D11ShaderResourceView> full_input;
    ComPtr<ID3D11ShaderResourceView> full_flares;
    ComPtr<ID3D11ShaderResourceView> game_flares;
    if (before) {
      full_input = display::twins.Follow(game_input.Get());
      context->PSGetShaderResources(LENS_FLARE_SLOT, 1, game_flares.GetAddressOf());
      full_flares = display::twins.Follow(game_flares.Get());
      if (full_input == nullptr) return {};
    } else if (!runtime.taa_full.resource || !EnsureView(runtime.device.Get(), input_view.Format, &runtime.taa_full)) {
      return {};
    } else {
      full_input = runtime.taa_full.srv;
    }
    if (!runtime.fullscreen_shader) return {};
    ComPtr<ID3D11Resource> full_resource;
    full_input->GetResource(full_resource.GetAddressOf());
    const D3D11_TEXTURE2D_DESC full_desc = {.Width = runtime.output_width, .Height = runtime.output_height};
    if (!EnsureTexture(runtime.device.Get(), target_desc.Format, full_desc.Width, full_desc.Height, target_view.Format,
                          &runtime.post_full)) {
      return {};
    }

    // The game's vertex stage, topology, viewports, scissors, targets and t0, restored after the draw.
    ComPtr<ID3D11VertexShader> game_vertex_shader;
    context->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
    D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    context->IAGetPrimitiveTopology(&game_topology);
    std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
    UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
    context->RSGetViewports(&game_viewport_count, game_viewports.data());
    std::array<D3D11_RECT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_scissors = {};
    UINT game_scissor_count = static_cast<UINT>(game_scissors.size());
    context->RSGetScissorRects(&game_scissor_count, game_scissors.data());

    const D3D11_VIEWPORT whole_viewport = {
        .Width = static_cast<float>(full_desc.Width),
        .Height = static_cast<float>(full_desc.Height),
        .MaxDepth = 1.f,
    };
    const D3D11_RECT whole_scissor = {.right = static_cast<LONG>(full_desc.Width), .bottom = static_cast<LONG>(full_desc.Height)};
    ID3D11RenderTargetView* outputs[] = {runtime.post_full.rtv.Get()};
    ID3D11ShaderResourceView* inputs[] = {full_input.Get()};
    context->VSSetShader(runtime.fullscreen_shader.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->RSSetViewports(1, &whole_viewport);
    context->RSSetScissorRects(1, &whole_scissor);
    context->OMSetRenderTargets(1, outputs, nullptr);
    context->PSSetShaderResources(0, 1, inputs);
    if (full_flares != nullptr) context->PSSetShaderResources(LENS_FLARE_SLOT, 1, full_flares.GetAddressOf());
    context->Draw(3, 0);
    if (full_flares != nullptr) context->PSSetShaderResources(LENS_FLARE_SLOT, 1, game_flares.GetAddressOf());
    if (runtime.generation_frame == frame) {
      twattila::frame_generation::KeepFrame(context.Get(), runtime.post_full.resource.Get(), runtime.generation);
    }
    {
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> pointers = {};
      for (uint32_t index = 0; index < pointers.size(); ++index) pointers[index] = game_targets[index].Get();
      ID3D11ShaderResourceView* game_inputs[] = {game_input.Get()};
      context->OMSetRenderTargets(static_cast<UINT>(pointers.size()), pointers.data(), game_depth.Get());
      context->PSSetShaderResources(0, 1, game_inputs);
    }
    context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(game_topology);
    context->RSSetViewports(game_viewport_count, game_viewports.data());
    context->RSSetScissorRects(game_scissor_count, game_scissors.data());
    if (const uint64_t captured = capture_frame.load(); captured == frame || captured + 1 == frame) {
      const std::string_view next = (captured == frame ? "" : "_next");
      if (captured == frame) {
        D3D11_SHADER_RESOURCE_VIEW_DESC full_view = {};
        full_input->GetDesc(&full_view);
        CaptureTexture(context.Get(), full_resource.Get(), full_view.Format, "post_input", 1.f, 0.f, 1.f);
      }
      context->PSGetShaderResources(LENS_FLARE_SLOT, 1, game_flares.ReleaseAndGetAddressOf());
      if (full_flares != nullptr) game_flares = full_flares;
      if (game_flares) {
        D3D11_SHADER_RESOURCE_VIEW_DESC flare_view = {};
        game_flares->GetDesc(&flare_view);
        ComPtr<ID3D11Resource> flare_resource;
        game_flares->GetResource(flare_resource.GetAddressOf());
        CaptureTexture(context.Get(), flare_resource.Get(), flare_view.Format, std::format("lens_flares{}", next), 1.f, 0.f, 1.f / 2.2f);
      }
      CaptureTexture(context.Get(), runtime.post_full.resource.Get(), target_view.Format,
                     std::format("post_output_{:08X}{}", command.matched_shader_hash, next), 1.f, 0.f, 1.f);
    }
    post_drawn_frame.store(frame);
    return {.bypass = before};
  }
};

// The native upscale of a frame whose post pass was drawn at the display size: that result copied 1:1 instead
// (0x52594503: Load of t1), into the back buffer, where the game's UI follows. Otherwise the game's own.
constexpr auto OnUpscaleDraw = []<typename Context>(Context& command) -> command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, command_action::DrawArguments>
                && !std::is_same_v<Arguments, command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    uint64_t frame;
    {
      const std::shared_lock lock(state.mutex);
      if (state.device != command.cmd_list->get_device() || post_drawn_frame.load() != state.frame) return {};
      frame = state.frame;
    }
    const auto context = ImmediateContext(command.cmd_list);
    if (!context) return {};
    ComPtr<ID3D11RenderTargetView> target;
    context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
    if (!target) return {};
    ComPtr<ID3D11Resource> target_resource;
    target->GetResource(target_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> target_texture;
    if (FAILED(target_resource.As(&target_texture))) return {};
    D3D11_TEXTURE2D_DESC target_desc = {};
    target_texture->GetDesc(&target_desc);
    D3D11_VIEWPORT viewport = {};
    UINT viewport_count = 1;
    context->RSGetViewports(&viewport_count, &viewport);

    const std::lock_guard runtime_lock(runtime_mutex);
    if (!runtime.post_full.resource || !runtime.smaa_shader) return {};
    D3D11_TEXTURE2D_DESC full_desc = {};
    runtime.post_full.resource->GetDesc(&full_desc);
    D3D11_RENDER_TARGET_VIEW_DESC full_view = {};
    runtime.post_full.rtv->GetDesc(&full_view);
    // The stored values: the game's upscale decodes sRGB, filters and encodes again.
    DXGI_FORMAT stored_format = full_view.Format;
    if (stored_format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && full_desc.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS) {
      stored_format = DXGI_FORMAT_R8G8B8A8_UNORM;
    } else if (stored_format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB && full_desc.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS) {
      stored_format = DXGI_FORMAT_B8G8R8A8_UNORM;
    }
    if (target_desc.Width != full_desc.Width || target_desc.Height != full_desc.Height || viewport_count != 1
        || viewport.TopLeftX != 0 || viewport.TopLeftY != 0 || viewport.Width != static_cast<float>(full_desc.Width)
        || viewport.Height != static_cast<float>(full_desc.Height)
        || !EnsureView(runtime.device.Get(), stored_format, &runtime.post_full)) {
      return {};
    }
    ComPtr<ID3D11PixelShader> game_shader;
    context->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    ComPtr<ID3D11ShaderResourceView> game_input;
    context->PSGetShaderResources(1, 1, game_input.GetAddressOf());
    ID3D11ShaderResourceView* inputs[] = {runtime.post_full.srv.Get()};
    context->PSSetShader(runtime.smaa_shader.Get(), nullptr, 0);
    context->PSSetShaderResources(1, 1, inputs);
    DrawAgain(context.Get(), command.arguments);
    ID3D11ShaderResourceView* game_inputs[] = {game_input.Get()};
    context->PSSetShaderResources(1, 1, game_inputs);
    context->PSSetShader(game_shader.Get(), nullptr, 0);
    shown_frame.store(frame);
    return {.bypass = true};
  }
};


// Debug: writes the captured stages (CaptureTexture) as PNGs next to the exe. Present thread.
void SaveCaptures() {
  const std::lock_guard lock(runtime_mutex);
  std::wstring exe(32768, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
  const auto folder = std::filesystem::path(exe).parent_path();
  ComPtr<ID3D11DeviceContext> context;
  if (runtime.device) {
    runtime.device->GetImmediateContext(context.GetAddressOf());
  }
  uint32_t saved = 0;
  for (const auto& capture : captures) {
    D3D11_TEXTURE2D_DESC desc = {};
    capture.texture.resource->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (!context || FAILED(runtime.device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) continue;
    context->CopyResource(staging.Get(), capture.texture.resource.Get());
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) continue;
    const size_t row_bytes = size_t{desc.Width} * 4;
    std::vector<uint8_t> pixels(row_bytes * desc.Height);
    for (uint32_t row = 0; row < desc.Height; ++row) {
      std::memcpy(pixels.data() + row * row_bytes, static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, row_bytes);
    }
    context->Unmap(staging.Get(), 0);
    if (renodx::utils::png::WriteRgba8(folder / std::format("ryse_capture_{}.png", capture.name), desc.Width, desc.Height, pixels)) {
      ++saved;
    }
  }
  capture_result = std::format("Saved {} of {} stages: {}", saved, captures.size(),
                               reinterpret_cast<const char*>((folder / "ryse_capture_*.png").u8string().c_str()));
  renodx::utils::log::i("[Ryse DLSS] ", capture_result);
  captures.clear();
}

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  Reset();
  // A saved DLSS on another vendor's GPU (DLSS starts on NVIDIA's only): XeSS on Intel, else FSR, saved (Attila's).
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(swapchain->get_device()->get_native()));
  if (upscaler.load() == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS) && !twattila::dlaa_bridge::OnNvidia()) {
    const auto fallback = static_cast<int>(twattila::dlaa_bridge::gpu_vendor.load() == 0x8086 ? twattila::dlaa_bridge::UPSCALER_XESS
                                                                                              : twattila::dlaa_bridge::UPSCALER_FSR);
    upscaler.store(fallback);
    reshade::set_config_value(nullptr, "Ryse AA", "Upscaler", fallback);
    renodx::utils::log::i("[Ryse DLSS] DLSS needs NVIDIA: the upscaler is ", UPSCALERS[fallback]);
  }
  const auto desc = swapchain->get_device()->get_resource_desc(swapchain->get_back_buffer(0));
  const std::unique_lock lock(state.mutex);
  state.device = swapchain->get_device();
  state.display_width = desc.texture.width;
  state.display_height = desc.texture.height;
}

// The game's render device: its particle vertex buffers are made after it, its particle threads start later
// (particle_counts.hpp).
void OnInitDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  rysesonofrome::particle_counts::Install();
#ifdef RYSE_ATTACK_PATTERNS
  if (save_attack_patterns.load()) {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    rysesonofrome::attack_patterns::SaveAtStart(std::filesystem::path(exe).parent_path() / L"ryse_attack_patterns");
  }
#endif
}

void OnDestroyDevice(reshade::api::device* device) {
  bool matching;
  {
    const std::unique_lock lock(state.mutex);
    matching = state.device == device;
    if (matching) state.device = nullptr;
  }
  if (matching) Reset();
  ReleaseGameDrawShaders();
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  twattila::frame_generation::OnDestroyDevice(native);
  twattila::reflex::OnDestroyDevice(native);
  // The bridge's objects after the ray tracing's (addon.cpp's handler runs first).
  twattila::dlaa_bridge::OnDestroyDevice(native);
}

// The frame is over: the game's own textures again.
void EndScene() {
  if (!display::watching.exchange(false)) return;
  const std::lock_guard runtime_lock(runtime_mutex);
  display::twins.End();
  // The place never came.
  if (display::prepared != nullptr && display::prepared->measuring) runtime.performance.End(nullptr);
  display::prepared.reset();
}

void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain, const reshade::api::rect*,
               const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  rysesonofrome::pixel_trace::OnPresent(queue);
  // The one-frame trace (Tales' frame_trace.hpp: ryse_frame_trace.txt): its button, or in a scripted run renodx_trace_now
  // next to the exe (looked for there only when the exe's folder changes).
  talesofarise::frame_trace::OnPresent("ryse");
  const auto mode = requested_mode.load();
  bool changed;
  bool missed;
  uint64_t closing_frame;
  {
    const std::unique_lock lock(state.mutex);
    if (state.device != swapchain->get_device()) return;
    changed = state.last_mode != mode;
    state.last_mode = mode;
    missed = state.claimed_frame != state.frame;
    if (upscaled_frame.load() == state.frame && shown_frame.load() != state.frame) {
      ++unshown_frames;
    }
    closing_frame = state.frame;
    ++state.frame;
    present_frame.store(state.frame, std::memory_order_relaxed);
  }
  EndScene();
  if (trace_requested.exchange(false)) {
    trace_lines.store(0);
    trace_frame.store(present_frame.load());
    renodx::utils::log::i("[Ryse DLSS trace] frame ", present_frame.load(), ", mode ", AA_MODES[static_cast<size_t>(mode)].name);
  }
  if (shadow_trace_frames.load() != 0) {
    const std::lock_guard lock(shadow_trace.mutex);
    for (const auto& [key, target] : shadow_trace.targets) {
      uint64_t texels = 0;
      std::string maps;
      for (const auto& [viewport, draws] : target.draws_per_viewport) {
        texels += static_cast<uint64_t>(viewport[2]) * static_cast<uint64_t>(viewport[3]);
        maps += std::format(" [{},{} {}x{}: {}]", viewport[0], viewport[1], viewport[2], viewport[3], draws);
      }
      const double used = 100.0 * static_cast<double>(texels) / std::max(1.0, static_cast<double>(target.width) * target.height);
      shadow_trace.file << std::format("frame {} | {} | {} maps, {:.1f}% |{}\n", shadow_trace.frame, target.description,
                                       target.draws_per_viewport.size(), used, maps);
    }
    shadow_trace.targets.clear();
    ++shadow_trace.frame;
    if (shadow_trace_frames.fetch_sub(1) == 1) {
      shadow_trace.file.close();
      renodx::utils::log::i("[Ryse DLSS] Shadow trace written (ryse_shadow_trace.txt).");
    }
  }
  if (options_measure.active) {
    const auto now = std::chrono::steady_clock::now();
    const std::array<double, 5> frame_values = {
        static_cast<double>(draw_counts.scene_draws.exchange(0)), static_cast<double>(draw_counts.scene_indices.exchange(0)),
        static_cast<double>(draw_counts.shadow_draws.exchange(0)), static_cast<double>(draw_counts.shadow_indices.exchange(0)),
        std::chrono::duration<double, std::milli>(now - options_measure.last_present).count()};
    options_measure.last_present = now;
    if (++options_measure.frame > MEASURE_SETTLE_FRAMES) {
      for (size_t index = 0; index < frame_values.size(); ++index) options_measure.sums[index] += frame_values[index];
    }
    if (options_measure.frame == MEASURE_SETTLE_FRAMES + MEASURE_FRAMES) {
      auto& option = quality_options[options_measure.option];
      const char* choice_name = ChoiceName(option, options_measure.choice);
      const auto& sums = options_measure.sums;
      options_measure.file << std::format("{} | {} | {:.0f} | {:.0f} | {:.0f} | {:.0f} | {:.2f}\n", option.label, choice_name,
                                          sums[0] / MEASURE_FRAMES, sums[1] / MEASURE_FRAMES, sums[2] / MEASURE_FRAMES,
                                          sums[3] / MEASURE_FRAMES, sums[4] / MEASURE_FRAMES);
      options_measure.sums = {};
      options_measure.frame = 0;
      // The next choice, else the next option (its own choice back first).
      if (++options_measure.choice < option.choice_count) {
        option.choice = options_measure.choice;
      } else {
        option.choice = options_measure.saved_choices[options_measure.option];
        options_measure.choice = 0;
        do {
          ++options_measure.option;
        } while (options_measure.option < quality_options.size()
                 && (std::string_view(quality_options[options_measure.option].key) == "EngineQuality"
                     || std::string_view(quality_options[options_measure.option].key) == "TexturePool"));
        if (options_measure.option < quality_options.size()) {
          quality_options[options_measure.option].choice = 0;
        } else {
          options_measure.active = false;
          counting_draws.store(false);
          options_measure.file.close();
          options_measure.result = "Done: ryse_options_measure.txt next to the exe. Your choices are back.";
        }
      }
    }
  }
  if (const bool wanted = trace_frame.load() == present_frame.load() || shadow_trace_frames.load() != 0 || counting_draws.load();
      wanted != debug_events) {
    debug_events = wanted;
    if (wanted) {
      reshade::register_event<reshade::addon_event::draw>(OnDraw);
      reshade::register_event<reshade::addon_event::draw_indexed>(OnDrawIndexed);
      reshade::register_event<reshade::addon_event::copy_resource>(OnTraceCopy);
      reshade::register_event<reshade::addon_event::copy_texture_region>(OnTraceCopyRegion);
    } else {
      reshade::unregister_event<reshade::addon_event::draw>(OnDraw);
      reshade::unregister_event<reshade::addon_event::draw_indexed>(OnDrawIndexed);
      reshade::unregister_event<reshade::addon_event::copy_resource>(OnTraceCopy);
      reshade::unregister_event<reshade::addon_event::copy_texture_region>(OnTraceCopyRegion);
    }
  }
  // The frame after the captured one ends here.
  if (const uint64_t captured = capture_frame.load(); captured != UINT64_MAX && closing_frame > captured) {
    capture_frame.store(UINT64_MAX);
    SaveCaptures();
  }
  if (changed) {
    Reset();
    unshown_frames.store(0);
  }
  if (mode == AAMode::OFF) {
    SetStatus("Off — original game TAA");
  } else if (missed || changed) {
    std::shared_lock lock(state.mutex);
    if (state.status.find(" active") != std::string::npos || changed) {
      lock.unlock();
      SetStatus("Waiting for the game's TAA: turn Temporal Anti-Aliasing on in the game's settings");
    }
  }

  // Renderer pins (renderer_pins) while DLSS / DLAA runs, once the game draws its world.
  if (taa_frame.load(std::memory_order_relaxed) != UINT64_MAX) {
    for (auto& pin : renderer_pins) {
      if (!pin.searched) {
        pin.searched = true;
        const auto take = [&pin](const auto& found) {
          pin.address = reinterpret_cast<int*>(found.value);
          pin.details = found.details;
          renodx::utils::log::i("[Ryse DLSS] ", found.details);
        };
        if (pin.game_float != nullptr) {
          take(rysesonofrome::engine_memory::FindStaticCvar<float>(pin.name));
        } else {
          take(rysesonofrome::engine_memory::FindStaticCvar<int>(pin.name));
        }
      }
      if (pin.address == nullptr) continue;
      const std::atomic_ref<int> value(*pin.address);
      const int current = value.load(std::memory_order_relaxed);
      const bool pinned = (mode != AAMode::OFF && !(pin.keep_game != nullptr && pin.keep_game->load()));
      if (pinned) {
        if (!pin.set) {
          pin.game_value = current;
          pin.set = true;
        }
        if (current != pin.value) {
          pin.game_value = current;  // also one the game sets meanwhile
          value.store(pin.value, std::memory_order_relaxed);
        }
      } else if (pin.set) {
        value.store(pin.game_value, std::memory_order_relaxed);
        pin.set = false;
      }
      if (pin.game_float != nullptr) {
        pin.game_float->store(pin.set ? std::bit_cast<float>(pin.game_value) : 0.f, std::memory_order_relaxed);
      }
    }
    if (mode != AAMode::OFF && !hair_motion_code.searched) {
      rysesonofrome::hair_motion::Find(&hair_motion_code);
      motion_blur_setting.store(hair_motion_code.motion_blur);
      renodx::utils::log::i("[Ryse DLSS] The game's code of its blended hair's motion: ", hair_motion_code.details);
    }
    if (const std::string became = rysesonofrome::hair_motion::Use(&hair_motion_code, mode != AAMode::OFF); !became.empty()) {
      renodx::utils::log::i("[Ryse DLSS] The game draws its blended hair's motion ", became,
                            (hair_motion_code.motion_blur != nullptr ? std::format(" (its Motion Blur is {})", *hair_motion_code.motion_blur) : ""));
    }
  }

  // Options the addon applies itself: screen-space reflections (the item, for the render thread: OnReflectionDraw) and
  // particles (the pool's size, found once the game draws its world; the factors, for the threads that start emitters).
  // Particle memory off: the particle options back to the in-game setting, saved.
  const bool game_draws = taa_frame.load(std::memory_order_relaxed) != UINT64_MAX;
  const bool particle_memory = ParticleMemoryChoice() != 0;
  for (auto& option : quality_options) {
    const std::string_view key = option.key;
    if (key == "Reflections") {
      reflection_quality.store(option.choice, std::memory_order_relaxed);
    }
    if (key == "ParticleMemory") {
      rysesonofrome::particle_counts::SetParticleMemory(static_cast<uint32_t>(option.values[option.choice]));
    }
    if (key == "LightLimit") {
      rysesonofrome::particle_counts::SetLightLimit(static_cast<uint32_t>(option.values[option.choice]));
    }
    for (const auto& [particle_key, kind] : PARTICLE_OPTIONS) {
      if (key != particle_key) continue;
      if (!particle_memory && option.choice != 0) {
        option.choice = 0;
        reshade::set_config_value(nullptr, "Ryse Game Settings", option.key, option.choice);
      }
      rysesonofrome::particle_counts::SetFactor(kind, option.values[option.choice]);
    }
  }
  if (game_draws) {
    rysesonofrome::particle_counts::FindParticlePool();
  }
  // The attack patterns were saved at this start: not again at the next one.
  if (save_attack_patterns.load() && rysesonofrome::attack_patterns::Saved() != 0) {
    save_attack_patterns.store(false);
    reshade::set_config_value(nullptr, "Ryse AA", "SaveAttackPatterns", false);
  }

  // Languages: as soon as the console exists (the menus too), when a choice changed.
  if (void* console = FindGameConsole(); console != nullptr) {
    for (auto& language : language_choices) {
      if (language.applied) continue;
      void* cvar = GetGameCvar(console, language.cvar);
      if (cvar == nullptr) continue;
      const char* current = (*reinterpret_cast<const char* (***)(void*)>(cvar))[CVAR_GET_STRING / sizeof(void*)](cvar);
      if (language.game_value.empty() && current != nullptr) language.game_value = current;
      const char* wanted = (language.choice == 0 ? language.game_value.c_str() : LANGUAGE_NAMES[language.choice]);
      if (wanted[0] != '\0' && (current == nullptr || _stricmp(current, wanted) != 0)) {
        (*reinterpret_cast<void (***)(void*, const char*)>(cvar))[CVAR_SET_STRING / sizeof(void*)](cvar, wanted);
        renodx::utils::log::i("[Ryse DLSS] ", language.cvar, ": ", (current != nullptr ? current : "(none)"), " -> ", wanted);
      }
      language.applied = true;
    }
  }

  if (void* console = ((game_draws && !test_cvars_set) ? FindGameConsole() : nullptr); console != nullptr) {
    test_cvars_set = true;
    std::array<char, 4096> value = {};
    const DWORD length = GetEnvironmentVariableA("RENODX_TW_CVARS", value.data(), static_cast<DWORD>(value.size()));
    for (const auto part : std::views::split(std::string_view(value.data(), (length < value.size() ? length : 0)), ';')) {
      const std::string_view pair(part.begin(), part.end());
      const size_t equals = pair.find('=');
      if (equals == std::string_view::npos) continue;
      const std::string name(pair.substr(0, equals));
      void* cvar = GetGameCvar(console, name.c_str());
      if (cvar == nullptr) {
        renodx::utils::log::w("[Ryse DLSS] Test: no console variable ", name);
        continue;
      }
      (*reinterpret_cast<void (***)(void*, const char*)>(cvar))[CVAR_SET_STRING / sizeof(void*)](cvar, std::string(pair.substr(equals + 1)).c_str());
      const char* now = (*reinterpret_cast<const char* (***)(void*)>(cvar))[CVAR_GET_STRING / sizeof(void*)](cvar);
      renodx::utils::log::i("[Ryse DLSS] Test: ", name, " = ", (now != nullptr ? now : "(none)"));
    }
  }

  // Game settings above its highest (quality_options), once the game draws its world (the game's TAA was seen).
  if (void* console = (game_draws ? FindGameConsole() : nullptr); console != nullptr) {
    // In memory (the console refuses them) or through the console.
    const auto in_memory = [](const QualityCvar& entry) {
      return entry.engine_offset != 0 || entry.animation_offset != 0 || entry.static_int;
    };
    const auto get = [&](const QualityCvar& entry) {
      if (in_memory(entry)) {
        if (entry.is_float) {
          return std::atomic_ref<float>(*static_cast<float*>(entry.cvar)).load(std::memory_order_relaxed);
        }
        return static_cast<float>(std::atomic_ref<int>(*static_cast<int*>(entry.cvar)).load(std::memory_order_relaxed));
      }
      if (entry.is_float) {
        return (*reinterpret_cast<float (***)(void*)>(entry.cvar))[CVAR_GET_FLOAT / sizeof(void*)](entry.cvar);
      }
      return static_cast<float>(GetCvar(entry.cvar));
    };
    const auto set = [&](const QualityCvar& entry, float value) {
      if (in_memory(entry)) {
        if (entry.is_float) {
          std::atomic_ref<float>(*static_cast<float*>(entry.cvar)).store(value, std::memory_order_relaxed);
        } else {
          std::atomic_ref<int>(*static_cast<int*>(entry.cvar)).store(static_cast<int>(value), std::memory_order_relaxed);
        }
      } else if (entry.is_float) {
        (*reinterpret_cast<void (***)(void*, float)>(entry.cvar))[CVAR_SET_FLOAT / sizeof(void*)](entry.cvar, value);
      } else {
        SetCvar(entry.cvar, static_cast<int>(value));
      }
    };
    for (auto& option : quality_options) {
      const QualityOption* floor_source =
          (option.floor_option >= 0 ? &quality_options[option.floor_option] : nullptr);
      const bool replaced = option.replaced_by != nullptr && option.replaced_by->load(std::memory_order_relaxed);
      const bool game_own = !replaced && option.choice == 0 && (floor_source == nullptr || floor_source->choice == 0);
      float value = option.values[option.choice];
      if (floor_source != nullptr) {
        value = std::max(value, floor_source->values[floor_source->choice]);
      }
      for (auto& entry : option.cvars) {
        if (!entry.looked_up) {
          if (entry.animation_offset != 0) {
            entry.looked_up = true;
            uint8_t* animation_cvars = AnimationCvars();
            entry.cvar = (animation_cvars != nullptr ? animation_cvars + entry.animation_offset : nullptr);
          } else if (entry.static_int) {
            entry.looked_up = true;
            auto found = rysesonofrome::engine_memory::FindStaticCvar<int>(entry.name);
            entry.cvar = found.value;
            renodx::utils::log::i("[Ryse DLSS] ", found.details);
          } else if (entry.engine_offset == 0) {
            entry.looked_up = true;
            entry.cvar = GetGameCvar(console, entry.name);
          } else if (uint8_t* cvars = EngineCvars(); cvars != nullptr || screen_res_pin.cvars == nullptr) {
            // Found (else the object is not created yet: again next present), or its code was not found.
            entry.looked_up = true;
            entry.cvar = (cvars != nullptr ? cvars + entry.engine_offset : nullptr);
          }
          if (entry.looked_up) {
            renodx::utils::log::i("[Ryse DLSS] ", entry.name, (entry.cvar != nullptr ? std::format(" = {}", get(entry)) : " not found"));
          }
        }
        if (entry.cvar == nullptr || entry.reverts >= CVAR_REFUSED_REVERTS) continue;
        const float current = get(entry);
        // The game set its own (its spec, e.g. its menu): the new game's value. Its own value back right after a
        // set, again and again: refused (VF_CHEAT cvars are put back every frame, each time with a console error).
        if (entry.set && current != entry.set_value) {
          if (!in_memory(entry) && current == entry.game_value
              && ++entry.reverts >= CVAR_REFUSED_REVERTS) {
            renodx::utils::log::w("[Ryse DLSS] ", entry.name, " refused: the game puts back ", current);
          }
          entry.set = false;
        }
        if (!replaced && (game_own || option.choice < entry.from_choice)) {
          if (entry.set) {
            set(entry, entry.game_value);
            entry.set = false;
          }
          continue;
        }
        if (!entry.set) {
          entry.game_value = current;
        }
        float desired = value;
        if (entry.absolute) {
          desired = entry.values[replaced ? 0 : option.choice];
        } else if (!option.absolute) {
          desired = (entry.inverse ? entry.game_value / value : entry.game_value * value);
        }
        if (entry.max_value > 0.f) {
          desired = std::min(desired, entry.max_value);
        }
        if (entry.min_value > 0.f) {
          desired = std::max(desired, entry.min_value);
        }
        if (!entry.is_float) {
          desired = std::round(desired);
        }
        // Set once per value: a cvar may clamp it (read back as set_value) or react to each set (e.g. reallocate).
        if (!entry.set || desired != entry.requested) {
          set(entry, desired);
          entry.requested = desired;
          entry.set_value = get(entry);
          entry.set = true;
        }
      }
    }
    // Character animation: the animation LOD list jump follows the last option's choice.
    AnimationCvars();
    if (const bool full = (quality_options.back().choice != 0);
        character_animation.lod_lists.address != nullptr && full != character_animation.lod_lists.applied) {
      const bool applied = rysesonofrome::engine_memory::ApplyCodePatch(&character_animation.lod_lists, full);
      renodx::utils::log::i("[Ryse DLSS] Every joint animated at any distance: ", (full ? "on" : "off"),
                            (applied ? "" : std::string(" (failed: ") + character_animation.lod_lists.details + ")"));
    }
  }

  // The jitter pattern: written every frame it differs (the game sets its own again from its settings).
  // The exe's code is only readable once the game runs, so the search waits for the first frames.
  auto& control = jitter_control;
  const int desired = (mode != AAMode::OFF ? GAME_JITTER_MODE : -1);
  if (desired >= 0 && !control.searched) {
    control.searched = true;
    const auto found = rysesonofrome::engine_memory::FindStaticCvar<int>("r_PostAAMode");
    control.value = found.value;
    control.details = found.details;
    if (found.value != nullptr) {
      renodx::utils::log::i("[Ryse DLSS] Found ", found.details);
    } else {
      renodx::utils::log::w("[Ryse DLSS] ", found.details);
    }
  }
  const bool own = mode != AAMode::OFF && own_jitter.load();
  if (own && !control.setup_searched) {
    control.setup_searched = true;
    std::string details;
    uint8_t* site = rysesonofrome::engine_memory::FindPattern(JITTER_SETUP, &details);
    uint8_t* stub = (site != nullptr ? rysesonofrome::engine_memory::AllocateNearExe(4096, PAGE_EXECUTE_READWRITE) : nullptr);
    // rel32 from the end of an instruction to `target`; false if out of reach.
    const auto rel32 = [](const uint8_t* end, const uint8_t* target, uint8_t* out) {
      const int64_t delta = target - end;
      if (delta < std::numeric_limits<int32_t>::min() || delta > std::numeric_limits<int32_t>::max()) return false;
      const auto value = static_cast<int32_t>(delta);
      std::memcpy(out, &value, sizeof(value));
      return true;
    };
    if (site == nullptr) {
      control.jitter_setup.details = details;
    } else if (stub == nullptr) {
      control.jitter_setup.details = details + ", no memory near the game";
    } else {
      int32_t no_jitter_offset;
      std::memcpy(&no_jitter_offset, site + 21, sizeof(no_jitter_offset));
      const uint8_t* no_jitter = site + 25 + no_jitter_offset;
      // movzx ecx, byte ptr [rbp + 0xb0] (the view's flag, used after the jump); mov rax, [rip + offset];
      // mov [r12 + 0xcd0], rax; jmp no_jitter.
      constexpr std::array<uint8_t, 3> LOAD = {0x48, 0x8B, 0x05};
      constexpr std::array<uint8_t, 8> STORE = {0x49, 0x89, 0x84, 0x24, 0xD0, 0x0C, 0x00, 0x00};
      std::memcpy(stub, site, 7);
      std::memcpy(stub + 7, LOAD.data(), LOAD.size());
      std::memcpy(stub + 14, STORE.data(), STORE.size());
      stub[22] = 0xE9;
      std::vector<uint8_t> jump = {0xE9, 0, 0, 0, 0};
      if (rel32(stub + 14, stub + STUB_OFFSET, stub + 10) && rel32(stub + 27, no_jitter, stub + 23)
          && rel32(site + 5, stub, jump.data() + 1)) {
        FlushInstructionCache(GetCurrentProcess(), stub, 27);
        control.stub = stub;
        control.jitter_setup = {
            .address = site,
            .original = std::vector<uint8_t>(site, site + jump.size()),
            .replacement = std::move(jump),
            .details = details,
        };
      } else {
        control.jitter_setup.details = details + ", stub out of reach";
      }
    }
    std::string apply_details;
    if (uint8_t* apply = rysesonofrome::engine_memory::FindPattern(JITTER_APPLY, &apply_details); apply != nullptr) {
      uint8_t* check = apply + PAUSE_FLAG_CHECK;
      control.pause_flag_check = {
          .address = check,
          .original = std::vector<uint8_t>(check, check + 2),
          .replacement = {0x90, 0x90},
          .details = apply_details,
      };
    } else {
      control.pause_flag_check.details = apply_details;
    }
    renodx::utils::log::i("[Ryse DLSS] Jitter setup: ", control.jitter_setup.details, "; pause flag check: ",
                          control.pause_flag_check.details);
  }
  const bool through_pause = own && jitter_while_paused.load();
  if (control.jitter_setup.address != nullptr
      && (control.jitter_setup.applied != own
          || (control.pause_flag_check.address != nullptr && control.pause_flag_check.applied != through_pause))) {
    const bool applied = rysesonofrome::engine_memory::ApplyCodePatch(&control.jitter_setup, own)
                         && (control.pause_flag_check.address == nullptr
                             || rysesonofrome::engine_memory::ApplyCodePatch(&control.pause_flag_check, through_pause));
    renodx::utils::log::i("[Ryse DLSS] Jitter: ", (own ? (through_pause ? "the addon's own, also paused" : "the addon's own") : "the game's"),
                          (applied ? "" : std::string(" (failed: ") + control.jitter_setup.details + "; "
                                              + control.pause_flag_check.details + ")"));
  }
  if (control.jitter_setup.applied) {
    // The next position in pixels (-0.5 to 0.5) as NDC of the render size; DLSS gets the jitter measured in the frame.
    uint32_t width;
    uint32_t height;
    uint32_t display_width;
    {
      const std::shared_lock lock(state.mutex);
      width = state.render_width;
      height = state.render_height;
      display_width = state.display_width;
    }
    // 8 x (display / render)^2 positions (NVIDIA): 8 for DLAA, 32 at 50%, 72 at 33%; at least 32 while the helper runs
    // Ray Reconstruction (the last UpdateHelper's use).
    const float ratio = (width != 0 && display_width > width ? static_cast<float>(display_width) / static_cast<float>(width) : 1.f);
    const uint32_t least = (upscaling::CurrentUse().ray_reconstruction != 0 ? RR_PHASES : JITTER_PHASES);
    const uint32_t phases = std::clamp(static_cast<uint32_t>(std::ceil(JITTER_PHASES * ratio * ratio - 0.01f)), least, MAX_JITTER_PHASES);
    const auto halton = [](uint32_t index, uint32_t base) {
      float fraction = 1.f;
      float value = 0.f;
      for (; index > 0; index /= base) {
        fraction /= static_cast<float>(base);
        value += fraction * static_cast<float>(index % base);
      }
      return value;
    };
    control.phase = (control.phase + 1) % phases;
    const std::array<float, 2> offset = {
        (width != 0 ? (halton(control.phase + 1, 2) - .5f) * 2.f / static_cast<float>(width) : 0.f),
        (height != 0 ? (halton(control.phase + 1, 3) - .5f) * 2.f / static_cast<float>(height) : 0.f),
    };
    std::atomic_ref<uint64_t>(*reinterpret_cast<uint64_t*>(control.stub + STUB_OFFSET))
        .store(std::bit_cast<uint64_t>(offset), std::memory_order_relaxed);
  }
  // The Rendering Resolution: the mode's while DLSS is on (DLAA: the display's), set once unchanged for SETTLE_PRESENTS
  // and again whenever the game sets its own (its menu); the game's own back with DLSS off.
  {
    auto& rendering = resolution;
    if (changed) {
      rendering.problem.clear();
      rendering.writes = 0;
    }
    const bool saved = saved_game_size[0] > 0 && saved_game_size[1] > 0;
    // AA mode Off: the game's own Rendering Resolution for the texture LOD bias, while the helper's rows show it (the
    // HDR-only download keeps the game's levels).
    const bool off_bias = mode == AAMode::OFF && texture_lod_bias_choice != 0 && twattila::dlaa_bridge::HelperInstalled();
    if (!rendering.searched && (mode != AAMode::OFF || saved || off_bias)) {
      rendering.searched = true;
      std::string details;
      if (const uint8_t* scene = rysesonofrome::engine_memory::FindPattern(RENDER_SCENE, &details); scene != nullptr) {
        int32_t displacement;
        std::memcpy(&displacement, scene + 23, sizeof(displacement));
        const uint8_t* renderer = scene + 27 + displacement;
        rendering.width = *reinterpret_cast<void* const*>(renderer + WIDTH_CVAR);
        rendering.height = *reinterpret_cast<void* const*>(renderer + HEIGHT_CVAR);
        rendering.native_res = *reinterpret_cast<void* const*>(renderer + NATIVE_RES_CVAR);
        rendering.fullscreen = *reinterpret_cast<void* const*>(renderer + FULLSCREEN_CVAR);
        rendering.fullscreen_window = *reinterpret_cast<void* const*>(renderer + FULLSCREEN_WINDOW_CVAR);
      }
      if (rendering.width == nullptr || rendering.height == nullptr || rendering.native_res == nullptr
          || rendering.fullscreen == nullptr || rendering.fullscreen_window == nullptr) {
        rendering.width = nullptr;
        rendering.problem = std::format("the game's Rendering Resolution was not found (RT_RenderScene {})", details);
        renodx::utils::log::w("[Ryse DLSS] ", rendering.problem);
      } else {
        renodx::utils::log::i("[Ryse DLSS] Rendering Resolution ", GetCvar(rendering.width), "x", GetCvar(rendering.height),
                              ", Native Upscaling ", GetCvar(rendering.native_res), ", Fullscreen ", GetCvar(rendering.fullscreen),
                              ", Fullscreen Window ", GetCvar(rendering.fullscreen_window), " (RT_RenderScene ", details, ")");
        // The last session ended with the addon's: the game's own comes from ReShade.ini.
        if (saved) {
          rendering.controlling = true;
          rendering.game_size = saved_game_size;
          rendering.target = {GetCvar(rendering.width), GetCvar(rendering.height)};
        }
      }
    }
    uint32_t display_width;
    uint32_t display_height;
    {
      const std::shared_lock lock(state.mutex);
      display_width = state.display_width;
      display_height = state.display_height;
    }
    if (rendering.width != nullptr && rendering.problem.empty() && display_width != 0 && display_height != 0) {
      const std::array<int, 2> now = {GetCvar(rendering.width), GetCvar(rendering.height)};
      const auto set = [&](const std::array<int, 2>& size) {
        SetCvar(rendering.width, size[0]);
        SetCvar(rendering.height, size[1]);
        rendering.target = {GetCvar(rendering.width), GetCvar(rendering.height)};
        rendering.last_seen = rendering.target;
        renodx::utils::log::i("[Ryse DLSS] Rendering Resolution ", now[0], "x", now[1], " -> ", rendering.target[0], "x",
                              rendering.target[1]);
      };
      // The game's own, kept in ReShade.ini while the addon's is set (0: none).
      const auto save = [](const std::array<int, 2>& size) {
        saved_game_size = size;
        reshade::set_config_value(nullptr, "Ryse AA", "GameRenderWidth", size[0]);
        reshade::set_config_value(nullptr, "Ryse AA", "GameRenderHeight", size[1]);
      };
      // The game set a size of its own this present (its menu, its settings at startup); not the addon's last one.
      const bool game_set = rendering.controlling && now != rendering.last_seen && now != rendering.target;
      rendering.last_seen = now;
      if (mode != AAMode::OFF) {
        if (!rendering.controlling || game_set) {
          rendering.game_size = now;
        }
        if (game_set) {
          ++rendering.writes;
        }
        // The display's exact aspect ratio: steps of its reduced ratio (16x9 at 4K; the HDR addon upgrades only textures
        // of that ratio, v20: 2227x1253 stayed 8-bit), each axis rounded where the steps are too coarse. At least the
        // game's minimum (512x300: it renders smaller sizes at that). Below the display size only with Native Upscaling
        // (else the game changes the display mode) and not windowed.
        const float scale = (mode == AAMode::DLAA ? 1.f : ModeScale(mode));
        const uint32_t divisor = std::gcd(display_width, display_height);
        std::array<int, 2> mode_size;
        if (divisor >= 16) {
          const uint32_t unit_width = display_width / divisor;
          const uint32_t unit_height = display_height / divisor;
          const uint32_t min_steps = std::max((MIN_RENDER_WIDTH + unit_width - 1) / unit_width, (MIN_RENDER_HEIGHT + unit_height - 1) / unit_height);
          const uint32_t steps = std::clamp(static_cast<uint32_t>(std::lround(divisor * scale)), std::min(min_steps, divisor), divisor);
          mode_size = {static_cast<int>(unit_width * steps), static_cast<int>(unit_height * steps)};
        } else {
          mode_size = {
              std::clamp(static_cast<int>(std::lround(display_width * scale)), static_cast<int>(std::min(MIN_RENDER_WIDTH, display_width)),
                         static_cast<int>(display_width)),
              std::clamp(static_cast<int>(std::lround(display_height * scale)), static_cast<int>(std::min(MIN_RENDER_HEIGHT, display_height)),
                         static_cast<int>(display_height)),
          };
        }
        const bool full = mode_size[0] == static_cast<int>(display_width) && mode_size[1] == static_cast<int>(display_height);
        // Windowed the back buffer is the Rendering Resolution: a smaller one shrank the window, and the next mode size
        // (of the smaller back buffer) shrank it again, down to the minimum. The game's own size there, as chosen in
        // its menu.
        const bool windowed = GetCvar(rendering.fullscreen) == 0 && GetCvar(rendering.fullscreen_window) == 0;
        const bool switched = windowed != rendering.windowed;
        if (switched) {
          rendering.windowed = windowed;
          renodx::utils::log::i("[Ryse DLSS] ",
                                (windowed ? "Windowed: the game's own Rendering Resolution" : "Fullscreen: the mode's Rendering Resolution"));
        }
        rendering.native_off = !full && !windowed && GetCvar(rendering.native_res) == 0;
        const std::array<int, 2> desired = ((windowed || rendering.native_off) ? rendering.game_size : mode_size);
        if (desired != rendering.pending) {
          rendering.pending = desired;
          // Into or out of windowed: at once (the new window took the Rendering Resolution as it was: waiting showed the
          // window at the mode's size for SETTLE_PRESENTS presents). The Custom slider's sizes settle first.
          rendering.pending_presents = (switched ? SETTLE_PRESENTS : 0);
        } else {
          ++rendering.pending_presents;
        }
        if (rendering.writes > 20) {
          rendering.problem = "the game keeps setting its own Rendering Resolution";
          renodx::utils::log::w("[Ryse DLSS] ", rendering.problem);
          set(rendering.game_size);
          rendering.controlling = false;
          save({});
        } else if (rendering.pending_presents >= SETTLE_PRESENTS
                   && (!rendering.controlling || desired != now || rendering.target != now)) {
          if (!rendering.controlling) save(rendering.game_size);
          // A size of the game's own that is the desired one (windowed: its menu's) becomes the target too: the LOD bias
          // and the vegetation pin follow it, and a later size of its own equal to an older target still counts as its own.
          if (desired != now) {
            set(desired);
          } else {
            rendering.target = now;
          }
          rendering.controlling = true;
        }
        if (++rendering.window >= 600) {
          rendering.window = 0;
          rendering.writes = 0;
        }
      } else if (rendering.controlling) {
        renodx::utils::log::i("[Ryse DLSS] Rendering Resolution back to the game's own");
        if (rendering.game_size != now) set(rendering.game_size);
        rendering.controlling = false;
        save({});
      }
    }

    // Vegetation detail at the display width while rendering below it (VEGETATION_SCREEN_RES).
    auto& pin = screen_res_pin;
    const bool below = rendering.controlling && rendering.target[0] > 0 && rendering.target[0] < static_cast<int>(display_width);
    // Texture LOD bias: log2(render / display width), minus 1 (Sharper) or 2 (Sharpest; XeSS 0 or 1), in the main view: with
    // the upscaler at every render size (the default -1 at 100%, DLSS Programming Guide 3.5 and FSR's own for native
    // anti-aliasing). The render size: the addon's Rendering Resolution, or with AA mode Off the game's own while it upscales
    // natively (Native Upscaling on, fullscreen or borderless: windowed it renders at the window's size).
    std::array<int, 2> render_size = {};
    if (below) {
      render_size = rendering.target;
    } else if (off_bias && rendering.width != nullptr && rendering.problem.empty() && GetCvar(rendering.native_res) != 0
               && (GetCvar(rendering.fullscreen) != 0 || GetCvar(rendering.fullscreen_window) != 0)) {
      render_size = {GetCvar(rendering.width), GetCvar(rendering.height)};
    } else if (mode != AAMode::OFF) {
      render_size = {static_cast<int>(display_width), static_cast<int>(display_height)};
    }
    // XeSS: src: XeSS SR developer guide 3.0.2 (doc/xess_sr_developer_guide_english.md:90-94, :495-502), its bias is
    // log2(render / display) with no -1, so the default (Sharper) gives Intel's and Sharpest one step past it.
    const bool xess = mode != AAMode::OFF && ChosenUpscaler() == static_cast<int>(twattila::dlaa_bridge::UPSCALER_XESS);
    float bias = 0.f;
    if (texture_lod_bias_choice != 0 && render_size[0] > 0 && render_size[1] > 0
        && (mode != AAMode::OFF || render_size[0] < static_cast<int>(display_width))) {
      bias = std::log2(static_cast<float>(render_size[0]) / static_cast<float>(display_width))
             - static_cast<float>(xess ? std::max(texture_lod_bias_choice - 2, 0) : (texture_lod_bias_choice - 1));
    }
    main_view_size.store((bias != 0.f ? (uint64_t{static_cast<uint32_t>(render_size[0])} << 32) | static_cast<uint32_t>(render_size[1]) : 0u),
                         std::memory_order_relaxed);
    twattila::texture_lod_bias::SetWrappingTrilinear(lod_bias_all_textures != 0.f);
    twattila::texture_lod_bias::SetTracking(queue, bias != 0.f);
    twattila::texture_lod_bias::SetBias(bias);
    if (uint8_t* cvars = (rendering.width != nullptr ? EngineCvars() : nullptr); cvars != nullptr) {
      const std::atomic_ref<int> value(*reinterpret_cast<int*>(cvars + SCREEN_RES_CVAR));
      const int current = value.load(std::memory_order_relaxed);
      if (below) {
        if (!pin.set) {
          pin.game_value = current;
          pin.set = true;
        }
        if (current != static_cast<int>(display_width)) {
          value.store(static_cast<int>(display_width), std::memory_order_relaxed);
        }
      } else if (pin.set) {
        value.store(pin.game_value, std::memory_order_relaxed);
        pin.set = false;
      }
    }
  }
  if (control.value == nullptr) return;
  const std::atomic_ref<int> cvar(*control.value);
  const int current = cvar.load(std::memory_order_relaxed);
  if (current != control.last_seen) {
    if (control.logged_changes < 20) {
      ++control.logged_changes;
      renodx::utils::log::i("[Ryse DLSS] r_PostAAMode is ", current, (control.last_seen >= 0 ? " (the game set it)" : ""));
    }
    control.last_seen = current;
  }
  if (desired >= 0 && current != desired) {
    if (control.controlling) ++control.rewrites;
    control.game_value = current;
    control.controlling = true;
    cvar.store(desired, std::memory_order_relaxed);
    control.last_seen = desired;
  } else if (desired < 0 && control.controlling) {
    cvar.store(control.game_value, std::memory_order_relaxed);
    control.last_seen = control.game_value;
    control.controlling = false;
  }
  postaamode.store(control.last_seen);
}

// Each present (addon.cpp, with the ray tracing's part of `use`: its ray_reconstruction non-zero while a ray-traced
// effect is on): what the helper serves this frame (upscaling.hpp) and frame generation's settings (with an AA mode on:
// its depth and motion are the upscaler's; without the helper none), Reflex's (any AA mode, the game's own device).
inline void UpdateHelper(reshade::api::swapchain* swapchain, upscaling::BridgeUse use, bool sdr_output) {
  const bool active = twattila::dlaa_bridge::HelperInstalled() && requested_mode.load() != AAMode::OFF;
  const int chosen = ChosenUpscaler();
  const int reconstruction = std::clamp(ray_reconstruction.load(), 0, static_cast<int>(RAY_RECONSTRUCTION_PRESETS.size()) - 1);
  const bool reconstruct = active && use.ray_reconstruction != 0 && chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS)
                           && reconstruction != 0;
  use.ray_reconstruction = reconstruct ? RAY_RECONSTRUCTION_PRESETS[reconstruction] + 1 : 0u;
  use.reflection_distance_hint = reflection_distance_hint.load();
  use.guides = use.guides || reconstruct;
  use.upscaler = active ? static_cast<uint32_t>(chosen) + 1 : 0u;
  const bool precise = active && chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS) && motion_precision.load() == 0;
  use.motion_format = precise ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT;
  use.scene_exposure = PlacedBefore()
                       && (chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_XESS)
                           || (chosen == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS) && use.ray_reconstruction == 0
                               && preset.load() == NVSDK_NGX_DLSS_Hint_Render_Preset_K));
  // FrameGenerationMultiplier 2-6, 0 Dynamic (frame_generation.hpp's 1), 1 off (Reflex alone).
  const bool generation = active && frame_generation.load();
  const uint32_t multiplier = frame_multiplier.load();
  twattila::frame_generation::Update({
      .multiplier = (!generation || multiplier == 1) ? 0u : (multiplier == 0 ? 1u : multiplier),
      .reflex_boost = reflex.load() == 2,
      .frame_limit = frame_limit.load(),
      .preset = static_cast<uint32_t>(std::clamp(frame_preset.load(), 0, 3)),
      .hud_recomposition = hud_recomposition.load() != 0,
      .debug_view = static_cast<uint32_t>(std::clamp(frame_debug_view.load(), 0, 2)),
      .sdr_output = sdr_output,
  });
  const auto reflex_mode = static_cast<uint32_t>(std::clamp(reflex.load(), 0, static_cast<int>(REFLEX_CHOICES.size()) - 1));
  twattila::reflex::Update(swapchain, generation ? std::max(reflex_mode, 1u) : reflex_mode, frame_limit.load());
  use.frame_format = twattila::frame_generation::Format();
  use.frame_backend = FRAME_BACKENDS[std::clamp(frame_method.load(), 0, static_cast<int>(FRAME_BACKENDS.size()) - 1)];
  upscaling::SetUse(use);
}

// Graphics 1 of 2's Anti-Aliasing and Upscaling (the renodx page draws it; once the DLSS add-on's overlay, its own
// Settings mode now the page's): the upscaler, frame generation and their status; with Advanced the diagnostics and
// the debug buttons. Without the helper only these (its download note above).
inline void DrawAntiAliasing(bool advanced) {
  {
    const std::shared_lock lock(state.mutex);
    aa_page_frame.store(state.frame + 1);
    if (advanced) overlay_frame.store(state.frame + 1);
  }
  const bool helper = twattila::dlaa_bridge::HelperInstalled();
  auto mode = requested_mode.load();
  // A choice of `items` saved as `key` ([Ryse AA]).
  const auto combo = [](const char* label, const char* key, std::atomic<int>* value, std::span<const char* const> items,
                        const char* tooltip) {
    const int current = std::clamp(value->load(), 0, static_cast<int>(items.size()) - 1);
    if (ImGui::BeginCombo(label, items[current])) {
      for (int item = 0; item < static_cast<int>(items.size()); ++item) {
        if (ImGui::Selectable(items[item], item == current)) {
          value->store(item);
          reshade::set_config_value(nullptr, "Ryse AA", key, item);
        }
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
  };
  constexpr ImU32 DLSS_COLOR = IM_COL32(0xB3, 0x9D, 0xDB, 0xFF);
  if (helper) {
    ImGui::PushStyleColor(ImGuiCol_Text, DLSS_COLOR);
    if (ImGui::BeginCombo("AA mode", AA_MODES[static_cast<size_t>(mode)].label)) {
      for (const AAMode option : MENU_ORDER) {
        if (ImGui::Selectable(AA_MODES[static_cast<size_t>(option)].label, option == mode)) {
          mode = option;
          requested_mode.store(mode);
          reshade::set_config_value(nullptr, "Ryse AA", "Mode", static_cast<int>(mode));
        }
      }
      ImGui::EndCombo();
    }
    if (float value = custom_scale.load(); mode == AAMode::DLSS_CUSTOM && ImGui::SliderFloat("Render scale", &value, MIN_CUSTOM_SCALE, 100.f, "%.0f%%")) {
      value = std::clamp(std::round(value), MIN_CUSTOM_SCALE, 100.f);
      custom_scale.store(value);
      reshade::set_config_value(nullptr, "Ryse AA", "CustomScale", value);
    }
    combo("Upscaler", "Upscaler", &upscaler, UPSCALERS,
          "Who renders the AA mode's size up to the display's. FSR and XeSS run on any GPU.\n"
          "Their files next to renodx-tw-dlaa64.exe.");
    const bool nvidia_model = upscaler.load() == static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS);
    const auto selected_preset = std::ranges::find(PRESETS, preset.load(), &PresetSettings::value);
    if (nvidia_model
        && ImGui::BeginCombo("DLSS preset", (selected_preset != PRESETS.end() ? selected_preset->label : PRESETS.back().label))) {
      for (const auto& option : PRESETS) {
        if (ImGui::Selectable(option.label, option.value == preset.load())) {
          preset.store(option.value);
          reshade::set_config_value(nullptr, "Ryse AA", "Preset", option.value);
        }
      }
      ImGui::EndCombo();
    }
    if (nvidia_model) {
      combo("DLSS Input (Experimental)", "AntiAliasingDlssInput", &dlss_input, DLSS_INPUTS,
            "Where DLSS runs. Before Tone Mapping: NVIDIA's way.\n"
            "Square Root: steadier dark tones with presets L, M and Ray Reconstruction.");
      combo("Motion Vector Precision", "MotionPrecision", &motion_precision, MOTION_PRECISIONS,
            "32-bit: more precise for fast motion; uses more video memory at 4K.\n"
            "16-bit: less video memory; fast motion is a little less precise.");
      combo("Ray Reconstruction (Experimental)", "RayReconstructionPreset", &ray_reconstruction, RAY_RECONSTRUCTION_CHOICES,
            "NVIDIA's denoiser for ray tracing in place of DLSS's usual model: less noise in everything ray-traced.\n"
            "Runs only while something is ray-traced. Needs nvngx_dlssd.dll next to nvngx_dlss.dll.");
    }
    if (nvidia_model && ray_reconstruction.load() != 0) {
      if (bool enabled = reflection_distance_hint.load(); ImGui::Checkbox("Reflection Distance Hint", &enabled)) {
        reflection_distance_hint.store(enabled);
        reshade::set_config_value(nullptr, "Ryse AA", "ReflectionDistanceHint", enabled);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Without ray-traced reflections: tells Ray Reconstruction that reflections show the far distance.\n"
                          "Steadier reflections while the camera moves.");
      }
    }
    if (bool enabled = frame_generation.load(); ImGui::Checkbox("Frame generation (Experimental)", &enabled)) {
      frame_generation.store(enabled);
      reshade::set_config_value(nullptr, "Ryse AA", "FrameGeneration", enabled);
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("More frames shown per rendered frame, with an AA mode on. Turn the game's VSync off; windowed or\n"
                        "borderless. DLSS: 2x on RTX 40 or newer, 3x to 6x and Dynamic on RTX 50. FSR: 2x. XeSS: 2x, up to\n"
                        "4x on Intel Arc.");
    }
    if (frame_generation.load()) {
      constexpr std::array<std::pair<uint32_t, const char*>, 7> FRAME_GENERATION_MODES = {
          {{2u, "2x"}, {3u, "3x"}, {4u, "4x"}, {5u, "5x"}, {6u, "6x"}, {0u, "Dynamic (up to the display's refresh rate)"}, {1u, "Off (Reflex only)"}}};
      const uint32_t current = frame_multiplier.load();
      const auto selected = std::ranges::find(FRAME_GENERATION_MODES, current, &std::pair<uint32_t, const char*>::first);
      if (ImGui::BeginCombo("Frame generation mode",
                            selected != FRAME_GENERATION_MODES.end() ? selected->second : FRAME_GENERATION_MODES[0].second)) {
        for (const auto& [value, label] : FRAME_GENERATION_MODES) {
          if (ImGui::Selectable(label, value == current)) {
            frame_multiplier.store(value);
            reshade::set_config_value(nullptr, "Ryse AA", "FrameGenerationMultiplier", value);
          }
        }
        ImGui::EndCombo();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Frames shown per rendered frame (limited to what the GPU supports).");
      combo("Frame generation method", "FrameGenerationMethod", &frame_method, FRAME_METHODS,
            "Auto: DLSS on an RTX 40 or newer, XeSS on Intel, else FSR.\n"
            "Their files next to renodx-tw-dlaa64.exe.");
      constexpr std::array<const char*, 2> OFF_ON = {"Off", "On"};
      combo("HUD recomposition", "FrameGenerationHudRecomposition", &hud_recomposition, OFF_ON,
            "Lays the HUD over the generated frames instead of warping it with the scene (no HUD smears).");
      constexpr std::array<const char*, 4> FRAME_PRESETS = {"Driver's", "A", "B", "C"};
      combo("Frame generation preset", "FrameGenerationPreset", &frame_preset, FRAME_PRESETS,
            "NVIDIA's presets. A: HUD recomposition off. B: on. C (Lite): lighter, lower quality.\n"
            "Saved in the NVIDIA driver profile of renodx-tw-dlaa64.exe; applies after restarting the game.");
      // Attila's notice tint (twattila/graphics_page.hpp NOTICE_TINT).
      ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0xFF, 0xE0, 0x66, 0xFF));
      ImGui::TextWrapped("Frame generation pauses while this menu is open. A new choice applies when it closes.");
      ImGui::PopStyleColor();
      std::string status = twattila::dlaa_bridge::FrameGenerationStatus();
      constexpr std::string_view PREFIX = "Frame generation: ";
      if (status.starts_with(PREFIX)) status.erase(0, PREFIX.size());
      if (!status.empty()) ImGui::TextWrapped("Before it opened: %s", status.c_str());
    }
    if (ImGui::Combo("Texture LOD bias", &texture_lod_bias_choice,
                     "Off (the game's own)\0"
                     "Matched (as sharp as at your output resolution)\0"
                     "Sharper (one step sharper; NVIDIA's recommendation)\0"
                     "Sharpest (two steps sharper; can shimmer)\0")) {
      reshade::set_config_value(nullptr, "Ryse AA", "TextureLodBias", texture_lod_bias_choice);
    }
    if (ImGui::IsItemHovered()) {
      // The bias each choice adds at the current mode's scale (the render width is rounded, so in game it can differ
      // slightly).
      std::string example;
      if (const float scale = ModeScale(mode); mode != AAMode::OFF && scale < 1.f) {
        const float matched = std::log2(scale);
        example = std::format("\n\nAt {:g}% (bias added to the game's, lower = sharper): Off 0.0, Matched {:.1f}, Sharper {:.1f}, "
                              "Sharpest {:.1f}.",
                              std::round(scale * 100.f), matched, matched - 1.f, matched - 2.f);
      }
      ImGui::SetTooltip("How sharp textures are while the game renders below 100%%: an AA mode's scale, or with Off\n"
                        "the game's own Rendering Resolution. Shadows keep the game's.\n"
                        "Matched: as sharp as at your output resolution.\n"
                        "Sharper / Sharpest: one / two steps sharper (more detail, can shimmer).%s",
                        example.c_str());
    }
    if (int filter = (gbuffer_filter.load() ? 1 : 0);
        ImGui::Combo("G-buffer filter", &filter,
                     "Off (Recommended, better highlights but less stable)\0" "On (Vanilla, weaker highlights but more stable)\0")) {
      gbuffer_filter.store(filter == 1);
      reshade::set_config_value(nullptr, "Ryse AA", "GBufferFilter", filter == 1);
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("The game smooths normals and gloss against sparkling highlights.\n"
                        "Off (Recommended): sharper, brighter highlights; small ones can flicker more.\n"
                        "On (Vanilla, as with TAA): weaker highlights, less flickering and shimmering.");
    }
    ImGui::PopStyleColor();
    ImGui::TextWrapped("Unlike the game's TAA, these AA modes also filter trees, foliage and fences anisotropically and turn "
                       "the G-buffer filter off (unless set to On).");
    ImGui::TextWrapped("Changing the AA mode or render scale briefly resets the game's exposure and reloads textures.");
  }
  // Reflex on NVIDIA with any AA mode (Attila's rows); the limit with Reflex or XeSS's frame generation (Xe Low Latency).
  const bool nvidia = twattila::dlaa_bridge::OnNvidia();
  const bool generating = helper && frame_generation.load();
  if (nvidia) {
    combo("NVIDIA Reflex", "Reflex", &reflex, REFLEX_CHOICES,
          "Less input lag on NVIDIA GPUs, with any anti-aliasing: each frame starts only as the GPU\n"
          "needs it. Boost also keeps the GPU's clocks up. Always on with frame generation.");
  }
  if (nvidia || (generating && twattila::dlaa_bridge::FrameGenerationBackend() == twattila::dlaa_bridge::FG_BACKEND_XESS)) {
    ImGui::BeginDisabled(reflex.load() == 0 && !generating);
    if (int limit = static_cast<int>(frame_limit.load()); ImGui::SliderInt("Frame rate limit", &limit, 0, 240, limit == 0 ? "Off" : "%d fps")) {
      frame_limit.store(static_cast<uint32_t>(std::clamp(limit, 0, 240)));
      reshade::set_config_value(nullptr, "Ryse AA", "FrameGenerationFrameLimit", frame_limit.load());
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip("Caps the rendered frame rate with NVIDIA Reflex or Xe Low Latency (frame generation multiplies it). A\n"
                        "cap the game always reaches keeps the frame rate steady: less VRR flicker on OLED displays.\n"
                        "Needs Reflex or frame generation on. 0: off.");
    }
  }

  std::string status;
  uint64_t completed;
  std::array<uint32_t, 2> extent;
  std::array<uint32_t, 2> output;
  std::array<uint32_t, 2> display;
  rysesonofrome::dlss::PerformanceSummary performance;
  {
    const std::shared_lock lock(state.mutex);
    status = state.status;
    completed = state.completed;
    extent = {state.render_width, state.render_height};
    output = {state.output_width, state.output_height};
    display = {state.display_width, state.display_height};
    performance = state.performance;
  }
  ImGui::Separator();
  ImGui::TextWrapped("%s", status.c_str());
  if (completed != 0 && status.find(" active") != std::string::npos) {
    if (output != extent) {
      ImGui::Text("Input %ux%u -> output %ux%u", extent[0], extent[1], output[0], output[1]);
    } else {
      ImGui::Text("Render resolution %ux%u%s", extent[0], extent[1],
                  (extent[0] < display[0] ? " (the game's own upscaling follows)" : ""));
    }
  }
  const auto& rendering = resolution;
  if (mode != AAMode::OFF) {
    if (!rendering.problem.empty()) {
      ImGui::TextWrapped("The addon does not set the Rendering Resolution: %s.", rendering.problem.c_str());
    } else if (rendering.windowed && ModeScale(mode) < 1.f) {
      ImGui::TextWrapped("Windowed: the game renders at the window size (it upscales only in fullscreen), so this mode runs at "
                         "100%% like DLAA. Fullscreen for the render scale.");
    } else if (rendering.native_off) {
      ImGui::TextWrapped("Turn on Native Upscaling in the game's options: the upscaler renders below the display resolution only with it.");
    }
    if (const uint64_t unshown = unshown_frames.load(); advanced && unshown != 0) {
      ImGui::TextWrapped("Frames upscaled but the game showed its own (no native upscale or post pass seen): %llu",
                         static_cast<unsigned long long>(unshown));
    }
  }
  const uint32_t phases = diagnostics.jitter_phases.load();
  std::string jitter;
  if (!diagnostics.jitter_found.load()) {
    jitter = "not found";
  } else if (phases == 0) {
    jitter = "measuring";
  } else if (phases == 1) {
    jitter = "off (always the same position)";
  } else if (phases > 1024) {
    jitter = "random (no repeat in 1024 frames)";
  } else {
    jitter = std::format("{} positions", phases);
  }
  const auto& control = jitter_control;
  const bool active = requested_mode.load() != AAMode::OFF && completed != 0;
  // 8 x (display / render)^2 positions (NVIDIA, DLSS Programming Guide 3.7.1); none while paused is the choice's.
  const float ratio = (extent[0] != 0 ? static_cast<float>(output[0]) / static_cast<float>(extent[0]) : 1.f);
  const auto wanted_phases = static_cast<uint32_t>(std::ceil(JITTER_PHASES * ratio * ratio - 0.01f));
  const bool still = phases == 1 && control.jitter_setup.applied && !jitter_while_paused.load();
  if (active && !still && (!diagnostics.jitter_found.load() || (phases != 0 && phases < wanted_phases))) {
    if (control.searched && control.value == nullptr) {
      ImGui::TextWrapped("The game's camera jitter is %s, and the addon could not find r_PostAAMode in the game (details in "
                         "ReShade.log). The upscaler needs %u or more positions.", jitter.c_str(), wanted_phases);
    } else if (!own_jitter.load()) {
      ImGui::TextWrapped("The game's camera jitter is %s: too few for this AA mode (%u), and the game stops it in slow motion "
                         "and pauses. Choose Jitter: the addon's own (Advanced).", jitter.c_str(), wanted_phases);
    } else if (control.setup_searched && !control.jitter_setup.applied) {
      ImGui::TextWrapped("The game's camera jitter is %s, and the addon could not take it over: %s.", jitter.c_str(),
                         control.jitter_setup.details.c_str());
    } else if (diagnostics.jittered_uploads.load() == 0) {
      ImGui::TextWrapped("The game is not jittering its camera right now (jitter %s). The upscaler then only smooths edges.", jitter.c_str());
    } else {
      ImGui::TextWrapped("The game's camera jitter is %s. The upscaler needs %u or more positions.", jitter.c_str(), wanted_phases);
    }
  }
  if (!advanced) return;

  ImGui::Separator();
  if (helper) {
    constexpr std::array<const char*, 2> UPSCALING_VIEWS = {"Off", "Motion Vectors"};
    combo("Upscaling debug view", "UpscalingDebugView", &upscaling_debug_view, UPSCALING_VIEWS,
          "Motion Vectors: the motion the upscaler gets over the picture (colour: direction, brighter: faster).");
    constexpr std::array<const char*, 3> FRAME_VIEWS = {"Off", "HUD-less image", "UI layer"};
    combo("Frame generation debug view", "FrameGenerationDebugView", &frame_debug_view, FRAME_VIEWS,
          "What frame generation gets, shown while this menu is closed: the picture without the HUD, or the HUD in magenta.");
  }
  ImGui::TextWrapped("Presets: K is the first transformer, M and L the second; L (the default) is the best and the heaviest.");
  ImGui::TextWrapped("The AA modes replace the game's TAA pass (and its SMAA) with the RenoDX helper's upscaler (renodx-tw-dlaa64.exe). "
                     "Below 100%% they set the game's Rendering Resolution for the mode (any size; needs Native Upscaling on and fullscreen; each change "
                     "resizes the game's textures) and the result goes through the game's post effects (sharpening, film grain, lens "
                     "flares) at the display resolution, in place of the game's upscale. The game's own Rendering Resolution comes back "
                     "with AA mode Off.");
  if (rendering.controlling) {
    ImGui::Text("Rendering Resolution %dx%d (the game's own: %dx%d)", rendering.target[0], rendering.target[1], rendering.game_size[0],
                rendering.game_size[1]);
  }
  ImGui::Text("Successful AA frames: %llu", static_cast<unsigned long long>(completed));
  if (diagnostics.measured.load()) {
    // Also measured while DLSS is off.
    // The values change every frame (one position per frame): only the count is readable. Both are in the log.
    ImGui::Text("Game jitter: %s", jitter.c_str());
    ImGui::Text("Jitter source: %s; camera uploads this frame %u, jittered main camera %u",
                (diagnostics.from_upload.load() ? "an earlier upload (the bound camera is not jittered)" : "the bound camera"),
                diagnostics.camera_uploads.load(), diagnostics.jittered_uploads.load());
  }
  ImGui::TextWrapped("%s", twattila::texture_lod_bias::Report().c_str());
  for (const auto& pin : renderer_pins) {
    if (pin.address != nullptr) {
      const auto text = [&pin](int value) {
        return (pin.game_float != nullptr) ? std::format("{}", std::bit_cast<float>(value)) : std::format("{}", value);
      };
      ImGui::Text("%s: %s%s", pin.name, text(*pin.address).c_str(),
                  (pin.set ? std::format(" (the game's: {})", text(pin.game_value)).c_str() : ""));
    } else if (pin.searched) {
      ImGui::TextWrapped("%s not found: %s", pin.name, pin.details.c_str());
    }
  }
  if (completed != 0) {
    ImGui::Text("Upscaler history resets: skipped frames %llu, restarts %llu",
                static_cast<unsigned long long>(diagnostics.skipped_frames.load()),
                static_cast<unsigned long long>(diagnostics.restarts.load()));
  }
  if (control.value != nullptr) {
    ImGui::Text("r_PostAAMode: %d%s", control.last_seen,
                (control.controlling ? std::format(" (the game's own: {}; set again by the game {} times)", control.game_value, control.rewrites).c_str()
                                     : " (the game's own)"));
  } else if (control.searched) {
    ImGui::TextWrapped("r_PostAAMode not found: %s", control.details.c_str());
  }
  if (control.setup_searched) {
    ImGui::TextWrapped("Jitter setup: %s%s; pause flag check: %s%s", control.jitter_setup.details.c_str(),
                       (control.jitter_setup.applied ? ", replaced by the addon's own jitter" : ""),
                       control.pause_flag_check.details.c_str(), (control.pause_flag_check.applied ? ", skipped" : ""));
  }
  ImGui::Separator();
  if (ImGui::Button("Count the lights and particles (debug, one frame)")) rysesonofrome::particle_counts::CountFrame();
  ImGui::TextWrapped("Counted frame: %s", rysesonofrome::particle_counts::LastFrameText().c_str());
  ImGui::TextWrapped("Lights: the game lights 255 at most (Light limit). Particle vertices: the most of the frame's buffer used, "
                     "65535 with the addon (the game: 30720); parts that did not fit are not drawn (they blink). "
                     "Particles not spawned: Particle memory full. Counted for one frame by the button above.");
  if (performance.gpu_samples != 0) {
    ImGui::Separator();
    ImGui::Text("GPU input preparation: %.3f ms", performance.gpu_ms[1]);
    ImGui::Text("GPU upscaler (its inputs, the helper's evaluation, its result): %.3f ms", performance.gpu_ms[2]);
    ImGui::Text("GPU copy into the game's target: %.3f ms", performance.gpu_ms[3]);
    ImGui::TextWrapped("Averages since selecting this AA mode, measured only while Advanced is open.");
  }
  ImGui::Separator();
  if (ImGui::Button("Log one frame's passes after the TAA (debug, ReShade.log)")) {
    trace_requested.store(true);
  }
  if (ImGui::Button("Trace one frame (debug, ryse_frame_trace.txt next to the exe)")) {
    talesofarise::frame_trace::Request();
  }
  if (const std::string status = talesofarise::frame_trace::Status(); !status.empty()) {
    ImGui::TextWrapped("%s", status.c_str());
  }
  if (ImGui::Button("Save two upscaled frames' stages (debug, PNGs next to the exe)")) {
    capture_requested.store(true);
    capture_result = "Waiting for an upscaled frame (an AA mode below 100%)";
  }
  if (!capture_result.empty()) ImGui::TextWrapped("%s", capture_result.c_str());
  if (ImGui::Button("Capture the upscaler's inputs (debug, 4 frames, ryse_dlss_capture_* next to the exe)")) {
    rysesonofrome::dlss_capture::Request();
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("For flickering while paused: pause where it flickers, then press this.");
  }
  if (const std::string status = rysesonofrome::dlss_capture::Status(); !status.empty()) {
    ImGui::TextWrapped("%s", status.c_str());
  }
  ImGui::BeginDisabled(shadow_trace_frames.load() != 0);
  if (ImGui::Button("Trace the shadow maps for 300 frames (debug, ryse_shadow_trace.txt next to the exe)")) {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    const std::lock_guard lock(shadow_trace.mutex);
    shadow_trace.file.open(std::filesystem::path(exe).parent_path() / L"ryse_shadow_trace.txt", std::ios::trunc);
    if (shadow_trace.file) {
      shadow_trace.file << "Graphics cvars: game's value -> the addon's request -> what the game kept\n";
      for (const auto& option : quality_options) {
        shadow_trace.file << std::format("{} (choice {}):\n", option.label, option.choice);
        for (const auto& entry : option.cvars) {
          if (entry.cvar == nullptr) {
            shadow_trace.file << std::format("  {}: not found\n", entry.name);
          } else if (entry.set) {
            shadow_trace.file << std::format("  {}: {} -> {} -> {}\n", entry.name, entry.game_value, entry.requested, entry.set_value);
          } else {
            shadow_trace.file << std::format("  {}: the game's\n", entry.name);
          }
        }
      }
      shadow_trace.file << "\nPer frame: depth target | maps, share of the target | [x,y width x height: draws]\n";
      shadow_trace.frame = 0;
      shadow_trace.targets.clear();
      shadow_trace_frames.store(SHADOW_TRACE_FRAMES);
      shadow_trace_result = "Tracing: stand still where the shadows flicker for a few seconds.";
    } else {
      shadow_trace_result = "Could not create ryse_shadow_trace.txt next to the exe.";
    }
  }
  ImGui::EndDisabled();
  if (!shadow_trace_result.empty()) ImGui::TextWrapped("%s", shadow_trace_result.c_str());
  ImGui::BeginDisabled(options_measure.active);
  if (ImGui::Button("Measure every option's choices (debug, a few minutes, ryse_options_measure.txt)")) {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    options_measure.file.open(std::filesystem::path(exe).parent_path() / L"ryse_options_measure.txt", std::ios::trunc);
    if (options_measure.file) {
      options_measure.file << std::format("Averages over {} frames, {} frames after each choice. The other options as you set them.\n"
                                          "Option | choice | scene draws | scene indices | shadow draws | shadow indices | frame ms\n",
                                          MEASURE_FRAMES, MEASURE_SETTLE_FRAMES);
      for (size_t index = 0; index < quality_options.size(); ++index) {
        options_measure.saved_choices[index] = quality_options[index].choice;
      }
      // The first option measured: the graphics preset is skipped.
      options_measure.option = 1;
      options_measure.choice = 0;
      options_measure.frame = 0;
      options_measure.sums = {};
      quality_options[options_measure.option].choice = 0;
      draw_counts.scene_draws.store(0);
      draw_counts.scene_indices.store(0);
      draw_counts.shadow_draws.store(0);
      draw_counts.shadow_indices.store(0);
      options_measure.last_present = std::chrono::steady_clock::now();
      options_measure.active = true;
      counting_draws.store(true);
      options_measure.result = "Measuring: stand still, do not touch anything until it says done.";
    } else {
      options_measure.result = "Could not create ryse_options_measure.txt next to the exe.";
    }
  }
  ImGui::EndDisabled();
  if (!options_measure.result.empty()) ImGui::TextWrapped("%s", options_measure.result.c_str());
  // Pixel trace (pixel_trace.hpp): a red cross marks the pixel.
  ImGui::SliderFloat2("Traced pixel (% of width, height)", traced_pixel.data(), 0.f, 100.f, "%.1f%%");
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  const ImVec2 cross = {screen.x * traced_pixel[0] / 100.f, screen.y * traced_pixel[1] / 100.f};
  ImDrawList* foreground = ImGui::GetForegroundDrawList(nullptr);
  foreground->AddLine({cross.x - 12.f, cross.y}, {cross.x + 12.f, cross.y}, IM_COL32(255, 0, 0, 255), 2.f);
  foreground->AddLine({cross.x, cross.y - 12.f}, {cross.x, cross.y + 12.f}, IM_COL32(255, 0, 0, 255), 2.f);
  if (ImGui::Button("Trace this pixel for one frame")) {
    rysesonofrome::pixel_trace::Request(traced_pixel[0] / 100.f, traced_pixel[1] / 100.f);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Finds which of the game's draws paint the pixel under the red cross, with their mesh (index\n"
                      "count, buffers), shaders and skinning bones. During the next frame, every draw, dispatch, clear\n"
                      "and copy that changes it is saved to ryse_pixel_trace.txt next to the game's exe (one short hitch).");
  }
  ImGui::TextWrapped("%s", rysesonofrome::pixel_trace::Status().c_str());
  if (ImGui::Button("Save the game's code for analysis (debug, about 55 MB)")) {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    saved_image = rysesonofrome::engine_memory::SaveImage(std::filesystem::path(exe).parent_path() / L"ryse_image.bin");
    renodx::utils::log::i("[Ryse DLSS] Saved the game's image: ", saved_image);
  }
  if (!saved_image.empty()) ImGui::TextWrapped("%s", saved_image.c_str());
  if (ImGui::Button("Save particle effect names (debug, ryse_particle_effects.txt next to the exe)")) {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    saved_particle_names =
        rysesonofrome::particle_counts::SaveNames(std::filesystem::path(exe).parent_path() / L"ryse_particle_effects.txt");
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Every particle effect part seen since the game began: the kind its particle option sees (fire,\n"
                      "sparks, smoke, blood, other), its effect, texture and material.");
  }
#ifdef RYSE_ATTACK_PATTERNS  // a development build's (the game's own encrypted script files)
  if (ImGui::Button("Save the enemy attack patterns at the next game start (debug, ryse_attack_patterns next to the exe)")) {
    save_attack_patterns.store(true);
    reshade::set_config_value(nullptr, "Ryse AA", "SaveAttackPatterns", true);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("The files that decide which enemies attack you and when (Scripts/AI/AttackPatterns in the game's\n"
                      "encrypted Scripts.pak), copied as the game reads them when it starts. Restart the game after.");
  }
  if (const std::string status = rysesonofrome::attack_patterns::Status(); !status.empty()) {
    ImGui::TextWrapped("Attack patterns: %s", status.c_str());
  } else if (save_attack_patterns.load()) {
    ImGui::TextWrapped("Attack patterns: restart the game; they are saved when it starts.");
  }
#endif
  ImGui::TextWrapped("Particle counts: %s%s%s", rysesonofrome::particle_counts::Details().c_str(),
                     (saved_particle_names.empty() ? "" : "; saved "), saved_particle_names.c_str());
  if (ImGui::Button("Save the game's settings (debug, ryse_cvars.txt next to the exe)")) {
    void* console = FindGameConsole();
    // The memory a game pointer leads to is committed and accessible for `size` bytes.
    const auto readable = [](const void* address, size_t size) {
      MEMORY_BASIC_INFORMATION info = {};
      return address != nullptr && VirtualQuery(address, &info, sizeof(info)) != 0 && info.State == MEM_COMMIT
             && (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0
             && static_cast<const uint8_t*>(address) + size <= static_cast<const uint8_t*>(info.BaseAddress) + info.RegionSize;
    };
    const uint8_t* variables = nullptr;
    if (readable(console, CONSOLE_VARIABLES + sizeof(void*))) {
      variables = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(console) + CONSOLE_VARIABLES);
    }
    if (console == nullptr) {
      saved_cvars = std::format("The game's console was not found ({})", game_console.details);
    } else if (!readable(variables, 0x30) || variables[0x29] == 0) {
      saved_cvars = std::format("The game's console variables were not found (console {}, {})", console, game_console.details);
    } else {
      const auto module = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
      const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(module + reinterpret_cast<const IMAGE_DOS_HEADER*>(module)->e_lfanew);
      const uint8_t* module_end = module + nt->OptionalHeader.SizeOfImage;
      const auto child = [](const uint8_t* node, size_t offset) { return *reinterpret_cast<const uint8_t* const*>(node + offset); };
      const int restricted = *game_console.restricted;
      std::wstring exe(32768, L'\0');
      exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
      const auto path = std::filesystem::path(exe).parent_path() / L"ryse_cvars.txt";
      std::ofstream file(path, std::ios::trunc);
      uint32_t count = 0;
      std::string problem;
      for (const uint8_t* node = child(variables, 0); node != variables && count < 100000; ++count) {
        if (!readable(node, 0x30)) {
          problem = std::format(", stopped at an unreadable node {}", static_cast<const void*>(node));
          break;
        }
        const char* name = *reinterpret_cast<const char* const*>(node + 0x18);
        void* cvar = *reinterpret_cast<void* const*>(node + 0x20);
        void* const* table = (readable(cvar, sizeof(void*)) ? *static_cast<void* const* const*>(cvar) : nullptr);
        const bool valid_cvar = readable(table, CVAR_GET_FLAGS + sizeof(void*))
                                && reinterpret_cast<const uint8_t*>(table) >= module
                                && reinterpret_cast<const uint8_t*>(table) < module_end;
        if (readable(name, 1)) {
          file << name;
        }
        if (valid_cvar) {
          const char* value = reinterpret_cast<const char* (*)(void*)>(table[CVAR_GET_STRING / sizeof(void*)])(cvar);
          const int flags = reinterpret_cast<int (*)(void*)>(table[CVAR_GET_FLAGS / sizeof(void*)])(cvar);
          file << " = " << (readable(value, 1) ? value : "?") << std::format("  [flags {:#x}]", flags);
        } else {
          file << " (not a variable the addon can read)";
        }
        file << '\n';
        // In-order successor: the right subtree's first node, else the first ancestor reached from a left child.
        if (const uint8_t* right = child(node, 0x10); right[0x29] == 0) {
          node = right;
          while (child(node, 0)[0x29] == 0) {
            node = child(node, 0);
          }
        } else {
          const uint8_t* parent = child(node, 8);
          while (parent[0x29] == 0 && node == child(parent, 0x10)) {
            node = parent;
            parent = child(node, 8);
          }
          node = parent;
        }
      }
      const void* width = GetGameCvar(console, "r_Width");
      saved_cvars = std::format("Saved {} console variables to {}{}; con_restricted {}; GetCVar(r_Width) {} ({}){}", count,
                                reinterpret_cast<const char*>(path.u8string().c_str()), problem, restricted, width,
                                (width == resolution.width ? "the renderer's" : "not the renderer's, or an AA mode was never on"),
                                (file ? "" : "; writing failed"));
    }
    renodx::utils::log::i("[Ryse DLSS] ", saved_cvars);
  }
  if (!saved_cvars.empty()) ImGui::TextWrapped("%s", saved_cvars.c_str());
  ImGui::Separator();
  if (int source = (own_jitter.load() ? (jitter_while_paused.load() ? 1 : 0) : 2);
      ImGui::Combo("Jitter", &source,
                   "The addon's own (still while paused)\0The addon's own (always on)\0The game's (stops in slow motion and pauses)\0")) {
    own_jitter.store(source != 2);
    jitter_while_paused.store(source == 1);
    reshade::set_config_value(nullptr, "Ryse AA", "OwnJitter", source != 2);
    reshade::set_config_value(nullptr, "Ryse AA", "JitterWhilePaused", source == 1);
    // Measures the new jitter from the start; the upscaler's history restarts.
    Reset();
  }
}

// A game setting's row: a slider over its items, showing the current one (as RenoDX's labelled settings), disabled
// while `locked`; with Advanced its cvars.
inline void OptionSlider(QualityOption* option, bool locked, bool advanced) {
  const bool world_seen = taa_frame.load(std::memory_order_relaxed) != UINT64_MAX;
  ImGui::BeginDisabled(locked);
  if (option->highlighted) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.75f, 0.2f, 1.f));
  if (ImGui::SliderInt(option->label, &option->choice, 0, option->choice_count - 1, ChoiceName(*option, option->choice),
                       ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
    reshade::set_config_value(nullptr, "Ryse Game Settings", option->key, option->choice);
  }
  if (option->highlighted) ImGui::PopStyleColor();
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("%s", option->tooltip);
  }
  if (!advanced || option->cvars.empty()) return;
  std::string values;
  for (const auto& entry : option->cvars) {
    std::string value = "in-game";
    if (entry.looked_up && entry.cvar == nullptr) {
      value = "not found";
    } else if (entry.reverts >= CVAR_REFUSED_REVERTS) {
      value = "refused (the game puts its value back)";
    } else if (entry.set) {
      value = std::format("{:g} -> {:g}", entry.game_value, entry.set_value);
    } else if (!world_seen) {
      value = "waiting for the game's world";
    }
    values += std::format("{}{}: {}", (values.empty() ? "" : ", "), entry.name, value);
  }
  ImGui::TextWrapped("%s", values.c_str());
}

// Graphics 2 of 2 (the renodx page draws it; once the DLSS add-on's overlay): the game's settings above its High and
// their presets, or (`experimental`) the Experimental ones and their buttons.
inline void DrawGameSettings(bool experimental, bool advanced) {
  if (experimental) {
    ImGui::TextWrapped("Experimental: the presets above leave these alone; only the buttons below change them.");
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.75f, 0.2f, 1.f));
    ImGui::TextWrapped("Can be heavy and may not work. The on / off switches are features the game shipped off and "
                       "may crash it: turn them off if something goes wrong. Particles blinking or missing: lower the "
                       "particle sliders.");
    ImGui::PopStyleColor();
    // Sets every Experimental option to its first item or to ATN's setting (atn_choice), saved.
    const auto experimental_button = [](const char* label, const char* tooltip, bool atn) {
      if (ImGui::Button(label)) {
        for (auto& option : quality_options) {
          if (!option.experimental) continue;
          option.choice = (atn ? option.atn_choice : option.default_choice);
          reshade::set_config_value(nullptr, "Ryse Game Settings", option.key, option.choice);
        }
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
      }
    };
    experimental_button("Reset##Experimental", "Every Experimental option back to the in-game setting (off), Light limit 512.",
                        false);
    ImGui::SameLine();
    experimental_button("ATN's setting", "Every switch on (high quality shadows: extra cascades), Particle memory 16x, "
                                         "particles: fire 2x, sparks 8x, smoke and dust 1.5x, blood 3x, other 1.5x, Light limit 512.",
                        true);
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.75f, 0.2f, 1.f));
    ImGui::TextWrapped("Game settings above the game's High. Most apply at once; some need a level load (e.g. texture "
                       "streaming) and detail can take a few seconds to stream in. Nx: N times the in-game preset's value.");
    ImGui::TextWrapped("Heaviest: Screen-space reflections (GPU) and Detail distance (CPU and GPU) at their higher settings.");
    ImGui::PopStyleColor();
    // A button that sets every option to the choice `pick` gives it, saved.
    // preset: -1 Reset, a GRAPHICS_PRESETS index, or GRAPHICS_PRESETS.size() for MAXED OUT.
    const auto preset_button = [](const char* label, const char* tooltip, int preset) {
      if (ImGui::Button(label)) {
        for (auto& option : quality_options) {
          if (option.experimental || option.audio) continue;
          int choice = option.choice_count - 1;
          if (preset < 0) {
            choice = option.default_choice;
          } else if (preset < static_cast<int>(GRAPHICS_PRESETS.size())) {
            choice = option.preset_choices[preset];
          }
          option.choice = choice;
          reshade::set_config_value(nullptr, "Ryse Game Settings", option.key, option.choice);
        }
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tooltip);
      }
    };
    preset_button("Reset", "Every option back to the in-game setting.", -1);
    for (int preset = 0; preset < static_cast<int>(GRAPHICS_PRESETS.size()); ++preset) {
      ImGui::SameLine();
      preset_button(GRAPHICS_PRESETS[preset].name, GRAPHICS_PRESETS[preset].tooltip, preset);
    }
    ImGui::SameLine();
    preset_button("MAXED OUT", "Every option at its highest (distances and details 64x), Experimental ones excepted.",
                  static_cast<int>(GRAPHICS_PRESETS.size()));
  }
  const bool particle_memory = ParticleMemoryChoice() != 0;
  for (auto& option : quality_options) {
    if (option.experimental != experimental || option.audio) continue;
    // The particle sliders need Particle memory (OnPresent keeps them at the in-game setting without it).
    const bool locked = !particle_memory && std::ranges::any_of(PARTICLE_OPTIONS, [&](const ParticleOption& particle) {
      return particle.key == option.key;
    });
    OptionSlider(&option, locked, advanced);
  }
  if (experimental && taa_frame.load(std::memory_order_relaxed) == UINT64_MAX) {
    ImGui::TextWrapped("They apply once the game draws its world with its Temporal Anti-Aliasing on.");
  }
}

// Graphics 2 of 2's Audio (once the DLSS add-on's overlay): the voice and text languages, the game's sound mixing.
inline void DrawAudio(bool advanced) {
  for (auto& language : language_choices) {
    if (ImGui::SliderInt(language.label, &language.choice, 0, static_cast<int>(LANGUAGE_NAMES.size()) - 1,
                         LANGUAGE_LABELS[language.choice], ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
      reshade::set_config_value(nullptr, "Ryse Game Settings", language.key, language.choice);
      language.applied = false;
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", language.tooltip);
    }
  }
  for (auto& option : quality_options) {
    if (option.audio) {
      OptionSlider(&option, false, advanced);
    }
  }
}

// After the HDR part's attach (mods::shader::Use has attached state and command_action, draw_dispatch::Use the fast
// dispatch, device_loss::InstallLast its last handlers): `module` is the add-on's, for frame generation's folder.
// Frame generation's HUD-less image goes through the HDR part's swap chain shaders with its shader constants
// (`injection_bytes` at `injection`, register b13).
// Before the resource upgrades' own events (addon.cpp): the game's clears and copies by its own textures, and what its shaders
// declare.
inline void InstallFrameEvents() {
  reshade::register_event<reshade::addon_event::init_pipeline>(twattila::display_twins::OnInitPipeline);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(twattila::display_twins::OnDestroyPipeline);
  reshade::register_event<reshade::addon_event::clear_render_target_view>(OnClearTarget);
  reshade::register_event<reshade::addon_event::copy_resource>(OnCopyTexture);
  reshade::register_event<reshade::addon_event::copy_texture_region>(OnCopyTextureBox);
}

inline void UninstallFrameEvents() {
  reshade::unregister_event<reshade::addon_event::init_pipeline>(twattila::display_twins::OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(twattila::display_twins::OnDestroyPipeline);
  reshade::unregister_event<reshade::addon_event::clear_render_target_view>(OnClearTarget);
  reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyTexture);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(OnCopyTextureBox);
}

inline void Install(std::span<const uint8_t> vertex_code, std::span<const uint8_t> pixel_code, const void* injection, UINT injection_bytes) {
  if (attached) return;
  // Settings apply at launch, without opening the overlay.
  if (int saved_mode = 0; reshade::get_config_value(nullptr, "Ryse AA", "Mode", saved_mode)
                          && saved_mode >= 0 && static_cast<size_t>(saved_mode) < AA_MODES.size()) {
    requested_mode.store(static_cast<AAMode>(saved_mode));
  }
  if (uint32_t saved_preset = 0; reshade::get_config_value(nullptr, "Ryse AA", "Preset", saved_preset)
                                 && std::ranges::find(PRESETS, saved_preset, &PresetSettings::value) != PRESETS.end()) {
    preset.store(saved_preset);
  }
  if (bool value = true; reshade::get_config_value(nullptr, "Ryse AA", "OwnJitter", value)) own_jitter.store(value);
  if (bool value = false; reshade::get_config_value(nullptr, "Ryse AA", "JitterWhilePaused", value)) jitter_while_paused.store(value);
  if (bool value = false; reshade::get_config_value(nullptr, "Ryse AA", "SaveAttackPatterns", value)) {
    save_attack_patterns.store(value);
  }
  if (float value = 50.f; reshade::get_config_value(nullptr, "Ryse AA", "CustomScale", value) && std::isfinite(value)) {
    custom_scale.store(std::clamp(std::round(value), MIN_CUSTOM_SCALE, 100.f));
  }
  for (auto& option : quality_options) {
    option.choice = option.default_choice;
    if (int choice = 0; reshade::get_config_value(nullptr, "Ryse Game Settings", option.key, choice)) {
      option.choice = std::clamp(choice, 0, option.choice_count - 1);
    }
  }
  for (auto& language : language_choices) {
    if (int choice = 0; reshade::get_config_value(nullptr, "Ryse Game Settings", language.key, choice)) {
      language.choice = std::clamp(choice, 0, static_cast<int>(LANGUAGE_NAMES.size()) - 1);
      language.applied = (language.choice == 0);
    }
  }
  if (bool value = false; reshade::get_config_value(nullptr, "Ryse AA", "GBufferFilter", value)) gbuffer_filter.store(value);
  if (int choice = 2; reshade::get_config_value(nullptr, "Ryse AA", "TextureLodBias", choice)) {
    texture_lod_bias_choice = std::clamp(choice, 0, 3);
  }
  reshade::get_config_value(nullptr, "Ryse AA", "GameRenderWidth", saved_game_size[0]);
  reshade::get_config_value(nullptr, "Ryse AA", "GameRenderHeight", saved_game_size[1]);
  const auto load_choice = [](const char* key, std::atomic<int>* value, size_t count) {
    if (int saved = 0; reshade::get_config_value(nullptr, "Ryse AA", key, saved)) {
      value->store(std::clamp(saved, 0, static_cast<int>(count) - 1));
    }
  };
  load_choice("Upscaler", &upscaler, UPSCALERS.size());
  load_choice("AntiAliasingDlssInput", &dlss_input, DLSS_INPUTS.size());
  load_choice("RayReconstruction", &ray_reconstruction, RAY_RECONSTRUCTION_OLD.size());
  ray_reconstruction.store(RAY_RECONSTRUCTION_OLD[ray_reconstruction.load()]);
  load_choice("RayReconstructionPreset", &ray_reconstruction, RAY_RECONSTRUCTION_CHOICES.size());
  load_choice("MotionPrecision", &motion_precision, MOTION_PRECISIONS.size());
  load_choice("UpscalingDebugView", &upscaling_debug_view, 2);
  load_choice("FrameGenerationMethod", &frame_method, FRAME_METHODS.size());
  load_choice("FrameGenerationHudRecomposition", &hud_recomposition, 2);
  load_choice("FrameGenerationPreset", &frame_preset, 4);
  load_choice("FrameGenerationDebugView", &frame_debug_view, 3);
  // Tales' frame generation keys and limits.
  if (bool value = false; reshade::get_config_value(nullptr, "Ryse AA", "FrameGeneration", value)) frame_generation.store(value);
  if (bool value = true; reshade::get_config_value(nullptr, "Ryse AA", "ReflectionDistanceHint", value)) {
    reflection_distance_hint.store(value);
  }
  if (uint32_t value = 2; reshade::get_config_value(nullptr, "Ryse AA", "FrameGenerationMultiplier", value)) {
    frame_multiplier.store(value <= 6 ? value : 2u);
  }
  if (int saved = 0; reshade::get_config_value(nullptr, "Ryse AA", "Reflex", saved)) {
    reflex.store(std::clamp(saved, 0, static_cast<int>(REFLEX_CHOICES.size()) - 1));
  } else if (bool boost = false; reshade::get_config_value(nullptr, "Ryse AA", "ReflexBoost", boost) && boost) {
    reflex.store(2);
  }
  if (uint32_t value = 0; reshade::get_config_value(nullptr, "Ryse AA", "FrameGenerationFrameLimit", value)) {
    frame_limit.store(std::min(value, 240u));
  }
  // The HDR-only download (no helper): the game's TAA, the saved mode kept for the full download.
  if (!twattila::dlaa_bridge::HelperInstalled()) {
    requested_mode.store(AAMode::OFF);
    renodx::utils::log::i("[Ryse DLSS] renodx-tw-dlaa64.exe is not next to the add-on: the game's TAA, no frame generation.");
  }
  twattila::frame_generation::Install(vertex_code, pixel_code, injection, injection_bytes, __fg_hdr10);
  twattila::reflex::Install();
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  reshade::register_event<reshade::addon_event::present>(OnPresent);
  // The texture LOD bias: the main view learned first, then the shared module's binding.
  twattila::texture_lod_bias::SetMainView([] { return main_view_bound.load(std::memory_order_relaxed); });
  reshade::register_event<reshade::addon_event::bind_viewports>(OnBindViewports);
  reshade::register_event<reshade::addon_event::bind_viewports>(twattila::texture_lod_bias::OnBindViewports);
  reshade::register_event<reshade::addon_event::init_sampler>(twattila::texture_lod_bias::OnInitSampler);
  reshade::register_event<reshade::addon_event::destroy_sampler>(twattila::texture_lod_bias::OnDestroySampler);
  reshade::register_event<reshade::addon_event::push_descriptors>(twattila::texture_lod_bias::OnPushDescriptors);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::texture_lod_bias::OnDestroyDevice);
  command_action::Register(OnTaaDraw, {.shader_hash = TAA_SHADER, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  for (const uint32_t shader_hash : {rysesonofrome::hair_motion::SHADERS[0], rysesonofrome::hair_motion::SHADERS[1],
                                     rysesonofrome::hair_motion::OTHER_BLENDED_SHADER}) {
    command_action::Register(OnHairMotionDraw, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  // The place before the tone mapper and the passes behind it: command-wide, only between the velocity pack and Present.
  command_action::Register(OnSceneCommand, {.command_types = command_action::COMMAND_TYPE_DIRECT_DRAW | command_action::COMMAND_TYPE_DISPATCH});
  command_action::fast::SetGate(OnSceneCommand, {.active = [](reshade::api::command_list*) { return display::watching.load(std::memory_order_relaxed); }});
  command_action::Register(OnVelocityPackDraw, {.shader_hash = VELOCITY_PACK_SHADER, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  command_action::Register(OnSceneCopyDraw, {.shader_hash = SCENE_COPY_SHADER, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  for (const uint32_t shader_hash : TONEMAP_SHADERS) {
    command_action::Register(OnFirstSceneReader, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
    command_action::Register(OnTonemapDraw, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : MOTION_BLUR_SHADERS) {
    command_action::Register(OnFirstSceneReader, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : {HALF_SCENE_SHADER, BLOOM_HALF_SHADER}) {
    command_action::Register(OnFirstSceneReader, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : {TAA_SHADER, TAA_1X_SHADER}) {
    command_action::Register(OnTaaBehindUpscaler, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : {SMAA_EDGES_SHADER, SMAA_WEIGHTS_SHADER, SMAA_BLEND_SHADER}) {
    command_action::Register(OnSmaaDraw, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : POST_SHADERS) {
    command_action::Register(OnPostDraw, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  command_action::Register(OnUpscaleDraw, {.shader_hash = UPSCALE_SHADER, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  command_action::Register(OnReflectionDraw, {.shader_hash = REFLECTION_TRACE_SHADER, .command_types = command_action::COMMAND_TYPE_DIRECT_DRAW});
  for (const uint32_t shader_hash : {TILED_LIGHTING_SHADER, TILED_LIGHTING_SUN_SHADER, TILED_LIGHTING_NO_REFLECTIONS_SHADER}) {
    command_action::Register(OnLightingDispatch, {.shader_hash = shader_hash, .command_types = command_action::COMMAND_TYPE_DISPATCH});
  }
  rysesonofrome::dlss::constants::Use(DLL_PROCESS_ATTACH);
  rysesonofrome::dlss::constants::SetUploadCallback(OnCameraUpload);
  attached = true;
}

// Before the HDR part's detach (command_action still attached for the Unregister calls).
inline void Uninstall() {
  if (!attached) return;
  command_action::fast::ClearGate(OnSceneCommand);
  command_action::Unregister(OnSceneCommand);
  command_action::Unregister(OnVelocityPackDraw);
  command_action::Unregister(OnSceneCopyDraw);
  command_action::Unregister(OnFirstSceneReader);
  command_action::Unregister(OnTonemapDraw);
  command_action::Unregister(OnTaaBehindUpscaler);
  command_action::Unregister(OnTaaDraw);
  command_action::Unregister(OnHairMotionDraw);
  command_action::Unregister(OnSmaaDraw);
  command_action::Unregister(OnPostDraw);
  command_action::Unregister(OnUpscaleDraw);
  command_action::Unregister(OnReflectionDraw);
  command_action::Unregister(OnLightingDispatch);
  rysesonofrome::dlss::constants::Use(DLL_PROCESS_DETACH);
  reshade::unregister_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
  twattila::reflex::Uninstall();
  twattila::frame_generation::Uninstall();
  rysesonofrome::pixel_trace::Stop();
  talesofarise::frame_trace::Stop();
  reshade::unregister_event<reshade::addon_event::draw>(OnDraw);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(OnDrawIndexed);
  reshade::unregister_event<reshade::addon_event::copy_resource>(OnTraceCopy);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(OnTraceCopyRegion);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(OnBindViewports);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(twattila::texture_lod_bias::OnBindViewports);
  reshade::unregister_event<reshade::addon_event::init_sampler>(twattila::texture_lod_bias::OnInitSampler);
  reshade::unregister_event<reshade::addon_event::destroy_sampler>(twattila::texture_lod_bias::OnDestroySampler);
  reshade::unregister_event<reshade::addon_event::push_descriptors>(twattila::texture_lod_bias::OnPushDescriptors);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::texture_lod_bias::OnDestroyDevice);
  twattila::texture_lod_bias::Shutdown();
  for (auto& pin : renderer_pins) {
    if (!pin.set) continue;
    std::atomic_ref<int>(*pin.address).store(pin.game_value, std::memory_order_relaxed);
    pin.set = false;
  }
  if (jitter_control.controlling) {
    std::atomic_ref<int>(*jitter_control.value).store(jitter_control.game_value, std::memory_order_relaxed);
    jitter_control.controlling = false;
  }
  if (uint8_t* cvars = (screen_res_pin.cvars != nullptr ? *screen_res_pin.cvars : nullptr); cvars != nullptr && screen_res_pin.set) {
    std::atomic_ref<int>(*reinterpret_cast<int*>(cvars + SCREEN_RES_CVAR)).store(screen_res_pin.game_value, std::memory_order_relaxed);
    screen_res_pin.set = false;
  }
  rysesonofrome::engine_memory::ApplyCodePatch(&jitter_control.jitter_setup, false);
  rysesonofrome::engine_memory::ApplyCodePatch(&jitter_control.pause_flag_check, false);
  rysesonofrome::engine_memory::ApplyCodePatch(&character_animation.lod_lists, false);
  rysesonofrome::hair_motion::Use(&hair_motion_code, false);
  rysesonofrome::particle_counts::Uninstall();
  rysesonofrome::attack_patterns::Uninstall();
  Reset();
  ReleaseGameDrawShaders();
  attached = false;
}

}  // namespace rysesonofrome::graphics
