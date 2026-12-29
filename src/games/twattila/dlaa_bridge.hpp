/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11_4.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <sstream>
#include <thread>
#include <string_view>
#include <span>
#include <tuple>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../utils/directx.hpp"
#include "../../utils/format.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./dlaa_bridge.h"
#include "./dlaa_helper/rrg_marker.hpp"
#include "./dlaa_helper/rt_body_map.h"
#include "./frame_trace.hpp"
#include "./module_version.hpp"
#include "./rt_pieces.hpp"

// The addon's side of the DLAA bridge (dlaa_bridge.h): on first use the 64-bit helper (renodx-tw-dlaa64.exe next to
// the addon) is started in a job that ends it with the game; the inputs (this frame linear, its depth and motion), the
// output and a fence are made shareable and their handles duplicated into it. Each frame: the fence signalled at the
// inputs, one request, and the helper's answer awaited on the CPU (it only submits its work, well under a millisecond);
// only then does the game's GPU wait for the helper's fence value, so a missing or late helper never stalls the GPU
// (no answer in 20 s: DLAA off; a request that may open the helper's devices goes on without it after OPEN_FIRST_MS
// instead, until its late answer: PollOpening). With Ray Reconstruction its guides too
// (written by the addon's G-buffer pass). With ray tracing (rt_scene.hpp) its textures too, and a request of its own
// each frame (TraceScene). With frame generation (frame_generation.hpp) the presented frame and the HUD-less frame in
// fg_format too, and a request at each present (PresentFrame). D3D11.4 (shared fences).
// A watcher thread follows the helper (Start): when it stops, does not answer or its GPU work stays stuck, what the game's
// GPU still waits for from it is signalled by the helper's exe run once more (its "rescue" mode). Neither that thread nor
// the unload (Shutdown) makes a device in the game or touches the game's device: ReShade counts the devices made in the
// game's process and unloads the addons with the last one, on the thread that releases it.
namespace twattila::dlaa_bridge {

using Microsoft::WRL::ComPtr;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  uint64_t frame = UINT64_MAX;  // the frame the game's side last wrote it in (rt_core.hpp CopySkyCube)
};

// The ground's material at the frame's hits (rt_material_table.hpp TakeGround; Shared::rt_ground_sums on).
struct GroundRequest {
  std::array<ID3D11Texture2D*, RT_GROUND_SUMS> sums = {};  // of `generation`; null: there are none
  bool send_sums = false;                                  // the helper holds none of them
  uint32_t generation = 0;
  uint32_t size = 0;
  uint32_t join = 0;  // the form + 1; 0: no material
  uint32_t blends = 0;
  std::array<std::array<float, 4>, RT_GROUND_LEVELS> levels = {};
  std::array<uint32_t, RT_GROUND_MAPS> maps = {};
};

// The materials of a frame's placed draws (rt_material_table.hpp; Shared::rt_vertex_values on).
struct MaterialRequest {
  uint64_t vertex_values = 0;
  uint64_t instance_values = 0;
  uint64_t constants = 0;
  uint32_t values_generation = 0;
  uint32_t material_generation = 0;
  std::span<const RtMaterial> materials;
  std::span<const std::array<uint8_t, RT_CONSTANT_ROW_BYTES>> places;
  std::span<const RtSurface> surfaces;
  uint64_t moving_values = 0;
  std::span<const RtSurface> moving_surfaces;  // RT_SURFACES + 1 on
  std::span<const uint32_t> capture_surfaces;  // as TraceRequest::captures
  std::span<const uint32_t> capture_values;
  std::span<const RtAddedCorners> added_corners;
  GroundRequest ground;
};

// v73, a draw's first instance among its frame's soldiers or rigid things (object_motion.hpp), the frame as Shared::rt_bodies_frame counts it.
struct BodyRecord {
  uint32_t frame = 0;
  uint32_t first = RT_NO_BODY;
};

// v73: what `bridge.rt_bodies` holds (Shared::rt_bodies_frame and the four after it).
struct BodyAnswers {
  uint32_t frame = 0;  // 0: nothing
  uint32_t soldiers_now = 0;
  uint32_t soldiers_last = 0;
  uint32_t rigid_now = 0;
  uint32_t rigid_last = 0;
};

// A ray tracing request (rt_scene.hpp): its flags and settings, the frame's new captures (a leaf's opacity mask slice
// each) and the meshes it drew.
struct TraceRequest {
  uint32_t flags = 0;  // RT_SUN_SHADOWS, RT_AMBIENT_OCCLUSION
  uint32_t kept_frames = 0;  // Shared::rt_kept_frames
  uint32_t room_cut = 0;  // Shared::rt_room_cut
  float ambient_range = 2.f;
  uint32_t ambient_rays = 2;
  float sun_softness = 0.f;  // the sun's angular radius in degrees (0: hard shadows)
  uint32_t frame = 0;
  uint32_t width = 0;  // the render size (the textures' top-left)
  uint32_t height = 0;
  std::span<const RtCapture> captures;
  std::span<const uint32_t> slices;  // as the captures: each one's mask (RT_MASK_*)
  std::span<const float> cutoffs;    // and its alpha cut-off
  std::span<const uint32_t> capture_rows;  // and Shared::rt_capture_rows
  std::span<const uint64_t> drawn;
  // v9, with RT_LOCAL_LIGHTS: the local lights (world position, reach in metres; RT_MAX_LIGHTS at most).
  std::span<const std::array<float, 4>> lights;
  std::span<const std::array<float, 4>> light_colours;  // v11: as `lights`
  std::span<const uint8_t> light_kinds;                  // v32: as `lights`, RT_LIGHT_* (none: smooth)
  std::array<float, 16> view_projection = {};            // v11: the camera's registers (the ambient's history)
  std::array<float, 2> jitter = {};                      // RT_SCENE_JITTER: pixels, x right, y down
  std::array<float, 4> eye = {};                         // v43: rt_eye
  std::array<float, 4> drawn_jitter = {};                // v43: rt_jitter
  std::span<const RtPlacement> placements;               // v14: the known placed draws (RT_PLACEMENTS at most)
  // v16: the compact draws and the cluster sets new to the helper, each one's data as `new_set_data` (copied into the
  // second mapping, the offsets packed there; once the helper answered the last request it no longer reads it).
  std::span<const RtCompactDraw> compact;
  std::span<const float> compact_cutoffs;  // as `compact`
  std::span<const uint32_t> compact_rows;  // the same: Shared::rt_compact_rows
  std::span<const RtClusterSet> new_sets;
  std::span<const std::span<const uint8_t>> new_set_data;
  float light_size = 0.f;     // v18: the local lights' radius (metres) for soft shadows under Ray Reconstruction
  uint32_t shadow_rays = 1;   // v18: rays a pixel toward the sun and each light
  float sway_range = 0.f;     // v18: swaying copies within these metres of the camera (0: everywhere; with the sign set: the grass's alone)
  float grass_shadow_range = 0.f;  // v18: pixels farther (metres) trace without grass (0: every pixel with it)
  float grass_range = 0.f;  // Shared::rt_grass_range: grass (placed or drawn) farther (metres) out of the scene (0: all of it in)
  float grass_fade = 0.f;   // Shared::rt_grass_fade: the share of that range over which it thins out
  float units_range = 0.f;  // Shared::rt_units_range: RT_UNIT draws' instances farther (metres) out of the scene (0: all in)
  uint32_t scene_flags = 0;  // Shared::rt_scene_flags: RT_SCENE_*
  bool lobe_guide = false;   // RT_SCENE_RAY_REGENERATION's trace and Light Bounce: the guides' roughness is RT_REFLECTION_LOBE_GUIDE's
  uint32_t di_flags = 0;     // Shared::rt_di_flags: RT_DI_LIGHTS when this frame asks Path-Traced Torch Light
  std::span<const RtLight> all_lights;  // v46, the whole list: RT_LISTED_LIGHTS at most; empty: only `lights`
  bool lights_for_smoke = false;        // v75: all_lights are for the smoke's store and the fog march alone (RT_LIST_SMOKE)
  float middle_grey = 0.f;              // Shared::rt_middle_grey
  uint32_t volume_quality = RT_VOLUME_AUTO;  // Shared::rt_volume_quality, with RT_DI_LIGHT_VOLUME_SMOKE or RT_DI_LIGHT_VOLUME
  std::span<const RtLight> air_lights;       // Shared::rt_air_lights, RT_MAX_LIGHTS at most
  float smoke_torch_light = 0.f;             // Shared::rt_volume_fill
  float smoke_brightness = 1.f;              // Shared::rt_smoke_brightness
  // v73: each placement's, capture's and compact draw's first record (BodyRecord::first; fewer: the rest have none), and the frame they are of.
  std::span<const uint32_t> placement_bodies;
  std::span<const uint32_t> capture_bodies;
  std::span<const uint32_t> compact_bodies;
  uint32_t bodies_frame = 0;
  MaterialRequest materials;            // v77
  uint32_t smooth_edges = 0;            // Shared::rt_smooth_edges
};

// A ray-traced Light Bounce request (light_bounce.hpp through rt_scene.hpp): the render size, the bounce's size and its
// texels' render pixels, the rays per texel and their reach (metres), this frame's view-projection (the camera's
// registers).
struct BounceRequest {
  uint32_t frame = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t bounce_width = 0;
  uint32_t bounce_height = 0;
  uint32_t scale = 1;
  uint32_t rays = 4;
  float range = 10.f;
  std::array<float, 16> view_projection = {};
  std::array<float, 2> jitter = {};  // as TraceRequest's
  std::array<float, 4> eye = {};
  std::array<float, 4> drawn_jitter = {};
  // v8: path tracing (RT_PATH_TRACING), its surfaces past the first and paths a texel; the guides written this frame.
  uint32_t path_flags = 0;
  uint32_t path_bounces = 2;
  uint32_t path_samples = 1;
  float sharc_scene_scale = 0.f;  // Shared::rt_sharc_scene_scale (0: the helper's)
  bool guides = false;
  uint32_t restir_flags = 0;  // Shared::rt_restir_flags: RT_RESTIR_*
  // The shine and mirrors in the shared paths (RT_REFLECTION_UNIFIED) and their cube, NVIDIA's Sky Light's and the haze's too
  // (RT_REFLECTIONS_FOG): ReflectRequest's fields.
  uint32_t reflection_flags = 0;
  uint32_t environment_size = 0;
  uint32_t environment_count = 0;
  float strength = 1.f;       // Shared::rt_bounce_strength
  float camera_range = 0.f;   // Shared::rt_bounce_camera_range
};

// A DI request (v35, Path-Traced Torch Light; the addon's at the frame's first main-view light draw, after its light-surface
// pack): the frame and render size of the trace request that decided its pixels, RT_DI_LIGHTS (0: no pass, still answered).
struct DiRequest {
  uint32_t frame = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t di_flags = 0;
  uint32_t environment_size = 0;  // Shared::rt_environment_size / _count, with RT_DI_SUN and NVIDIA's Sky Light (0: none sent)
  uint32_t environment_count = 0;
};

// A late request (v72, late_light.hpp): the frame's trace, its render size, rt_positions.cs_5_0.hlsl's inverse_view_projection of
// the frame, RT_LATE_*.
// The see-through layers' draws of the frame (Shared::rt_layer_corners and on), of `materials` the lists alone.
struct LayerScene {
  uint64_t corners = 0;
  uint64_t values = 0;
  uint32_t generation = 0;
  uint32_t corner_count = 0;
  std::span<const RtLayerDraw> draws;
  std::span<const RtSurface> surfaces;  // as `draws`
  MaterialRequest materials;
};

struct LateRequest {
  uint64_t frame = 0;
  std::array<uint32_t, 2> size = {};
  std::array<float, 16> inverse_view_projection = {};
  uint32_t layer = RT_LATE_WATER;
  bool bounced = false;  // the bounce on them too (Shared::rt_late_bounced), into `rt_late_bounce`
  bool reflected = false;  // the reflection on them too (Shared::rt_late_reflected), into `rt_late_reflection`
  bool torched = false;  // the torches on them too (Shared::rt_late_torched), into `rt_late_torches`
  uint32_t see_through_layers = 0;  // RT_LATE_SEE_THROUGH's (Shared::rt_see_through_layers), into `rt_see_through`
  LayerScene layers;
};

// A reflections request (v8, rt_scene.hpp at the game's reflection pass): the render size, RT_REFLECTIONS and / or
// RT_SPECULAR_OCCLUSION, the GGX samples a pixel and the surfaces their paths go on past the first, the paths' reach
// past the first surface and the specular occlusion's (metres), this frame's view-projection, the guides written.
struct ReflectRequest {
  uint32_t frame = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t flags = 0;
  uint32_t reflection_flags = 0;  // Shared::rt_reflection_flags: RT_REFLECTION_*
  uint32_t samples = 1;
  uint32_t bounces = 1;
  float range = 10.f;
  float reflection_range = 10.f;
  std::array<float, 16> view_projection = {};
  std::array<float, 2> jitter = {};  // as TraceRequest's
  std::array<float, 4> eye = {};
  std::array<float, 4> drawn_jitter = {};
  bool guides = false;
  // The faces' size in `bridge.rt_environment` and how many times they were written (PrepareOptions::environment; 0: none).
  uint32_t environment_size = 0;
  uint32_t environment_count = 0;
};

// A frame generation request (frame_generation.hpp): the game's window, the settings, whether the HUD-less frame and
// this frame's DLAA inputs (the depth and motion textures, their size and jitter) were written, and the camera (row
// vectors, without the jitter).
struct FrameRequest {
  HWND window = nullptr;
  uint32_t multiplier = 0;
  bool reflex_boost = false;
  uint32_t frame_limit = 0;  // Reflex's or Xe Low Latency's, frames per second (0: none)
  uint32_t preset = 0;       // NVIDIA's A-C as 1-3 (0: the driver's)
  bool hud_recomposition = false;
  uint32_t debug_view = 0;  // 1 the HUD-less image, 2 the UI layer tinted (0: off)
  bool sdr_output = false;
  bool hudless = false;
  bool inputs = false;
  uint32_t frame_index = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  float jitter_x = 0.f;
  float jitter_y = 0.f;
  bool reset = false;
  std::array<float, 16> view_to_clip = {};
  std::array<float, 16> view_projection = {};
  std::array<float, 16> previous_view_projection = {};
  std::array<float, 12> camera = {};  // position, right, up, forward
  std::array<float, 3> world = {};    // the matrices' and the position's origin in the world (Shared::fg_world)
  float near_plane = 0.f;
  float far_plane = 0.f;
  uint32_t sync_interval = 0;  // the game's at this present (0: V-Sync off)
  bool left_click = false;     // the left mouse button went down this frame (Reflex's flash indicator)
  bool motion = false;         // `bridge.fg_motion` holds this frame's (PrepareOptions::fg_motion)
  bool haze = false;           // `bridge.fg_haze` holds this frame's (PrepareOptions::fg_haze)
  bool hud_alpha = false;      // `bridge.fg_hud_alpha` holds this frame's (PrepareOptions::fg_hud_alpha)
};

// A set's optional textures (Prepare; each made only when asked for).
struct PrepareOptions {
  // The size of the upscaler's and the rays' inputs, the frame drawn into their top-left corner; {0, 0}: the display's [NV: RTXPT v1.9.0
  // SampleCommon/RenderTargets.cpp:51-52 and :224-225: every input at the render size, what the upscaler writes at the display's].
  std::array<UINT, 2> input_size = {};
  // Nothing is made or let go: whether a set stands that is not the one asked for (never part of the set's own options).
  bool ask_only = false;
  // The upscalers' motion format: R16G16_FLOAT or R32G32_FLOAT [NV: DLSS Programming Guide 310.9.16 3.3 and 3.6.1,
  // "RG32_FLOAT or RG16_FLOAT"; DLSS-RR Integration Guide 3.4.6]; `bridge.motion` and `bridge.fg_motion` R32G32B32A32_FLOAT
  // for R32G32_FLOAT where D3D11 does not share that (Prepare), the helper taking each from the resource.
  DXGI_FORMAT motion_format = DXGI_FORMAT_R16G16_FLOAT;
  // `bridge.motion` with four channels, its z for RT_SCENE_MOTION_DEPTH, with ray tracing: R32G32B32A32_FLOAT for R32G32_FLOAT,
  // R16G16B16A16_FLOAT for R16G16_FLOAT [NV: NRD-Sample's Mv, Source/NRDSample.cpp:2535, RGBA16F; RTXDI FullSample's].
  bool motion_depth = false;
  // `bridge.depth`'s: R32_FLOAT, or R16_FLOAT (anti_aliasing.hpp's test switch) [NV: ibid. 3.3, "any format with one
  // channel in it"].
  DXGI_FORMAT depth_format = DXGI_FORMAT_R32_FLOAT;
  // `bridge.color`'s and, one format for both, the colour before the see-through things' (RR_EXTRA_COLOR_BEFORE) [NV: DLSS-RR
  // Integration Guide 310.9.16 3.4.11].
  DXGI_FORMAT color_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
  bool exposure_texture = false;  // `bridge.dlss_exposure_texture` (Shared::dlss_exposure_texture)
  uint32_t fg_preset = 0;         // Shared::fg_preset, for the helper's start of DLSS-G (never part of the set's own options)
  bool fg_motion = false;         // `bridge.fg_motion` (Shared::fg_motion), with frame generation
  bool fg_haze = false;           // `bridge.fg_haze` (Shared::fg_haze), with DLSS's, FSR's or Auto's frame generation
  bool fg_hud_alpha = false;      // `bridge.fg_hud_alpha` (Shared::fg_hud_alpha), not with XeSS's
  bool glow_guide = false;        // `bridge.rr_diffuse_albedo` (Shared::rr_diffuse_albedo), with the guides
  bool environment = false;       // `bridge.rt_environment` (Shared::rt_environment), with ray tracing; the reflections' `rt_specular` then R16_FLOAT
  bool fog_sky = false;           // `bridge.rt_environment` with slices 6 to 11: the cube the game's fog reads
  bool specular_f0 = false;       // `bridge.specular_f0` (Shared::specular_f0), with the guides and ray tracing
  // Path-Traced Torch Light's (dlaa_bridge.h RT_DI_LIGHTS), with ray tracing: `bridge.rt_light_surface` and
  // `bridge.rt_di_light`. RENODX_TW_DI_NO_SURFACE=1 (test switch) leaves the light surface out (handle 0: the helper runs
  // no DI, rt_di_ok reads 0).
  bool torch_di = false;
  // With `torch_di`: `bridge.rt_sun_share` (Shared::rt_sun_share, RT_DI_SUN), and with Coloured Shadows its colour, `bridge.rt_sun_share_tint`.
  bool sun_share = false;
  bool sun_share_tint = false;
  bool geo_normal = false;  // `bridge.rt_geo_normal` (Shared::rt_geo_normal), with ray tracing
  bool fog_smoke = false;  // `bridge.rt_smoke_map` and `bridge.rt_smoke_views` (Fog Shadows with Smoke Shadows), with ray tracing
  bool fsr_masks = false;  // `bridge.fsr_masks` (Shared::fsr_masks), with FSR
  // Late light's (Shared::rt_late_depth and the three after it), with ray tracing: `bridge.rt_late_*`.
  bool late_light = false;
  // Each with `late_light`: `bridge.rt_late_material`, `rt_late_drawn` (Shared::rt_late_material) and its own light on them,
  // `rt_late_bounce`, `rt_late_reflection` or, with `torch_di`, `rt_late_torches`.
  bool late_bounce = false;
  bool late_reflection = false;
  bool late_torches = false;
  bool see_through = false;  // with `late_light`: `bridge.rt_see_through` and the two behind it (Shared::rt_see_through)
  bool water_lobe = false;  // `bridge.rt_water_lobe` (Far Water From Waves), with ray tracing
  // `bridge.rt_volume_light` and the three after it (torch light for smoke), with ray tracing: the store's cells across and down
  // and its slices (VolumeCells; 0: none).
  std::array<uint32_t, 3> volume_cells = {};
  // Without those: `bridge.rt_volume_light` and `bridge.rt_volume_age` for the sun's share alone. Its cells are counted in the set's own pixels,
  // so that no step of the upscaler makes the set anew [OURS OP-460: RTX Remix counts render pixels, rtx_global_volumetrics.cpp:827-845].
  bool volume_sun = false;
  // With ray tracing, what an effect alone fills (off: handle 0, the helper runs that effect not at all): `bridge.rt_light` and
  // `bridge.rt_bounce` (the Light Bounce's and the reflections'), `bridge.rt_light_mask` (the local lights'), `bridge.rt_tint`
  // (Coloured Shadows'). 174 MB at 4K.
  bool bounce = true;
  bool light_mask = true;
  bool tint = true;
  // The textures the pixels' places take turns in (`bridge.rt_places`, TakePlaces), with ray tracing: 2, or 3 with the water's own
  // places; 1: `bridge.rt_positions` alone, last frame's copied in the helper.
  uint32_t places = 1;
  bool fog_march = false;  // `bridge.rt_fog_march` (Fog Light), with ray tracing
  bool bodies = false;     // `bridge.rt_bodies` (which body is which, for ReSTIR PT), with ray tracing
  // `bridge.rt_vertices`' rows, with ray tracing (0: none, the corners lie in the shared pieces: rt_pieces.hpp).
  uint32_t vertex_rows = RT_TRANSFER_HEIGHT;

  bool operator==(const PrepareOptions&) const = default;
};

// An evaluation's optional inputs (each default as before them).
// Their exposure fields: the exposure with every evaluation, or with none (a change between the two makes DLSS's feature
// again).
struct EvaluateOptions {
  uint32_t extra_written = 0;  // bits of RR_EXTRA_*: written for this evaluation (Ray Reconstruction's, FSR's colour before)
  float exposure = 0.f;        // DLSS's for presets J / K (0: its AutoExposure; 1 for a display-referred input)
  float fsr_sharpness = 0.f;   // FSR's RCAS, 0-1 (0: off)
  bool exposure_texture = false;  // `bridge.dlss_exposure_texture` holds this evaluation's exposure (before `exposure`)
  bool fsr_masks_written = false;  // `bridge.fsr_masks` are this evaluation's
};

// Ray Reconstruction's settings for a request (its guides are the bridge's textures).
struct RayReconstruction {
  uint32_t preset = 0;  // NVSDK_NGX_RayReconstruction_Hint_Render_Preset
  std::array<float, 16> world_to_view = {};
  std::array<float, 16> view_to_clip = {};
  uint32_t last_guides = 0;  // RR_LAST_*: what the helper lays over the two colour guides, by `last_camera`
  std::array<float, RR_LAST_CAMERA> last_camera = {};
};

// The requests' kinds (each steady or not on its own).
enum RequestKind : size_t {
  EVALUATE,
  TRACE_SCENE,
  TRACE_BOUNCE,
  TRACE_REFLECTIONS,
  TRACE_DI,
  TRACE_LATE,
  PRESENT_FRAME,
  ASK_RENDER_SIZES,
  REQUEST_KINDS,
};

// A set that went (another size, another anti-aliasing) while the game's GPU may still wait on its fence for `value`:
// its fence for the game's thread alone (RetireFence drops it once there), the fence's shared handle for the recovery.
struct RetiredFence {
  ComPtr<ID3D11Fence> fence;
  HANDLE recovery = nullptr;
  uint64_t value = 0;
};

// What the watcher thread and the game's thread share. The watcher reads no D3D object: the handles are the recovery's.
struct Watchdog {
  std::shared_mutex mutex;  // `recovery` and `retired`
  HANDLE recovery = nullptr;  // bridge.fence's shared handle (null: no set)
  std::vector<RetiredFence> retired;
  // The highest value the game's GPU was told to wait for on bridge.fence (0: none). Stored before the wait is queued and
  // `failed` read after it, the watcher the other way round: a wait is either not queued or in what the recovery frees.
  std::atomic<uint64_t> waited = 0;
  // The helper stopped, did not answer or its GPU work stayed stuck: off until the next start (the addon's unload).
  std::atomic<bool> failed = false;
  // The watcher after the helper's end: nothing the game's GPU waited for from it, or its rescue freed all of it.
  std::atomic<bool> freed = false;
};

// What Prepare was asked for.
struct SetAsked {
  UINT width = 0;
  UINT height = 0;
  std::array<UINT, 2> input_size = {};
  bool guides = false;
  bool ray_tracing = false;
  DXGI_FORMAT fg_format = DXGI_FORMAT_UNKNOWN;
  bool reflections = false;
  uint32_t upscaler = 0;
  uint32_t fg_backend = 0;
  uint32_t rr_extra = 0;
  bool hit_distance_fill = false;
  PrepareOptions options;
  bool operator==(const SetAsked&) const = default;
};

// What the player chose that asks for a DLSS feature of its own, beside the output size.
struct DlssChoice {
  uint32_t upscaler = UPSCALER_DLSS;  // or the game's own number for it
  uint32_t ray_reconstruction = 0;
  uint32_t preset = 0;
  float quality = 0.f;  // the render scale, or the game's own number of the mode
  bool operator==(const DlssChoice&) const = default;
};

// DLSS refused (the helper's dlss_refused): FSR in its place. Asked for again only once the player's choice or the output size is
// another one [NV: RTX Remix a437ee8 rtx_dlss.cpp:200-215 changes the player's upscaler itself, so it too waits for the player], or
// the rays that Ray Reconstruction needs are on since (Evaluate).
struct DlssRefusal {
  std::shared_mutex mutex;  // the settings' thread reads and writes it too
  uint32_t refused = 0;     // DLSS_REFUSED_*
  bool ask_again = false;   // told with the next request
  bool spared = false;      // the last one of DLSS alone was a frame without Ray Reconstruction's guides (Evaluate)
  DlssChoice choice;        // the last one told while DLSS was not refused
  std::array<UINT, 2> output = {};
  bool guides = false;      // the set had Ray Reconstruction's guides then
  bool rays = false;        // and ray tracing: beside FSR the guides are made for some rays alone (rt_scene.hpp Configure)
  std::string text;         // the player's: why

  void AskAgain() {
    refused = 0;
    ask_again = true;
  }
};

struct Bridge {
  Watchdog watchdog;
  // The last evaluation ran Ray Reconstruction: the addon's own denoisers (Light Bounce, AO filter, the reflections'
  // accumulation and filter) leave its noise to it. Not where the helper ran DLSS without it (rr_refused). An anti-aliasing
  // that leaves the helper (the game's) reaches no evaluation: the addon takes it down then, by Release or, where the set
  // stays, by DropReconstruction.
  bool reconstructing = false;
  // The last evaluation answered: `reconstructing` is known (else rt_core.hpp ReconstructionExpected goes by the chosen upscaler).
  bool reconstruction_answered = false;
  // DropReconstruction since the last evaluation: the other requests ask for none either. The helper counts each request whose block still
  // asks as a use, so the rays' would keep its memory for the session (main.cpp: rr_used).
  bool reconstruction_dropped = false;
  bool rr_refused = false;  // the helper's last word on it (logged when it changes)
  DlssRefusal dlss_refusal;
  // This graphics card or its driver has no DirectX Raytracing 1.1 (NO_RAY_TRACING): the settings run without rays (RaysRefused).
  std::atomic<bool> rays_refused = false;
  // The helper's RAYS_OFF, and RAYS_OFF_MEMORY in its word, also without the first: they could not start (RaysOff, RaysOffForMemory). Of
  // this helper, not latched.
  std::atomic<bool> rays_off = false;
  std::atomic<bool> rays_off_for_memory = false;
  // The graphics card's memory for the settings page (MemoryShort, LowMemory): written with the requests, asked by the page.
  ShortMemory short_memory;
  std::atomic<bool> low_memory = false;
  std::atomic<uint64_t> memory_asked_ms = 0;  // when the page last asked
  uint64_t memory_read_ms = 0;                // when Windows is asked again
  bool residency_unread = false;              // a new set no evaluation has used yet
  // The colour last written into `color` is the light's square root (the upscaler's input for L, M, Ray Reconstruction): the
  // helper's paths square it back (RT_PATH_COLOR_SQUARE_ROOT).
  bool color_square_root = false;
  // The Denoiser setting at NRD: which signals are asked for it, and which the helper denoises by it (asked, and it has
  // not said otherwise: rt_nrd_off), the addon's own denoisers off those. None under Ray Reconstruction (R-1994: NVIDIA runs
  // no NRD under it, NRD-Sample NRDSample.cpp:3888).
  bool nrd_ask_bounce = false;
  bool nrd_ask_reflections = false;
  bool nrd_ambient = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The rays' AO at Half Resolution (NVIDIA), and the helper has not said it fell back (rt_nrd_off): cleaned by its own filters.
  bool ambient_half = false;
#endif
  bool nrd_bounce = false;
  bool nrd_reflections = false;
  uint32_t upscaler = UPSCALER_DLSS;
  uint32_t fg_backend = FG_BACKEND_DLSS;
  // The game's view-space unit in metres (Shared::metres_per_unit, written at the session's start and with every
  // request): a game in centimetres sets 0.01 as it installs, WH3 its campaign map's at each present.
  std::atomic<float> metres_per_unit = 1.f;
  HANDLE mapping = nullptr;
  HANDLE request = nullptr;
  HANDLE done = nullptr;
  HANDLE job = nullptr;
  HANDLE process = nullptr;
  HANDLE watcher = nullptr;       // The thread's own handle: signalled once its code in this module is done.
  HANDLE watcher_stop = nullptr;
  Shared* shared = nullptr;
  // The cluster sets' data (v16): the second mapping, RT_CLUSTER_DATA_BYTES.
  HANDLE cluster_mapping = nullptr;
  uint8_t* cluster_data = nullptr;
  // The whole list of torches (v46): the third mapping, RT_LISTED_LIGHTS lights (RT_LIGHT_LIST's builds alone).
  HANDLE light_mapping = nullptr;
  RtLight* light_data = nullptr;
  HANDLE material_mapping = nullptr;
  RtMaterialData* material_data = nullptr;
  uint32_t material_generation = 0;  // whose materials the mapping holds, and how many
  uint32_t material_count = 0;
  uint32_t ground_generation = 0;  // the ground's sums that went to the helper last, and the request's frame
  uint32_t ground_frame = 0;
  std::optional<uint32_t> values_frame;  // the rt_frame of the last request that named the materials' value buffers to this helper
  bool started = false;
  bool failed = false;
  // Fresh helpers started after GPU resets this game session (HELPER_EXIT_RESTART; Shutdown keeps both) and the next
  // helper's first Shared::rt_device: one past the last helper's, so the addon captures its scene again (rt_core.hpp).
  uint32_t restarts = 0;
  uint32_t rt_device_next = 0;
  std::string status = "DLAA: not started";
  // The helper's DLAA, frame generation and ray tracing lines as last logged (each change goes to the log).
  std::array<std::string, 3> logged;
  uint64_t logged_time = 0;  // the ray tracing line's (GetTickCount64)
  // The game's device and its shared objects: the output and what the game's own full-size draws write at `width` x `height`, the
  // inputs at `input_width` x `input_height` (PrepareOptions::input_size).
  ComPtr<ID3D11Device5> device;
  UINT width = 0;
  UINT height = 0;
  UINT input_width = 0;
  UINT input_height = 0;
  bool input_refusal_logged = false;  // this set's (Evaluate)
  uint32_t sets = 0;                  // those published so far (a set made in the middle of a frame is told by it)
  Texture color;
  Texture depth;
  Texture motion;
  Texture output;
  // Ray Reconstruction's guides (made when it is on).
  Texture diffuse_albedo;
  Texture rr_diffuse_albedo;  // PrepareOptions::glow_guide's
  Texture specular_albedo;
  Texture normals;
  Texture roughness;
  bool guides = false;
  // Ray tracing's (made when it is on): the vertex texture, world positions, the sun in; the visibilities out.
  Texture rt_vertices;
  rt_pieces::Pieces pieces;  // the corners' and rows' buffers of a host that streams into them (rt_core.hpp Host::corner_pieces)
  Texture rt_positions;  // the frame's: one of `rt_places`, when those take turns
  std::array<Texture, 3> rt_places;
  uint32_t places_count = 1;
  PlacesTurn places_turn;
  Texture rt_geo_normal;  // PrepareOptions::geo_normal's (none: refused, the rest of the set stays)
  Texture rt_sun;
  Texture rt_visibility;
  Texture rt_ambient;
  // The ray-traced Light Bounce's (v7): its prepared light in, the bounce out.
  Texture rt_light;
  Texture rt_bounce;
  Texture rt_light_mask;  // v9: the local lights' lit bits
  uint32_t rt_light_tile_row = 0;  // v31: its tiles' first row (LightTileRows below the pixels); 0: none
  Texture rt_fog;         // v11: the fog shadows (a quarter of the size each way)
  Texture rt_fog_lights;  // v18: the local lights' light in the fog (as rt_fog)
  // v68, PrepareOptions::fog_smoke's: the smoke's maps for the fog (no views here: smoke_map.hpp makes its own) and their places.
  Texture rt_smoke_map;
  Texture rt_smoke_views;
  // v75, PrepareOptions::volume_cells': torch light for smoke, two sets, and their age; v87: the same light without its shadows and the
  // torches it came from. volume_sun's: the first two alone.
  std::array<Texture, 2> rt_volume_light;
  std::array<Texture, 2> rt_volume_age;
  std::array<Texture, 2> rt_volume_all;
  std::array<Texture, 2> rt_volume_torches;
  Texture rt_fog_march;   // PrepareOptions::fog_march's
  Texture rt_bodies;      // PrepareOptions::bodies' (Shared::rt_bodies_texture)
  BodyAnswers bodies;     // written into it before this request's signal (before_trace); the scene's trace takes them
  Texture rt_tint;        // v19: Coloured Shadows' filter (as rt_visibility)
  // The reflections' (v8, made when they are on): the reflected light and the specular occlusion out; Ray
  // Reconstruction's specular hit distance (v17), written by this frame's reflections, ray-traced or the screen-space
  // march's (rt_scene OnReflectionDrawn) (`hit_distance_written`).
  Texture rt_reflection;
  Texture rt_specular;
  Texture specular_f0;     // v76: the G-buffer's F0, written with the guides (PrepareOptions::specular_f0)
  Texture rt_environment;  // v37: the game's environment cube, RT_ENVIRONMENT_SIZE square slices (PrepareOptions::environment)
  Texture rr_hit_distance;
  bool hit_distance_written = false;
  bool normals_bent = false;  // this frame's whole reflections put their lobes' normals into `normals`, the water's among them
  bool late_reflection_written = false;  // `rt_late_reflection` has this frame's answer (TraceLate)
  // The frame of this frame's traced bounce request with RT_REFLECTION_UNIFIED, for Evaluate (its caller counts other frames than
  // the requests'); UINT32_MAX: none, or the picture does not show those paths' shine.
  uint32_t unified_frame = UINT32_MAX;
  // D-17 F1 (R-684): Prepare's `hit_distance_fill`; the texture holds what a pixel without a traced reflection gets: all
  // RR_SKY_HIT_DISTANCE (cleared by Evaluate) or, 64-bit Attila, by its roughness (anti_aliasing WriteGuides), until a reflections
  // request may have written it.
  bool hit_distance_fill = false;
  bool hit_distance_filled = false;
  // PrepareOptions::torch_di's (v32 fields): the light surface the add-on packs, the two DI textures the helper writes.
  Texture rt_light_surface;
  std::array<Texture, 2> rt_di_light;
  // PrepareOptions::sun_share's and sun_share_tint's (v67 fields), cleared by the add-on, written by the helper.
  Texture rt_sun_share;
  Texture rt_sun_share_tint;
  // PrepareOptions::late_light's (v72 fields): the late surfaces the add-on draws, the sun on them the helper writes. Empty where they
  // could not be made (the set is whole without them).
  struct DrawnTexture : Texture {
    ComPtr<ID3D11RenderTargetView> rtv;
  };
  DrawnTexture rt_late_depth;
  DrawnTexture rt_late_surface;
  Texture rt_late_visibility;
  Texture rt_late_tint;
  // PrepareOptions::late_bounce's (v111 fields), late_reflection's (v113) and late_torches' (v114): what the solid late surfaces are made of, by
  // their own draws, the light that bounces onto them, what they reflect and their torches by the helper. Empty where they could not be made.
  DrawnTexture rt_late_material;
  DrawnTexture rt_late_drawn;
  Texture rt_late_bounce;
  Texture rt_late_reflection;
  Texture rt_late_torches;
  // PrepareOptions::see_through's (v118), all three or none.
  Texture rt_see_through;
  Texture rt_see_through_alpha;
  Texture rt_see_through_depth;
  DrawnTexture rt_water_lobe;  // PrepareOptions::water_lobe's (v79); empty where it could not be made
  // Ray Reconstruction's optional inputs (v25), the bits of `rr_extra` that asked for them.
  std::array<Texture, RR_EXTRA_INPUTS> rr_extra_textures;
  uint32_t rr_extra = 0;
  // Those of PrepareOptions, as the set has them.
  Texture dlss_exposure_texture;
  std::array<Texture, FSR_MASKS> fsr_masks;
  Texture fg_motion;
  Texture fg_haze;
  Texture fg_hud_alpha;
  PrepareOptions options;
  bool reflections = false;
  bool ray_tracing = false;
  bool details = false;  // Log Details (RT_DETAILS)
  // Frame generation's (made when it is on): the presented frame and the HUD-less frame, in fg_format (the swap chain's;
  // HDR10 for an scRGB one).
  ComPtr<ID3D11Texture2D> fg_frame;
  ComPtr<ID3D11RenderTargetView> fg_frame_rtv;
  ComPtr<ID3D11Texture2D> fg_hudless;
  ComPtr<ID3D11RenderTargetView> fg_hudless_rtv;
  DXGI_FORMAT fg_format = DXGI_FORMAT_UNKNOWN;
  ComPtr<ID3D11Fence> fence;
  uint64_t value = 0;
  bool answered = false;  // the helper's first answer came (NVIDIA's set-up: up to seconds)
  uint64_t warming_since = 0;  // QueryUnbiasedInterruptTime when WarmAhead first saw the helper start or warm (0: it does not)
  uint64_t warming_said_ms = 0;  // since then: when the log last said that it still starts (0: not yet)
  // R-863 (grs_first_frame v6): a request that may open the helper's devices (a set's first, a kind's first or one idle
  // past STEADY_GAP_MS) unanswered in OPEN_FIRST_MS, as on a cold shader cache (NVIDIA's DXCache empty after an update, a
  // new driver or a cleared cache). Frames go on without the helper until its late answer (PollOpening), OPEN_BUDGET_MS
  // at most; the game's GPU waits for nothing of that request meanwhile.
  struct Opening {
    bool active = false;
    RequestKind kind = EVALUATE;
    uint64_t since = 0;      // its request's QueryUnbiasedInterruptTime (100 ns; a PC's sleep not counted)
    bool owe_empty = false;  // a Release(true) came: the empty set goes after the late answer
    bool orphaned = false;   // a Release came: its set's fence went, nothing of the late answer is waited for
  };
  Opening opening;
  bool open_latch = false;  // RENODX_TW_OPEN_LATCH=1 (read by Start): no opening; every request's answer 20 s, then off
  // A history reset the next evaluation or present owes (by RequestKind), once: after an opening's late answer, and after
  // an evaluation the helper failed (the frames it missed are not in the upscaler's history).
  std::array<bool, REQUEST_KINDS> reset_next = {};
  uint64_t last_open_ms = 0;  // the last opening's time, its request to its late answer (harnesses)
  // R-899's HDR screenshot under way (Screenshot): the swap chain's copy, the query that says the game's GPU made it,
  // whether the helper has it and since when (GetTickCount64).
  struct Shot {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11Query> made;
    uint64_t in_helper = 0;
    uint64_t handed_ms = 0;
  };
  Shot shot;
  // Steady requests (their kind ran last time with this fence; not frame generation's presents) go without waiting for
  // the helper's work (~0.25 ms of the game's frame): the game's GPU waits for the helper's next value at once and the
  // answer is read with the next request (`pending`).
  std::array<bool, REQUEST_KINDS> steady = {};
  // What the last evaluation asked NVIDIA's feature for (Request).
  std::array<uint32_t, 8> evaluated_for = {};
  std::array<uint64_t, REQUEST_KINDS> requested_ms = {};  // each kind's last request (GetTickCount64)
  bool pending = false;
  RequestKind pending_kind = EVALUATE;
  // The game's thread waiting for the helper's answers so far (QueryPerformanceCounter ticks; the ray tracing profile).
  int64_t answer_ticks = 0;
  // Of those, the frame generation presents' answers: the helper's Present and Reflex's sleep for the next frame, where
  // frame generation paces the game (not a wait for the helper's work).
  int64_t present_answer_ticks = 0;
  // The helper's value the game's GPU has yet to wait for (0: none): a frame generation present's (its copies of the
  // frame, depth and motion) or an unevaluated request's, waited for before the next request's signal or the next
  // writes into the shared textures (BeforeSharedWrites) instead of stalling the game's GPU right after the request.
  uint64_t deferred = 0;
  // The last published set's handles in the helper, and whether a request has told it of the set since: it opens a set
  // only within a request, closing the one it opened before, so an unread set's handles (its textures with them) would
  // stay open there until it exits. Closed from here before the next set replaces an unread one.
  std::array<uint64_t, 96> published_handles = {};
  size_t published_count = 0;
  bool published_read = false;
  // Prepare's textures that could not be made: the set they were for, asked for again after a wait counted in the game's presents
  // (frame_generation.hpp OnReshadePresent), or never where the driver refuses one; another set or device at once.
  SetAsked refused_set;
  AskAgain set_again;
  uint64_t presents = 0;
  // The upscaler's inputs as last logged (Prepare): UPSCALER_*, the motion's (the upscaler's, the share's) and the depth's
  // DXGI_FORMAT, the size.
  std::array<uint32_t, 6> logged_inputs = {};
  // 32-bit motion's share on `motion_share_device` (Prepare): R32G32_FLOAT, R32G32B32A32_FLOAT, or UNKNOWN (neither shared
  // nor made there: R16G16_FLOAT).
  ID3D11Device* motion_share_device = nullptr;
  DXGI_FORMAT motion_share = DXGI_FORMAT_UNKNOWN;
  ID3D11Device* motion_depth_refused = nullptr;  // the device whose four channels could not be made (PrepareOptions::motion_depth)
};

static Bridge bridge;

// The rays' ambient occlusion is denoised by Ray Reconstruction or NRD: the addon's own filter and history leave its noise
// to them (ao_filter.hpp Update; ao_pass.hpp's GT-VBAO asks `reconstructing` alone: drawn where no rays were traced, NRD
// never has it). [NV: DLSS-RR Integration Guide 3.5, p22: RR "allows turning off other denoising passes"; NRD's README:
// its input is the raw signal.]
inline bool AmbientDenoisedElsewhere() {
#if defined(RENODX_TW_TRACED_GI_FORM)
  // [NV: RTXPT 1.9.0 IntroSample/AORenderer.cpp:280-303: trace, spatial and temporal filter, nothing after them.]
  if (bridge.ambient_half) return true;
#endif
  return bridge.reconstructing || bridge.nrd_ambient;
}

// Before a trace request's signal (the helper's reads of the last shared textures already waited for), on the request's
// context: the add-on's writes the traces read that its AA pass would make only later in the frame (anti_aliasing.hpp
// WriteTraceMotion: this frame's motion). What the shared `motion` holds then: RT_SCENE_TRACE_MOTION, this frame's against last
// frame's camera, RT_SCENE_MOTION_DEPTH with it, or 0. None: nothing written, no flag.
using BeforeTrace = uint32_t (*)(ID3D11DeviceContext* context);
static std::atomic<BeforeTrace> before_trace = nullptr;
// Inside a trace request's fill (the helper's last answer is in, its next read not yet asked for): the masks' and hit materials'
// list and the helper's answer to it (hit_texture_pages.hpp Fill).
static std::atomic<void (*)()> fill_trace = nullptr;

// The game's GPU's PCI vendor (ReadGpuVendor at the add-on's first present; 0: not known, no DXGI adapter found yet).
inline std::atomic<uint32_t> gpu_vendor = 0;

// DLSS, Ray Reconstruction, Reflex and Streamline's frame generation start on NVIDIA's GPUs only. An unknown vendor is
// not NVIDIA: none of their rows.
inline bool OnNvidia() {
  return gpu_vendor.load(std::memory_order_relaxed) == 0x10DE;
}

// The PCI numbers of the GPU `device` (ReShade's proxy or not) was made on, asked anew at every call; none: 0, 0. RENODX_TW_FAKE_VENDOR and
// RENODX_TW_FAKE_DEVICE (tests, hexadecimal): another's; a made-up vendor without a made-up device has the number 0, never the real card's.
struct Gpu {
  uint32_t vendor = 0;
  uint32_t device = 0;
};
// The adapter of `device` (ReShade's proxy or not) for its memory's numbers; null: an older Windows.
inline ComPtr<IDXGIAdapter3> MemoryAdapter(ID3D11Device* device) {
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIAdapter3> adapter3;
  if (device != nullptr && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) && SUCCEEDED(dxgi_device->GetAdapter(adapter.GetAddressOf()))) {
    adapter.As(&adapter3);
  }
  return adapter3;
}
inline Gpu ReadGpu(ID3D11Device* device) {
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  if (DXGI_ADAPTER_DESC description = {}; device != nullptr && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf())))
                                          && SUCCEEDED(dxgi_device->GetAdapter(adapter.GetAddressOf())) && SUCCEEDED(adapter->GetDesc(&description))) {
    const auto fake = [](const char* name) -> std::optional<uint32_t> {
      std::array<char, 16> text = {};
      if (GetEnvironmentVariableA(name, text.data(), static_cast<DWORD>(text.size())) == 0) return std::nullopt;
      return static_cast<uint32_t>(std::strtoul(text.data(), nullptr, 16));
    };
    const auto fake_vendor = fake("RENODX_TW_FAKE_VENDOR");
    return {.vendor = fake_vendor.value_or(description.VendorId), .device = fake("RENODX_TW_FAKE_DEVICE").value_or(fake_vendor ? 0 : description.DeviceId)};
  }
  return {};
}

// The game's GPU's vendor from its device, once.
inline void ReadGpuVendor(ID3D11Device* device) {
  if (gpu_vendor.load(std::memory_order_relaxed) != 0) return;
  if (const Gpu gpu = ReadGpu(device); gpu.vendor != 0) {
    gpu_vendor.store(gpu.vendor);
    renodx::utils::log::i("[Total War] GPU vendor ", std::format("0x{:04X}", gpu.vendor));
  }
}

// A harness's wait for the first answer since the addon started the helper, in ms (0, the game's: the answers' own).
// Its requests also go while the helper warms ahead (READY_WARMING), the game's not: the harness's first answer waits
// for that warm-ahead (20.1-20.7 s on a cold driver, hs2_1204 T2, past the answers' 20 s); harnesses set 65000.
inline DWORD first_answer_ms = 0;

// A recording is made this session (RENODX_TW_RECORD set for the recorder build's helper, dlaa_helper/main.cpp; tests only):
// what a later mode needs of a frame is written whatever the rows are.
inline bool RecorderAsked() {
  static const bool asked = GetEnvironmentVariableW(L"RENODX_TW_RECORD", nullptr, 0) != 0;
  return asked;
}

namespace internal {

// renodx-tw-dlaa64.exe next to this addon.
inline std::wstring HelperPath() {
  HMODULE addon = nullptr;
  static const int ANCHOR = 0;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&ANCHOR), &addon);
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(addon, path.data(), MAX_PATH));
  return path.substr(0, path.find_last_of(L"\\/") + 1) + L"renodx-tw-dlaa64.exe";
}

// The file that says what the helper at `helper_path` was doing in AMD's Ray Regeneration (there on an AMD card alone).
inline std::filesystem::path RayRegenerationMarker(const std::filesystem::path& helper_path) {
  return helper_path.parent_path() / dlaa_helper::RrgMarker::FILE_NAME;
}

inline bool Fail(const std::string& status) {
  bridge.failed = true;
  bridge.status = status;
  renodx::utils::log::w("[Total War] ", status);
  return false;
}

// Shared::rt_losses between two helpers of a game session, in the process's environment: an add-on loaded anew with the game's next
// device has it too (device_loss.hpp DEVICE_LOST_MARK). By the process's number: a game that starts itself again begins from none.
inline std::wstring RayLossesName() {
  return L"RENODX_TW_RAY_LOSSES_" + std::to_wstring(GetCurrentProcessId());
}

// A Signal or Wait of the game's on the set's fence was queued; false: off. Past a failed wait the game's next signal
// could land before the helper's, and past a failed signal the helper would wait for a value that never comes: either way
// the helper's late signal moves the fence below the game's values, which the recovery can't free.
inline bool Queued(HRESULT result) {
  if (SUCCEEDED(result)) return true;
  return Fail("DLAA: the game's GPU could not signal or wait for the helper's fence (off).");
}

// The watcher's verdict taken over on the game's thread (said once); false: the helper runs.
inline bool HelperLost() {
  if (!bridge.watchdog.failed.load()) return false;
  if (!bridge.failed) {
    Fail(std::string("DLAA: the helper stopped (") + bridge.shared->status + "; renodx-tw-dlaa64.log next to the addon).");
  }
  return true;
}

// The set's fence goes (the game's thread): kept with its recovery handle while the game's GPU may still wait on it,
// and the kept ones that got there dropped. `device_goes`: none kept (its waits go with its context, and every child of
// the device has to go).
inline void RetireFence(bool device_goes) {
  const std::unique_lock lock(bridge.watchdog.mutex);
  auto& watchdog = bridge.watchdog;
  std::erase_if(watchdog.retired, [&](const RetiredFence& retired) {
    if (!device_goes && retired.fence->GetCompletedValue() < retired.value) return false;
    CloseHandle(retired.recovery);
    return true;
  });
  const uint64_t waited = watchdog.waited.exchange(0);
  const HANDLE recovery = std::exchange(watchdog.recovery, nullptr);
  if (recovery == nullptr) return;
  if (!device_goes && bridge.fence && bridge.fence->GetCompletedValue() < waited) {
    watchdog.retired.push_back({.fence = bridge.fence, .recovery = recovery, .value = waited});
  } else {
    CloseHandle(recovery);
  }
}

// The watcher stopped and the helper ended, then the session's objects closed. Outside DllMain only (it waits for a
// thread): the addon's unload (Shutdown) and a start that failed half way.
inline void StopSession() {
  // The watcher first: an exit it saw before this is the helper's own, one after it is this unload's.
  if (bridge.watcher_stop != nullptr) {
    SetEvent(bridge.watcher_stop);
  }
  if (bridge.watcher != nullptr) {
    WaitForSingleObject(bridge.watcher, INFINITE);
    CloseHandle(std::exchange(bridge.watcher, nullptr));
  }
  const bool runs = bridge.process != nullptr && !bridge.watchdog.failed.load() && WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT;
  if (bridge.job != nullptr) {
    CloseHandle(std::exchange(bridge.job, nullptr));
  }
  if (bridge.process != nullptr) {
    TerminateProcess(bridge.process, HELPER_EXIT_ENDED_BY_ADDON);
    // The names are the next start's: it refuses them while this helper holds them.
    if (WaitForSingleObject(bridge.process, 5000) != WAIT_OBJECT_0) {
      renodx::utils::log::w("[Total War] DLAA: the helper is still ending (the next start may be refused).");
    } else if (runs) {
      // This end stopped no call into AMD's Ray Regeneration: only a helper that ended by itself, or hung, did (R-2413).
      dlaa_helper::RrgMarker::EndedOrdinarily(RayRegenerationMarker(HelperPath()));
    }
  }
  if (bridge.cluster_data != nullptr) {
    UnmapViewOfFile(std::exchange(bridge.cluster_data, nullptr));
  }
  if (bridge.light_data != nullptr) {
    UnmapViewOfFile(std::exchange(bridge.light_data, nullptr));
  }
  if (bridge.material_data != nullptr) {
    UnmapViewOfFile(std::exchange(bridge.material_data, nullptr));
  }
  if (bridge.shared != nullptr) {
    if (const uint32_t losses = bridge.shared->rt_losses; losses != 0) {
      SetEnvironmentVariableW(RayLossesName().c_str(), std::to_wstring(losses).c_str());
    }
    UnmapViewOfFile(std::exchange(bridge.shared, nullptr));
  }
  bridge.values_frame.reset();
  for (HANDLE* handle : {&bridge.watcher_stop, &bridge.process, &bridge.cluster_mapping, &bridge.light_mapping,
                         &bridge.material_mapping, &bridge.done, &bridge.request, &bridge.mapping}) {
    if (*handle != nullptr) {
      CloseHandle(std::exchange(*handle, nullptr));
    }
  }
  // Its handles went with it: none to close in a next helper.
  bridge.published_count = 0;
  bridge.published_read = false;
}

// The helper started (once; false: it cannot be), told the game's GPU (`device`'s) before it runs.
inline bool Start(ID3D11Device* device) {
  if (bridge.started) return !bridge.failed;
  bridge.started = true;
  std::array<wchar_t, 4> open_latch = {};
  bridge.open_latch = GetEnvironmentVariableW(L"RENODX_TW_OPEN_LATCH", open_latch.data(), static_cast<DWORD>(open_latch.size())) == 1
                      && open_latch[0] == L'1';
  PROCESS_INFORMATION information = {};
  const auto fail_start = [&](const std::string& status) {
    if (information.hThread != nullptr) {
      CloseHandle(std::exchange(information.hThread, nullptr));
    }
    StopSession();
    return Fail(status);
  };
  // A name that exists is a helper's of an earlier load that did not end: a second one on its events would take its
  // requests (and it this one's).
  const std::wstring name = L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(GetCurrentProcessId());
  bridge.mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name.c_str());
  if (bridge.mapping == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
    return fail_start("DLAA: shared memory unavailable or another helper session still owns it.");
  }
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, (name + L"_request").c_str());
  if (bridge.request == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
    return fail_start("DLAA: request event unavailable or already in use.");
  }
  bridge.done = CreateEventW(nullptr, FALSE, FALSE, (name + L"_done").c_str());
  if (bridge.done == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
    return fail_start("DLAA: completion event unavailable or already in use.");
  }
  bridge.shared = static_cast<Shared*>(MapViewOfFile(bridge.mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
  if (bridge.shared == nullptr) return fail_start("DLAA: shared memory unavailable.");
  *bridge.shared = Shared{};
  bridge.shared->metres_per_unit = bridge.metres_per_unit;
  bridge.shared->rt_device = bridge.rt_device_next;
  if (std::array<wchar_t, 12> losses = {};
      GetEnvironmentVariableW(RayLossesName().c_str(), losses.data(), static_cast<DWORD>(losses.size())) != 0) {
    bridge.shared->rt_losses = std::wcstoul(losses.data(), nullptr, 10);
  }
  // The cluster sets' (compact draws without it: none).
  bridge.cluster_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, RT_CLUSTER_DATA_BYTES, (name + L"_clusters").c_str());
  if (bridge.cluster_mapping != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
    return fail_start("DLAA: cluster mapping is already in use.");
  }
  if (bridge.cluster_mapping != nullptr) {
    bridge.cluster_data = static_cast<uint8_t*>(MapViewOfFile(bridge.cluster_mapping, FILE_MAP_ALL_ACCESS, 0, 0, RT_CLUSTER_DATA_BYTES));
  }
#if defined(RT_LIGHT_LIST)
  bridge.light_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(RtLight) * RT_LISTED_LIGHTS, (name + L"_lights").c_str());
  if (bridge.light_mapping != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
    return fail_start("DLAA: light mapping is already in use.");
  }
  if (bridge.light_mapping != nullptr) {
    bridge.light_data = static_cast<RtLight*>(MapViewOfFile(bridge.light_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(RtLight) * RT_LISTED_LIGHTS));
  }
  if (bridge.light_data == nullptr) {
    renodx::utils::log::i("[Total War] No room for the whole list of torches: the nearest 128 alone.");
  }
#endif
#if defined(TWATTILA_HIT_MATERIALS)
  bridge.material_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(RtMaterialData), (name + L"_materials").c_str());
  if (bridge.material_mapping != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
    return fail_start("DLAA: material mapping is already in use.");
  }
  if (bridge.material_mapping != nullptr) {
    bridge.material_data = static_cast<RtMaterialData*>(MapViewOfFile(bridge.material_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(RtMaterialData)));
  }
  bridge.material_count = 0;
  if (bridge.material_data == nullptr) {
    renodx::utils::log::w("[Total War] No room for the hit materials' tables: the rays go on without them.");
  }
#endif
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  DXGI_ADAPTER_DESC adapter_desc = {};
  if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) && SUCCEEDED(dxgi_device->GetAdapter(adapter.GetAddressOf()))
      && SUCCEEDED(adapter->GetDesc(&adapter_desc))) {
    bridge.shared->adapter_luid_low = adapter_desc.AdapterLuid.LowPart;
    bridge.shared->adapter_luid_high = adapter_desc.AdapterLuid.HighPart;
  }

  const std::wstring path = internal::HelperPath();
  // "restarts <n>": the fresh helpers so far, which decide whether this one ends for another after a GPU reset.
  // "warm_whole": a harness's (first_answer_ms) also waits for ray tracing's programs before its first answer.
  std::wstring command = L"\"" + path + L"\" " + std::to_wstring(GetCurrentProcessId()) + L" restarts "
                        + std::to_wstring(bridge.restarts) + (first_answer_ms != 0 ? L" warm_whole" : L"");
  // Windows' own libraries come from Windows' folder, whatever their names (Microsoft's PreferSystem32Images; it counts only
  // from a process's creation on), and with them the Visual C++ runtime of the vendors' DLLs: only when Windows' is at least
  // as new as one in the game's folder (Firefox's launcher compares the two likewise). Else, and on a Windows that refuses the
  // policy, the helper's own list at its start (dlaa_helper/main.cpp) answers alone.
  const auto runtime_version = [](const std::wstring& folder) {
    std::optional<std::array<uint16_t, 4>> version;
    if (const HMODULE file = LoadLibraryExW((folder + L"msvcp140.dll").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE); file != nullptr) {
      version = ModuleFileVersion(file);
      FreeLibrary(file);
    }
    return version;
  };
  std::wstring windows(MAX_PATH, L'\0');
  windows.resize(GetSystemWindowsDirectoryW(windows.data(), MAX_PATH));
  // The 64-bit helper's System32, which a 32-bit game sees as Sysnative.
  const auto windows_runtime = runtime_version(windows + ((sizeof(void*) == 4) ? L"\\Sysnative\\" : L"\\System32\\"));
  bool started = false;
  if (!windows_runtime.has_value() || runtime_version(path.substr(0, path.find_last_of(L"\\/") + 1)) <= windows_runtime) {
    alignas(std::max_align_t) std::array<std::byte, 128> attribute_storage = {};
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.data());
    SIZE_T attribute_size = attribute_storage.size();
    if (InitializeProcThreadAttributeList(attributes, 1, 0, &attribute_size)) {
      DWORD64 policy = PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_PREFER_SYSTEM32_ALWAYS_ON;
      STARTUPINFOEXW startup = {.StartupInfo = {.cb = sizeof(STARTUPINFOEXW)}, .lpAttributeList = attributes};
      started = UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &policy, sizeof(policy), nullptr, nullptr)
                && CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE,
                                  CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                  &startup.StartupInfo, &information);
      if (!started) {
        renodx::utils::log::i("[Total War] DLAA: the helper starts without Windows' PreferSystem32Images policy (error ", GetLastError(), ").");
      }
      DeleteProcThreadAttributeList(attributes);
    }
  }
  if (!started) {
    STARTUPINFOW startup = {.cb = sizeof(STARTUPINFOW)};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                        nullptr, &startup, &information)) {
      const DWORD error = GetLastError();
      return fail_start((error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
                            ? std::string("DLAA: renodx-tw-dlaa64.exe not found next to the addon.")
                            : std::format("DLAA: Windows did not start renodx-tw-dlaa64.exe (error {}; 5 or 225: a virus scanner blocks it).", error));
    }
  }
  bridge.process = information.hProcess;
  // Ended with the game (the job's last handle closes with it). Without a job it still ends: it waits on the game's
  // process, and the unload ends it.
  bridge.job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (bridge.job != nullptr) {
    SetInformationJobObject(bridge.job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    AssignProcessToJobObject(bridge.job, bridge.process);
  }
  bridge.watcher_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (bridge.watcher_stop == nullptr) return fail_start("DLAA: could not create the helper watcher stop event.");
  try {
    std::thread watcher([path] {
      constexpr DWORD POLL_MS = 250;
      // The helper's GPU work that did not move for 30 s is stuck (the game's thread gives an answer 20 s at most, an
      // opening OPEN_BUDGET_MS, so a helper busy in a request is its to judge first; PollOpening reads the fence for it
      // meanwhile); a helper told to end gets 5 s to be gone.
      constexpr uint32_t STUCK_POLLS = 30000 / POLL_MS;
      constexpr uint32_t ENDING_POLLS = 5000 / POLL_MS;
      // The sets whose fences one rescue frees (the open one and those retired before the game's GPU got to them).
      constexpr size_t RESCUED_SETS = 16;
      // Out of memory in here must not end the game: the watcher goes instead. Up to the rescue's start only the log lines
      // allocate, each in a try of its own (a 32-bit game short of address space with a stuck helper keeps its recovery);
      // only the line of the watcher's own failed wait relies on the outer one (the watcher ends there, rescuing nothing).
      try {
        const std::array<HANDLE, 2> stop_or_exit = {bridge.watcher_stop, bridge.process};
        uint64_t completed = 0;
        uint32_t stuck_polls = 0;
        uint32_t ending_polls = 0;
        bool ended_as_stuck = false;
        // Polls are counted, not time read: a PC that slept does not make the work look stuck.
        while (ending_polls < ENDING_POLLS) {
          const DWORD woken = WaitForMultipleObjects(2, stop_or_exit.data(), FALSE, POLL_MS);
          if (woken == WAIT_OBJECT_0 + 1) break;
          if (woken == WAIT_OBJECT_0) return;
          if (woken != WAIT_TIMEOUT) {
            renodx::utils::log::w("[Total War] DLAA: the helper watcher stopped (wait error ", GetLastError(), "); a stuck helper is not ended.");
            return;
          }
          if (!bridge.watchdog.failed.load()) {
            // The fence as the helper last read it (v30: each request, each second without one): behind what the game's
            // GPU waits for and not moving.
            const auto& shared = *bridge.shared;
            const uint64_t read = shared.fence_completed;
            const bool stuck = shared.fence_generation == shared.generation && read < bridge.watchdog.waited.load() && read == completed;
            completed = read;
            stuck_polls = (stuck ? stuck_polls + 1 : 0);
            if (stuck_polls < STUCK_POLLS) continue;
            bridge.watchdog.failed.store(true);
            ended_as_stuck = true;
          }
          // Stuck, or without an answer on the game's thread (Answer): ended.
          if (ending_polls++ == 0) {
            TerminateProcess(bridge.process, HELPER_EXIT_ENDED_BY_ADDON);
            if (ended_as_stuck) {
              try {
                renodx::utils::log::w("[Total War] DLAA: the helper's GPU work did not move for 30 s (the helper is ended).");
              } catch (const std::exception&) {
                // No-op: out of memory costs this line, not the recovery below.
              }
            }
          }
        }
        // Its own end's reason (a crash's code, a start-up exit, its stop on unfinished GPU work), also with nothing to
        // free; before `failed`, which the game's thread then reports.
        // STILL_ACTIVE: only after the 5 s the watcher gave the helper it ended (the loop's other way out is its end).
        DWORD exit_code = STILL_ACTIVE;
        DWORD exit_error = 0;
        if (!GetExitCodeProcess(bridge.process, &exit_code)) {
          exit_error = GetLastError();
        }
        try {
          if (exit_error != 0) {
            renodx::utils::log::w("[Total War] DLAA: the helper ended (its exit code not read: error ", exit_error, ").");
          } else if (exit_code == STILL_ACTIVE) {
            renodx::utils::log::w("[Total War] DLAA: the helper did not end within 5 s after the watcher ended it.");
          } else {
            renodx::utils::log::w(std::format("[Total War] DLAA: the helper ended (exit code 0x{:08X}: {}{}).", exit_code, HelperExitMeaning(exit_code),
                                              (ending_polls != 0) ? ", ended by the watcher" : ""));
          }
        } catch (const std::exception&) {
          // No-op: out of memory costs this line, not the recovery below.
        }
        if ((std::atomic_ref(bridge.shared->rt_di_ok).load() & RT_DI_OK_RAY_REGENERATION_INSIDE) != 0u) {
          try {
            dlaa_helper::RrgMarker::EndedInside(RayRegenerationMarker(path));
          } catch (const std::exception&) {
            // No-op: out of memory costs this word (the helper's own handlers may have written it), not the recovery below.
          }
        }
        bridge.watchdog.failed.store(true);
        // What the game's GPU may still wait for from the helper, freed once: its exe again in its rescue mode (its own
        // D3D12 device in its own process signals the fences from the CPU), given this thread's own copies of the
        // handles, which it takes from this process by their values.
        std::array<HANDLE, RESCUED_SETS> copies = {};
        size_t copy_count = 0;
        // The path, four numbers, then two of at most 20 digits for each set.
        std::array<wchar_t, MAX_PATH + 64 + (RESCUED_SETS * 42)> command = {};
        int command_length = std::swprintf(command.data(), command.size(), L"\"%ls\" %lu rescue %lu %ld", path.c_str(), GetCurrentProcessId(),
                                           static_cast<unsigned long>(bridge.shared->adapter_luid_low),
                                           static_cast<long>(bridge.shared->adapter_luid_high));
        {
          const std::shared_lock lock(bridge.watchdog.mutex);
          const auto add = [&](HANDLE recovery, uint64_t value) {
            HANDLE copy = nullptr;
            if (recovery == nullptr || value == 0 || command_length < 0 || copy_count == copies.size()
                || !DuplicateHandle(GetCurrentProcess(), recovery, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
            copies[copy_count++] = copy;
            command_length += std::swprintf(command.data() + command_length, command.size() - command_length, L" %llu %llu",
                                            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(copy)),
                                            static_cast<unsigned long long>(value));
          };
          // Oldest first: the game's queue reaches a later set's signals only past the earlier sets' waits.
          for (const RetiredFence& retired : bridge.watchdog.retired) add(retired.recovery, retired.value);
          add(bridge.watchdog.recovery, bridge.watchdog.waited.load());
        }
        if (copy_count == 0) {
          bridge.watchdog.freed.store(true);
          return;
        }
        PROCESS_INFORMATION rescue = {};
        const auto start_rescue = [&](LPPROC_THREAD_ATTRIBUTE_LIST attributes) {
          STARTUPINFOEXW startup = {.StartupInfo = {.cb = static_cast<DWORD>((attributes != nullptr) ? sizeof(STARTUPINFOEXW) : sizeof(STARTUPINFOW))},
                                    .lpAttributeList = attributes};
          const DWORD flags = CREATE_NO_WINDOW | ((attributes != nullptr) ? EXTENDED_STARTUPINFO_PRESENT : 0u);
          return CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &startup.StartupInfo, &rescue) != FALSE;
        };
        // Made inside the helper's job (kill on close): the game's end or a kill ends it too, even before its first
        // instruction (a game gone while this thread is inside CreateProcessW) or inside a driver call. A job the list
        // cannot take: made outside it, its wait on the game's handle still ends it, unless a driver call holds it.
        bool started = false;
        if (bridge.job != nullptr) {
          // One attribute's list, here (no allocation before the rescue's start); the job's handle read at the creation.
          alignas(std::max_align_t) std::array<std::byte, 128> attribute_storage = {};
          auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.data());
          SIZE_T attribute_size = attribute_storage.size();
          HANDLE rescue_job = bridge.job;
          DWORD job_error = 0;
          if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attribute_size)) {
            job_error = GetLastError();
          } else {
            started = UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &rescue_job, sizeof(rescue_job), nullptr, nullptr)
                      && start_rescue(attributes);
            if (!started) {
              job_error = GetLastError();
            }
            DeleteProcThreadAttributeList(attributes);
          }
          if (!started) {
            try {
              renodx::utils::log::w("[Total War] DLAA: the rescue is not in the helper's job (error ", job_error, ").");
            } catch (const std::exception&) {
              // No-op: out of memory costs this line, not the recovery.
            }
          }
        }
        if (!started) {
          started = start_rescue(nullptr);
        }
        std::string not_freed;
        if (started) {
          const std::array<HANDLE, 2> stop_or_done = {bridge.watcher_stop, rescue.hProcess};
          // A new D3D12 device after a GPU fault can take seconds. Past 15 s the rescue still waits for the game's GPU (no
          // time limit: it ends when the GPU gets there, the game ends or this unload ends it).
          DWORD rescue_woken = WaitForMultipleObjects(2, stop_or_done.data(), FALSE, 15000);
          if (rescue_woken == WAIT_TIMEOUT) {
            try {
              renodx::utils::log::w("[Total War] DLAA: the helper stopped; its rescue still waits for the game's GPU (renodx-tw-dlaa64.log).");
            } catch (const std::exception&) {
              // No-op: out of memory costs this line, not the recovery.
            }
            rescue_woken = WaitForMultipleObjects(2, stop_or_done.data(), FALSE, INFINITE);
          }
          switch (rescue_woken) {
            case WAIT_OBJECT_0 + 1: {
              DWORD result = STILL_ACTIVE;
              if (!GetExitCodeProcess(rescue.hProcess, &result)) {
                not_freed = std::format("the rescue's exit code not read (error {})", GetLastError());
              } else if (result != HELPER_EXIT_DONE) {
                not_freed = std::format("the rescue's exit code 0x{:08X}: {}; renodx-tw-dlaa64.log", result, HelperExitMeaning(result));
              }
              break;
            }
            case WAIT_OBJECT_0: not_freed = "the unload ended the rescue"; break;
            default:            not_freed = std::format("the rescue's wait failed (error {})", GetLastError()); break;
          }
          if (rescue_woken != WAIT_OBJECT_0 + 1) {
            TerminateProcess(rescue.hProcess, HELPER_EXIT_ENDED_BY_ADDON);
          }
          CloseHandle(rescue.hThread);
          CloseHandle(rescue.hProcess);
        } else {
          not_freed = std::format("the rescue did not start (error {})", GetLastError());
        }
        for (size_t index = 0; index < copy_count; ++index) CloseHandle(copies[index]);
        if (not_freed.empty()) {
          bridge.watchdog.freed.store(true);
          renodx::utils::log::w("[Total War] DLAA: the helper stopped; what the game's GPU waited for from it was freed.");
        } else {
          renodx::utils::log::w("[Total War] DLAA: the helper stopped; what the game's GPU waited for from it was not freed (", not_freed, ").");
        }
      } catch (const std::exception&) {
        bridge.watchdog.failed.store(true);
      }
    });
    HANDLE completion = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), watcher.native_handle(), GetCurrentProcess(), &completion,
                         SYNCHRONIZE, FALSE, 0)) {
      SetEvent(bridge.watcher_stop);
      watcher.join();
      return fail_start("DLAA: could not retain the helper watcher (stopped).");
    }
    bridge.watcher = completion;
    watcher.detach();
  } catch (const std::exception&) {
    return fail_start("DLAA: could not start the helper watcher (stopped).");
  }
  if (ResumeThread(information.hThread) == static_cast<DWORD>(-1)) {
    return fail_start("DLAA: could not resume the helper (stopped).");
  }
  CloseHandle(std::exchange(information.hThread, nullptr));
  bridge.status = "DLAA: starting the helper";
  renodx::utils::log::i("[Total War] DLAA: renodx-tw-dlaa64.exe started.");
  return true;
}

// `object`'s shared handle, duplicated into the helper (closed here).
inline uint64_t ShareWithHelper(HANDLE handle) {
  HANDLE duplicate = nullptr;
  if (!DuplicateHandle(GetCurrentProcess(), handle, bridge.process, &duplicate, 0, FALSE,
                       DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE)) return 0;
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(duplicate));
}

enum class Answered : uint8_t { ANSWERED, BUSY, FAILED };

// The last request's answer (once the helper read it and signalled its value; a steady one's usually long there),
// waited for `timeout` ms at most; FAILED: none (it stopped or did not answer: off; the watcher ends it and frees what
// the game's GPU waits for from it). A steady request's (`pending`) wait for the helper's next value is queued already: an
// answer without that value (a helper whose fence went) would leave the game's GPU waiting for good, so it is none either.
// `may_open` (a request that may open the helper's devices): no answer in `timeout` is BUSY, nothing set or said.
inline Answered Answer(DWORD timeout, bool may_open) {
  if (!bridge.answered) {
    timeout = std::max(timeout, first_answer_ms);
  }
  const bool steady = std::exchange(bridge.pending, false);
  const auto& shared = *bridge.shared;
  const std::array<HANDLE, 2> handles = {bridge.done, bridge.process};
  LARGE_INTEGER started;
  LARGE_INTEGER ended;
  QueryPerformanceCounter(&started);
  const DWORD woken = WaitForMultipleObjects(2, handles.data(), FALSE, timeout);
  const DWORD wait_error = (woken == WAIT_FAILED) ? GetLastError() : 0u;
  const uint64_t wanted = bridge.value + (steady ? 1u : 0u);
  QueryPerformanceCounter(&ended);
  bridge.answer_ticks += ended.QuadPart - started.QuadPart;
  if (woken == WAIT_TIMEOUT && may_open) return Answered::BUSY;
  if (woken != WAIT_OBJECT_0 || shared.done_value < wanted) {
    bridge.watchdog.failed.store(true);
    const char* request = (steady ? "a steady request" : "a request");
    switch (woken) {
      case WAIT_OBJECT_0:
        Fail(std::format("DLAA: the helper answered {} with {}, wanted {} (off).", request, shared.done_value, wanted));
        break;
      case WAIT_OBJECT_0 + 1: {
        DWORD exit_code = 0;
        GetExitCodeProcess(bridge.process, &exit_code);
        Fail(std::format("DLAA: the helper ended before it answered {} (exit code 0x{:08X}: {}; off).", request, exit_code,
                         HelperExitMeaning(exit_code)));
        break;
      }
      case WAIT_TIMEOUT:
        Fail(std::format("DLAA: the helper did not answer {} in {} ms (off).", request, timeout));
        break;
      default:
        Fail(std::format("DLAA: the wait for the helper's answer failed (error {}; off).", wait_error));
        break;
    }
    return Answered::FAILED;
  }
  bridge.answered = true;
  // The value it signalled after its work (one higher; also after a failure, so the next request starts above it).
  bridge.value = shared.done_value;
  bridge.status = shared.status;
  return Answered::ANSWERED;
}

// A set's handles in the helper, by Shared's names (0: not in the set).
struct SharedSet {
  uint64_t color = 0;
  uint64_t depth = 0;
  uint64_t motion = 0;
  uint64_t output = 0;
  uint64_t fence = 0;
  uint64_t diffuse_albedo = 0;
  uint64_t rr_diffuse_albedo = 0;
  uint64_t specular_albedo = 0;
  uint64_t normals = 0;
  uint64_t roughness = 0;
  std::array<uint64_t, RR_EXTRA_INPUTS> rr_extra = {};
  uint64_t rt_vertices = 0;
  uint64_t rt_positions = 0;
  std::array<uint64_t, 2> rt_places = {};
  uint64_t rt_geo_normal = 0;
  uint64_t rt_sun = 0;
  uint64_t rt_visibility = 0;
  uint64_t rt_ambient = 0;
  uint64_t rt_light = 0;
  uint64_t rt_bounce = 0;
  uint64_t rt_light_mask = 0;
  uint32_t rt_light_tile_row = 0;
  uint64_t rt_fog = 0;
  uint64_t rt_fog_lights = 0;
  uint64_t rt_smoke_map = 0;
  uint64_t rt_smoke_views = 0;
  std::array<uint64_t, 2> rt_volume_light = {};
  std::array<uint64_t, 2> rt_volume_age = {};
  std::array<uint64_t, 2> rt_volume_all = {};
  std::array<uint64_t, 2> rt_volume_torches = {};
  uint64_t rt_fog_march = 0;
  uint64_t rt_bodies_texture = 0;
  uint64_t rt_tint = 0;
  uint64_t rt_reflection = 0;
  uint64_t rt_specular = 0;
  uint64_t rt_environment = 0;
  uint64_t specular_f0 = 0;
  uint64_t rr_hit_distance = 0;
  uint64_t dlss_exposure_texture = 0;
  std::array<uint64_t, FSR_MASKS> fsr_masks = {};
  uint64_t rt_light_surface = 0;
  std::array<uint64_t, 2> rt_di_light = {};
  uint64_t rt_sun_share = 0;
  uint64_t rt_sun_share_tint = 0;
  uint64_t rt_late_depth = 0;
  uint64_t rt_late_surface = 0;
  uint64_t rt_late_visibility = 0;
  uint64_t rt_late_tint = 0;
  uint64_t rt_late_material = 0;
  uint64_t rt_late_drawn = 0;
  uint64_t rt_late_bounce = 0;
  uint64_t rt_late_reflection = 0;
  uint64_t rt_late_torches = 0;
  uint64_t rt_see_through = 0;
  uint64_t rt_see_through_alpha = 0;
  uint64_t rt_see_through_depth = 0;
  uint64_t rt_water_lobe = 0;
  uint64_t fg_frame = 0;
  uint64_t fg_hudless = 0;
  uint64_t fg_motion = 0;
  uint64_t fg_haze = 0;
  uint64_t fg_hud_alpha = 0;
};
// One handle too many and no set at all is made.
static_assert(sizeof(SharedSet) <= sizeof(Bridge::published_handles),
              "Bridge::published_handles (and Prepare's `transferred`, of its size) has no room for all handles of a SharedSet: make it bigger");

// Handles duplicated into the helper, closed there (their numbers belong to the helper, never to this process).
inline void CloseInHelper(std::span<const uint64_t> handles) {
  for (const uint64_t handle : handles) {
    HANDLE local = nullptr;
    if (DuplicateHandle(bridge.process, reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), GetCurrentProcess(), &local, 0, FALSE,
                        DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE)) {
      CloseHandle(local);
    } else {
      renodx::utils::log::w("[Total War] DLAA: a handle in the helper could not be closed.");
    }
  }
}

// `set` as the helper's next one, its handles `transferred` (an unread last set's closed first: Bridge::published_read).
// Field by field: the block also holds what the helper writes on its own threads at any time (ready, its status lines,
// rt_device, ...), which a copy of the whole block would take back.
inline void Publish(const SharedSet& set, std::span<const uint64_t> transferred = {}) {
  if (!bridge.published_read) {
    CloseInHelper(std::span(bridge.published_handles.data(), bridge.published_count));
  }
  bridge.published_count = std::min(transferred.size(), bridge.published_handles.size());
  std::copy_n(transferred.begin(), bridge.published_count, bridge.published_handles.begin());
  bridge.published_read = false;
  auto& shared = *bridge.shared;
  shared.color = set.color;
  shared.depth = set.depth;
  shared.motion = set.motion;
  shared.output = set.output;
  shared.fence = set.fence;
  shared.diffuse_albedo = set.diffuse_albedo;
  shared.rr_diffuse_albedo = set.rr_diffuse_albedo;
  shared.specular_albedo = set.specular_albedo;
  shared.normals = set.normals;
  shared.roughness = set.roughness;
  std::ranges::copy(set.rr_extra, shared.rr_extra);
  shared.rt_vertices = set.rt_vertices;
  shared.rt_positions = set.rt_positions;
  std::ranges::copy(set.rt_places, shared.rt_places);
  shared.rt_geo_normal = set.rt_geo_normal;
  shared.rt_sun = set.rt_sun;
  shared.rt_visibility = set.rt_visibility;
  shared.rt_ambient = set.rt_ambient;
  shared.rt_light = set.rt_light;
  shared.rt_bounce = set.rt_bounce;
  shared.rt_light_mask = set.rt_light_mask;
  shared.rt_light_tile_row = set.rt_light_tile_row;
  shared.rt_fog = set.rt_fog;
  shared.rt_fog_lights = set.rt_fog_lights;
  shared.rt_smoke_map = set.rt_smoke_map;
  shared.rt_smoke_views = set.rt_smoke_views;
  std::ranges::copy(set.rt_volume_light, shared.rt_volume_light);
  std::ranges::copy(set.rt_volume_age, shared.rt_volume_age);
  std::ranges::copy(set.rt_volume_all, shared.rt_volume_all);
  std::ranges::copy(set.rt_volume_torches, shared.rt_volume_torches);
  shared.rt_fog_march = set.rt_fog_march;
  shared.rt_bodies_texture = set.rt_bodies_texture;
  shared.rt_tint = set.rt_tint;
  shared.rt_reflection = set.rt_reflection;
  shared.rt_specular = set.rt_specular;
  shared.rt_environment = set.rt_environment;
  shared.specular_f0 = set.specular_f0;
  shared.rr_hit_distance = set.rr_hit_distance;
  shared.dlss_exposure_texture = set.dlss_exposure_texture;
  std::ranges::copy(set.fsr_masks, shared.fsr_masks);
  shared.rt_light_surface = set.rt_light_surface;
  std::ranges::copy(set.rt_di_light, shared.rt_di_light);
  shared.rt_sun_share = set.rt_sun_share;
  shared.rt_sun_share_tint = set.rt_sun_share_tint;
  shared.rt_late_depth = set.rt_late_depth;
  shared.rt_late_surface = set.rt_late_surface;
  shared.rt_late_visibility = set.rt_late_visibility;
  shared.rt_late_tint = set.rt_late_tint;
  shared.rt_late_material = set.rt_late_material;
  shared.rt_late_drawn = set.rt_late_drawn;
  shared.rt_late_bounce = set.rt_late_bounce;
  shared.rt_late_reflection = set.rt_late_reflection;
  shared.rt_late_torches = set.rt_late_torches;
  shared.rt_see_through = set.rt_see_through;
  shared.rt_see_through_alpha = set.rt_see_through_alpha;
  shared.rt_see_through_depth = set.rt_see_through_depth;
  shared.rt_water_lobe = set.rt_water_lobe;
  shared.fg_frame = set.fg_frame;
  shared.fg_hudless = set.fg_hudless;
  shared.fg_motion = set.fg_motion;
  shared.fg_haze = set.fg_haze;
  shared.fg_hud_alpha = set.fg_hud_alpha;
  ++shared.generation;
}

// An empty set for the helper, read at once: the last set's handles and what it opened of them go there (DLSS's feature
// too, the rest with its idle release). Nothing when the last set was empty or the helper is gone. While the helper
// starts or warms ahead, the game's goes unanswered: no request of the game's came yet (Request; after one, Release waits for the
// warm-up's end), so the helper opened nothing of any set, and its answer would wait for the warm (an AA switch, a failed
// Prepare: 20 s, then off, on a cold driver). `another_follows` (Shared::set_exchange): the helper keeps all that does not
// depend on the textures; where that other one never came, a second empty set tells it. An exchange's goes unanswered for a harness
// too before the helper's first look (`ready` 0): it has opened nothing yet, the full set follows at once, and while a harness waited
// here the helper would find the empty one and make nothing ahead.
inline void PublishEmptySet(bool another_follows = false) {
  if (bridge.shared == nullptr || (bridge.shared->color == 0 && bridge.shared->set_exchange == 0) || bridge.watchdog.failed.load()
      || WaitForSingleObject(bridge.process, 0) == WAIT_OBJECT_0) {
    return;
  }
  auto& shared = *bridge.shared;
  shared.set_exchange = (another_follows ? 1u : 0u);
  shared.rt_request = 0;
  shared.fg_request = 0;
  shared.ray_reconstruction = 0;
  shared.value = 0;
  bridge.value = 0;
  Publish({});
  // A helper that opened a set of the game's can hold its requests again (READY_WARMING: its question for NVIDIA's newer models, what changed
  // settings ask for), and left unread the old textures stay open there beside the new ones: waited for, at most as long as for the game's card
  // (Prepare).
  if (bridge.answered && first_answer_ms == 0) {
    const uint64_t until = GetTickCount64() + 1000;
    while (std::atomic_ref(shared.ready).load(std::memory_order_acquire) == READY_WARMING && GetTickCount64() < until
           && WaitForSingleObject(bridge.process, 1) == WAIT_TIMEOUT) {
    }
  }
  if (const uint32_t ready = std::atomic_ref(shared.ready).load(std::memory_order_acquire);
      (ready == 0 && another_follows) || ((ready == 0 || ready == READY_WARMING) && first_answer_ms == 0)) {
    return;
  }
  ResetEvent(bridge.done);
  SetEvent(bridge.request);
  Answer(20000, false);
}

}  // namespace internal

// grs_first_frame v6 section 5 (ffr_'s tuning): the first block never above 5 s; the budget 180 s until a logged cold
// open passes 60 s (then 3 x the slowest, never below 120 s).
constexpr DWORD OPEN_FIRST_MS = 5000;
// A slow start of the helper is said after SLOW_START_MS, then every SLOW_START_AGAIN_MS (WarmAhead).
#if defined(RENODX_TW_TEST_OPEN_BUDGET)
inline uint64_t OPEN_BUDGET_MS = 180000;  // tw_battle_start sets them
inline uint64_t SLOW_START_MS = 180000;
inline uint64_t SLOW_START_AGAIN_MS = 60000;
#else
constexpr uint64_t OPEN_BUDGET_MS = 180000;
constexpr uint64_t SLOW_START_MS = 180000;
constexpr uint64_t SLOW_START_AGAIN_MS = 60000;
#endif

// The helper is still opening what a request asked for (Bridge::opening): DLAA, Ray Reconstruction, ray tracing and
// frame generation wait for it.
inline bool Opening() {
  return bridge.opening.active;
}

// Bridge::status says why nothing runs: no helper, or no set. The helper knows nothing of a set that could not be made, its own status goes on.
inline bool SaysWhyOff() {
  return bridge.failed || bridge.set_again.failures != 0;
}

// What the upscaler does or why it does not, for a status line.
inline std::string StatusText() {
  return ((SaysWhyOff() || bridge.shared == nullptr) ? bridge.status : std::string(bridge.shared->status));
}

// An opening's late answer, its deadline and the empty set it owes; true: no opening in the way (none, or it answered),
// false: still opening or failed. Requests, Prepare, Release(true) and each present (frame_generation.hpp) poll it, so the
// deadline and the owed empty set also come in frames without a request. `set_follows` (Prepare): a set is published
// right after, so an owed empty set is dropped, not sent (kept while still opening).
inline bool PollOpening(bool set_follows = false) {
  auto& opening = bridge.opening;
  if (!opening.active) return true;
  const internal::Answered answered = internal::Answer(0, true);
  ULONGLONG now = 0;
  QueryUnbiasedInterruptTime(&now);
  const uint64_t open_ms = (now - opening.since) / 10000;
  if (answered == internal::Answered::BUSY) {
    // Sent into the helper's warm-ahead (Request): that has no limit (WarmAhead), the opening's time starts behind it.
    const bool held = std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire) == READY_WARMING;
    if (held) {
      opening.since = now;
    }
    if (held || open_ms < OPEN_BUDGET_MS) {
      // The watcher's stuck check reads the fence as the helper last read it, which it does not while it opens.
      if (bridge.fence) {
        bridge.shared->fence_completed = bridge.fence->GetCompletedValue();
      }
      return false;
    }
    // The watcher ends the helper and frees what the game's GPU may still wait for from it.
    bridge.watchdog.failed.store(true);
    opening = {};
    return internal::Fail(std::format("DLAA: the helper did not open in {} s (off).", OPEN_BUDGET_MS / 1000));
  }
  const bool owe_empty = opening.owe_empty && !set_follows;
  const bool orphaned = opening.orphaned;
  const RequestKind kind = opening.kind;
  opening = {};
  if (answered == internal::Answered::FAILED) return false;
  // A set released meanwhile took its fence along: nothing of this answer is waited for.
  if (!orphaned) {
    bridge.watchdog.waited.store(bridge.value);
    bridge.deferred = bridge.value;
    bridge.steady[kind] = false;
    if (kind >= TRACE_SCENE && kind <= TRACE_LATE) bridge.pieces.NoteReads(bridge.fence, bridge.value);
  }
  bridge.reset_next[EVALUATE] = true;
  bridge.reset_next[PRESENT_FRAME] = true;
  bridge.last_open_ms = open_ms;
  renodx::utils::log::i(std::format("[Total War] DLAA: the helper opened after {:.1f} s.", static_cast<double>(open_ms) / 1000.0));
  if (owe_empty) {
    internal::PublishEmptySet();
  }
  return true;
}

// A texture's bytes by its description, 0 for none.
inline uint64_t TextureBytes(const Texture& texture) {
  if (!texture.texture) return 0;
  D3D11_TEXTURE2D_DESC desc = {};
  texture.texture->GetDesc(&desc);
  return uint64_t{reshade::api::format_row_pitch(static_cast<reshade::api::format>(desc.Format), desc.Width)} * desc.Height * desc.ArraySize;
}

// Every texture of the set but frame generation's two frames (which have no reader's view).
inline auto SetTextures() {
  return std::to_array<const Texture*>({&bridge.color, &bridge.depth, &bridge.motion, &bridge.output, &bridge.diffuse_albedo, &bridge.rr_diffuse_albedo, &bridge.specular_albedo,
                                        &bridge.normals, &bridge.roughness, &bridge.rt_vertices, &bridge.rt_positions, &bridge.rt_places[1], &bridge.rt_places[2], &bridge.rt_geo_normal, &bridge.rt_sun, &bridge.rt_visibility,
                                        &bridge.rt_ambient, &bridge.rt_light, &bridge.rt_bounce, &bridge.rt_light_mask, &bridge.rt_fog, &bridge.rt_fog_lights,
                                        &bridge.rt_smoke_map, &bridge.rt_smoke_views,
                                        &bridge.rt_volume_light[0], &bridge.rt_volume_light[1], &bridge.rt_volume_age[0], &bridge.rt_volume_age[1], &bridge.rt_volume_all[0], &bridge.rt_volume_all[1], &bridge.rt_volume_torches[0], &bridge.rt_volume_torches[1], &bridge.rt_fog_march, &bridge.rt_bodies,
                                        &bridge.rt_tint, &bridge.rt_sun_share, &bridge.rt_sun_share_tint, &bridge.rt_reflection, &bridge.rt_specular, &bridge.rt_environment, &bridge.specular_f0, &bridge.rr_hit_distance,
                                        &bridge.rt_light_surface, &bridge.rt_di_light[0], &bridge.rt_di_light[1], &bridge.rr_extra_textures[0],
                                        &bridge.rr_extra_textures[1], &bridge.rr_extra_textures[2], &bridge.fsr_masks[0], &bridge.fsr_masks[1],
                                        &bridge.dlss_exposure_texture, &bridge.fg_motion, &bridge.fg_haze, &bridge.fg_hud_alpha,
                                        &bridge.rt_late_depth, &bridge.rt_late_surface,
                                        &bridge.rt_late_visibility, &bridge.rt_late_tint, &bridge.rt_water_lobe,
                                        &bridge.rt_late_material, &bridge.rt_late_drawn, &bridge.rt_late_bounce, &bridge.rt_late_reflection, &bridge.rt_late_torches,
                                        &bridge.rt_see_through, &bridge.rt_see_through_alpha, &bridge.rt_see_through_depth});
}

// The bridge's device is going away (OnDestroyDevice checks that it is): the shared objects with it (the helper reopens the
// next ones). `tell_helper`: another anti-aliasing took over: an empty set for the helper (its handles and DLSS's feature go
// at once, the rest with its idle release); the device and the leaves' atlas stay for a quick return, its meshes still point
// there (rt_scene frees it).
// While the helper is still opening, its request is orphaned instead (Bridge::opening): no wait for it, and the empty set
// (which would write `shared` under the busy helper) goes after its late answer. `tell_helper` while a helper that had a set
// warms ahead again (WarmAhead): nothing yet, it would not read the empty set and keep the last one's feature and textures
// for the session; the callers ask each present while a set is there.
inline void Release(bool tell_helper = false) {
  if (tell_helper && bridge.answered && bridge.shared != nullptr && first_answer_ms == 0 && !bridge.watchdog.failed.load()
      && std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire) == READY_WARMING) {
    return;
  }
  if (tell_helper) {
    PollOpening();
  }
  if (tell_helper && bridge.pending) {
    internal::Answer(20000, false);
  }
  internal::RetireFence(!tell_helper);
  bridge.color = {};
  bridge.depth = {};
  bridge.motion = {};
  bridge.output = {};
  bridge.diffuse_albedo = {};
  bridge.rr_diffuse_albedo = {};
  bridge.specular_albedo = {};
  bridge.normals = {};
  bridge.roughness = {};
  bridge.rt_vertices = {};
  bridge.rt_positions = {};
  bridge.rt_places = {};
  bridge.places_count = 1;
  bridge.places_turn = {};
  bridge.rt_geo_normal = {};
  bridge.rt_sun = {};
  bridge.rt_visibility = {};
  bridge.rt_ambient = {};
  bridge.rt_light = {};
  bridge.rt_bounce = {};
  bridge.rt_light_mask = {};
  bridge.rt_light_tile_row = 0;
  bridge.rt_fog = {};
  bridge.rt_fog_lights = {};
  bridge.rt_smoke_map = {};
  bridge.rt_smoke_views = {};
  bridge.rt_volume_light = {};
  bridge.rt_volume_age = {};
  bridge.rt_volume_all = {};
  bridge.rt_volume_torches = {};
  bridge.rt_fog_march = {};
  bridge.rt_bodies = {};
  bridge.bodies = {};
  bridge.rt_tint = {};
  bridge.rt_reflection = {};
  bridge.rt_specular = {};
  bridge.rt_environment = {};
  bridge.specular_f0 = {};
  bridge.rr_hit_distance = {};
  bridge.rt_light_surface = {};
  bridge.rt_di_light = {};
  bridge.rt_sun_share = {};
  bridge.rt_sun_share_tint = {};
  bridge.rt_late_depth = {};
  bridge.rt_late_surface = {};
  bridge.rt_late_visibility = {};
  bridge.rt_late_tint = {};
  bridge.rt_late_material = {};
  bridge.rt_late_drawn = {};
  bridge.rt_late_bounce = {};
  bridge.rt_late_reflection = {};
  bridge.rt_late_torches = {};
  bridge.rt_see_through = {};
  bridge.rt_see_through_alpha = {};
  bridge.rt_see_through_depth = {};
  bridge.rt_water_lobe = {};
  bridge.rr_extra_textures = {};
  bridge.dlss_exposure_texture = {};
  bridge.fsr_masks = {};
  bridge.fg_motion = {};
  bridge.fg_haze = {};
  bridge.fg_hud_alpha = {};
  bridge.fg_frame.Reset();
  bridge.fg_hudless.Reset();
  bridge.fg_frame_rtv.Reset();
  bridge.fg_hudless_rtv.Reset();
  bridge.fg_format = DXGI_FORMAT_UNKNOWN;
  bridge.fence.Reset();
  bridge.width = 0;
  bridge.input_width = 0;
  bridge.input_height = 0;
  bridge.reconstructing = false;
  bridge.reconstruction_answered = false;
  bridge.rr_refused = false;
  bridge.color_square_root = false;
  bridge.deferred = 0;
  bridge.steady = {};
  bridge.guides = false;
  bridge.ray_tracing = false;
  bridge.reflections = false;
  bridge.hit_distance_written = false;
  bridge.normals_bent = false;
  bridge.late_reflection_written = false;
  bridge.unified_frame = UINT32_MAX;
  bridge.hit_distance_fill = false;
  bridge.hit_distance_filled = false;
  if (bridge.opening.active) {
    bridge.opening.orphaned = true;
    bridge.opening.owe_empty = bridge.opening.owe_empty || tell_helper;
  } else if (tell_helper) {
    // Also after a failure on this side: a helper still running would keep the last set's textures for the session.
    internal::PublishEmptySet();
  }
  if (!tell_helper) {
    bridge.shot = {};
    bridge.device.Reset();
    bridge.pieces.ForgetDevice();
  } else {
    bridge.pieces.LetGoAll();
  }
}

// The addon's unload (AddonUninit, after its users of the bridge are unregistered; never DllMain: it waits for the
// watcher thread). ReShade calls it from the release of the game's last device: nothing here makes a device (ReShade
// would load the addons again under this call) or waits for the GPU, whose waits on the helper went with the device.
// Also before a fresh helper's start (Prepare, its watcher done: its rescue freed those waits).
inline void Shutdown() {
  internal::StopSession();
  Release();
  bridge.pending = false;
  bridge.value = 0;
  bridge.answered = false;
  bridge.warming_since = 0;
  bridge.warming_said_ms = 0;
  bridge.opening = {};
  bridge.reset_next = {};
  bridge.last_open_ms = 0;
  bridge.answer_ticks = 0;
  bridge.present_answer_ticks = 0;
  bridge.logged = {};
  bridge.logged_time = 0;
  bridge.nrd_ask_bounce = false;
  bridge.nrd_ask_reflections = false;
  bridge.nrd_ambient = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
  bridge.ambient_half = false;
#endif
  bridge.nrd_bounce = false;
  bridge.nrd_reflections = false;
  bridge.status = "DLAA: not started";
  bridge.started = false;
  bridge.failed = false;
  bridge.watchdog.failed.store(false);
  bridge.watchdog.freed.store(false);
  bridge.refused_set = {};
  bridge.set_again = {};
}

// The shared objects for `width` x `height` on `device` (with Ray Reconstruction's guides when `guides`, ray tracing's
// textures when `ray_tracing`, frame generation's in `fg_format` unless unknown, the reflections' with ray tracing when
// `reflections`, `upscaler` the helper's UPSCALER_*, `fg_backend` its FG_BACKEND_*, `rr_extra` the RR_EXTRA_* inputs asked for:
// with the guides, or FSR's colour before the particles for its reactive mask; made again when any changes); false: not
// available. `hit_distance_fill` (D-17 F1, R-684; off until P1's G-near or ATN's Q1): with the guides, Ray
// Reconstruction's specular hit distance is made without the reflections too, and an evaluation without this frame's
// reflections gets RR_SKY_HIT_DISTANCE everywhere. `options`: the set's other optional textures.
inline bool Prepare(ID3D11Device* native_device, UINT width, UINT height, bool guides = false, bool ray_tracing = false,
                    DXGI_FORMAT fg_format = DXGI_FORMAT_UNKNOWN, bool reflections = false, uint32_t upscaler = UPSCALER_DLSS,
                    uint32_t fg_backend = FG_BACKEND_DLSS, uint32_t rr_extra = 0u, bool hit_distance_fill = false,
                    PrepareOptions options = {}) {
  const bool ask_only = std::exchange(options.ask_only, false);
  const uint32_t fg_preset = std::exchange(options.fg_preset, 0u);
  if (ask_only && bridge.width == 0) return false;
  // A helper that ended for a fresh one (HELPER_EXIT_RESTART: a GPU reset removed Streamline's devices) is started again
  // as on the first start, once its watcher is done (no wait here; frames go on without the helper until then) and freed
  // what the game's GPU waited for from it (else Shutdown would drop the recovery handles a stuck wait still needs). Any
  // other end keeps it off (HelperLost).
  if (DWORD exit_code = STILL_ACTIVE; bridge.watchdog.failed.load() && bridge.watchdog.freed.load()
                                      && bridge.watcher != nullptr && WaitForSingleObject(bridge.watcher, 0) == WAIT_OBJECT_0
                                      && GetExitCodeProcess(bridge.process, &exit_code)
                                      && exit_code == HELPER_EXIT_RESTART) {
    ++bridge.restarts;
    bridge.rt_device_next = bridge.shared->rt_device + 1;
    renodx::utils::log::i(std::format(
        "[Total War] DLAA: a GPU reset removed Streamline's devices: the helper starts again ({} of {}).", bridge.restarts,
        HELPER_RESTARTS));
    Shutdown();
  }
  if (internal::HelperLost()) return false;
  // No textures for rays on a card that can not trace them: the next set is without them.
  ray_tracing = ray_tracing && !bridge.rays_refused.load(std::memory_order_relaxed);
  // Inputs that follow the upscaling mode, for the memory message below.
  const bool follows_mode = options.input_size != std::array<UINT, 2>{};
  if (!follows_mode) {
    options.input_size = {width, height};
  } else if (options.input_size[0] > width || options.input_size[1] > height) {
    static std::array<UINT, 2> logged = {};
    if (std::exchange(logged, options.input_size) != options.input_size) {
      renodx::utils::log::w(std::format("[Total War] DLAA: inputs of {} x {} for a display of {} x {}: the display's size is taken.",
                                        options.input_size[0], options.input_size[1], width, height));
    }
    options.input_size = {std::min(options.input_size[0], width), std::min(options.input_size[1], height)};
  }
  // Compared as the set's own size, as `width` and `height` are.
  const auto [input_width, input_height] = std::exchange(options.input_size, {});
  reflections = reflections && ray_tracing;
  hit_distance_fill = hit_distance_fill && guides;
  options.fg_motion = options.fg_motion && fg_format != DXGI_FORMAT_UNKNOWN;
  options.fg_haze = options.fg_haze && fg_format != DXGI_FORMAT_UNKNOWN && fg_backend != FG_BACKEND_XESS;
  options.fg_hud_alpha = options.fg_hud_alpha && fg_format != DXGI_FORMAT_UNKNOWN && fg_backend != FG_BACKEND_XESS;
  options.glow_guide = options.glow_guide && guides;
  options.environment = options.environment && ray_tracing;
  options.fog_sky = options.fog_sky && options.environment;
  options.specular_f0 = options.specular_f0 && guides && ray_tracing;
  options.torch_di = (options.torch_di || RecorderAsked()) && ray_tracing;
  options.sun_share = options.sun_share && options.torch_di;
  options.sun_share_tint = options.sun_share_tint && options.sun_share;
  options.geo_normal = options.geo_normal && ray_tracing;
  options.fog_smoke = options.fog_smoke && ray_tracing;
  options.fsr_masks = options.fsr_masks && upscaler == UPSCALER_FSR;
  options.late_light = options.late_light && ray_tracing;
  options.late_bounce = options.late_bounce && options.late_light;
  options.late_reflection = options.late_reflection && options.late_light && guides;
  options.late_torches = options.late_torches && options.late_light && options.torch_di;
  options.see_through = options.see_through && options.late_light;
  options.bounce = (options.bounce || RecorderAsked()) && ray_tracing;
  options.light_mask = (options.light_mask || RecorderAsked()) && ray_tracing;
  options.tint = (options.tint || RecorderAsked()) && ray_tracing;
  options.water_lobe = options.water_lobe && ray_tracing;
  options.fog_march = options.fog_march && ray_tracing;
  options.bodies = options.bodies && ray_tracing;
  options.motion_depth = options.motion_depth && ray_tracing && bridge.motion_depth_refused != native_device;
  if (!ray_tracing) {
    options.volume_cells = {};
    options.volume_sun = false;
    options.vertex_rows = 0;
  }
  // A recording's state holds the helper's own copies.
  options.places = ((ray_tracing && !RecorderAsked()) ? options.places : 1u);
  // The motion's share: R32G32_FLOAT motion goes as R32G32B32A32_FLOAT (xy written) where D3D11 does not share R32G32_FLOAT
  // by NT handle (FORMAT_SUPPORT2_SHAREABLE 0 on an RTX 5090 12-21, its CreateTexture2D E_INVALIDARG), the helper copying xy
  // into an R32G32_FLOAT of its own for the upscalers (dlaa_helper/motion_xy.hpp) [OURS: D3D11 cannot share RG32F]; neither
  // shared: R16G16_FLOAT, said once a device (R-2396).
  if (options.motion_format == DXGI_FORMAT_R32G32_FLOAT && std::exchange(bridge.motion_share_device, native_device) != native_device) {
    const auto shareable = [native_device](DXGI_FORMAT format) {
      D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support = {.InFormat = format};
      return SUCCEEDED(native_device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &support, sizeof(support)))
             && (support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_SHAREABLE) != 0;
    };
    if (shareable(DXGI_FORMAT_R32G32_FLOAT)) {
      bridge.motion_share = DXGI_FORMAT_R32G32_FLOAT;
    } else if (shareable(DXGI_FORMAT_R32G32B32A32_FLOAT)) {
      bridge.motion_share = DXGI_FORMAT_R32G32B32A32_FLOAT;
    } else {
      bridge.motion_share = DXGI_FORMAT_UNKNOWN;
      renodx::utils::log::i("[Total War] DLAA: this GPU's D3D11 shares neither R32G32_FLOAT nor R32G32B32A32_FLOAT textures: "
                            "the upscaler's motion stays R16G16_FLOAT.");
    }
  }
  if (options.motion_format == DXGI_FORMAT_R32G32_FLOAT && bridge.motion_share == DXGI_FORMAT_UNKNOWN) {
    options.motion_format = DXGI_FORMAT_R16G16_FLOAT;
  }
  DXGI_FORMAT motion_share = (options.motion_format == DXGI_FORMAT_R32G32_FLOAT ? bridge.motion_share : options.motion_format);
  if (options.motion_depth) {
    motion_share = (options.motion_format == DXGI_FORMAT_R32G32_FLOAT ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT);
  }
  // A format's DXGI name without its prefix, as the logs below and the game batch's regex read it.
  const auto format_name = [](DXGI_FORMAT format) {
    std::ostringstream stream;
    stream << format;
    const std::string text = stream.str();
    return (text.starts_with("DXGI_FORMAT_") ? text.substr(std::string_view("DXGI_FORMAT_").size()) : text);
  };
  if (!guides) {
    rr_extra &= (upscaler == UPSCALER_FSR) ? (1u << RR_EXTRA_COLOR_BEFORE) : 0u;
  }
  if (!internal::Start(native_device)) return false;
  ComPtr<ID3D11Device5> device;
  if (FAILED(native_device->QueryInterface(IID_PPV_ARGS(device.GetAddressOf())))) {
    return internal::Fail("DLAA: the game's device has no D3D11.4 (shared fences).");
  }
  // A GPU reset that removed one of the helper's devices leaves the shared fence at all ones: every wait on it passes at
  // once and nothing is in order (ATN 2026-10-29: Ray Reconstruction and frame generation broken after a freeze), so all
  // are made again with a new fence.
  if (bridge.device == device && bridge.width == width && bridge.height == height && bridge.input_width == input_width
      && bridge.input_height == input_height && bridge.guides == guides
      && bridge.ray_tracing == ray_tracing && bridge.fg_format == fg_format && bridge.reflections == reflections && bridge.upscaler == upscaler
      && bridge.fg_backend == fg_backend && bridge.rr_extra == rr_extra && bridge.hit_distance_fill == hit_distance_fill
      && bridge.options == options && (!bridge.fence || bridge.fence->GetCompletedValue() != UINT64_MAX)) {
    return !ask_only;
  }
  const SetAsked wanted = {.width = width,
                           .height = height,
                           .input_size = {input_width, input_height},
                           .guides = guides,
                           .ray_tracing = ray_tracing,
                           .fg_format = fg_format,
                           .reflections = reflections,
                           .upscaler = upscaler,
                           .fg_backend = fg_backend,
                           .rr_extra = rr_extra,
                           .hit_distance_fill = hit_distance_fill,
                           .options = options};
  if (bridge.device != device || bridge.refused_set != wanted) {
    bridge.set_again = {};
  }
  if (bridge.set_again.Waits(bridge.presents)) return false;
  if (ask_only) return true;
  // The helper done with the last request before `shared` changes (a steady one can have opened a lost scene again: the
  // opening's time; a request's opening: tried again each frame); the new objects' first requests wait for answers.
  if (!PollOpening(true)) return false;
  if (bridge.pending && internal::Answer(20000, false) != internal::Answered::ANSWERED) return false;
  // The set that stands goes before the new textures are made, on the device it lives on: with both, part of the new one lands in
  // system memory and stays there [NV: RTX Remix a437ee8 rtx_resources.cpp:758-833; RTXPT v1.9.0 Sample.cpp:2738-2757].
  const bool exchange = bridge.width != 0 && bridge.device == device && bridge.fence && bridge.fence->GetCompletedValue() != UINT64_MAX;
  PrepareOptions standing = bridge.options;
  standing.volume_cells = options.volume_cells;
  standing.volume_sun = options.volume_sun;
  // Nothing but the inputs' size differs: what does not depend on it stays (`lasting`) [NV: RTX Remix, ibid.: the groups of its images].
  bool keeps = exchange && bridge.width == width && bridge.height == height && bridge.guides == guides && bridge.ray_tracing == ray_tracing
               && bridge.fg_format == fg_format && bridge.reflections == reflections && bridge.upscaler == upscaler
               && bridge.fg_backend == fg_backend && bridge.rr_extra == rr_extra && bridge.hit_distance_fill == hit_distance_fill
               && standing == options;
  internal::RetireFence(false);
  const auto release_prepared = [&] {
    bridge.steady = {};
    bridge.color = {};
    bridge.depth = {};
    bridge.motion = {};
    bridge.output = {};
    bridge.diffuse_albedo = {};
    bridge.rr_diffuse_albedo = {};
    bridge.specular_albedo = {};
    bridge.normals = {};
    bridge.roughness = {};
    bridge.rt_vertices = {};
    bridge.rt_positions = {};
    bridge.rt_places = {};
    bridge.places_count = 1;
    bridge.places_turn = {};
    bridge.rt_geo_normal = {};
    bridge.rt_sun = {};
    bridge.rt_visibility = {};
    bridge.rt_ambient = {};
    bridge.rt_light = {};
    bridge.rt_bounce = {};
    bridge.rt_light_mask = {};
    bridge.rt_light_tile_row = 0;
    bridge.rt_fog = {};
    bridge.rt_fog_lights = {};
    bridge.rt_smoke_map = {};
    bridge.rt_smoke_views = {};
    bridge.rt_volume_light = {};
    bridge.rt_volume_age = {};
    bridge.rt_volume_all = {};
    bridge.rt_volume_torches = {};
    bridge.rt_fog_march = {};
    bridge.rt_bodies = {};
    bridge.bodies = {};
    bridge.rt_tint = {};
    bridge.rt_reflection = {};
    bridge.rt_specular = {};
    bridge.rt_environment = {};
    bridge.specular_f0 = {};
    bridge.rr_hit_distance = {};
    bridge.rt_light_surface = {};
    bridge.rt_di_light = {};
    bridge.rt_sun_share = {};
    bridge.rt_sun_share_tint = {};
    bridge.rt_late_depth = {};
    bridge.rt_late_surface = {};
    bridge.rt_late_visibility = {};
    bridge.rt_late_tint = {};
    bridge.rt_late_material = {};
    bridge.rt_late_drawn = {};
    bridge.rt_late_bounce = {};
    bridge.rt_late_reflection = {};
    bridge.rt_late_torches = {};
    bridge.rt_see_through = {};
    bridge.rt_see_through_alpha = {};
    bridge.rt_see_through_depth = {};
    bridge.rt_water_lobe = {};
    bridge.rr_extra_textures = {};
    bridge.dlss_exposure_texture = {};
    bridge.fsr_masks = {};
    bridge.fg_motion = {};
    bridge.fg_haze = {};
    bridge.fg_hud_alpha = {};
    bridge.hit_distance_written = false;
    bridge.normals_bent = false;
    bridge.late_reflection_written = false;
    bridge.hit_distance_filled = false;
    bridge.unified_frame = UINT32_MAX;
    bridge.fg_frame.Reset();
    bridge.fg_hudless.Reset();
    bridge.fg_frame_rtv.Reset();
    bridge.fg_hudless_rtv.Reset();
    bridge.fg_format = DXGI_FORMAT_UNKNOWN;
    bridge.fence.Reset();
    bridge.deferred = 0;
    bridge.reconstructing = false;
    bridge.reconstruction_answered = false;
  };
  // Staged until all are made: the helper never sees part of a set, and what it got of a failed one is closed there.
  internal::SharedSet shared;
  std::array<uint64_t, std::tuple_size_v<decltype(bridge.published_handles)>> transferred = {};
  size_t transferred_count = 0;
  bool published = false;
  const auto rollback = [&](void*) {
    if (published) return;
    internal::CloseInHelper(std::span(transferred.data(), transferred_count));
    release_prepared();
  };
  const std::unique_ptr<void, decltype(rollback)> rollback_guard(&bridge, rollback);
  ComPtr<ID3D11DeviceContext> context;
  device->GetImmediateContext(context.GetAddressOf());
  auto milliseconds = [last = std::chrono::steady_clock::now()]() mutable {
    const auto before = std::exchange(last, std::chrono::steady_clock::now());
    return std::chrono::duration<double, std::milli>(last - before).count();
  };
  double released_ms = 0.0;
  double game_ms = 0.0;
  double helper_ms = 0.0;
  if (exchange) {
    // The new set takes the kept textures by handles of its own, duplicated inside the helper: a texture gives one by
    // CreateSharedHandle once [Microsoft: IDXGIResource1::CreateSharedHandle, Remarks].
    if (keeps) {
      const auto& last = *bridge.shared;
      for (const auto& [handle, kept] : std::initializer_list<std::pair<uint64_t, uint64_t*>>{
               {last.output, &shared.output},
               {last.rt_vertices, &shared.rt_vertices},
               {last.rt_sun, &shared.rt_sun},
               {last.rt_environment, &shared.rt_environment},
               {last.rt_smoke_map, &shared.rt_smoke_map},
               {last.rt_smoke_views, &shared.rt_smoke_views},
               {last.dlss_exposure_texture, &shared.dlss_exposure_texture},
               {last.rt_late_depth, &shared.rt_late_depth},
               {last.rt_late_surface, &shared.rt_late_surface},
               {last.rt_late_material, &shared.rt_late_material},
               {last.rt_late_drawn, &shared.rt_late_drawn},
               {last.rt_water_lobe, &shared.rt_water_lobe},
               {last.fg_frame, &shared.fg_frame},
               {last.fg_hudless, &shared.fg_hudless},
               {last.fg_haze, &shared.fg_haze},
               {last.fg_hud_alpha, &shared.fg_hud_alpha},
           }) {
        HANDLE copy = nullptr;
        if (handle == 0) continue;
        if (!DuplicateHandle(bridge.process, reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), bridge.process, &copy, 0, FALSE,
                             DUPLICATE_SAME_ACCESS)) {
          renodx::utils::log::w("[Total War] DLAA: a kept texture's handle could not be copied (error ", GetLastError(), "): the whole set is made again.");
          internal::CloseInHelper(std::span(transferred.data(), transferred_count));
          transferred_count = 0;
          shared = {};
          keeps = false;
          break;
        }
        *kept = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(copy));
        transferred[transferred_count++] = *kept;
      }
    }
    // Our views off the game's slots, or the context would hold their textures: those alone, whatever stage they are bound at.
    if (bridge.places_count > 1) {
      bridge.rt_positions = bridge.rt_places[0];  // SetTextures names each of the three once
    }
    const auto textures = SetTextures();
    const auto let_go = [&](auto get, auto set) {
      std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
      (context.Get()->*get)(0, static_cast<UINT>(views.size()), views.data());
      for (UINT slot = 0; slot < views.size(); ++slot) {
        if (views[slot] == nullptr) continue;
        if (std::ranges::any_of(textures, [&](const Texture* texture) { return texture->srv.Get() == views[slot]; })) {
          ID3D11ShaderResourceView* const none = nullptr;
          (context.Get()->*set)(slot, 1, &none);
        }
        views[slot]->Release();
      }
    };
    let_go(&ID3D11DeviceContext::PSGetShaderResources, &ID3D11DeviceContext::PSSetShaderResources);
    let_go(&ID3D11DeviceContext::CSGetShaderResources, &ID3D11DeviceContext::CSSetShaderResources);
    let_go(&ID3D11DeviceContext::VSGetShaderResources, &ID3D11DeviceContext::VSSetShaderResources);
    let_go(&ID3D11DeviceContext::GSGetShaderResources, &ID3D11DeviceContext::GSSetShaderResources);
    // What an exchange of the size alone keeps, the last evaluation's answers among it: without them the next trace would light the
    // torches and the sun as without Ray Reconstruction for one frame.
    auto lasting = std::tie(bridge.output, bridge.rt_vertices, bridge.rt_sun, bridge.rt_environment, bridge.rt_smoke_map, bridge.rt_smoke_views,
                            bridge.dlss_exposure_texture, bridge.rt_late_depth, bridge.rt_late_surface, bridge.rt_late_material, bridge.rt_late_drawn,
                            bridge.rt_water_lobe, bridge.fg_haze, bridge.fg_hud_alpha,
                            bridge.fg_frame, bridge.fg_frame_rtv, bridge.fg_hudless, bridge.fg_hudless_rtv, bridge.reconstructing, bridge.reconstruction_answered);
    {
      const auto kept = std::apply([](const auto&... each) { return std::make_tuple(each...); }, lasting);
      release_prepared();
      if (keeps) {
        lasting = kept;
      }
    }
    released_ms = milliseconds();
    // The game's card done with them [NV: RTXPT v1.9.0 Sample.cpp:2738 waitForIdle]: Flush alone returns at once.
    ComPtr<ID3D11Query> done;
    if (const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT}; SUCCEEDED(device->CreateQuery(&desc, done.GetAddressOf()))) {
      context->End(done.Get());
      context->Flush();
      constexpr uint64_t GAME_WAIT_MS = 1000;
      const uint64_t until = GetTickCount64() + GAME_WAIT_MS;
      HRESULT answered = S_FALSE;
      while ((answered = context->GetData(done.Get(), nullptr, 0, 0)) == S_FALSE && GetTickCount64() < until) SwitchToThread();
      if (answered == S_FALSE) {
        renodx::utils::log::w("[Total War] DLAA: the game's card still works on the last textures after 1 s: the new ones are made beside them.");
      }
      done.Reset();
    }
    context->Flush();
    game_ms = milliseconds();
    internal::PublishEmptySet(true);
    helper_ms = milliseconds();
  } else {
    release_prepared();
  }
  bridge.device = device;
  bridge.width = 0;
  bridge.input_width = 0;
  bridge.input_height = 0;
  if (bridge.watchdog.failed.load()) return false;
  // What could not be made last, for the log, and D3D11's answer to it (S_OK: made, but its handle did not reach the helper).
  std::string unmade;
  HRESULT unmade_answer = S_OK;
  const auto not_made = [&](std::string_view what, HRESULT answer) {
    unmade = std::format(" {}: error 0x{:08X}.", what, static_cast<uint32_t>(answer));
    unmade_answer = answer;
    return false;
  };
  const auto texture_name = [&](const D3D11_TEXTURE2D_DESC& desc) {
    return std::format("{}, {} x {} x {}", format_name(desc.Format), desc.Width, desc.Height, desc.ArraySize);
  };
  const auto transfer = [&](HANDLE handle) {
    // The table holds every handle a set has (SharedSet's).
    assert(transferred_count < transferred.size());
    if (transferred_count == transferred.size()) {
      CloseHandle(handle);
      unmade = " More handles than a set has room for.";
      unmade_answer = S_OK;
      return uint64_t{0};
    }
    const uint64_t remote = internal::ShareWithHelper(handle);
    if (remote == 0) {
      unmade = std::format(" A handle could not go to the helper (error {}).", GetLastError());
      unmade_answer = S_OK;
    } else {
      transferred[transferred_count++] = remote;
    }
    return remote;
  };
  uint64_t made_bytes = 0;
  // At the inputs' size unless another is named, and nothing where the texture was kept. New ones are cleared, or the first frames show what the memory held [NV: RTX Remix
  // a437ee8 rtx_resources.cpp:125-126 "Initialize to zero, or we get corruption on resolution change"]: not the vertices, whose
  // places are written before they are read.
  const auto make = [&](DXGI_FORMAT format, Texture* texture, uint64_t* shared_handle, UINT texture_width = 0,
                        UINT texture_height = 0, const D3D11_SUBRESOURCE_DATA* initial_data = nullptr, UINT slices = 1,
                        UINT more_bind_flags = 0) {
    if (*shared_handle != 0) return true;
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = (texture_width != 0 ? texture_width : input_width),
        .Height = (texture_height != 0 ? texture_height : input_height),
        .MipLevels = 1,
        .ArraySize = slices,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | more_bind_flags,
        .MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED,
    };
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    HRESULT answer = S_OK;
    const bool made = SUCCEEDED(answer = device->CreateTexture2D(&desc, initial_data, texture->texture.GetAddressOf()))
                      && SUCCEEDED(answer = device->CreateShaderResourceView(texture->texture.Get(), nullptr, texture->srv.GetAddressOf()))
                      && SUCCEEDED(answer = device->CreateUnorderedAccessView(texture->texture.Get(), nullptr, texture->uav.GetAddressOf()))
                      && SUCCEEDED(answer = texture->texture.As(&resource))
                      && SUCCEEDED(answer = resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                                                         nullptr, &handle));
    if (!made) return not_made(texture_name(desc), answer);
    if (initial_data == nullptr && texture != &bridge.rt_vertices) {
      constexpr std::array<UINT, 4> ZERO = {};
      context->ClearUnorderedAccessViewUint(texture->uav.Get(), ZERO.data());
    }
    made_bytes += uint64_t{reshade::api::format_row_pitch(static_cast<reshade::api::format>(format), desc.Width)} * desc.Height * slices;
    *shared_handle = transfer(handle);
    return *shared_handle != 0;
  };
  // Frame generation's: copied into and drawn into (render targets), read by the helper.
  const auto make_frame = [&](ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11RenderTargetView>* target, uint64_t* shared_handle) {
    if (*shared_handle != 0) return true;
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = width,
        .Height = height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = fg_format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
        .MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED,
    };
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    HRESULT answer = S_OK;
    const bool made = SUCCEEDED(answer = device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf()))
                      && SUCCEEDED(answer = device->CreateRenderTargetView(texture->Get(), nullptr, target->GetAddressOf()))
                      && SUCCEEDED(answer = texture->As(&resource))
                      && SUCCEEDED(answer = resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                                                         nullptr, &handle));
    if (!made) return not_made(texture_name(desc), answer);
    constexpr std::array<float, 4> DARK = {};
    context->ClearRenderTargetView(target->Get(), DARK.data());
    made_bytes += uint64_t{reshade::api::format_row_pitch(static_cast<reshade::api::format>(fg_format), width)} * height;
    *shared_handle = transfer(handle);
    return *shared_handle != 0;
  };
  const auto make_extra = [&] {
    const std::array<DXGI_FORMAT, RR_EXTRA_INPUTS> formats = {DXGI_FORMAT_R16G16B16A16_FLOAT, options.color_format, DXGI_FORMAT_R16_FLOAT};
    for (size_t index = 0; index < RR_EXTRA_INPUTS; ++index) {
      // The colour before the see-through things is a target too: anti_aliasing.hpp OnDrawnBeforeTransparency draws into it.
      const UINT more_bind_flags = (index == RR_EXTRA_COLOR_BEFORE ? D3D11_BIND_RENDER_TARGET : 0u);
      if ((rr_extra & (1u << index)) != 0u
          && !make(formats[index], &bridge.rr_extra_textures[index], &shared.rr_extra[index], 0, 0, nullptr, 1, more_bind_flags)) {
        return false;
      }
    }
    return true;
  };
  bool make_light_surface = false;
  if (options.torch_di) {
    std::array<wchar_t, 4> no_surface = {};
    make_light_surface = GetEnvironmentVariableW(L"RENODX_TW_DI_NO_SURFACE", no_surface.data(),
                                                 static_cast<DWORD>(no_surface.size())) != 1
                         || no_surface[0] != L'1';
  }
  HANDLE fence_handle = nullptr;
  HRESULT fence_answer = S_OK;
  // rt_sun made zeroed (d18 3.3, a bug fix): a texel neither the game's rt_sun.cs nor the harness writes (texel 2's
  // "0: not written yet", rt_light_tiles.hlsli; texels 3-8 without HARNESS_SKY) reads 0, not undefined memory
  // [OFFICIAL: sdk-api nf-d3d11-id3d11device-createtexture2d.md:70: no initial data, undefined contents].
  static constexpr std::array<float, 16 * 4> SUN_ZEROS = {};
  const D3D11_SUBRESOURCE_DATA sun_zeros = {.pSysMem = SUN_ZEROS.data(), .SysMemPitch = sizeof(SUN_ZEROS)};
  assert(motion_share == DXGI_FORMAT_R16G16_FLOAT || motion_share == DXGI_FORMAT_R32G32_FLOAT
         || motion_share == DXGI_FORMAT_R32G32B32A32_FLOAT || motion_share == DXGI_FORMAT_R16G16B16A16_FLOAT);
  assert(options.depth_format == DXGI_FORMAT_R32_FLOAT || options.depth_format == DXGI_FORMAT_R16_FLOAT);
  // The motion first: a 32-bit or four-channel share that cannot be made (short of memory, or a GPU that lists the format as
  // shareable but refuses it) falls back to R16G16_FLOAT on this device, said once, so the set is still made (R-2396).
  bool motion_made = make(motion_share, &bridge.motion, &shared.motion);
  if (!motion_made && motion_share != DXGI_FORMAT_R16G16_FLOAT) {
    if (bridge.set_again.failures == 0) {
      renodx::utils::log::w(std::format("[Total War] DLAA: the {} motion texture could not be made: the upscaler's motion is "
                                        "R16G16_FLOAT on this device.{}",
                                        format_name(motion_share), unmade));
    }
    bridge.motion = {};
    if (options.motion_format == DXGI_FORMAT_R32G32_FLOAT) {
      bridge.motion_share = DXGI_FORMAT_UNKNOWN;
    }
    if (std::exchange(options.motion_depth, false)) {
      bridge.motion_depth_refused = native_device;
    }
    options.motion_format = DXGI_FORMAT_R16G16_FLOAT;
    motion_share = DXGI_FORMAT_R16G16_FLOAT;
    motion_made = make(motion_share, &bridge.motion, &shared.motion);
  }
  const bool made = motion_made && make(options.color_format, &bridge.color, &shared.color)
                    && make(options.depth_format, &bridge.depth, &shared.depth)
                    && make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.output, &shared.output, width, height)
                    && (!guides
                        || (make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.diffuse_albedo, &shared.diffuse_albedo)
                            && make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.specular_albedo, &shared.specular_albedo)
                            && make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.normals, &shared.normals)
                            && make(DXGI_FORMAT_R8_UNORM, &bridge.roughness, &shared.roughness)))
                    && (!options.glow_guide || make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.rr_diffuse_albedo, &shared.rr_diffuse_albedo))
                    && (!ray_tracing
                        || ((options.vertex_rows == 0
                             || make(DXGI_FORMAT_R32G32B32A32_FLOAT, &bridge.rt_vertices, &shared.rt_vertices, RT_TRANSFER_WIDTH, options.vertex_rows))
                            && make(DXGI_FORMAT_R32G32B32A32_FLOAT, &bridge.rt_positions, &shared.rt_positions)
                            && make(DXGI_FORMAT_R32G32B32A32_FLOAT, &bridge.rt_sun, &shared.rt_sun, 16, 1, &sun_zeros)
                            && make(DXGI_FORMAT_R8_UNORM, &bridge.rt_visibility, &shared.rt_visibility)
                            && make(DXGI_FORMAT_R8_UNORM, &bridge.rt_ambient, &shared.rt_ambient)
                            && (!options.bounce
                                || (make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.rt_light, &shared.rt_light)
                                    && make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.rt_bounce, &shared.rt_bounce)))
                            && (!options.light_mask
                                || make(DXGI_FORMAT_R32_UINT, &bridge.rt_light_mask, &shared.rt_light_mask, input_width,
                                        input_height + LightTileRows(input_height)))
                            && make(DXGI_FORMAT_R8_UNORM, &bridge.rt_fog, &shared.rt_fog, (input_width + 3) / 4, (input_height + 3) / 4)
                            && make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.rt_fog_lights, &shared.rt_fog_lights, (input_width + 3) / 4, (input_height + 3) / 4)
                            && (!options.tint || make(DXGI_FORMAT_R8G8B8A8_UNORM, &bridge.rt_tint, &shared.rt_tint))))
                    && (!reflections
                        || (make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.rt_reflection, &shared.rt_reflection)
                            && make(options.environment ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R8_UNORM, &bridge.rt_specular, &shared.rt_specular)))
                    && (!options.environment
                        || make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.rt_environment, &shared.rt_environment, RT_ENVIRONMENT_SIZE, RT_ENVIRONMENT_SIZE,
                                nullptr, options.fog_sky ? 12 : 6))
                    && (!(reflections || hit_distance_fill)
                        || make(DXGI_FORMAT_R16_FLOAT, &bridge.rr_hit_distance, &shared.rr_hit_distance))
                    && (!options.torch_di
                        || ((!make_light_surface || make(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_light_surface, &shared.rt_light_surface))
                            && make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.rt_di_light[0], &shared.rt_di_light[0])
                            && make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.rt_di_light[1], &shared.rt_di_light[1])))
                    && (!options.sun_share || make(DXGI_FORMAT_R16G16_FLOAT, &bridge.rt_sun_share, &shared.rt_sun_share))
                    && (!options.sun_share_tint || make(DXGI_FORMAT_R8G8B8A8_UNORM, &bridge.rt_sun_share_tint, &shared.rt_sun_share_tint))
                    && make_extra()
                    && (!options.exposure_texture
                        || make(DXGI_FORMAT_R16_FLOAT, &bridge.dlss_exposure_texture, &shared.dlss_exposure_texture, 1, 1))
                    && (!options.fsr_masks || std::ranges::all_of(std::array{FSR_MASK_COMPOSITION, FSR_MASK_REACTIVE}, [&](FsrMask mask) {
                          return make(DXGI_FORMAT_R8_UNORM, &bridge.fsr_masks[mask], &shared.fsr_masks[mask]);
                        }))
                    && (!options.fg_motion || make(motion_share, &bridge.fg_motion, &shared.fg_motion))
                    && (!options.fg_haze
                        || make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.fg_haze, &shared.fg_haze, (width + 1) / 2, (height + 1) / 2))
                    && (!options.fg_hud_alpha || make(DXGI_FORMAT_R8_UNORM, &bridge.fg_hud_alpha, &shared.fg_hud_alpha, width, height))
                    && (fg_format == DXGI_FORMAT_UNKNOWN
                        || (make_frame(std::addressof(bridge.fg_frame), std::addressof(bridge.fg_frame_rtv), &shared.fg_frame)
                            && make_frame(std::addressof(bridge.fg_hudless), std::addressof(bridge.fg_hudless_rtv), &shared.fg_hudless)))
                    && SUCCEEDED(fence_answer = device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(bridge.fence.GetAddressOf())))
                    && SUCCEEDED(fence_answer = bridge.fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &fence_handle));
  if (FAILED(fence_answer)) {
    not_made("The fence", fence_answer);
  }
  // The smoke's maps for the helper's fog and, first, their places; without either the fog has no smoke over it, so a failure
  // costs no set. Two 16-bit slices a texel; smoke_map_carry writes both at once as R32_UINT, so typeless [Microsoft: Unpacking
  // and Packing DXGI_FORMAT for In-Place Image Editing].
  if (made && options.fog_smoke && shared.rt_smoke_map == 0) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = RT_SMOKE_MAP_SIZE,
        .Height = RT_SMOKE_MAP_SIZE,
        .MipLevels = 1,
        .ArraySize = RT_SMOKE_MAP_LAYERS,
        .Format = DXGI_FORMAT_R16G16_TYPELESS,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET,
        .MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED,
    };
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    if (make(DXGI_FORMAT_R32G32B32A32_FLOAT, &bridge.rt_smoke_views, &shared.rt_smoke_views, RT_SMOKE_VIEW_TEXELS, 1, &sun_zeros)) {
      HRESULT answer = S_OK;
      if (SUCCEEDED(answer = device->CreateTexture2D(&desc, nullptr, bridge.rt_smoke_map.texture.GetAddressOf())) && SUCCEEDED(answer = bridge.rt_smoke_map.texture.As(&resource))
          && SUCCEEDED(answer = resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle))) {
        shared.rt_smoke_map = transfer(handle);
      } else {
        not_made(texture_name(desc), answer);
      }
    }
    if (shared.rt_smoke_map == 0) {
      bridge.rt_smoke_map = {};
      renodx::utils::log::w("[Total War] Fog Shadows: the smoke's maps could not be made: no shade of the smoke in the fog.", unmade);
    }
  }
  // Light for smoke: all eight (a store of the sun alone: all four) or none, no set lost over them (the smoke then keeps the brightest
  // torches, and the sun's shadow of the surface behind it).
  if (made && (options.volume_cells[0] != 0 || options.volume_sun)) {
    const bool sun_alone = options.volume_cells[0] == 0;
    const auto [across, down, slices] = (sun_alone ? VolumeCells(RT_VOLUME_MEDIUM, width, height) : options.volume_cells);
    const size_t transferred_before = transferred_count;
    bool shared_all = true;
    for (size_t set = 0; set < 2; ++set) {
      shared_all = shared_all
                   && make((sun_alone ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT), &bridge.rt_volume_light[set], &shared.rt_volume_light[set],
                           across, down, nullptr, slices)
                   && make(DXGI_FORMAT_R8_UNORM, &bridge.rt_volume_age[set], &shared.rt_volume_age[set], across, down, nullptr, slices);
      if (sun_alone) continue;
      shared_all = shared_all
                   && make(DXGI_FORMAT_R16G16_FLOAT, &bridge.rt_volume_all[set], &shared.rt_volume_all[set], across, down, nullptr, slices)
                   && make(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_volume_torches[set], &shared.rt_volume_torches[set], RT_SMOKE_TABLE_WIDTH, RT_SMOKE_TABLE_HEIGHT);
    }
    if (!shared_all) {
      bridge.rt_volume_light = {};
      bridge.rt_volume_age = {};
      bridge.rt_volume_all = {};
      bridge.rt_volume_torches = {};
      shared.rt_volume_light = {};
      shared.rt_volume_age = {};
      shared.rt_volume_all = {};
      shared.rt_volume_torches = {};
      // The helper is not told of these: its handles alone would hold their memory for the session.
      internal::CloseInHelper(std::span(transferred.data() + transferred_before, transferred_count - transferred_before));
      transferred_count = transferred_before;
      renodx::utils::log::w(std::format("[Total War] Smoke Light: its {} x {} x {} cells could not be made: the smoke keeps the {}.{}", across, down, slices,
                                        (sun_alone ? "sun's shadow of what stands behind it" : "brightest torches"), unmade));
    }
  }
  // The fog march's picture: no set lost over it (the older fog pass goes on), and none of it left where it was not made whole.
  if (made && options.fog_march) {
    const size_t transferred_before = transferred_count;
    if (make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.rt_fog_march, &shared.rt_fog_march, (input_width + 1) / 2, (input_height + 1) / 2)) {
      ComPtr<ID3D11DeviceContext> context;
      device->GetImmediateContext(context.GetAddressOf());
      constexpr std::array<float, 4> NOT_MARCHED = {0.f, 0.f, 0.f, -1.f};
      context->ClearUnorderedAccessViewFloat(bridge.rt_fog_march.uav.Get(), NOT_MARCHED.data());
    } else {
      bridge.rt_fog_march = {};
      shared.rt_fog_march = 0;
      internal::CloseInHelper(std::span(transferred.data() + transferred_before, transferred_count - transferred_before));
      transferred_count = transferred_before;
      renodx::utils::log::w("[Total War] Fog Light: its picture could not be made: the fog keeps its simple light.", unmade);
    }
  }
  // Which body is which: no set lost over it (the paths then keep no light with what moves).
  if (made && options.bodies) {
    const size_t transferred_before = transferred_count;
    if (!make(DXGI_FORMAT_R32_UINT, &bridge.rt_bodies, &shared.rt_bodies_texture, dlaa_helper::BODY_ANSWERS_WIDTH, dlaa_helper::BODY_ANSWERS_HEIGHT)) {
      bridge.rt_bodies = {};
      shared.rt_bodies_texture = 0;
      internal::CloseInHelper(std::span(transferred.data() + transferred_before, transferred_count - transferred_before));
      transferred_count = transferred_before;
      renodx::utils::log::w("[Total War] Path-traced light: the list of what moves could not be made: it keeps no light there.", unmade);
    }
  }
  // A helper that ended meanwhile (a start that failed: nothing can be duplicated into it) is said as that, with its own
  // status and log, and what it was given went with it: nothing to close there. Otherwise its last set goes there too (it
  // would keep the set's textures for the session), and textures that could not be made are asked for again
  // (Bridge::set_again), unless the driver refuses one: its answer stays the same.
  const auto fail = [&](const std::string& status, bool retryable) {
    if (WaitForSingleObject(bridge.process, 0) == WAIT_OBJECT_0) {
      transferred_count = 0;
      bridge.watchdog.failed.store(true);
      internal::HelperLost();
      return false;
    }
    internal::PublishEmptySet();
    // The helper did not answer it: said there, off for good.
    if (bridge.failed) return false;
    if (!retryable) return internal::Fail(status + unmade);
    // What the motion gave up above while memory was short: asked for again with the set.
    if (options.motion_format != wanted.options.motion_format) {
      bridge.motion_share_device = nullptr;
    }
    if (options.motion_depth != wanted.options.motion_depth) {
      bridge.motion_depth_refused = nullptr;
    }
    bridge.refused_set = wanted;
    const bool first = bridge.set_again.Failed(bridge.presents);
    // The same question gets the same answer [MS: D3D11_RESOURCE_MISC_SHARED_NTHANDLE: the runtime confirms that the shared resource works on
    // the hardware (it answers E_INVALIDARG, measured on an RTX 5090); IDXGIResource1::CreateSharedHandle: DXGI_ERROR_INVALID_CALL].
    const bool refused = unmade_answer == E_INVALIDARG || unmade_answer == DXGI_ERROR_INVALID_CALL;
    if (refused) {
      bridge.set_again.at = UINT64_MAX;
      bridge.status = "DLAA: the graphics driver refuses what the helper needs. A newer driver may help. Off until a setting changes.";
      D3D11_FEATURE_DATA_D3D11_OPTIONS5 sharing = {};
      device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS5, &sharing, sizeof(sharing));
      unmade += std::format(" The driver shares textures at tier {} of 3.", static_cast<uint32_t>(sharing.SharedResourceTier));
    } else if (unmade_answer == E_OUTOFMEMORY) {
      // [NV: RTX Remix a437ee8 rtx_resources.cpp:758-833 "NOT ENOUGH VIDEO MEMORY ... Lower resolution or DLSS quality"]
      bridge.status = std::format("DLAA: not enough video memory at {} x {}{}. It comes on by itself when there is room.", input_width, input_height,
                                  (follows_mode ? ": pick a lower Upscaling Mode" : ""));
    } else {
      bridge.status = status + " It is tried again by itself.";
    }
    if (first || refused) {
      renodx::utils::log::w("[Total War] ", bridge.status, unmade);
    }
    return false;
  };
  if (!made) return fail("DLAA: the helper's textures could not be made.", true);
  if (options.specular_f0 && !make(DXGI_FORMAT_R8G8B8A8_UNORM, &bridge.specular_f0, &shared.specular_f0)) {
    renodx::utils::log::w("[Total War] DLAA: the surfaces' specular colour could not be made: the reflections keep the game's look.", unmade);
    bridge.specular_f0 = {};
    shared.specular_f0 = 0;
  }
  if (options.geo_normal && !make(DXGI_FORMAT_R32_UINT, &bridge.rt_geo_normal, &shared.rt_geo_normal)) {
    renodx::utils::log::w("[Total War] DLAA: the drawn normals' texture could not be made: the rays' normals come from the neighbouring pixels.", unmade);
    bridge.rt_geo_normal = {};
    shared.rt_geo_normal = 0;
  }
  // All or none: with the one alone the helper copies last frame's places.
  if (options.places > 1) {
    const size_t transferred_before = transferred_count;
    bridge.rt_places[0] = bridge.rt_positions;
    bridge.places_count = options.places;
    for (uint32_t index = 1; index < options.places; ++index) {
      if (make(DXGI_FORMAT_R32G32B32A32_FLOAT, &bridge.rt_places[index], &shared.rt_places[index - 1])) continue;
      bridge.rt_places = {};
      bridge.places_count = 1;
      shared.rt_places = {};
      // The helper closes only what the block names.
      internal::CloseInHelper(std::span(transferred.data(), transferred_count).subspan(transferred_before));
      transferred_count = transferred_before;
      renodx::utils::log::w("[Total War] DLAA: the places' second textures could not be made: the helper copies last frame's.", unmade);
      break;
    }
  }
  // Late light's, after all a set needs: without them the water keeps the game's light.
  const auto make_drawn = [&](DXGI_FORMAT format, Bridge::DrawnTexture* texture, uint64_t* shared_handle) {
    // The game's own draws write them beside its depth buffer, which has the display's size. Two 32-bit numbers a pixel go as
    // R32G32B32A32_UINT, xy written: D3D11 shares no R32G32 format (its CreateTexture2D answers E_INVALIDARG), as for the motion above.
    HRESULT answer = S_OK;
    return make(format, texture, shared_handle, width, height, nullptr, 1, D3D11_BIND_RENDER_TARGET)
           && (texture->rtv || SUCCEEDED(answer = device->CreateRenderTargetView(texture->texture.Get(), nullptr, texture->rtv.GetAddressOf()))
               || not_made(format_name(format) + " as a render target", answer));
  };
  // The helper closes only what the block names.
  const auto let_handles_go = [&](std::initializer_list<uint64_t*> handles) {
    for (uint64_t* const handle : handles) {
      if (*handle == 0) continue;
      internal::CloseInHelper(std::span(handle, 1));
      transferred_count = std::remove(transferred.begin(), transferred.begin() + transferred_count, *handle) - transferred.begin();
      *handle = 0;
    }
  };
  if (options.late_light) {
    if (!make_drawn(DXGI_FORMAT_R32_FLOAT, &bridge.rt_late_depth, &shared.rt_late_depth)
        || !make_drawn(DXGI_FORMAT_R16G16B16A16_SNORM, &bridge.rt_late_surface, &shared.rt_late_surface)
        || !make(DXGI_FORMAT_R8_UNORM, &bridge.rt_late_visibility, &shared.rt_late_visibility)
        || !make(DXGI_FORMAT_R8G8B8A8_UNORM, &bridge.rt_late_tint, &shared.rt_late_tint)) {
      bridge.rt_late_depth = {};
      bridge.rt_late_surface = {};
      bridge.rt_late_visibility = {};
      bridge.rt_late_tint = {};
      let_handles_go({&shared.rt_late_depth, &shared.rt_late_surface, &shared.rt_late_visibility, &shared.rt_late_tint});
      renodx::utils::log::w("[Total War] DLAA: late light's textures could not be made: the water keeps the game's sun light.", unmade);
    }
  }
  if (options.late_bounce || options.late_reflection || options.late_torches) {
    const bool surfaces = bridge.rt_late_tint.texture && make_drawn(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_late_material, &shared.rt_late_material)
                          && make_drawn(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_late_drawn, &shared.rt_late_drawn);
    const auto light_on_them = [&](bool asked, Texture* texture, uint64_t* shared_handle, const char* kept) {
      if (!asked) return false;
      if (surfaces && make(DXGI_FORMAT_R16G16B16A16_FLOAT, texture, shared_handle)) return true;
      *texture = {};
      let_handles_go({shared_handle});
      renodx::utils::log::w("[Total War] DLAA: a light on what the game draws solid late could not be made: it keeps the game's ", kept, ".", unmade);
      return false;
    };
    const bool bounce = light_on_them(options.late_bounce, &bridge.rt_late_bounce, &shared.rt_late_bounce, "ambient light");
    const bool reflection = light_on_them(options.late_reflection, &bridge.rt_late_reflection, &shared.rt_late_reflection, "reflections");
    const bool torches = light_on_them(options.late_torches, &bridge.rt_late_torches, &shared.rt_late_torches, "look near torches");
    if (!bounce && !reflection && !torches) {
      bridge.rt_late_material = {};
      bridge.rt_late_drawn = {};
      let_handles_go({&shared.rt_late_material, &shared.rt_late_drawn});
    }
  }
  if (options.see_through
      && (!bridge.rt_late_tint.texture || !make(DXGI_FORMAT_R16G16B16A16_FLOAT, &bridge.rt_see_through, &shared.rt_see_through)
          || !make(DXGI_FORMAT_R8G8_UNORM, &bridge.rt_see_through_alpha, &shared.rt_see_through_alpha)
          || !make(DXGI_FORMAT_R32_FLOAT, &bridge.rt_see_through_depth, &shared.rt_see_through_depth))) {
    bridge.rt_see_through = {};
    bridge.rt_see_through_alpha = {};
    bridge.rt_see_through_depth = {};
    let_handles_go({&shared.rt_see_through, &shared.rt_see_through_alpha, &shared.rt_see_through_depth});
    renodx::utils::log::w("[Total War] DLAA: the see-through layers' textures could not be made: blended leaves and grass keep the game's light.", unmade);
  }
  if (options.water_lobe) {
    const size_t transferred_before = transferred_count;
    if (!make_drawn(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_water_lobe, &shared.rt_water_lobe)) {
      bridge.rt_water_lobe = {};
      internal::CloseInHelper(std::span(transferred.data(), transferred_count).subspan(transferred_before));
      transferred_count = transferred_before;
      shared.rt_water_lobe = 0;
      renodx::utils::log::w("[Total War] DLAA: the rivers' waves could not be made: far rivers keep today's look.", unmade);
    }
  }
  bridge.rt_light_tile_row = (ray_tracing ? input_height : 0u);
  shared.rt_light_tile_row = bridge.rt_light_tile_row;
  shared.fence = transfer(fence_handle);
  if (shared.fence == 0) return fail("DLAA: could not transfer the shared fence.", false);
  // A second handle of the fence stays here for the recovery: without one nothing would free this set if the helper
  // stopped, so none is a failure, as a watcher that could not start.
  HANDLE recovery = nullptr;
  if (const HRESULT answer = bridge.fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &recovery); FAILED(answer)) {
    not_made("The fence", answer);
    return fail("DLAA: no recovery handle for the shared fence.", false);
  }
  {
    const std::unique_lock lock(bridge.watchdog.mutex);
    bridge.watchdog.recovery = recovery;
  }
  bridge.value = 0;
  bridge.shared->fg_format = static_cast<uint32_t>(fg_format);
  bridge.shared->fg_preset = fg_preset;
  bridge.shared->fg_failed = 0;
  bridge.shared->rt_flags = (bridge.details ? RT_DETAILS : 0u);
  bridge.shared->upscaler = upscaler;
  bridge.shared->fg_backend = fg_backend;
  bridge.shared->set_exchange = 0;
  internal::Publish(shared, std::span(transferred.data(), transferred_count));
  published = true;
  bridge.set_again = {};
  // The reason goes with the failure: some games show Bridge::status itself, which else keeps it until the helper's first answer, a minute or
  // more on a new driver.
  if (std::exchange(bridge.refused_set, {}) != SetAsked{}) {
    bridge.status = (bridge.shared->status[0] != '\0' ? bridge.shared->status : "DLAA: starting the helper");
  }
  ++bridge.sets;
  if (keeps) {
    // The first present with new inputs [NV: RTXPT v1.9.0 Sample.cpp:2755 -> :3691]. Not the upscaler's: a new mode is a new feature, and
    // inside a mode the input's size may change from frame to frame, a reset is for a new scene alone [NV: DLSS Programming Guide
    // 310.9.16 3.2.2 and 3.13].
    bridge.reset_next[PRESENT_FRAME] = true;
  }
  bridge.width = width;
  bridge.height = height;
  bridge.input_width = input_width;
  bridge.input_height = input_height;
  bridge.input_refusal_logged = false;
  bridge.residency_unread = true;
  bridge.guides = guides;
  bridge.ray_tracing = ray_tracing;
  bridge.fg_format = fg_format;
  bridge.reflections = reflections;
  bridge.hit_distance_fill = hit_distance_fill;
  bridge.upscaler = upscaler;
  bridge.rr_extra = rr_extra;
  bridge.options = options;
  bridge.fg_backend = fg_backend;
  renodx::utils::log::i(std::format("[Total War] DLAA: a new shared set for {} x {}, its inputs {} x {}: {} MiB made, {}; ms: release {:.1f}, the "
                                    "game's card {:.1f}, the helper {:.1f}, making {:.1f}.",
                                    width, height, input_width, input_height, made_bytes >> 20, (keeps ? "the rest kept" : "none kept"), released_ms,
                                    game_ms, helper_ms, milliseconds()));
  // The upscaler's inputs as it gets them (the motion's share named when the helper copies it), once a change (R-2396: a
  // run's log says its arm; the batch reads "motion format X, depth format Y").
  D3D11_TEXTURE2D_DESC motion_desc = {};
  D3D11_TEXTURE2D_DESC depth_desc = {};
  bridge.motion.texture->GetDesc(&motion_desc);
  bridge.depth.texture->GetDesc(&depth_desc);
  if (const std::array<uint32_t, 6> inputs = {upscaler, static_cast<uint32_t>(options.motion_format), static_cast<uint32_t>(motion_desc.Format),
                                              static_cast<uint32_t>(depth_desc.Format), input_width, input_height};
      std::exchange(bridge.logged_inputs, inputs) != inputs) {
    // FG_BACKEND_NAMES: the same names in UPSCALER_*'s order.
    renodx::utils::log::i(std::format(
        "[Total War] {} inputs: motion format {}{}, depth format {}, {} x {}.", FG_BACKEND_NAMES[std::min<uint32_t>(upscaler, 2u)],
        format_name(options.motion_format),
        (motion_desc.Format == options.motion_format ? std::string() : std::format(" (shared as {})", format_name(motion_desc.Format))),
        format_name(depth_desc.Format), input_width, input_height));
  }
  return true;
}

// The helper started and told what the settings will ask for (`features`: WARM_*), before there is a set: it makes them while
// the menus and the loading screen are drawn, so the first battle picture finds them [NV: RTX Remix a437ee8
// rtx_ngx_wrapper.cpp:347 starts NGX on a thread of its own from the device's creation, "so the game can present its loading
// screen while it completes"; rtx_initializer.h:58 its pipelines in "the initial loading screen of a game"]. Each present;
// written when it changes. [OURS] Nothing to make: no helper started for it (Remix starts NGX always): memory for players who
// never use it. `fg_preset`: Shared::fg_preset, which DLSS-G reads at its start.
inline void WarmAhead(ID3D11Device* device, uint32_t features, uint32_t upscaler, UINT width, UINT height, uint32_t fg_preset = 0) {
  if (width == 0 || height == 0
      || (features == 0 && (bridge.shared == nullptr || (bridge.shared->warm_features == 0 && bridge.warming_since == 0)))
      || internal::HelperLost() || !internal::Start(device)) {
    return;
  }
  auto& shared = *bridge.shared;
  // A slow start or warm-up is waited for without a limit, the game going on without the helper meanwhile; never ended, never
  // started a second time [NV: RTX Remix's own helper program, bridge-remix 7dbbd37 global_options.h:400 disableTimeouts true,
  // d3d9_lss.cpp:166 InitServer]. The log says it, also when nothing is left to make meanwhile (another anti-aliasing picked):
  // the helper's processor time growing, the driver compiles; none, it hangs.
  if (const uint32_t ready = std::atomic_ref(shared.ready).load(std::memory_order_acquire); ready != 0 && ready != READY_WARMING) {
    bridge.warming_since = 0;
    if (std::exchange(bridge.warming_said_ms, 0) != 0 && !SaysWhyOff()) {
      bridge.status = shared.status;
    }
  } else {
    ULONGLONG now = 0;
    QueryUnbiasedInterruptTime(&now);
    if (bridge.warming_since == 0) {
      bridge.warming_since = now;
    }
    const uint64_t warming_ms = (now - bridge.warming_since) / 10000;
    if (warming_ms >= (bridge.warming_said_ms == 0 ? SLOW_START_MS : bridge.warming_said_ms + SLOW_START_AGAIN_MS)) {
      bridge.warming_said_ms = warming_ms;
      FILETIME created = {};
      FILETIME exited = {};
      FILETIME kernel = {};
      FILETIME user = {};
      GetProcessTimes(bridge.process, &created, &exited, &kernel, &user);
      const auto seconds = [](FILETIME time) { return ((uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime) / 10'000'000; };
      renodx::utils::log::i(std::format("[Total War] DLAA: the helper still starts after {} s ({} s of processor time).", warming_ms / 1000,
                                        seconds(kernel) + seconds(user)));
      if (!SaysWhyOff()) {
        bridge.status = std::format("DLAA: still starting ({} min). It switches on by itself when it is ready.", warming_ms / 60000);
      }
    }
  }
  // The helper reads the block inside the request that opens: told at a later present.
  if (bridge.opening.active) return;
  if (shared.warm_features == features && shared.warm_output_width == width && shared.warm_output_height == height) return;
  // Ray tracing's device is made for its Log Details and the upscaler's GPUs (Prepare writes both with a set).
  if (bridge.width == 0) {
    shared.rt_flags = (bridge.details ? RT_DETAILS : 0u);
    shared.upscaler = upscaler;
  }
  shared.fg_preset = fg_preset;
  shared.warm_features = features;
  shared.warm_output_width = width;
  shared.warm_output_height = height;
  std::atomic_ref(shared.warm_serial).fetch_add(1, std::memory_order_release);
}

namespace internal {

// One request (its fields written by `fill` after the fence's signal) and the game's GPU then waiting for the helper's
// value; false: none (it is not ready, did not run, or did not answer: off). A steady one returns at once (it ran last
// time); the others wait for the helper's answer (at once, but for a new NVIDIA feature: the first, or after a size,
// preset or Ray Reconstruction change).
template <typename Fill>
bool Request(ID3D11DeviceContext* context, RequestKind kind, Fill&& fill) {
  if (HelperLost() || bridge.failed || bridge.width == 0) return false;
  auto& shared = *bridge.shared;
  if (const uint32_t ready = std::atomic_ref(shared.ready).load(std::memory_order_acquire);
      ready == 0 || (ready == READY_WARMING && first_answer_ms == 0)) {
    return false;
  }
  if (!PollOpening()) return false;
  ComPtr<ID3D11DeviceContext4> context4;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context4.GetAddressOf())))) {
    return Fail("DLAA: the game's context has no D3D11.4.");
  }
  // What an answer says of its kind's next request. The sizes' answer is read here, so their request always waits for it.
  const auto note_answer = [&](RequestKind answered_kind) {
    const bool ran = shared.evaluated != 0;
    bridge.steady[answered_kind] = ran && shared.done_value == shared.value + 1 && answered_kind != ASK_RENDER_SIZES;
    if (!ran && answered_kind == EVALUATE) bridge.reset_next[EVALUATE] = true;
  };
  if (bridge.pending) {
    const RequestKind last = bridge.pending_kind;
    // A steady request may still open a device in the helper (a lost or failed scene made again, a stalled one resumed):
    // an opening's time, as Prepare's. Normally the answer is already there.
    if (Answer(20000, false) != Answered::ANSWERED) return false;
    note_answer(last);
  }
  if (bridge.deferred != 0 && !Queued(context4->Wait(bridge.fence.Get(), std::exchange(bridge.deferred, 0)))) return false;
  const bool traces = kind >= TRACE_SCENE && kind <= TRACE_LATE;
  uint32_t motion_flags = 0;
  // The reflections and the late surfaces read the motion for NRD or AMD's denoiser alone (rt_d3d12.hpp NrdMotion), and neither runs beside
  // Ray Reconstruction: not written for them then [NV: NVIDIA-RTX/godot 49a825d render_forward_clustered.cpp:2110, 2509, the motion made for a
  // reader alone]. A recording keeps it: its takes are played with either denoiser.
  if (traces && (!bridge.reconstructing || RecorderAsked() || (kind != TRACE_REFLECTIONS && kind != TRACE_LATE))) {
    if (const BeforeTrace write = before_trace.load(); write != nullptr) {
      motion_flags = write(context);
    }
  }
  // The game's values odd, the helper's even (the recovery signals only a landed odd one's next), also after a fence-less
  // answer that gave back the game's own value.
  bridge.value = (bridge.value + 1) | 1u;
  if (!Queued(context4->Signal(bridge.fence.Get(), bridge.value))) return false;
  context->Flush();
  shared.value = bridge.value;
  shared.metres_per_unit = bridge.metres_per_unit;
  shared.render_sizes_request = 0;
  if (bridge.reconstruction_dropped) {
    shared.ray_reconstruction = 0;
  }
  shared.rt_places_now = bridge.places_turn.now;
  {
    const std::unique_lock lock(bridge.dlss_refusal.mutex);
    if (std::exchange(bridge.dlss_refusal.ask_again, false)) {
      shared.dlss_refused = 0;
    }
  }
  fill(&shared);
  // Another upscaler, preset or size than the last evaluation's: the helper makes its feature inside this request, where they were
  // let go its device and runtime too. Waited for, with an opening's time: a steady request would hold the next one instead, 20 s at
  // most, and then DLSS is off. After the last request's answer above, which says steady again. Both presets: a refused Ray
  // Reconstruction is still asked for while DLSS runs.
  if (kind == EVALUATE) {
    const std::array<uint32_t, 8> asks_for = {shared.ray_reconstruction, shared.ray_reconstruction_preset, shared.preset,
                                              shared.width, shared.height, shared.output_width, shared.output_height,
                                              (shared.dlss_exposure_written != 0 || shared.dlss_exposure > 0.f) ? 1u : 0u};
    if (std::exchange(bridge.evaluated_for, asks_for) != asks_for) {
      bridge.steady[EVALUATE] = false;
    }
  }
  if (traces) {
    if (const auto fill_pages = fill_trace.load(); fill_pages != nullptr) {
      fill_pages();
    }
    // Of this request, whichever trace it is: the scene flags stay from the last scene request, which may be a frame's ago.
    shared.rt_scene_flags = (shared.rt_scene_flags & ~(RT_SCENE_TRACE_MOTION | RT_SCENE_MOTION_DEPTH)) | motion_flags;
  }
  ResetEvent(bridge.done);
  // A kind not asked for in STEADY_GAP_MS may find its device let go in the helper (after 10 s without its requests:
  // main.cpp's IDLE_RELEASE) and made again inside this request: waited for then, with an opening's time.
  constexpr uint64_t STEADY_GAP_MS = 8000;
  const uint64_t now_ms = GetTickCount64();
  const bool recent = now_ms - std::exchange(bridge.requested_ms[kind], now_ms) < STEADY_GAP_MS;
  const bool steady = bridge.steady[kind] && kind != PRESENT_FRAME && recent;
  // The game's only (a harness's first_answer_ms waits instead, as RENODX_TW_OPEN_LATCH): presents by the same rule.
  const bool may_open = !(bridge.steady[kind] && recent) && !bridge.open_latch && first_answer_ms == 0;
  // A traced frame: each request among the game's commands (requests with none between them would need one Flush only).
  if (frame_trace::Tracing()) {
    constexpr std::array<std::string_view, REQUEST_KINDS> KIND_NAMES = {"evaluate", "trace scene", "trace bounce",
                                                                         "trace reflections", "trace DI", "trace late", "present frame",
                                                                         "render sizes"};
    frame_trace::Mark(std::format("bridge request: {} (value {}, {}), its Signal flushed", KIND_NAMES[kind], bridge.value,
                                  (steady ? "steady: answer read at the next request" : "answer waited for")));
  }
  SetEvent(bridge.request);
  bridge.published_read = true;
  // `ready` again, behind the event: the helper says READY_WARMING first and looks for a request then (main.cpp hold_requests), so
  // either it finds this one and answers it first, or its warm-ahead is seen here, however long the lines above took. The game's GPU
  // is told to wait for nothing then: an opening, unless the answer comes at once.
  const bool held = first_answer_ms == 0 && !bridge.open_latch && std::atomic_ref(shared.ready).load() == READY_WARMING;
  // The end of what this request reads (rt_pieces.hpp): every ray kind's hits read the corners. Steady: said before the helper has read the list.
  if (steady && !held && traces) bridge.pieces.NoteReads(bridge.fence, bridge.value + 1);
  if (steady && !held) {
    bridge.watchdog.waited.store(bridge.value + 1);
    if (HelperLost()) return false;
    bridge.pending = true;
    bridge.pending_kind = kind;
    return Queued(context4->Wait(bridge.fence.Get(), bridge.value + 1));
  }
  // Waited for: the first after new shared objects may start NVIDIA's features (Streamline and DLSS-G: seconds when cold).
  const int64_t answer_ticks_before = bridge.answer_ticks;
  // An opening's time starts with its request: its first OPEN_FIRST_MS block counts (the log's and harnesses' open time,
  // the budget).
  ULONGLONG asked = 0;
  QueryUnbiasedInterruptTime(&asked);
  // Held: [OURS OP-669: 100 ms, as the helper looks for a request before its warm-ahead.]
  const Answered answered = Answer(held ? 100 : (may_open ? OPEN_FIRST_MS : 20000), held || may_open);
  if (kind == PRESENT_FRAME) bridge.present_answer_ticks += bridge.answer_ticks - answer_ticks_before;
  if (answered == Answered::BUSY) {
    bridge.opening = {.active = true, .kind = kind, .since = asked};
    renodx::utils::log::w("[Total War] DLAA: the helper is still opening (first start after an update?): frames go on without it until it answers.");
    return false;
  }
  if (answered != Answered::ANSWERED) return false;
  note_answer(kind);
  bridge.watchdog.waited.store(bridge.value);
  if (traces) bridge.pieces.NoteReads(bridge.fence, bridge.value);  // with or without a result
  // Nothing of the helper's to read after a present or without a result: its value is waited for later (`deferred`).
  if (shared.evaluated == 0 || kind == PRESENT_FRAME) {
    bridge.deferred = bridge.value;
    return shared.evaluated != 0;
  }
  if (HelperLost()) return false;
  return Queued(context4->Wait(bridge.fence.Get(), bridge.value));
}

// The helper's words that rays do not run: NO_RAY_TRACING latched (RaysRefused), said once: the word goes with the rays' requests, which end
// here; RAYS_OFF as it stands, for a fresh helper starts without it.
inline void ReadRaysWord() {
  if (bridge.shared == nullptr) return;
  const std::string_view word = bridge.shared->rt_status;
  if (word.starts_with(NO_RAY_TRACING) && !bridge.rays_refused.exchange(true)) {
    renodx::utils::log::w("[Total War] ", NO_RAY_TRACING, ": the effects without rays run in their place until the game restarts.");
  }
  bridge.rays_off.store(word.starts_with(RAYS_OFF), std::memory_order_relaxed);
  // Not at its end alone: on AMD's cards a reason of their denoiser may follow (main.cpp scene_status).
  bridge.rays_off_for_memory.store(word.find(RAYS_OFF_MEMORY) != std::string_view::npos, std::memory_order_relaxed);
}

// The graphics card's memory for the page. `traced`: with a trace request, whose answer brings the helper's word; it stands for a second, so that it
// ends with the rays. This process's own budget: Windows is asked once a second while the page is open.
inline void ReadMemory(bool traced) {
  const uint64_t now = GetTickCount64();
  if (traced && bridge.shared != nullptr && !bridge.failed) {
    const uint32_t answer = std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_relaxed);
    bridge.low_memory.store((answer & RT_DI_OK_LOW_MEMORY) != 0u, std::memory_order_relaxed);
    if ((answer & RT_DI_OK_MEMORY_SHORT) != 0u) {
      bridge.short_memory.Found(now, 1000);
    }
  }
  if (now < bridge.memory_read_ms || now >= bridge.memory_asked_ms.load(std::memory_order_relaxed) + 2000) return;
  bridge.memory_read_ms = now + 1000;
  DXGI_QUERY_VIDEO_MEMORY_INFO video = {};
  if (const ComPtr<IDXGIAdapter3> adapter = MemoryAdapter(bridge.device.Get());
      adapter && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video)) && VideoMemoryFull(video.CurrentUsage, video.Budget, std::nullopt)) {
    bridge.short_memory.Found(now);
  }
}

// The materials and rows of places that the helper's block does not hold yet: a material stays as it is under its number.
inline void WriteMaterials(const MaterialRequest& materials) {
  auto& data = *bridge.material_data;
  if (std::exchange(bridge.material_generation, materials.material_generation) != materials.material_generation) {
    bridge.material_count = 0;
  }
  const auto count = static_cast<uint32_t>(std::min<size_t>(materials.materials.size(), RT_MATERIALS));
  const uint32_t known = std::min(bridge.material_count, count);
  std::copy_n(materials.materials.begin() + known, count - known, data.materials + known);
  bridge.material_count = count;
  std::memcpy(data.places, materials.places.data(), std::min<size_t>(materials.places.size(), RT_CONSTANT_ROWS) * RT_CONSTANT_ROW_BYTES);
}

}  // namespace internal

// Before the game's GPU writes the shared textures (the DLAA inputs, the frame generation frames) on `context`: the
// helper's reads of the last ones done.
inline void BeforeSharedWrites(ID3D11DeviceContext* context) {
  if (bridge.deferred == 0) return;
  // A helper that stopped may never signal it, and the recovery may have run: no wait after it.
  if (bridge.failed || bridge.watchdog.failed.load()) {
    bridge.deferred = 0;
    return;
  }
  ComPtr<ID3D11DeviceContext4> context4;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context4.GetAddressOf())))) return;
  // Failed: off, so no later signal of the game's comes before the helper's.
  internal::Queued(context4->Wait(bridge.fence.Get(), std::exchange(bridge.deferred, 0)));
}

// The texture for the places of `frame`'s pixels, before they are written, in `bridge.rt_positions` from here on: the ground's before
// its trace; the `water`'s before its reflections (`kept`: Softer Water Reflections).
inline void TakePlaces(uint32_t frame, bool water = false, bool kept = false) {
  if (bridge.places_count == 1) return;
  auto& turn = bridge.places_turn;
  bridge.rt_positions = bridge.rt_places[water ? turn.TakeWater(bridge.places_count, frame, kept) : turn.TakeGround(bridge.places_count, frame)];
}

constexpr uint32_t GROUND_RESEND_FRAMES = 8;

// Before the game's GPU writes a piece, the rows' or the smoke's buffer on `context`: the last request that reads them is done. A wait a request, not a
// frame: a refused scene's frame streams into the same places again. Not BeforeSharedWrites', which waits for frame generation's presents too.
inline void BeforePieceWrites(ID3D11DeviceContext* context) {
  const auto end = bridge.pieces.TakeWait();
  if (!end || !end->fence) return;
  // A helper that stopped may never signal it, and the recovery may have run: no wait after it.
  if (bridge.failed || bridge.watchdog.failed.load()) return;
  assert(end->fence != bridge.fence || end->value <= bridge.watchdog.waited.load());  // the rescue frees the game's GPU up to there alone
  ComPtr<ID3D11DeviceContext4> context4;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context4.GetAddressOf())))) return;
  if (frame_trace::Tracing()) frame_trace::Mark(std::format("pieces: the first write waits for value {}", end->value));
  internal::Queued(context4->Wait(end->fence.Get(), end->value));
}

// This frame's ray tracing (its inputs written on `context` before this: the vertex texture's captures, the positions,
// the sun) in the helper into `bridge.rt_visibility` / `rt_ambient`, which the game's GPU then waits for; false: nothing
// traced this frame.
inline bool TraceScene(ID3D11DeviceContext* context, const TraceRequest& request) {
  if (!bridge.ray_tracing) return false;
  const bool traced = internal::Request(context, TRACE_SCENE, [&](Shared* shared) {
    shared->fg_request = 0;
    shared->rt_request = 1;
    shared->rt_places_last = ((bridge.places_turn.ground.frame == request.frame) ? bridge.places_turn.trace_last : RT_PLACES_NONE);
    shared->rt_flags = request.flags;
    shared->rt_kept_frames = request.kept_frames;
    shared->rt_room_cut = request.room_cut;
    shared->rt_ambient_range = request.ambient_range;
    shared->rt_ambient_rays = request.ambient_rays;
    shared->rt_sun_softness = request.sun_softness;
    shared->rt_light_size = request.light_size;
    shared->rt_shadow_rays = request.shadow_rays;
    shared->rt_sway_range = request.sway_range;
    shared->rt_grass_shadow_range = request.grass_shadow_range;
    shared->rt_grass_range = request.grass_range;
    shared->rt_grass_fade = request.grass_fade;
    shared->rt_units_range = request.units_range;
    shared->rt_scene_flags = request.scene_flags | RT_SCENE_JITTER;
    if (request.lobe_guide) {
      shared->rt_reflection_flags |= RT_REFLECTION_LOBE_GUIDE;  // the reflections' request says it alone, and may never come
    }
    shared->rt_di_flags = request.di_flags;
    shared->rt_smooth_edges = request.smooth_edges;
    shared->rt_frame = request.frame;
    shared->rt_volume_quality = request.volume_quality;
    shared->rt_volume_fill = std::bit_cast<uint32_t>(request.smoke_torch_light);
    shared->rt_smoke_brightness = request.smoke_brightness;
    shared->rt_width = request.width;
    shared->rt_height = request.height;
    shared->rt_capture_count = static_cast<uint32_t>(std::min<size_t>(request.captures.size(), RT_CAPTURES));
    std::copy_n(request.captures.begin(), shared->rt_capture_count, shared->rt_captures);
    std::fill_n(shared->rt_capture_slices, shared->rt_capture_count, 0u);
    std::copy_n(request.slices.begin(), std::min<size_t>(request.slices.size(), shared->rt_capture_count), shared->rt_capture_slices);
    std::fill_n(shared->rt_capture_cutoffs, shared->rt_capture_count, 0.f);
    std::copy_n(request.cutoffs.begin(), std::min<size_t>(request.cutoffs.size(), shared->rt_capture_count), shared->rt_capture_cutoffs);
    std::fill_n(shared->rt_capture_rows, shared->rt_capture_count, RT_NO_ROWS);
    std::copy_n(request.capture_rows.begin(), std::min<size_t>(request.capture_rows.size(), shared->rt_capture_count), shared->rt_capture_rows);
    bridge.pieces.Tell(shared);
    shared->rt_drawn_count = static_cast<uint32_t>(std::min<size_t>(request.drawn.size(), RT_DRAWN));
    std::copy_n(request.drawn.begin(), shared->rt_drawn_count, shared->rt_drawn);
    shared->rt_light_count = static_cast<uint32_t>(std::min<size_t>(request.lights.size(), RT_ALL_LIGHTS));
    for (uint32_t light = 0; light < shared->rt_light_count; ++light) {
      const bool first = light < RT_MAX_LIGHTS;
      float* position = (first ? shared->rt_lights[light] : shared->rt_lights_more[light - RT_MAX_LIGHTS]);
      float* colour = (first ? shared->rt_light_colours[light] : shared->rt_light_colours_more[light - RT_MAX_LIGHTS]);
      std::copy_n(request.lights[light].begin(), 4, position);
      if (light < request.light_colours.size()) std::copy_n(request.light_colours[light].begin(), 4, colour);
      shared->rt_light_kinds[light] = (light < request.light_kinds.size() ? request.light_kinds[light] : RT_LIGHT_SMOOTH);
    }
    const auto count = static_cast<uint32_t>(std::min<size_t>(request.all_lights.size(), RT_LISTED_LIGHTS));
    if (bridge.light_data != nullptr) {
      std::copy_n(request.all_lights.begin(), count, bridge.light_data);
    }
    shared->rt_light_total = (bridge.light_data != nullptr) ? count : 0u;
    shared->rt_light_flags = (bridge.light_data == nullptr) ? 0u : (request.lights_for_smoke ? RT_LIST_SMOKE : RT_LIST_WHOLE);
    shared->rt_air_light_count = static_cast<uint32_t>(std::min<size_t>(request.air_lights.size(), RT_MAX_LIGHTS));
    std::copy_n(request.air_lights.begin(), shared->rt_air_light_count, shared->rt_air_lights);
    shared->rt_middle_grey = request.middle_grey;
    std::copy_n(request.view_projection.begin(), 16, shared->rt_view_projection);
    shared->jitter_x = request.jitter[0];
    shared->jitter_y = request.jitter[1];
    std::ranges::copy(request.eye, shared->rt_eye);
    std::ranges::copy(request.drawn_jitter, shared->rt_jitter);
    shared->rt_placement_count = static_cast<uint32_t>(std::min<size_t>(request.placements.size(), RT_PLACEMENTS));
    std::copy_n(request.placements.begin(), shared->rt_placement_count, shared->rt_placements);
    // Which body is which, for this request alone: `before_trace` wrote the answers in front of its signal, or there are none.
    const BodyAnswers bodies = std::exchange(bridge.bodies, {});
    shared->rt_bodies_frame = bodies.frame;
    shared->rt_soldier_records_now = bodies.soldiers_now;
    shared->rt_soldier_records_last = bodies.soldiers_last;
    shared->rt_rigid_records_now = bodies.rigid_now;
    shared->rt_rigid_records_last = bodies.rigid_last;
    if (bodies.frame != 0) {
      const auto copy_records = [&](std::span<const uint32_t> records, std::span<uint32_t> to) {
        const size_t count = (request.bodies_frame == bodies.frame ? std::min(records.size(), to.size()) : 0);
        std::ranges::copy(records.first(count), to.begin());
        std::ranges::fill(to.subspan(count), RT_NO_BODY);
      };
      copy_records(request.placement_bodies, shared->rt_placement_bodies);
      copy_records(request.capture_bodies, shared->rt_capture_bodies);
      copy_records(request.compact_bodies, shared->rt_compact_bodies);
    }
    shared->rt_compact_count = static_cast<uint32_t>(std::min<size_t>(request.compact.size(), RT_COMPACT_DRAWS));
    std::copy_n(request.compact.begin(), shared->rt_compact_count, shared->rt_compact);
    std::fill_n(shared->rt_compact_cutoffs, shared->rt_compact_count, 0.f);
    std::copy_n(request.compact_cutoffs.begin(), std::min<size_t>(request.compact_cutoffs.size(), shared->rt_compact_count), shared->rt_compact_cutoffs);
    std::fill_n(shared->rt_compact_rows, shared->rt_compact_count, RT_NO_ROWS);
    std::copy_n(request.compact_rows.begin(), std::min<size_t>(request.compact_rows.size(), shared->rt_compact_count), shared->rt_compact_rows);
    // The helper copies the tables before it answers (dlaa_helper/main.cpp), so they are free to write again here. A material stays as
    // it is under its number: only the new ones go in.
    const MaterialRequest& materials = request.materials;
    const bool has_materials = bridge.material_data != nullptr && !(materials.surfaces.empty() && materials.moving_surfaces.empty());
    if (has_materials) {
      auto& data = *bridge.material_data;
      internal::WriteMaterials(materials);
      std::copy_n(materials.surfaces.begin(), std::min<size_t>(materials.surfaces.size(), RT_SURFACES), data.surfaces);
      std::copy_n(materials.moving_surfaces.begin(), std::min<size_t>(materials.moving_surfaces.size(), RT_MOVING_SURFACES), data.surfaces + RT_SURFACES);
    }
    shared->rt_vertex_values = materials.vertex_values;
    shared->rt_instance_values = materials.instance_values;
    shared->rt_material_constants = materials.constants;
    shared->rt_values_generation = materials.values_generation;
    shared->rt_material_generation = materials.material_generation;
    shared->rt_material_count = has_materials ? bridge.material_count : 0u;
    shared->rt_place_row_count = has_materials ? static_cast<uint32_t>(std::min<size_t>(materials.places.size(), RT_CONSTANT_ROWS)) : 0u;
    shared->rt_surface_count = has_materials ? static_cast<uint32_t>(std::min<size_t>(materials.surfaces.size(), RT_SURFACES)) : 0u;
    shared->rt_moving_surface_count = has_materials ? static_cast<uint32_t>(std::min<size_t>(materials.moving_surfaces.size(), RT_MOVING_SURFACES)) : 0u;
    shared->rt_moving_values = materials.moving_values;
    if (materials.vertex_values != 0) {
      bridge.values_frame = request.frame;
    }
    shared->rt_added_count = has_materials ? static_cast<uint32_t>(std::min<size_t>(materials.added_corners.size(), RT_CAPTURES)) : 0u;
    std::copy_n(materials.added_corners.begin(), shared->rt_added_count, shared->rt_added_corners);
    std::fill_n(shared->rt_capture_surfaces, shared->rt_capture_count, 0u);
    std::fill_n(shared->rt_capture_values, shared->rt_capture_count, RT_NO_CORNERS);
    if (has_materials) {
      std::copy_n(materials.capture_surfaces.begin(), std::min<size_t>(materials.capture_surfaces.size(), shared->rt_capture_count), shared->rt_capture_surfaces);
      std::copy_n(materials.capture_values.begin(), std::min<size_t>(materials.capture_values.size(), shared->rt_capture_count), shared->rt_capture_values);
    }
    // The ground's sums as handles made for the helper. A request it never took left its handles: they are closed first. The same ones again
    // only after GROUND_RESEND_FRAMES: the helper opens them on its own thread, and says so with a later answer.
    const GroundRequest& ground = materials.ground;
    if (shared->rt_ground_sums[0] != 0) {
      internal::CloseInHelper(shared->rt_ground_sums);
    }
    std::ranges::fill(shared->rt_ground_sums, 0ull);
    if (ground.send_sums && ground.size != 0
        && (ground.generation != bridge.ground_generation || request.frame - bridge.ground_frame >= GROUND_RESEND_FRAMES)) {
      std::array<uint64_t, RT_GROUND_SUMS> sent = {};
      for (size_t sum = 0; sum < sent.size(); ++sum) {
        ComPtr<IDXGIResource1> resource;
        HANDLE handle = nullptr;
        if (SUCCEEDED(ground.sums[sum]->QueryInterface(IID_PPV_ARGS(resource.GetAddressOf())))
            && SUCCEEDED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle))) {
          sent[sum] = internal::ShareWithHelper(handle);
        }
      }
      if (std::ranges::find(sent, 0ull) == sent.end()) {
        std::ranges::copy(sent, shared->rt_ground_sums);
      } else {
        for (const uint64_t& handle : sent) {
          if (handle != 0) internal::CloseInHelper(std::span(&handle, 1));
        }
      }
      bridge.ground_generation = ground.generation;
      bridge.ground_frame = request.frame;
    }
    shared->rt_ground_generation = ground.generation;
    shared->rt_ground_size = ground.size;
    shared->rt_ground_join = ground.join;
    shared->rt_ground_blends = ground.blends;
    for (size_t level = 0; level < ground.levels.size(); ++level) std::ranges::copy(ground.levels[level], shared->rt_ground_levels[level]);
    std::ranges::copy(ground.maps, shared->rt_ground_maps);
    shared->rt_new_set_count = 0;
    uint32_t offset = 0;
    for (size_t index = 0; index < std::min({request.new_sets.size(), request.new_set_data.size(), size_t{RT_NEW_SETS}}); ++index) {
      const auto data = request.new_set_data[index];
      if (bridge.cluster_data == nullptr || uint64_t{offset} + data.size() > RT_CLUSTER_DATA_BYTES) break;
      std::memcpy(bridge.cluster_data + offset, data.data(), data.size());
      shared->rt_new_sets[shared->rt_new_set_count] = request.new_sets[index];
      shared->rt_new_sets[shared->rt_new_set_count++].offset = offset;
      offset += static_cast<uint32_t>((data.size() + 15) / 16 * 16);
    }
  });
  // Here too: a game that traces without an upscaler (Shogun 2) never asks for an evaluation.
  internal::ReadRaysWord();
  if (!bridge.opening.active && bridge.shared != nullptr) bridge.pieces.Read(bridge.shared);
  internal::ReadMemory(true);
  return traced;
}

// The helper's compact draw state (v16, rt_compact_ok): 0 none taken, else it changes each time its sets were dropped
// (sent again as they are drawn).
inline uint32_t CompactState() {
  return (bridge.shared != nullptr && bridge.cluster_data != nullptr) ? bridge.shared->rt_compact_ok : 0u;
}

// The helper's alpha-tested dynamic corners a request (rt_dynamic_uvs; an older helper's: RT_DYNAMIC_UVS / 2).
inline uint32_t DynamicUvs() {
  return (bridge.shared != nullptr && bridge.shared->rt_dynamic_uvs != 0) ? std::min(bridge.shared->rt_dynamic_uvs, RT_DYNAMIC_UVS)
                                                                         : RT_DYNAMIC_UVS / 2;
}

// A mesh's triangles (`indices`, three a triangle) in Morton order of their centres (`corners`: its first instance's
// captured corners, three a triangle in index order; garbage ones last): a cluster set made from them has its clusters
// close in space. In index order a grass patch's clusters each spanned the whole patch (its blades in no order), every
// ray entering it went through all of them (the harness's field of 1000-blade patches at 4K: 0.35 ms of the trace in
// random order, 0.03 sorted).
inline void SortTriangles(std::span<uint32_t> indices, std::span<const std::array<float, 4>> corners) {
  const size_t triangles = std::min(indices.size(), corners.size()) / 3;
  if (triangles < 2) return;
  std::array<float, 3> low = {FLT_MAX, FLT_MAX, FLT_MAX};
  std::array<float, 3> high = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
  for (size_t corner = 0; corner < triangles * 3; ++corner) {
    for (size_t axis = 0; axis < 3; ++axis) {
      if (!std::isfinite(corners[corner][axis])) continue;
      low[axis] = std::min(low[axis], corners[corner][axis]);
      high[axis] = std::max(high[axis], corners[corner][axis]);
    }
  }
  // 10 bits an axis of the centre in the mesh's box, interleaved.
  const auto spread = [](uint32_t value) {
    value = (value | (value << 16)) & 0x030000FFu;
    value = (value | (value << 8)) & 0x0300F00Fu;
    value = (value | (value << 4)) & 0x030C30C3u;
    return (value | (value << 2)) & 0x09249249u;
  };
  std::vector<std::pair<uint32_t, uint32_t>> order(triangles);
  for (size_t triangle = 0; triangle < triangles; ++triangle) {
    uint32_t code = 0;
    bool finite = true;
    for (size_t axis = 0; axis < 3; ++axis) {
      const float centre = (corners[triangle * 3][axis] + corners[triangle * 3 + 1][axis] + corners[triangle * 3 + 2][axis]) / 3.f;
      finite = finite && std::isfinite(centre);
      const float extent = high[axis] - low[axis];
      const float unit = (finite && extent > 0.f) ? std::clamp((centre - low[axis]) / extent, 0.f, 1.f) : 0.f;
      code |= spread(static_cast<uint32_t>(unit * 1023.f)) << axis;
    }
    order[triangle] = {finite ? code : UINT32_MAX, static_cast<uint32_t>(triangle)};
  }
  std::ranges::stable_sort(order, {}, &std::pair<uint32_t, uint32_t>::first);
  std::vector<uint32_t> sorted;
  sorted.reserve(triangles * 3);
  for (const auto& [code, triangle] : order) sorted.insert(sorted.end(), indices.begin() + (triangle * 3), indices.begin() + (triangle * 3) + 3);
  std::ranges::copy(sorted, indices.begin());
}

// What a mesh's vertex is to a ray: its place, UV and sway weight, as bits (-0 as 0).
using VertexContent = std::array<uint32_t, 6>;

// Each triangle once: a grass mesh holds every blade twice, front and back, for a raster that culls; no ray of ours culls, and a hit
// turns the normal to its ray. Of the triangles over the same three corners the first authored stays with all others of its winding, those of
// the other winding go; degenerate and non-finite ones stay as they are. The weight is in the corner: where it differs, two corners
// part in the wind (why Falcor 2 leaves skinned meshes alone). `corners` (SortTriangles', which comes after) and `content`: each index's.
// Returns how many same-winding doubles stayed.
// [NV: Falcor 2 897e64223 src/falcor2/importers/importer_types.cpp:992-1022, 1057-1154]
inline uint32_t KeepTrianglesOnce(std::vector<uint32_t>* indices, std::vector<std::array<float, 4>>* corners, std::span<const VertexContent> content) {
  std::map<VertexContent, uint32_t> numbers;
  std::vector<uint32_t> number_of;  // each index's
  std::vector<bool> finite;
  number_of.reserve(content.size());
  for (const VertexContent& vertex : content) {
    const auto [entry, added] = numbers.try_emplace(vertex, static_cast<uint32_t>(numbers.size()));
    if (added) {
      finite.push_back(std::ranges::all_of(std::span(vertex).first(3), [](uint32_t bits) { return std::isfinite(std::bit_cast<float>(bits)); }));
    }
    number_of.push_back(entry->second);
  }
  std::map<std::array<uint32_t, 3>, bool> met;  // the winding a key was first met with
  uint32_t same_winding = 0;
  size_t kept = 0;
  for (size_t at = 0; at + 2 < indices->size(); at += 3) {
    std::array<uint32_t, 3> key = {number_of[at], number_of[at + 1], number_of[at + 2]};
    const bool odd = ((key[0] > key[1]) != (key[0] > key[2])) != (key[1] > key[2]);
    std::ranges::sort(key);
    if (key[0] != key[1] && key[1] != key[2] && finite[key[0]] && finite[key[1]] && finite[key[2]]) {
      const auto [first, added] = met.try_emplace(key, odd);
      if (!added && first->second != odd) continue;
      if (!added) {
        ++same_winding;
      }
    }
    for (size_t corner = 0; corner < 3; ++corner) {
      (*indices)[kept + corner] = (*indices)[at + corner];
      (*corners)[kept + corner] = (*corners)[at + corner];
    }
    kept += 3;
  }
  indices->resize(kept);
  corners->resize(kept);
  return same_winding;
}

// A mesh's cluster set (v16) from its index list (three a triangle; degenerate ones left out): its triangles in order,
// in clusters of at most RT_CLUSTER_TRIANGLES over at most RT_CLUSTER_VERTICES vertices; `remap` the mesh vertex each
// texel of a block streams (each cluster's vertices in turn: a vertex in two clusters streams twice), `data` the set's
// data as RtClusterSet has it, its first pose from `positions` (a mesh vertex each, by the numbers in `indices`; NaN
// past their end). Empty: none (indices past 2^24, garbage).
struct ClusterSetData {
  std::vector<uint32_t> remap;
  std::vector<uint8_t> data;
  uint32_t clusters = 0;
  uint32_t triangles = 0;
};
inline ClusterSetData MakeClusterSet(std::span<const uint32_t> indices, std::span<const std::array<float, 3>> positions = {}) {
  ClusterSetData set;
  const uint32_t highest = indices.empty() ? 0u : *std::ranges::max_element(indices);
  if (indices.size() < 3 || highest >= (1u << 24)) return set;
  std::vector<std::array<uint32_t, 4>> clusters;  // first vertex in the block, vertices, first triangle, triangles
  std::vector<uint8_t> corners;
  std::vector<std::array<float, 3>> poses;  // one a `remap` entry
  // Each mesh vertex's cluster when it was last given a place in one, and that place; the cluster being filled.
  std::vector<uint32_t> cluster_of(size_t{highest} + 1, UINT32_MAX);
  std::vector<uint8_t> place(cluster_of.size());
  uint32_t current = UINT32_MAX;
  for (size_t at = 0; at + 2 < indices.size(); at += 3) {
    const std::array<uint32_t, 3> triangle = {indices[at], indices[at + 1], indices[at + 2]};
    if (triangle[0] == triangle[1] || triangle[1] == triangle[2] || triangle[0] == triangle[2]) continue;
    const auto added = static_cast<uint32_t>(std::ranges::count_if(triangle, [&](uint32_t vertex) { return cluster_of[vertex] != current; }));
    if (current == UINT32_MAX || clusters[current][3] == RT_CLUSTER_TRIANGLES || clusters[current][1] + added > RT_CLUSTER_VERTICES) {
      current = static_cast<uint32_t>(clusters.size());
      clusters.push_back({static_cast<uint32_t>(set.remap.size()), 0, set.triangles, 0});
    }
    auto& cluster = clusters[current];
    for (const uint32_t vertex : triangle) {
      if (cluster_of[vertex] != current) {
        cluster_of[vertex] = current;
        place[vertex] = static_cast<uint8_t>(cluster[1]++);
        set.remap.push_back(vertex);
        poses.push_back((vertex < positions.size()) ? positions[vertex] : std::array<float, 3>{NAN, NAN, NAN});
      }
      corners.push_back(place[vertex]);
    }
    ++cluster[3];
    ++set.triangles;
  }
  set.clusters = static_cast<uint32_t>(clusters.size());
  const size_t poses_at = (clusters.size() * 16) + ((corners.size() + 3) / 4 * 4);
  set.data.resize(poses_at + (poses.size() * 12));
  std::memcpy(set.data.data(), clusters.data(), clusters.size() * 16);
  std::memcpy(set.data.data() + (clusters.size() * 16), corners.data(), corners.size());
  std::memcpy(set.data.data() + poses_at, poses.data(), poses.size() * 12);
  return set;
}

// The ray-traced Light Bounce (its prepared light copied into `bridge.rt_light` on `context` before this) in the helper
// into `bridge.rt_bounce`, which the game's GPU then waits for; false: not traced.
inline bool TraceBounce(ID3D11DeviceContext* context, const BounceRequest& request) {
  bridge.unified_frame = UINT32_MAX;
  if (!bridge.ray_tracing || !bridge.rt_bounce.texture) return false;
  const bool traced = internal::Request(context, TRACE_BOUNCE, [&](Shared* shared) {
    shared->fg_request = 0;
    shared->rt_request = 2;
    shared->rt_places_last = bridge.places_turn.ForPaths(request.frame);
    shared->rt_frame = request.frame;
    shared->rt_width = request.width;
    shared->rt_height = request.height;
    shared->rt_bounce_width = request.bounce_width;
    shared->rt_bounce_height = request.bounce_height;
    shared->rt_bounce_scale = request.scale;
    shared->rt_bounce_rays = request.rays;
    shared->rt_bounce_range = request.range;
    std::copy_n(request.view_projection.begin(), 16, shared->rt_view_projection);
    shared->jitter_x = request.jitter[0];
    shared->jitter_y = request.jitter[1];
    std::ranges::copy(request.eye, shared->rt_eye);
    std::ranges::copy(request.drawn_jitter, shared->rt_jitter);
    shared->rt_path_flags = request.path_flags | (bridge.color_square_root ? RT_PATH_COLOR_SQUARE_ROOT : 0u);
    shared->rt_path_bounces = request.path_bounces;
    shared->rt_path_samples = request.path_samples;
    shared->rt_sharc_scene_scale = request.sharc_scene_scale;
    shared->rt_guides = (request.guides && bridge.guides) ? 1u : 0u;
    shared->rt_restir_flags = request.restir_flags;
    // The guide's unit stays as the frame's trace or the last reflections said it: AMD's denoiser reads it at this request too (the
    // helper's RrgRequestOf).
    shared->rt_reflection_flags = request.reflection_flags | (shared->rt_reflection_flags & RT_REFLECTION_LOBE_GUIDE);
    shared->rt_environment_size = request.environment_size;
    shared->rt_environment_count = request.environment_count;
    shared->rt_bounce_strength = request.strength;
    shared->rt_bounce_camera_range = request.camera_range;
  });
  if (traced && (request.reflection_flags & RT_REFLECTION_UNIFIED) != 0u) bridge.unified_frame = request.frame;
  return traced;
}

// The reflections and specular occlusion (v8; the guides written on `context` before this) in the helper into
// `bridge.rt_reflection` / `rt_specular`, which the game's GPU then waits for; false: not traced.
inline bool TraceReflections(ID3D11DeviceContext* context, const ReflectRequest& request) {
  if (!bridge.ray_tracing || !bridge.rt_reflection.texture) {
    bridge.unified_frame = UINT32_MAX;
    return false;
  }
  const bool traced = internal::Request(context, TRACE_REFLECTIONS, [&](Shared* shared) {
    shared->fg_request = 0;
    shared->rt_request = 3;
    shared->rt_places_last = bridge.places_turn.ForPaths(request.frame);
    shared->rt_frame = request.frame;
    shared->rt_width = request.width;
    shared->rt_height = request.height;
    shared->rt_path_flags = request.flags | (bridge.color_square_root ? RT_PATH_COLOR_SQUARE_ROOT : 0u);
    shared->rt_reflection_flags = request.reflection_flags;
    shared->rt_path_bounces = request.bounces;
    shared->rt_path_samples = request.samples;
    shared->rt_bounce_range = request.range;
    shared->rt_reflection_range = request.reflection_range;
    shared->rt_environment_size = request.environment_size;
    shared->rt_environment_count = request.environment_count;
    std::copy_n(request.view_projection.begin(), 16, shared->rt_view_projection);
    shared->jitter_x = request.jitter[0];
    shared->jitter_y = request.jitter[1];
    std::ranges::copy(request.eye, shared->rt_eye);
    std::ranges::copy(request.drawn_jitter, shared->rt_jitter);
    shared->rt_guides = (request.guides && bridge.guides) ? 1u : 0u;
  });
  constexpr uint32_t RAW_REFLECTIONS = RT_REFLECTIONS | RT_REFLECTIONS_RAW;
  bridge.normals_bent = traced && (request.reflection_flags & RT_REFLECTION_WHOLE) != 0u;
  bridge.hit_distance_written = traced && (request.flags & RAW_REFLECTIONS) == RAW_REFLECTIONS && bridge.rr_hit_distance.texture;
  // The helper writes the hit distance on every RAW request, Specular Occlusion alone included (rt_d3d12.hpp PATH_RAW),
  // also one whose answer did not come (`traced` false after the request went): the fill is gone then (D-17 G3; P1's
  // G3 mutant removes this block).
  if ((request.flags & RT_REFLECTIONS_RAW) != 0u) {
    bridge.hit_distance_filled = false;
  }
  // Refused: the game's own reflections stand in the picture, so the paths' records of what a mirror shows are not for this frame. Not
  // whole: this request traced the land itself, over the paths' shine.
  if (!traced || (request.reflection_flags & RT_REFLECTION_WHOLE) == 0u) bridge.unified_frame = UINT32_MAX;
  return traced;
}

// Path-Traced Torch Light's RTXDI passes (v35) in the helper into its two DI textures (Shared::rt_di_light), for the
// frame whose trace request decided its pixels, which the game's GPU then waits for; false: not sent (whether its passes
// ran: rt_di_ok RT_DI_OK_LIGHTS).
inline bool TraceDi(ID3D11DeviceContext* context, const DiRequest& request) {
  if (!bridge.ray_tracing) return false;
  return internal::Request(context, TRACE_DI, [&](Shared* shared) {
    shared->fg_request = 0;
    shared->rt_request = 4;
    shared->rt_frame = request.frame;
    shared->rt_width = request.width;
    shared->rt_height = request.height;
    shared->rt_di_flags = request.di_flags;
    shared->rt_environment_size = request.environment_size;
    shared->rt_environment_count = request.environment_count;
  });
}

// The sun on the late surfaces drawn into `bridge.rt_late_depth` / `rt_late_surface`, in the helper into `rt_late_visibility` /
// `rt_late_tint`, which the game's GPU then waits for; false: no answer in this frame. Where the request asks the bounce, the
// reflection or the torches, the add-on has cleared `rt_late_bounce`, `rt_late_reflection` or `rt_late_torches` before it. RT_LATE_SEE_THROUGH:
// the see-through layers' light, from `rt_see_through_alpha` and `rt_see_through_depth` into `rt_see_through`, which says itself where it is one.
inline bool TraceLate(ID3D11DeviceContext* context, const LateRequest& request) {
  const Texture& answer = (request.layer == RT_LATE_SEE_THROUGH ? bridge.rt_see_through : bridge.rt_late_tint);
  if (!bridge.ray_tracing || !answer.texture) return false;
  const bool reflected = request.reflected && bridge.rt_late_reflection.texture;
  const bool traced = internal::Request(context, TRACE_LATE, [&](Shared* shared) {
    shared->fg_request = 0;
    shared->rt_request = 5;
    shared->rt_frame = static_cast<uint32_t>(request.frame);
    shared->rt_width = request.size[0];
    shared->rt_height = request.size[1];
    std::ranges::copy(request.inverse_view_projection, shared->rt_late_unproject);
    shared->rt_late_layer = request.layer;
    shared->rt_late_bounced = (request.bounced && bridge.rt_late_bounce.texture) ? 1u : 0u;
    shared->rt_late_reflected = reflected ? 1u : 0u;
    shared->rt_late_torched = (request.torched && bridge.rt_late_torches.texture) ? 1u : 0u;
    shared->rt_see_through_layers = request.see_through_layers;
    const LayerScene& layers = request.layers;
    const bool has_layers = bridge.material_data != nullptr && !layers.draws.empty();
    shared->rt_layer_draw_count = has_layers ? static_cast<uint32_t>(layers.draws.size()) : 0u;
    if (has_layers) {
      // The trace's own moving surfaces, which stood there, the helper has copied before it answered it.
      std::ranges::copy(layers.surfaces, bridge.material_data->surfaces + RT_SURFACES);
      internal::WriteMaterials(layers.materials);
      shared->rt_values_generation = layers.materials.values_generation;
      shared->rt_material_generation = layers.materials.material_generation;
      shared->rt_material_count = bridge.material_count;
      shared->rt_place_row_count = static_cast<uint32_t>(std::min<size_t>(layers.materials.places.size(), RT_CONSTANT_ROWS));
      shared->rt_layer_corners = layers.corners;
      shared->rt_layer_values = layers.values;
      shared->rt_layer_generation = layers.generation;
      shared->rt_layer_corner_count = layers.corner_count;
      std::ranges::copy(layers.draws, shared->rt_layer_draws);
    }
  });
  bridge.late_reflection_written = bridge.late_reflection_written || (traced && reflected);
  return traced;
}

// The helper's last ray tracing status (one line).
inline std::string TraceStatus() {
  return (bridge.shared != nullptr) ? std::string(bridge.shared->rt_status) : std::string();
}

// The helper still makes ray tracing's device or programs (its main.cpp scene_status): no trace runs yet, their count grows.
inline bool TraceStarting() {
  return bridge.shared != nullptr && std::string_view(bridge.shared->rt_status).starts_with("Ray tracing starts");
}

// False: only the HDR addon is installed (no renodx-tw-dlaa64.exe next to it): no DLSS, frame generation or ray tracing.
inline bool HelperInstalled() {
  static const bool installed = GetFileAttributesW(internal::HelperPath().c_str()) != INVALID_FILE_ATTRIBUTES;
  return installed;
}

// The helper's ray tracing device count (a new device after a GPU fault or hang: its scene empty).
inline uint32_t RayTracingDevice() {
  return (bridge.shared != nullptr) ? bridge.shared->rt_device : 0u;
}

// The helper takes no materials for the rays' hits (dlaa_bridge.h RT_ROOM_NO_MATERIALS).
inline bool RefusesHitMaterials() {
  return bridge.shared != nullptr && (std::atomic_ref(bridge.shared->rt_room).load(std::memory_order_acquire) & RT_ROOM_NO_MATERIALS) != 0u;
}

// What the helper had no room for among the still meshes (dlaa_bridge.h rt_room and the fields behind it).
struct RoomAnswer {
  uint32_t frame = 0;  // the entries of every trace up to this one have been read
  uint32_t back = 0;
  bool no_structures = false;
  std::array<uint32_t, 3> left = {};
  std::array<uint32_t, 2> run = {};
  std::array<uint32_t, 3> coming = {};
  std::vector<RtRefused> refused;  // since the last call
};
// The mirror of the helper's writing: the frame first, so that every entry up to it is in what is read behind it. False: no helper.
inline bool ReadRoom(RoomAnswer* answer) {
  if (bridge.shared == nullptr) return false;
  Shared& shared = *bridge.shared;
  answer->frame = std::atomic_ref(shared.rt_room_frame).load(std::memory_order_acquire);
  const uint32_t room = std::atomic_ref(shared.rt_room).load(std::memory_order_acquire);
  const auto told = [](uint32_t* word) { return std::atomic_ref(*word).load(std::memory_order_relaxed); };
  answer->back = told(&shared.rt_room_back);
  answer->no_structures = (room & RT_ROOM_NO_STRUCTURES) != 0;
  for (size_t kind = 0; kind < answer->left.size(); ++kind) answer->left[kind] = told(&shared.rt_room_left[kind]);
  for (size_t kind = 0; kind < answer->run.size(); ++kind) answer->run[kind] = told(&shared.rt_room_run[kind]);
  for (size_t kind = 0; kind < answer->coming.size(); ++kind) answer->coming[kind] = told(&shared.rt_room_coming[kind]);
  const uint32_t written = room >> RT_ROOM_REFUSED_SHIFT;
  uint32_t read = shared.rt_refused_read;
  if (read == written) return true;
  for (; read != written; read = (read + 1) & RT_ROOM_COUNT) answer->refused.push_back(shared.rt_refused[read % RT_REFUSED]);
  std::atomic_ref(shared.rt_refused_read).store(read, std::memory_order_release);
  return true;
}

// The triangles the helper left out of the scene so far (far off or stretched: garbage) and the last capture's key.
inline std::pair<uint32_t, uint64_t> RayTracingLeftOut() {
  return (bridge.shared != nullptr) ? std::pair{bridge.shared->rt_left_out, bridge.shared->rt_left_out_key} : std::pair{0u, uint64_t{0}};
}

// The inputs (written on `context` before this; their top-left `input_width` x `input_height`) through NVIDIA's DLAA
// (or DLSS, when that is below the textures' size; Ray Reconstruction with `ray_reconstruction` and the guides) into
// `bridge.output`, which the game's GPU then waits for; false: no result this frame (helper not ready, or no answer).
// FSR and XeSS take the camera's near, far and field of view from `view_to_clip` (row vectors).
inline bool Evaluate(ID3D11DeviceContext* context, UINT input_width, UINT input_height, float jitter_x, float jitter_y,
                     bool reset, uint32_t preset, const RayReconstruction* ray_reconstruction = nullptr,
                     const std::array<float, 16>* view_to_clip = nullptr, const EvaluateOptions& options = {}) {
  if (input_width > bridge.input_width || input_height > bridge.input_height) {
    if (bridge.width != 0 && !std::exchange(bridge.input_refusal_logged, true)) {
      renodx::utils::log::w(std::format("[Total War] DLAA: a frame of {} x {} does not fit the inputs of {} x {}: not evaluated.", input_width,
                                        input_height, bridge.input_width, bridge.input_height));
    }
    return false;
  }
  auto& refusal = bridge.dlss_refusal;
  {
    const std::unique_lock lock(refusal.mutex);
    if (ray_reconstruction != nullptr) {
      refusal.spared = false;
    }
    // Another output size; or the rays are on since, and with them Ray Reconstruction, which was not asked without them.
    if ((refusal.refused == DLSS_REFUSED_FEATURE && refusal.output != std::array{bridge.width, bridge.height})
        || (refusal.refused != 0 && refusal.choice.ray_reconstruction != 0
            && ((!refusal.guides && bridge.guides) || (!refusal.rays && bridge.ray_tracing)))) {
      refusal.AskAgain();
    }
  }
  // D-17 F1: Ray Reconstruction without this frame's reflections gets "infinitely far" (the RT path's own value where
  // no ray met anything), cleared on the game's context after the helper's last reads, before the request's signal
  // (the helper's RR waits for it), only when the texture does not already hold it.
  const bool fill = ray_reconstruction != nullptr && bridge.hit_distance_fill && !bridge.hit_distance_written
                    && bridge.rr_hit_distance.uav;
  if (fill && !bridge.hit_distance_filled) {
    BeforeSharedWrites(context);
    constexpr std::array<float, 4> SKY = {RR_SKY_HIT_DISTANCE, RR_SKY_HIT_DISTANCE, RR_SKY_HIT_DISTANCE,
                                          RR_SKY_HIT_DISTANCE};
    context->ClearUnorderedAccessViewFloat(bridge.rr_hit_distance.uav.Get(), SKY.data());
    bridge.hit_distance_filled = true;
  }
  bool asked = false;
  const bool evaluated = internal::Request(context, EVALUATE, [&](Shared* shared) {
    asked = true;
    shared->fg_request = 0;
    shared->rt_request = 0;
    shared->rt_frame = bridge.unified_frame;
    shared->width = input_width;
    shared->height = input_height;
    shared->output_width = bridge.width;
    shared->output_height = bridge.height;
    shared->jitter_x = jitter_x;
    shared->jitter_y = jitter_y;
    shared->reset = (std::exchange(bridge.reset_next[EVALUATE], false) || reset) ? 1u : 0u;
    shared->preset = preset;
    bridge.reconstruction_dropped = false;
    shared->ray_reconstruction = (ray_reconstruction != nullptr && bridge.guides) ? 1u : 0u;
    if (shared->ray_reconstruction != 0) {
      shared->ray_reconstruction_preset = ray_reconstruction->preset;
      std::copy_n(ray_reconstruction->world_to_view.begin(), 16, shared->world_to_view);
      std::copy_n(ray_reconstruction->view_to_clip.begin(), 16, shared->view_to_clip);
      shared->rr_last_guides = ray_reconstruction->last_guides;
      std::ranges::copy(ray_reconstruction->last_camera, shared->rr_last_camera);
      // The helper writes it where DLSS is asked alone, or behind a refused Ray Reconstruction: an earlier frame's late word is not this one's.
      shared->dlss_refused = 0;
    }
    if (view_to_clip != nullptr) std::copy_n(view_to_clip->begin(), 16, shared->view_to_clip);
    shared->rr_hit_distance_written =
        (shared->ray_reconstruction != 0 && (bridge.hit_distance_written || fill)) ? 1u : 0u;
    shared->rr_extra_written = options.extra_written & bridge.rr_extra;
    shared->dlss_exposure = options.exposure;
    shared->dlss_exposure_written = (options.exposure_texture && bridge.options.exposure_texture) ? 1u : 0u;
    shared->fsr_sharpness = options.fsr_sharpness;
    shared->fsr_masks_written = (options.fsr_masks_written && bridge.options.fsr_masks) ? 1u : 0u;
  });
  bridge.hit_distance_written = false;
  bridge.normals_bent = false;
  bridge.late_reflection_written = false;
  bridge.unified_frame = UINT32_MAX;
  // Asked for and refused (Pharaoh's folder had no nvngx_dlssd.dll; a size, preset or evaluation NVIDIA does not take): the
  // rays denoise and shadow as without it (raw into plain DLSS otherwise). A helper's answer comes with the request or,
  // steady, before the next; its status begins with the reason.
  const bool refused = ray_reconstruction != nullptr && bridge.shared != nullptr && bridge.shared->rr_refused != 0;
  if (refused != bridge.rr_refused) {
    bridge.rr_refused = refused;
    if (refused) {
      renodx::utils::log::w("[Total War] Ray Reconstruction does not run (", bridge.status,
                            "): DLSS runs without it, the rays denoised as without it.");
    }
  }
  bridge.reconstructing = evaluated && ray_reconstruction != nullptr && bridge.guides && !refused;
  bridge.reconstruction_answered = evaluated;
  // DLSS does not run (helpers that write it; older ones leave 0).
  if (asked && bridge.shared != nullptr && bridge.shared->dlss_refused != 0) {
    const std::unique_lock lock(refusal.mutex);
    if (refusal.refused == 0 && !refusal.ask_again) {
      // Ray Reconstruction is chosen, and this frame had none of its guides: a new set's first one (anti_aliasing.hpp Apply), a menu. It has a
      // DLL and a support query of its own [NV: DLSS-RR Integration Guide 310.9.16 2.1], so a DLSS alone that can not start says nothing about
      // it, however many such frames come [NV: RTX Remix a437ee8 rtx_context.cpp:596 "Pending capabilities are not unsupported capabilities"]:
      // the helper asks NVIDIA for nothing there. A feature refused is asked for anew each time: a second such frame in a row counts.
      if (ray_reconstruction == nullptr && bridge.guides && refusal.choice.ray_reconstruction != 0
          && (bridge.shared->dlss_refused == DLSS_REFUSED_START || !refusal.spared)) {
        refusal.spared = true;
        refusal.AskAgain();
      } else {
        refusal.refused = bridge.shared->dlss_refused;
        refusal.output = {bridge.width, bridge.height};
        refusal.guides = bridge.guides;
        refusal.rays = bridge.ray_tracing;
        refusal.spared = false;  // asked for again later: the count starts anew
        if (refusal.refused == DLSS_REFUSED_FEATURE) {
          refusal.text = std::format("DLSS does not run ({}): FSR is tried in its place. Another upscaling mode, preset or resolution tries DLSS again.", bridge.status);
        } else if (refusal.choice.ray_reconstruction != 0 && !bridge.guides) {
          // Its guides come with the rays, and with them it is asked for (above).
          refusal.text = std::format("DLSS could not start ({}): FSR is tried in its place until ray tracing is on, then Ray Reconstruction is tried.", bridge.status);
        } else {
          refusal.text = std::format("DLSS could not start ({}) and stays off until the game restarts: FSR is tried in its place.", bridge.status);
        }
        renodx::utils::log::w("[Total War] ", refusal.text);
      }
    }
  }
  internal::ReadRaysWord();
  internal::ReadMemory(false);
  // Which of a new set's pictures Windows put into system memory for want of room, where the card reads them slowly [NV: dxvk-remix a437ee8
  // rtx_resources.cpp:816-834, by its allocations' own answers; Direct3D 11 has none, so it is asked where they lie]. `Evicted` says nothing
  // of the room: a picture the card has not used yet lies nowhere and is called that on an empty card too. Once a set: the question is slow. A
  // removed device calls everything shared memory [MS: IDXGIDevice::QueryResourceResidency].
  if (evaluated && std::exchange(bridge.residency_unread, false)) {
    std::vector<ComPtr<IDXGIResource>> pictures;
    std::vector<IUnknown*> asked;
    std::vector<uint64_t> bytes;
    for (const Texture* texture : SetTextures()) {
      ComPtr<IDXGIResource> picture;
      if (!texture->texture || FAILED(texture->texture.As(&picture))) continue;
      asked.push_back(picture.Get());
      bytes.push_back(TextureBytes(*texture));
      pictures.push_back(std::move(picture));
    }
    std::vector<DXGI_RESIDENCY> places(asked.size(), DXGI_RESIDENCY_FULLY_RESIDENT);
    ComPtr<IDXGIDevice> dxgi_device;
    if (!asked.empty() && SUCCEEDED(bridge.device.As(&dxgi_device))
        && SUCCEEDED(dxgi_device->QueryResourceResidency(asked.data(), places.data(), static_cast<UINT>(asked.size())))
        && SUCCEEDED(bridge.device->GetDeviceRemovedReason())) {
      uint64_t outside = 0;
      for (size_t index = 0; index < places.size(); ++index) {
        if (places[index] == DXGI_RESIDENCY_RESIDENT_IN_SHARED_MEMORY) {
          outside += bytes[index];
        }
      }
      if (outside != 0) {
        renodx::utils::log::w(std::format("[Total War] DLAA: {} MB of the shared set found no room in the graphics card's memory: the frame rate falls.",
                                          outside >> 20));
        bridge.short_memory.Found(GetTickCount64());
      }
    }
  }
  if (bridge.shared != nullptr) {
    // Ray tracing's counts change every frame: its line is logged when the part before ": " changes, else with Log Details
    // each minute.
    const std::string_view ray_tracing = bridge.shared->rt_status;
    const std::array<std::string_view, 3> lines = {bridge.status, bridge.shared->fg_status,
                                                   ray_tracing.substr(0, ray_tracing.find(": "))};
    const uint64_t now = GetTickCount64();
    for (size_t index = 0; index < lines.size(); ++index) {
      if (bridge.logged[index] == lines[index] && (index != 2 || lines[index].empty() || !bridge.details || now < bridge.logged_time + 60000)) continue;
      bridge.logged[index] = lines[index];
      if (index == 2) bridge.logged_time = now;
      if (!lines[index].empty()) renodx::utils::log::i("[Total War] ", (index == 2 ? ray_tracing : lines[index]));
    }
  }
  return evaluated;
}

// The helper is up and answers requests (Request's test; its first minute on a cold driver it does not).
inline bool HelperAnswers() {
  if (bridge.failed || bridge.watchdog.failed.load() || bridge.shared == nullptr) return false;
  const uint32_t ready = std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire);
  return ready != 0 && ready != READY_WARMING;
}

// A request for NGX's render sizes at the set's output size, for `features` (bits 1 << RENDER_SIZES_*): they are known
// before the first evaluation, so no DLSS feature is made at a size that changes with them, and Ray Reconstruction's
// before it ever ran. False: no answer yet (asked again next frame).
inline bool AskRenderSizes(ID3D11DeviceContext* context, uint32_t features) {
  return internal::Request(context, ASK_RENDER_SIZES, [&](Shared* shared) {
    shared->fg_request = 0;
    shared->rt_request = 0;
    shared->output_width = bridge.width;
    shared->output_height = bridge.height;
    shared->render_sizes_request = features;
  });
}

// NGX's render sizes of `feature` for `output_size` (the warm-up's answer comes before the first set), by RenderSizesMode (none: not known yet, AskRenderSizes or the
// helper's warm-up, WarmAhead; a mode's width 0: NGX gives none for it).
inline std::optional<std::array<RenderSizes, RENDER_SIZES_MODES>> NgxRenderSizes(RenderSizesFeature feature, const std::array<uint32_t, 2>& output_size) {
  Shared* shared = bridge.shared;
  if (shared == nullptr || output_size[0] == 0
      || (std::atomic_ref(shared->render_sizes_known).load(std::memory_order_acquire) & (1u << feature)) == 0
      || shared->render_sizes_output_width != output_size[0] || shared->render_sizes_output_height != output_size[1]) {
    return std::nullopt;
  }
  std::array<RenderSizes, RENDER_SIZES_MODES> sizes = {};
  std::ranges::copy(shared->render_sizes[feature], sizes.begin());
  sizes[RENDER_SIZES_ULTRA_QUALITY] = shared->render_sizes_ultra_quality[feature];
  return sizes;
}

// Whether the settings run FSR in DLSS's place; each call tells the player's choice, whatever upscaler it is. A DLSS that could not start is
// asked for once more when Ray Reconstruction is chosen behind a choice without it: that one has a DLL of its own.
inline bool DlssRefused(const DlssChoice& choice) {
  auto& refusal = bridge.dlss_refusal;
  const std::unique_lock lock(refusal.mutex);
  if ((refusal.refused == DLSS_REFUSED_FEATURE && choice != refusal.choice)
      || (refusal.refused == DLSS_REFUSED_START && choice.ray_reconstruction != 0 && refusal.choice.ray_reconstruction == 0)) {
    refusal.AskAgain();
  }
  if (refusal.refused == 0) {
    refusal.choice = choice;
  }
  return refusal.refused != 0;
}

// The same without a word of the choice (feature_settings.hpp Reconstructing, the pages' rows).
inline bool DlssRefused() {
  const std::shared_lock lock(bridge.dlss_refusal.mutex);
  return bridge.dlss_refusal.refused != 0;
}

// The pages' line: why DLSS does not run (empty: it does). Whether FSR took its place says the status below it.
inline std::string DlssRefusalText() {
  const std::shared_lock lock(bridge.dlss_refusal.mutex);
  return (bridge.dlss_refusal.refused != 0) ? bridge.dlss_refusal.text : std::string();
}

// This graphics card or its driver can not trace rays: the settings run the effects without them.
inline bool RaysRefused() {
  return bridge.rays_refused.load(std::memory_order_relaxed);
}

// The helper says that this card and driver can't (`refusal`: an RT_DI_OK_NO_... bit; an older helper says nothing).
inline bool CardRefuses(uint32_t refusal) {
  auto* const shared = bridge.shared;
  return shared != nullptr && (std::atomic_ref(shared->rt_di_ok).load(std::memory_order_relaxed) & refusal) != 0u;
}

// The helper ended ray tracing after repeated failures, until the game restarts; and the card's memory was full as it did, or as its rays
// could not start.
inline bool RaysOff() { return bridge.rays_off.load(std::memory_order_relaxed); }
inline bool RaysOffForMemory() { return bridge.rays_off_for_memory.load(std::memory_order_relaxed); }

// The graphics card's memory is short, by the helper's word or this process's own budget: for the settings page alone, whose question keeps
// ReadMemory asking.
inline bool MemoryShort() {
  const uint64_t now = GetTickCount64();
  bridge.memory_asked_ms.store(now, std::memory_order_relaxed);
  return bridge.short_memory.Now(now);
}

// The card has 8 GB or less, by the helper's word: this process may be a 32-bit one, where Windows' number ends below 4 GB.
inline bool LowMemory() { return bridge.low_memory.load(std::memory_order_relaxed); }

// A present through frame generation (the frame and HUD-less frame written on `context` before this): the helper copies
// the frame and presents it into its window over the game's (the game's GPU waits for its copies only before the next
// shared writes); false: not presented (helper not ready, off, or frame generation unavailable: FrameGenerationFailed).
inline bool PresentFrame(ID3D11DeviceContext* context, const FrameRequest& request) {
  if (bridge.fg_format == DXGI_FORMAT_UNKNOWN) return false;
  return internal::Request(context, PRESENT_FRAME, [&](Shared* shared) {
    shared->rt_request = 0;
    shared->fg_request = 1;
    shared->fg_window = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(request.window));
    shared->fg_multiplier = request.multiplier;
    shared->fg_reflex_boost = (request.reflex_boost ? 1u : 0u);
    shared->fg_frame_limit = request.frame_limit;
    shared->fg_preset = request.preset;
    shared->fg_ui = (request.hud_recomposition ? 1u : 0u);
    shared->fg_debug = request.debug_view;
    shared->fg_sdr = (request.sdr_output ? 1u : 0u);
    shared->fg_hudless_valid = (request.hudless ? 1u : 0u);
    shared->fg_inputs = (request.inputs ? 1u : 0u);
    shared->fg_frame_index = request.frame_index;
    shared->width = request.width;
    shared->height = request.height;
    shared->jitter_x = request.jitter_x;
    shared->jitter_y = request.jitter_y;
    shared->reset = (std::exchange(bridge.reset_next[PRESENT_FRAME], false) || request.reset) ? 1u : 0u;
    shared->fg_sync_interval = std::min(request.sync_interval, 1u);
    shared->fg_left_click = (request.left_click ? 1u : 0u);
    shared->fg_motion_written = (request.motion && bridge.options.fg_motion) ? 1u : 0u;
    shared->fg_haze_written = (request.haze && bridge.options.fg_haze) ? 1u : 0u;
    shared->fg_hud_alpha_written = (request.hud_alpha && bridge.options.fg_hud_alpha) ? 1u : 0u;
    std::copy_n(request.view_to_clip.begin(), 16, shared->fg_view_to_clip);
    std::copy_n(request.view_projection.begin(), 16, shared->fg_view_projection);
    std::copy_n(request.previous_view_projection.begin(), 16, shared->fg_previous_view_projection);
    std::copy_n(request.camera.begin(), 12, shared->fg_camera);
    std::copy_n(request.world.begin(), 3, shared->fg_world);
    shared->fg_near = request.near_plane;
    shared->fg_far = request.far_plane;
  });
}

// Whether the helper found frame generation unavailable here (its DLLs missing, DLSS's without an RTX 40, ...).
inline bool FrameGenerationFailed() {
  return bridge.shared != nullptr && bridge.shared->fg_failed != 0;
}

// The frame generation backend the helper runs (FG_BACKEND_*: Auto's choice too).
inline uint32_t FrameGenerationBackend() {
  return (bridge.shared != nullptr) ? bridge.shared->fg_running : FG_BACKEND_DLSS;
}

// What the helper's frame generation last really presented and the most its backend presents here (Shared::fg_presented).
inline uint32_t FrameGenerationPresented() {
  return (bridge.shared != nullptr) ? bridge.shared->fg_presented : 0u;
}

// The helper's last frame generation status (one line).
inline std::string FrameGenerationStatus() {
  return (bridge.shared != nullptr) ? std::string(bridge.shared->fg_status) : std::string();
}

// R-899, at each present: `asked`, an HDR swap chain's `back_buffer` (HDR10 or scRGB) is copied on `context`; once the
// game's GPU made the copy it goes to the helper, which writes the PNG (Shared::shot_*), and once the helper read it the
// copy goes. One at a time.
inline void Screenshot(ID3D11DeviceContext* context, ID3D11Texture2D* back_buffer, bool asked) {
  auto& shot = bridge.shot;
  auto* shared = bridge.shared;
  if (shot.texture && shot.in_helper == 0) {
    if (context->GetData(shot.made.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
    D3D11_TEXTURE2D_DESC desc = {};
    shot.texture->GetDesc(&desc);
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    if (SUCCEEDED(shot.texture.As(&resource)) && SUCCEEDED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle))) {
      shot.in_helper = internal::ShareWithHelper(handle);
    }
    // DUPLICATE_CLOSE_SOURCE closed `handle` either way.
    if (shot.in_helper == 0) {
      shot = {};
      renodx::utils::log::w("[Total War] HDR screenshot: the copy could not go to the helper.");
      return;
    }
    shared->shot_texture = shot.in_helper;
    shared->shot_format = static_cast<uint32_t>(desc.Format);
    std::atomic_ref(shared->shot_serial).store(shared->shot_serial + 1, std::memory_order_release);
    shot.handed_ms = GetTickCount64();
    return;
  }
  if (shot.texture) {
    // 30 s (ours: the helper reads it at its next request or idle second): a helper older than v34 never does.
    const bool read = std::atomic_ref(shared->shot_read).load(std::memory_order_acquire) == shared->shot_serial;
    if (!read && GetTickCount64() < shot.handed_ms + 30000) return;
    if (!read) {
      // Taken back first: Windows gives a closed number out again, so the helper must not open or close this one later.
      std::atomic_ref(shared->shot_read).store(shared->shot_serial, std::memory_order_release);
      internal::CloseInHelper(std::span(&shot.in_helper, 1));
      renodx::utils::log::w("[Total War] HDR screenshot: the helper did not take it (an older helper?).");
    }
    shot = {};
    return;
  }
  if (!asked) return;
  if (shared == nullptr || bridge.failed || bridge.watchdog.failed.load()) {
    renodx::utils::log::w("[Total War] HDR screenshot: needs the helper (DLAA or frame generation on).");
    return;
  }
  D3D11_TEXTURE2D_DESC desc = {};
  back_buffer->GetDesc(&desc);
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const D3D11_TEXTURE2D_DESC copy_desc = {.Width = desc.Width,
                                          .Height = desc.Height,
                                          .MipLevels = 1,
                                          .ArraySize = 1,
                                          .Format = desc.Format,
                                          .SampleDesc = {.Count = 1, .Quality = 0},
                                          .Usage = D3D11_USAGE_DEFAULT,
                                          .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                          .CPUAccessFlags = 0,
                                          .MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
  const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_EVENT, .MiscFlags = 0};
  if (FAILED(device->CreateTexture2D(&copy_desc, nullptr, shot.texture.GetAddressOf()))
      || FAILED(device->CreateQuery(&query_desc, shot.made.GetAddressOf()))) {
    shot = {};
    renodx::utils::log::w("[Total War] HDR screenshot: no room for the copy.");
    return;
  }
  context->CopyResource(shot.texture.Get(), back_buffer);
  context->End(shot.made.Get());
}

// The present's use asks no Ray Reconstruction and the set stays (no Release): as with Release and a new set, nothing is
// known of it until an evaluation answers.
inline void DropReconstruction() {
  bridge.reconstructing = false;
  bridge.reconstruction_answered = false;
  bridge.reconstruction_dropped = true;
}

// A D3D11 device of the game's process is going away (ReShade's proxy or not): the bridge's objects with it when it is
// theirs. Another's end (a probe's, an overlay's) leaves the set alone: its recovery handles and the waits the game's GPU
// has queued on its fence, which Release would drop.
inline void OnDestroyDevice(ID3D11Device* device) {
  if (device == nullptr || !bridge.device) return;
  const auto identity = [](IUnknown* object) {
    renodx::utils::directx::TryNativeFromReShadeProxy(&object);
    ComPtr<IUnknown> unknown;
    object->QueryInterface(IID_PPV_ARGS(unknown.GetAddressOf()));
    return unknown;
  };
  if (identity(device) != identity(bridge.device.Get())) return;
  Release();
}

}  // namespace twattila::dlaa_bridge
