/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>

// NVIDIA's DLSS runs only in 64-bit processes; Attila, Rome II and Thrones are 32-bit. The DLAA bridge: the addon
// (dlaa_bridge.hpp) shares its inputs, output and a fence with a 64-bit helper (dlaa_helper/main.cpp) on the same GPU,
// through this block of shared memory ("Local\RenoDX_TW_DLAA_<game pid>") and two events (its name + "_request" /
// "_done"). Handles are the helper's own (the addon duplicates them into it); 64-bit fields so both builds agree.
namespace twattila::dlaa_bridge {

// v38 (R-2396; no bytes, as v35): `motion` may be R32G32B32A32_FLOAT with xy, the add-on's 32-bit motion where D3D11 does
// not share R32G32_FLOAT. An older helper would view it as RG16F (NRD, ray tracing) or refuse it (DLSS), so it refuses
// this block instead ("another bridge version"). A v38 helper takes older blocks' RG16F as before.
// v39 (R-2382): NGX's Ultra Quality sizes, at the block's end (render_sizes_ultra_quality).
// v40 (no bytes, as v38): RT_SCENE_BOUNCE_SH asked. An older helper would leave the bounce at its texels and say nothing.
// v41 (R-2647): what the settings will ask for, at the block's end (warm_features), made by the helper in the menus.
// v42, v44, v45 and v47 to v63: no block has them (other branches' numbers).
// v43 (R-2381): the camera's place that the positions are relative to, the rest of the picture's jitter and the drawn triangles'
// own normals, at the block's end (rt_eye). An older helper would take places from the eye for places in the world: refused.
// v46 (R-2536): the whole list of torches in its own mapping, its length and the scene's middle grey at the block's end
// (rt_light_total).
// v64 (R-2411; no bytes, as v38): NVIDIA's ReSTIR PT in the helper (RT_UNIFIED_PATHS). A helper before it is refused, it would run
// the older unified GI.
// v65: the world place of the origin that frame generation's camera is given around, at the block's end (fg_world).
// v66 (no bytes): lights of the kind RT_LIGHT_REAL. An older helper would light them by the game's curve or lose those out of reach:
// refused.
// v67 (R-2545): the sun's share of each pixel out of the torches' memory, at the block's end (rt_sun_share).
// v68: the smoke's nested maps seen from the sun, for the fog, at the block's end (rt_smoke_map).
// v69 (R-2671): FSR's masks for what is see-through, at the block's end (fsr_masks).
// v70 (no bytes in the block, R-2514): a new cluster set's data ends with its first pose (RT_SET_POSES_VERSION). An older helper
// would read a set's end short.
// v71: the finished picture's distortion field for frame generation, at the block's end (fg_haze).
// v72 (R-2409): the late request's four textures and rows (rt_late_depth), at the block's end.
// v73 (R-2735): which of last frame's bodies each soldier and each moving thing is, at the block's end (rt_bodies_texture).
// v74 (R-2786): an alpha-tested draw names its mask (RT_MASK_*) where it had an atlas slice, with its own
// cut-off at the block's end (rt_capture_cutoffs). A slice read as a mask would be another texture's: a helper of this version traces
// nothing for an older add-on, and says so.
// v75 (R-2522): the store of torch light in space for smoke, at the block's end (rt_volume_light). Builds with 64 slices called it v73:
// such a helper does not count them and would write past the 48, so the number is a new one.
// v76 (R-2059): the G-buffer's specular F0, at the block's end (specular_f0).
// v77 (R-2386): the materials of the placed draws, at the block's end (rt_vertex_values) and in the mapping <name>_materials.
// v78 (no bytes, R-2806): the add-on takes the battle fog's mark (rt_battle_fog.hlsli) away when the fog is gone, and the helper dims
// a real torch by the fog between it and what it lights. An older helper would leave the torch as bright as through clear air: refused.
// v79 (R-2824): the mean and the spread of a river's waves in each pixel, at the block's end (rt_water_lobe).
// v80 (no bytes): the two albedo guides are R11G11B10_FLOAT, NVIDIA's RTXPT's format, where they were R8G8B8A8_UNORM. An older helper
// would read them through views of the old format.
// v81 (R-3078): Ray Reconstruction's own diffuse albedo guide where surfaces glow, at the block's end (rr_diffuse_albedo).
// v82 (R-2535): an empty set that another one follows, at the block's end (set_exchange).
// v83: the pixels' places in textures that take turns, at the block's end (rt_places).
// v84 (R-3017): what the helper has no room for among the still meshes, at the block's end (rt_room).
// v85 (no bytes, R-2783): the colour, and the picture before what is see-through with it, may be R11G11B10F. An older helper would read
// them as RGBA16F: refused.
// v86 (R-2386): the ground's material at a ray's hit, at the block's end (rt_ground_sums), with the campaign's fog of war (R-2670).
// v87 (R-2930): the store's light without its shadows and the torches each set was lit by, at the block's end (rt_volume_all).
// v88 (no bytes): a smoke capture's corners can hold the particles' pictures (RT_SMOKE_CARDS). An older helper would read them as
// discs: refused.
// v89 (R-2991): the sun's share in the smoke's store of light, or in one of its own, at the block's end (rt_volume_sun_frame), and the
// brightness of the smoke in reflections (rt_smoke_brightness).
// v90 (R-2408): NVIDIA's fog march and the torches that Torch and Fire Shadow Range leaves out, for the fog, at the block's end
// (rt_fog_march, rt_air_lights).
// v91 (R-2412): the Light Bounce's Strength for the helper, at the block's end (rt_bounce_strength).
// v94 (R-2386): the surfaces of what moves, behind the placed draws' in <name>_materials, whose layout changes with it, and
// the values of its corners, at the block's end (rt_moving_values).
// v95: no block has it (another branch's number).
// v96 (R-2586): what the helper lays over Ray Reconstruction's two colour guides behind what the mirrors show in them, at the block's end
// (rr_last_guides).
// v97 to v99: no block has them (other branches' numbers).
// v100 (R-2402): the HUD's own opacity for frame generation, at the block's end (fg_hud_alpha).
// v101 to v104: no block has them (other branches' numbers).
// v105 (R-2987): the corners' values of meshes that stand in the scene without them, at the block's end (rt_added_corners).
// v106 (no bytes, R-2757): from which roughness on a surface gets no reflection ray of its own (RT_REFLECTION_LIMIT_SHIFT).
// v107 (R-2638): Smooth Shadow Edges, at the block's end (rt_smooth_edges); two corners of a sprite soldier's card hold numbers in place of
// their UVs (RT_STANDING_CARDS). An older helper would cut his shadow by them: refused.
// v108: no block has it (another branch's number).
// v109 (no bytes, R-3741): the helper's last guide pass may lay RTX Remix's roughness factor over the shine guide (RR_LAST_ROUGHNESS). An older
// helper would leave it out in the frames whose mirrors it paints, and the picture would change with them: refused.
// v110 (no bytes, R-2522): with real torches (RT_LIGHT_REAL) the store of torch light holds their whole light, from the light cells. An older
// helper would leave it dark: refused.
// v111 (R-3372): the bounced light on the solid late surfaces, its two textures in and one out, at the block's end (rt_late_material).
// v112 (no bytes, R-3372): a late request may ask that light also where Ray Reconstruction does not run, and gets it with a denoiser of its
// own behind it. An older helper would answer with the noise as it is: refused.
// v113 (R-3372): the traced reflection on the solid late surfaces, at the block's end (rt_late_reflection).
// v114 (R-3372): the path-traced torches on them, at the block's end (rt_late_torches).
// v115 (no bytes, R-3372): a DI request may ask the torches' light in its two parts (RT_DI_PARTS). An older helper would answer with the sum,
// which the addon's draw then reads as parts: refused.
// v116: the soldiers' corners, the placed draws' rows and the smoke's squares in buffers that the game streams into and the helper reads (RtPiece), at
// the block's end (rt_pieces).
// v117: no block has it here (another branch's number).
// v118 (R-3373): the light of the half see-through leaves and grass that the game mixes into its picture, at the block's end (rt_see_through).
// v119 (R-3373): the corners of those leaves and grass as this frame draws them, at the block's end (rt_layer_corners).
// v120 (no bytes, R-2386): Water in Bounced Light's bit in the paths' and the reflections' requests (RT_RESTIR_WATER_BENT, RT_REFLECTION_WATER_BENT).
// v121 (no bytes, R-3318): Light Reuse in New Areas' bit in the paths' request (RT_RESTIR_PT_FALLBACK).
constexpr uint32_t VERSION = 121;
constexpr uint32_t RT_PT_FALLBACK_VERSION = 121;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_WATER_BENT_VERSION = 120;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_LAYERS_VERSION = 119;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_SEE_THROUGH_VERSION = 118;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_PIECES_VERSION = 116;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_PLACES_VERSION = 83;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t SET_EXCHANGE_VERSION = 82;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_WATER_LOBE_VERSION = 79;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_BOUNCE_STRENGTH_VERSION = 91;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t SMOOTH_EDGES_VERSION = 107;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t MASKS_VERSION = 74;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t MATERIALS_VERSION = 77;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t ROOM_VERSION = 84;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t GROUND_VERSION = 86;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t MOVING_VERSION = 94;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t FG_HUD_ALPHA_VERSION = 100;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t ADDED_CORNERS_VERSION = 105;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_FOG_MARCH_VERSION = 90;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_REFLECTION_LIMIT_VERSION = 106;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RR_LAST_GUIDES_VERSION = 96;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_LATE_BOUNCE_VERSION = 111;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_LATE_REFLECTION_VERSION = 113;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_LATE_TORCHES_VERSION = 114;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_TORCH_PARTS_VERSION = 115;  // its own landing's number; a later one moves VERSION alone
// The helper still answers addons of this version (v20 grew RT_CAPTURES, RT_DRAWN and RT_PLACEMENTS in place: older
// addons' blocks no longer match).
constexpr uint32_t OLDEST_VERSION = 20;

// "RENODX_TW_BRIDGE=083;": VERSION in every program built with this header, for the release tools (they refuse a helper and an addon
// of two builds). Nothing reads it here: `used` keeps it in the file.
static_assert(VERSION < 1000);
[[gnu::used]] inline constexpr auto VERSION_MARK = [] {
  auto mark = std::to_array("RENODX_TW_BRIDGE=000;");
  mark[17] = static_cast<char>('0' + VERSION / 100);
  mark[18] = static_cast<char>('0' + VERSION / 10 % 10);
  mark[19] = static_cast<char>('0' + VERSION % 10);
  return mark;
}();

// Ray tracing (v4, rt_scene.hpp / dlaa_helper/rt_d3d12.hpp): the captured triangles' world positions, RT_TRANSFER_WIDTH
// per row of the shared vertex texture (RT_TRANSFER_HEIGHT rows; 4096 since the units' and the terrain's shares were
// full in a battle, 5120 with swaying trees, 8192 since city walls were left out in a 4x battle; a helper of either
// height reads the rows an addon fills); new captures and drawn meshes a frame at most (v20: 1024 and 16384, from 256
// and 8192: Constantinople's grass shadows flickered, ATN 2026-11-01; a grass draw that is not placed takes a capture,
// what did not fit changed every frame).
constexpr uint32_t RT_TRANSFER_WIDTH = 4096;
constexpr uint32_t RT_TRANSFER_HEIGHT = 8192;
constexpr uint32_t RT_CAPTURES = 1024;
constexpr uint32_t RT_DRAWN = 16384;
// The leaves' opacity masks (v6 to v73): an R8 texture array of RT_ATLAS_SLICES slices RT_ATLAS_SIZE square.
constexpr uint32_t RT_ATLAS_SIZE = 512;
constexpr uint32_t RT_ATLAS_SLICES = 256;
// Shared::rt_smoke_map (v68): texels across a map and layers, 1 + 4 maps x 128 slices / 2 (smoke_map_read.hlsli SmokeLayer:
// smoke_map.hpp's step Low, 67 MB); Shared::rt_smoke_views' texels, 4 a map.
constexpr uint32_t RT_SMOKE_MAP_SIZE = 256;
constexpr uint32_t RT_SMOKE_MAP_LAYERS = 257;
constexpr uint32_t RT_SMOKE_VIEW_TEXELS = 16;
// The game's environment for the reflections (v37, Shared::rt_environment): its faces' largest size, the campaign map's cube whole [NV: RTX
// Remix rtx_options.h:1273 skyProbeSide 1024; RTXPT 1.9.0 EnvMapBaker.cpp:398-399: 1024 or 2048, baked from the picture's first level].
constexpr uint32_t RT_ENVIRONMENT_SIZE = 1024;
// Local lights' shadows (v9): at most this many lights a request (a bit each in the lit mask); v31: RT_ALL_LIGHTS, each
// 8 x 8 tile of the mask its own RT_MAX_LIGHTS (their list in the mask's rows from rt_light_tile_row on).
constexpr uint32_t RT_MAX_LIGHTS = 32;
constexpr uint32_t RT_ALL_LIGHTS = 128;
// The whole list of torches (v46): every torch the game drew and those it left out behind the camera (kept_lights.hpp), in the
// mapping <name>_lights; `rt_light_flags`: the list is whole (false: the mapping is missing).
constexpr uint32_t RT_LISTED_LIGHTS = 32768;
constexpr uint32_t RT_LIST_WHOLE = 1;
// v75, Smoke Light or Fog Light with fewer torches than "All": the whole list is there for the smoke's store and the fog march alone.
constexpr uint32_t RT_LIST_SMOKE = 2;
struct RtLight {
  float place[3];
  float reach;
  float colour[3];
  uint32_t kind;  // RT_LIGHT_SMOOTH, RT_LIGHT_LINEAR, beside it RT_LIGHT_REAL
};
static_assert(sizeof(RtLight) == 32);
// The lit mask's tiles (v31): a tile's RT_MAX_LIGHTS lights a byte each (RT_NO_LIGHT past the last), its eight words at
// column tile x * 4 + (word & 3), row rt_light_tile_row + tile y * 2 + (word >> 2); the mask that many rows taller.
constexpr uint32_t RT_LIGHT_TILE = 8;
constexpr uint32_t RT_NO_LIGHT = 0xFF;
constexpr uint32_t LightTileRows(uint32_t height) { return ((height + RT_LIGHT_TILE - 1) / RT_LIGHT_TILE) * 2; }
// Shared::rt_light_kinds (v32): the falloff of the game's point-light shader that drew each sent light, over its distance
// d and reach r.
constexpr uint8_t RT_LIGHT_SMOOTH = 0;  // (1 - d / r)^2 (older addons: every light)
constexpr uint8_t RT_LIGHT_LINEAR = 1;  // 1 - d / r
// A bit beside the falloff's (kinds 8 and 9; bits 1 and 2 are R-1639's): the light is a real one, RTX Remix's sphere light fitted
// to that falloff (torch_falloff.hlsli).
constexpr uint8_t RT_LIGHT_REAL = 8;
// Another (no bytes and no version of its own: an older helper leaves it out): the game hung this light's fire on a mesh: a building, a
// barricade, a ship, a tree. That mesh's burning triangles then give its light where paths land (rt_fire_lights.hlsl).
constexpr uint8_t RT_LIGHT_OF_FIRE = 128;
// Another bit beside them (no bytes and no version of its own: an older helper reads neither the bit nor the w): a light for its
// shadow alone, a spot light whose cone only the game's shader knows. Its sent colour is 0, so the paths, the fog and the torch
// lists take no light of it; the colour's w is its brightness, by which Importance-Sampled Torch Shadows pick its ray
// (rt_lights.hlsli PickWeight). Without the bit such a light was never picked and its shadow stood still.
constexpr uint8_t RT_LIGHT_SHADOW_ONLY = 16;
// Shared::rt_di_flags (v32, the addon's; helpers from PT DI step 4c on): Path-Traced Torch Light, NVIDIA's RTXDI lighting
// the listed torches of each pixel that reaches more than four, with the whole list (RT_LISTED_LIGHTS) those of every pixel; their
// mask words 0, the addon adds the helper's light at
// the point lights' draw. The addon's rules with it:
// - Only with a denoiser in the helper: Ray Reconstruction, or NVIDIA's NRD by RT_DI_NRD (the addon's gate: without either the
//   helper runs it too, the lights at their centres), and only when the DI request answered rt_di_ok with RT_DI_OK_LIGHTS.
// - v35: the trace request decides the DI pixels (their mask words 0, the tiles' members); the DI request of the same frame
//   (`rt_request` 4, after the light surface's pack) runs the passes into the DI textures. A DI request whose frame's trace
//   decided none (another frame or size, no trace), or with `rt_di_flags` 0, runs no pass and is still answered (value + 1).
//   Helpers v32-v34 ran the passes in the trace request; a v35 helper honours RT_DI_LIGHTS from v35 blocks only.
// - After a lowdef light draw no DI is asked for 5 frames (torch_di.hpp LOWDEF_FRAMES): DI shades every listed light as highdef, too
//   bright in DI pixels where lowdef's saturate(lit x ssao) clips, mostly in SDR.
// - The light surface (rt_light_surface): RGBA32_UINT, made with UAV access, at least the set's render size (a read past
//   it is 0: no DI surface, the pixel's word 0 with no DI light, black where torches crowd). Its w: the light model in the low byte,
//   and 0x100 on cloth and sails that light goes through (material_id.hlsli LIGHT_SURFACE_SHEET; older helpers do not read it). The DI textures
//   (rt_di_light): made with UAV access, R11G11B10_FLOAT or R16G16B16A16_FLOAT, at least the render size too.
// - The three handles are SharedSet's: Publish writes them every set (0: none, so PublishEmptySet's Publish({}) zeroes
//   them), and they are in Prepare's `transferred` (an unread set's are closed in the helper by CloseInHelper).
// - DI pixels get no Screen-Space Shadows contact shadow (sss_bend clears mask bits; theirs is 0 already): a seam can
//   show between DI and exact pixels (a 4d look line).
constexpr uint32_t RT_DI_LIGHTS = 1;
// The unified path tracing mode (unified_pt.md section 7 "Signalling", A9.2, A10.1; flag values, no bytes; helpers before U1
// ignore them; add-ons send them from RT_UNIFIED_PATHS on: ReSTIR PT, R-2411). Each request's word carries its own
// stream's mode bit (below: RT_RESTIR_UNIFIED, RT_REFLECTION_UNIFIED). The helper runs the mode only where the selected
// route's pipelines are ready (rt_di_ok RT_DI_OK_UNIFIED); until then, and with no route, the hybrid runs.
// - RT_DI_UNIFIED: the mode, this frame (the trace request).
// - RT_DI_RESET: the camera cut (or a replay jumped) since the last trace, whatever else is asked (A10.1's first row, and
//   SHaRC's cache, every denoiser's history, the AO's and the lights' kept bits start again [NV: dxvk-remix
//   rtx_context.cpp:423, :444, :1965]; the upscale request's `reset` is the last
//   upscale's when a trace request is read, so the trace request carries its own; a load is the helper's own gap event).
//   [DLSS Programming Guide 3.13
//   "Scene Transitions" (the DLSS-RR Integration Guide 3.8 sends there): the reset on the first frame after a major
//   transition only; wrong resets show as temporal flicker.] A row the helper cannot tell from the frame's content (Torch
//   and Fire Light in the Light Bounce on or off) is the addon's to signal, as this one.
// - RT_DI_UNIFIED_RR / RT_DI_UNIFIED_FRR: the denoiser route (A9.2): Ray Reconstruction, or FSR Ray Regeneration; neither:
//   NRD; both: never sent (NRD). RT_DI_UNIFIED_RR only with RT_RECONSTRUCTED; RT_RECONSTRUCTED without it: Ray
//   Reconstruction upscales the NRD route's frame (the RR -> NRD fallback). A route that cannot run falls back to NRD, NRD
//   to the hybrid (Rollback): the addon clears its bit. A route change between two frames that both ran the mode is a route
//   event (the denoiser's history reset, the reservoirs kept while their pages' count stays; NRD's gradient needs a third for the torches).
// - RT_DI_UNIFIED_HYBRID_*: that feature alone back to the hybrid (the trace request's: the primary rays and the sun, the
//   torch DI, the fog), the others stay in the mode; a change is that feature's mode event (on or off), not a route's.
// - RT_DI_UNIFIED_EXPECTED (the trace request; no version, a helper that does not know it ignores it): this battle's Light Bounces ask
//   ReSTIR PT (RT_RESTIR_PT_BOUNCE), or the whole mode will be asked once Ray Reconstruction has answered. Said from the very first trace
//   on, before any request did, so that what else wants the card's last memory waits for ReSTIR PT's (R-2987). Nothing else goes by it.
// Values proposed by U1 (ours: the design names the meanings, not the numbers); 256 kept for U6p's smoke fallback.
// - RT_DI_SUN (R-2545): the sun is one more light of the torches' memory. Sent with RT_DI_LIGHTS in both requests of a frame, the
//   trace's (every surface pixel gets a memory: RT_SUN_SHADOWS, RT_LOCAL_LIGHTS with the light mask, the light surface and the DI
//   textures, also by day with no torch, and rt_sun_share) and the DI request's (which runs it); in one of the two alone, or without what it
//   needs, no sun is in the memory (said once), RT_DI_OK_SUN stays clear and the game keeps its sun shadow. The same, unsaid, in a frame
//   without a second scene (RT_SCENE_KEEP_LAST: its row off, no room for it, or still being made). Not with RT_DI_NRD
//   (NRD's shadow denoiser can not clean a share above 1).
constexpr uint32_t RT_DI_UNIFIED = 2;
constexpr uint32_t RT_DI_RESET = 4;
constexpr uint32_t RT_DI_UNIFIED_RR = 8;
constexpr uint32_t RT_DI_UNIFIED_FRR = 16;
constexpr uint32_t RT_DI_UNIFIED_HYBRID_PRIMARY = 32;
constexpr uint32_t RT_DI_UNIFIED_HYBRID_DI = 64;
constexpr uint32_t RT_DI_UNIFIED_HYBRID_FOG = 128;
constexpr uint32_t RT_DI_SUN = 512;
// NVIDIA's NRD on the torches' light (R-2412), without Ray Reconstruction [NV: RTXDI FullSample fdbd9b3 SceneRenderer.cpp:1131-1135,
// ShadingHelpers.hlsli:125-205: the direct light raw in the denoiser's two inputs, the paths' added to it, one
// REBLUR_DIFFUSE_SPECULAR for both].
// - RT_DI_BEFORE_BOUNCE, in a DI request: this frame's Light Bounce request follows, at the render size: the torches' light waits
//   for it, that request adds its own and cleans the sum. The bounce then holds the torches' matte light over the Strength, and
//   rt_di_light[0] their shine. A Light Bounce that can not take it cleans the torches alone.
// - RT_DI_NRD, in the trace request and in the DI request of the same frame: NRD cleans these torches, so every surface pixel gets
//   a memory. In one of the two alone it does nothing (said once). Refused (RT_NRD_OFF_PAIR) in the DI request: the finished light, as
//   without it; from then on, or refused in the trace request already: none of it, RT_DI_OK_LIGHTS clear, until the textures are made again.
//   Not with RT_DI_SUN: the sun stays out, RT_DI_OK_SUN clear.
constexpr uint32_t RT_DI_BEFORE_BOUNCE = 2048;
constexpr uint32_t RT_DI_NRD = 4096;
constexpr uint32_t RT_DI_UNIFIED_EXPECTED = 16384;
// Torch light for smoke, the store of light in space (v75, a trace request's; R-2522): the helper writes one of the two sets of
// Shared::rt_volume_light, the one `rt_frame` & 1 names, and answers that frame's number in rt_volume_frame when it records the
// pass. A steady request is recorded after the add-on draws with it, and only once its slot is free: several frames later while the
// game is ahead of the graphics card (up to 3 frames [MS: IDXGIDevice1::SetMaximumFrameLatency, the default]). So the add-on takes
// an answer for a promise while it is younger than 8 frames, RTX Remix's window for what comes late from another thread with its
// frame's number: kMaxFramesInFlight x 2 [NV: dxvk-remix a437ee8 rtx_objectpicking.cpp:28-31, rtx_utils.h:50]; a broken promise reads
// the light that set was written with last. With real torches (RT_LIGHT_REAL, v110) the set holds their whole light, out of the light cells of
// rt_fog_cells.hlsli, and rt_volume_torches is not written; no memory for those cells: no answer.
constexpr uint32_t RT_DI_LIGHT_VOLUME_SMOKE = 1024;
// Torch Light Quality, three bits beside RT_DI_LIGHTS (no version of their own: an older helper ignores them): which of RTXDI's presets the
// torches' passes run, by rt_di_presets.hpp TorchQuality's numbers; 0: the torches' own set, as before the bits.
constexpr uint32_t RT_DI_TORCH_QUALITY_SHIFT = 16;
// Torch Lists, two bits beside RT_DI_LIGHTS (as those, no version of their own): how many torches each tile of the screen keeps for NEE-AT,
// which picks where RTXDI's passes do not; 0 Low, 1 High, 2 Ultra (rt_neeat_host.hpp NEEAT_LIST_SIZES).
constexpr uint32_t RT_DI_TORCH_LISTS_SHIFT = 19;
// The torches' light in two parts, a DI request's (RT_TORCH_PARTS_VERSION; R-3372): rt_di_light[0] the matte light without the material's colour,
// rt_di_light[1] the shine with its own, both light models in each, in place of a texture for each model; the matte light x the pixel's matte
// colour (tw_point_light.hlsli TwPointLightMatteColour) + the shine = the light those have without it. What is half see-through borrows the
// two apart [NV: RTX Remix a437ee8 composite_alpha_blend.comp.slang:52-70]. Under RT_DI_NRD too where the torches are cleaned alone; not
// with RT_DI_BEFORE_BOUNCE, whose Light Bounce takes the matte light (the bit does nothing there).
constexpr uint32_t RT_DI_PARTS = 2097152;
constexpr uint32_t RT_VOLUME_ANSWER_FRAMES = 7;  // the oldest answer taken
// NVIDIA's fog march (v90, a trace request's, with RT_FOG_SHADOWS; dlaa_helper/rt_fog_march.hlsl): the helper marches the fog into
// Shared::rt_fog_march and answers RT_DI_OK_VOLUME. Until RT_VOLUME_ANSWER_FRAMES requests in a row have run it, and in any request it
// does not run for, it makes the older pass's textures (rt_fog, rt_fog_lights) too: the add-on hears of either a few frames late.
constexpr uint32_t RT_DI_LIGHT_VOLUME = 8192;
constexpr uint32_t RT_VOLUME_VERSION = 75;  // its own landing's number; a later one moves VERSION alone
constexpr uint32_t RT_SMOKE_TORCHES_VERSION = 87;  // its own landing's number; a later one moves VERSION alone
// The sun's share at the store's points (v89, a trace request's): beside the torches' light, or alone in arrays of two channels
// (R16G16_FLOAT). The helper answers in rt_volume_sun_frame, never in rt_volume_frame: an older helper leaves no share there.
constexpr uint32_t RT_DI_LIGHT_VOLUME_SUN = 32768;
constexpr uint32_t RT_VOLUME_SUN_VERSION = 89;  // its own landing's number; a later one moves VERSION alone
// Shared::rt_volume_torches, the torches a set of the store was lit by, for the smoke's own sum at its own place: four words a
// texel. Row 0: texel 0 the frame, the entries, the torches, 1 for a whole table; texel 1 the eye (x, y, z as float bits), 0; texel 2
// the ground grid's corner (x, z as float bits), 0, 0. Then, each from a row of its own, the grid's starts (dlaa_helper/
// rt_light_list.hpp MakeTorchGrid), the frame's list as it stands (RtLight, places from the eye, two texels each) and the grid's
// entries. rt_smoke_light.hlsli holds copies of the two rows (test/tw_smoke_light reads by them).
constexpr uint32_t RT_SMOKE_TABLE_WIDTH = 1024;
constexpr uint32_t RT_SMOKE_TABLE_HEIGHT = 192;
constexpr uint32_t RT_SMOKE_START_ROW = 1;
constexpr uint32_t RT_SMOKE_TORCH_ROW = 8;
constexpr uint32_t RT_SMOKE_ENTRY_ROW = 72;
constexpr uint32_t RT_SMOKE_ROW_WORDS = RT_SMOKE_TABLE_WIDTH * 4;
constexpr uint32_t RT_SMOKE_ENTRIES = (RT_SMOKE_TABLE_HEIGHT - RT_SMOKE_ENTRY_ROW) * RT_SMOKE_ROW_WORDS;
static_assert((RT_SMOKE_ENTRY_ROW - RT_SMOKE_TORCH_ROW) * RT_SMOKE_ROW_WORDS * sizeof(uint32_t) == RT_LISTED_LIGHTS * sizeof(RtLight),
              "the table holds the whole list");
// Shared::rt_volume_quality and rt_volume_auto: RTX Remix's four steps and its choice by the graphics card [NV: dxvk-remix a437ee8
// rtx_global_volumetrics.cpp:202-208, rtx_gpu_profile.cpp:176-233].
constexpr uint32_t RT_VOLUME_AUTO = 0;
constexpr uint32_t RT_VOLUME_LOW = 1;
constexpr uint32_t RT_VOLUME_MEDIUM = 2;
constexpr uint32_t RT_VOLUME_HIGH = 3;
constexpr uint32_t RT_VOLUME_ULTRA = 4;
// The store's reach behind the near plane in metres [NV: a setting of each game (.h:106), to be raised where the store ends inside the
// picture; 800: Attila's smoke].
constexpr float RT_VOLUME_RANGE = 800.f;
// The store's cells across and down and its slices at `quality` (not Auto): one cell for 32, 32, 16 or 8 render pixels each way. Low is RTX
// Remix's own [NV: the same .cpp:202-208, 32, 16, 8 or 4 pixels, always 48 slices, over 20 m; .cpp:211 asks for a choice a game]. The steps
// above it have 256 slices and fewer cells across [OURS OP-444: over 800 m a slice of 48 is 17 to 33 m thick where Attila's smoke stands,
// and lies through walls].
constexpr std::array<uint32_t, 3> VolumeCells(uint32_t quality, uint32_t width, uint32_t height) {
  const uint32_t pixels = (quality <= RT_VOLUME_MEDIUM) ? 32u : (64u >> (quality - 1));
  return {(width + pixels - 1) / pixels, (height + pixels - 1) / pixels, (quality <= RT_VOLUME_LOW) ? 48u : 256u};
}
// A camera's clip z over its view depth w (its registers' rows 0 to 3): z = slope x w + offset. {0, 0}: no camera.
constexpr std::array<double, 2> DepthLine(const float* view_projection) {
  const auto at = [&](size_t row, size_t column) { return double{view_projection[(row * 4) + column]}; };
  const double axis = (at(3, 0) * at(3, 0)) + (at(3, 1) * at(3, 1)) + (at(3, 2) * at(3, 2));
  if (axis <= 0.0) return {};
  const double slope = ((at(2, 0) * at(3, 0)) + (at(2, 1) * at(3, 1)) + (at(2, 2) * at(3, 2))) / axis;
  return {slope, at(2, 3) - (slope * at(3, 3))};
}
// Where the store begins, for the helper and the add-on alike: the near plane, the view depth at which clip z reaches the near end of
// the depth range (0; reversed: 1). 0: none inside the store.
constexpr float VolumeNear(const float* view_projection) {
  const auto [slope, offset] = DepthLine(view_projection);
  double near_plane = 0.0;
  if (offset > 0.0 && slope < 1.0) {
    near_plane = offset / (1.0 - slope);
  } else if (offset < 0.0 && slope > 0.0) {
    near_plane = -offset / slope;
  }
  return (near_plane < RT_VOLUME_RANGE) ? static_cast<float>(near_plane) : 0.f;
}
// The view depth where the depth range ends (1; reversed: 0): how far the fog march's ray into the sky goes. A far plane at infinity: 100 km.
constexpr float VolumeFar(const float* view_projection) {
  const auto [slope, offset] = DepthLine(view_projection);
  double far_plane = 1e5;
  if (offset > 0.0 && slope < 0.0) {
    far_plane = -offset / slope;
  } else if (offset < 0.0 && slope > 1.0) {
    far_plane = offset / (1.0 - slope);
  }
  return static_cast<float>((far_plane < 1e5) ? far_plane : 1e5);
}
// Shared::rt_di_ok (the helper's): a set of values, each reader tests its own with & (never rt_di_ok != 0). The trace request
// clears its own values at its start and sets them; the Light Bounce and reflections requests only OR theirs in, never clear
// (a plain store from either request would clear the other's bits). Close clears every value.
// - RT_DI_OK_LIGHTS (v35): the last DI request ran its passes. The DI request clears and sets only this value; the trace
//   request keeps it while it decides DI and clears it when it decides none (v32-v34: the trace request ran them). A decided
//   frame whose DI request never comes keeps the last one's value until then; a trace request that ends before it decides
//   (no visibility, a failed record) keeps it too. Read at a steady answer, the value is the previous DI request's (the
//   answer comes before the helper runs the request).
// - RT_DI_OK_UNIFIED: the trace request ran the unified primary (its route's pipelines ready): never without listed torches.
// - RT_DI_OK_UNIFIED_PATHS: the last Light Bounce request ran ReSTIR PT; that request alone sets and clears it (a trace
//   request without RT_DI_UNIFIED clears it too, but where the last Light Bounces asked RT_RESTIR_PT_BOUNCE: once two traces in a row
//   had none before them).
// - RT_DI_OK_UNIFIED_NO_ROOM: ReSTIR PT was asked and the card had too little free video memory for it; set and cleared where
//   _PATHS is. It is looked at again at a new set, in a new scene and when the mode is chosen again.
// - RT_DI_OK_UNIFIED_PAUSED: a GPU reset removed ray tracing's device in this game session: ReSTIR PT stays off until the game
//   restarts. The helper adds it to every request's answer.
// - RT_DI_OK_UNIFIED_MADE, RT_DI_OK_UNIFIED_NEVER (no version; an older helper says neither): ReSTIR PT's pipelines are there, or it can
//   never run in this helper (one of them could not be made, or the card lacks its formats). Neither: they are on their way, or nobody
//   asked yet. Each Light Bounce request that asks it writes both, whatever its resolution; a trace request keeps them.
// - RT_DI_OK_MEMORY_SHORT: the graphics card's memory is full, or was in the last ten seconds (ShortMemory); RT_DI_OK_LOW_MEMORY: the card has
//   8 GB or less. The helper adds both to every request's answer; an older one never sets them.
// - RT_DI_OK_SUN (v67): the last DI request wrote rt_sun_share; cleared, set and kept as RT_DI_OK_LIGHTS. Only then K may stand in
//   the game's sun draw.
// - RT_DI_OK_RAY_REGENERATION, _INSIDE and _STOPPED are AMD FSR Ray Regeneration's (R-2413), the helper's library's and no
//   request's: neither the trace request's clear nor Close touches them. _INSIDE is written into the block around each call into
//   AMD's code, from any thread, so every other writer keeps it as it finds it. On another card none is ever set.
// - RT_DI_OK_VOLUME (v90): the last trace request ran the fog march (RT_DI_LIGHT_VOLUME) into rt_fog_march.
// - RT_DI_OK_NO_SORTING, RT_DI_OK_NO_MICROMAPS (no version; an older helper says neither, nor one whose ray tracing has no device yet): what this card
//   and driver can not, no request's:
//   neither the trace request's clear nor Close touches them. Sorted rays (Shader Execution Reordering) and opacity micromaps.
// - RT_DI_OK_SHORT_HISTORY: last frame's scene is asked for (RT_SCENE_KEEP_LAST and lights that need it) and the card has too little free
//   video memory for it. The trace request alone sets and clears it, where it decides, and keeps it at its start.
// - RT_DI_OK_BODIES (no version; an older helper never says it): ReSTIR PT keeps its points as triangles of their bodies and reads
//   rt_bodies_texture and what follows it. The trace request alone sets and clears it, at its start; without it the add-on writes no answers.
// - RT_DI_OK_LAST_CORNERS (no version; an older helper never says it): ReSTIR PT asks last frame's scene, which stands or is on its way, so the
//   corners of two scenes are wanted in turn (rt_piece_set). The trace request alone sets and clears it, where it decides about that scene.
// The later values are the design's, each defined by its step: 4 column lists written, 8 smoke shadows written, 64 guided paths ran (the bounce request's, PG). 1u << 31: a CONTROL helper's
// test bit (rt_d3d12.hpp UNIFIED_PT_CONTROL, tests only), never a player's.
constexpr uint32_t RT_DI_OK_LIGHTS = 1;
constexpr uint32_t RT_DI_OK_UNIFIED = 2;
constexpr uint32_t RT_DI_OK_UNIFIED_PATHS = 128;
constexpr uint32_t RT_DI_OK_SUN = 1024;
constexpr uint32_t RT_DI_OK_SHORT_HISTORY = 2048;
constexpr uint32_t RT_DI_OK_VOLUME = 4096;
constexpr uint32_t RT_DI_OK_UNIFIED_NO_ROOM = 16384;
constexpr uint32_t RT_DI_OK_UNIFIED_PAUSED = 32768;
constexpr uint32_t RT_DI_OK_UNIFIED_MADE = 524288;
constexpr uint32_t RT_DI_OK_UNIFIED_NEVER = 1048576;
constexpr uint32_t RT_DI_OK_LAST_CORNERS = 2097152;
constexpr uint32_t RT_DI_OK_NO_SORTING = 8388608;
constexpr uint32_t RT_DI_OK_NO_MICROMAPS = 16777216;
constexpr uint32_t RT_DI_OK_BODIES = 33554432;
constexpr uint32_t RT_DI_OK_MEMORY_SHORT = 131072;
constexpr uint32_t RT_DI_OK_LOW_MEMORY = 262144;
constexpr uint32_t RT_DI_OK_RAY_REGENERATION = 16;           // it can run on this card and driver
constexpr uint32_t RT_DI_OK_RAY_REGENERATION_INSIDE = 256;   // AMD's code is running now: a helper that ends with it stopped there
constexpr uint32_t RT_DI_OK_RAY_REGENERATION_STOPPED = 512;  // it stopped an earlier helper or the graphics card: NRD, until the row moves
// Shared::rt_restir_flags (v32, a Light Bounce request's; the next trace reads the paths' reach out of it, RT_RESTIR_UNIFIED_RANGE_SHIFT,
// for the sky in the torches' memory): Ray Reconstruction's decorrelation; the unified mode's GI stream (helpers from U1 on), and that
// stream alone back to the hybrid. 8 is path guiding's (RT_RESTIR_GUIDE, restir_pg.md): kept free. COMPATIBLE, older ReSTIR GI's
// neighbours, is gone: read by helpers of bridge 109 and before alone. The bit is never used again.
constexpr uint32_t RT_RESTIR_COMPATIBLE = 1;
constexpr uint32_t RT_RESTIR_DECORRELATE = 2;
constexpr uint32_t RT_RESTIR_UNIFIED = 4;
constexpr uint32_t RT_RESTIR_UNIFIED_HYBRID = 16;
// Bounce History Check: gone, RTXDI's own passes check nothing again; read by helpers of bridge 109 and before alone. The bits are never
// used again.
constexpr uint32_t RT_RESTIR_HISTORY_RTXDI = 32;
constexpr uint32_t RT_RESTIR_HISTORY_KAJIYA = 64;
// With RT_PATH_SHARC, Radiance Cache Depth 3 (Experimental; older helpers ignore it: depth 2): SHaRC's update carries its
// light back along 3 path vertices with cache resampling from depth 2, RTXPT 1.9.0's pair (SharcBindings.hlsli:23-26),
// not SHaRC's default depth 2 (SharcCommon.h:94-99); the same buffers.
constexpr uint32_t RT_RESTIR_SHARC_DEPTH_3 = 128;
// With RT_PATH_SHARC, Radiance Cache Updates (R-3266): how many surfaces SHaRC's update adds to the cache in a frame, RTX Remix's High and
// Medium [NV: dxvk-remix rtx_spatially_hashed_radiance_cache.cpp:104-131]. Neither bit, and every older helper: a path a 4 x 4 block, its Ultra.
constexpr uint32_t RT_RESTIR_SHARC_RECORDS_65536 = 524288;
constexpr uint32_t RT_RESTIR_SHARC_RECORDS_32768 = 1048576;
// With RT_RESTIR_UNIFIED or RT_RESTIR_PT_BOUNCE, read by ReSTIR PT alone (R-2411), two bits each, 0 NVIDIA's default: its preset (0 Medium, 1 Fast,
// 2 Ultra [NV: RTXDI FullSample UserInterface.cpp:364-426, the default UserInterface.h:215]) and how far its rays reach (0 no
// limit, NVIDIA's; 1 100 m, 2 50 m, 3 25 m). An end for the rays is NVIDIA's too [NV: KickstartRT 1.0.0 KickstartRT_inl.h:546
// maxRayLength]. [OURS OP-284: the bits' numbers and the three stops]
constexpr uint32_t RT_RESTIR_UNIFIED_QUALITY_SHIFT = 8;
constexpr uint32_t RT_RESTIR_UNIFIED_RANGE_SHIFT = 10;
// The Light Bounce alone by NVIDIA's ReSTIR PT, everything else the hybrid's (R-2801); RT_RESTIR_UNIFIED_QUALITY / _RANGE count for it too.
// A helper that does not know it runs the request's other bits: today's form.
constexpr uint32_t RT_RESTIR_PT_BOUNCE = 32768;
// With RT_PATH_AMBIENT, two bits: the sky the paths' rays bring, baked into a map (rt_env.hlsli). 0: no map, the game's ambient by direction
// as before; 1: Game's Look, the map fitted to the game's six ambient colours; 2: NVIDIA's, the game's own sky cube, from slices 0 to 5 of
// `rt_environment` (rt_environment_size and _count in the same request; without them the helper takes 1), as it is or, with
// RT_REFLECTIONS_FOG and the cube the fog reads (slices 6 to 11), through the game's fog. The frame's reflections follow the Light
// Bounce's, and a DI request with RT_DI_SUN, which comes before it, the last one's with its own size and count. Older helpers ignore them.
constexpr uint32_t RT_RESTIR_SKY_FORM_SHIFT = 17;
// With RT_PATH_TRACING: the Rays step's one ray (Attila 64), not Path Tracing at 0 Bounces: neither the firefly filter nor the roulette
// [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl:111-161]. Older helpers ignore it.
constexpr uint32_t RT_RESTIR_ONE_RAY = 2097152;
// With RT_PATH_SHARC, Leaves Share Cells (Experimental): the leaves of a cell in one entry, whichever way they face, NRD-Sample's form
// (dlaa_helper/rt_sharc_bits.h SHARC_LEAVES_ONE_CELL). Older helpers ignore it: by their triangle.
constexpr uint32_t RT_RESTIR_SHARC_LEAVES_ONE_CELL = 4194304;
// With RT_PATH_SHARC, three bits: `rt_bounce` holds a picture of the light cache this frame, alpha 0 (dlaa_helper/rt_sharc_bits.h
// SHARC_VIEW_CELLS to SHARC_VIEW_LIGHT; 0: none, the light). Older helpers ignore them: the light.
constexpr uint32_t RT_RESTIR_SHARC_VIEW_SHIFT = 23;
// With RT_PATH_SHARC, Radiance Cache Form, two bits: whose numbers the light cache runs with, each NVIDIA program's set whole (the helper
// has them; the scale, the depth and the records come from the add-on). 0, and every older helper: RTX Remix's.
constexpr uint32_t RT_RESTIR_SHARC_FORM_SHIFT = 27;
constexpr uint32_t RT_SHARC_FORM_GUIDE = 1;
constexpr uint32_t RT_SHARC_FORM_RTXPT = 2;
// With RT_RESTIR_UNIFIED or RT_RESTIR_PT_BOUNCE: ReSTIR PT without caustics, the light that smooth surfaces throw onto matte ones [NV:
// Falcor 759aad0 PathTracer.h:177 disableCaustics, off by default]. Older helpers ignore it.
constexpr uint32_t RT_RESTIR_NO_CAUSTICS = 1u << 26;
// With RT_PATH_TRACING or ReSTIR PT, and the hits' materials: water is a surface of the paths, which mirrors or bends them [NV: RTX Remix a437ee8
// rtx_options.cpp:434, :492, :514, her Ultra]; else they go straight through it, as in her other levels. Older helpers know no water in the rays.
constexpr uint32_t RT_RESTIR_WATER_BENT = 1u << 29;
// With RT_RESTIR_UNIFIED or RT_RESTIR_PT_BOUNCE: where no place of the last frame fits, ReSTIR PT's temporal pass takes the path that lay at the
// same pixel [NV: RTXDI ReSTIRPT.cpp:79 enableFallbackSampling, on there]; else it takes none [NV: her box, FullSample UserInterface.cpp:1299;
// Falcor 759aad0 TemporalResampling.cs.slang:107-114]. From an older addon: by the preset (dlaa_helper/rt_pt_host.hpp SetPtQuality).
constexpr uint32_t RT_RESTIR_PT_FALLBACK = 1u << 30;
// (Attila 64's, helpers with RTXPT's preset table; older ones ignore it) The Light Bounce's own paths under Ray Reconstruction
// take the share of the pixels that trace a frame and the first ray's numbers from the DLSS mode, as RTXPT's presets do.
constexpr uint32_t RT_RESTIR_PRESET_PATHS = 65536;
// The helper this header is built with has ReSTIR PT (R-1865). Off, the add-on asks for none of the unified mode: its helper would
// run the older unified GI.
constexpr bool RT_UNIFIED_PATHS = true;
static_assert(!RT_UNIFIED_PATHS || VERSION > 46, "ReSTIR PT needs a VERSION of its own: a v46 helper would run the older unified GI");
// Placed draws (v14) a frame at most, besides the new captures (v20: 16384).
constexpr uint32_t RT_PLACEMENTS = 16384;

// One of the add-on's shared buffers (v116, rt_pieces.hpp): its legacy handle, which holds nothing alive and is never closed, its room in corners (or
// rows' texels) of 16 bytes and its number, never given twice (0: no buffer). A draw's place is its piece << RT_PIECE_SHIFT + its first corner; pieces 0
// and 1 are the helper's own, rt_pieces[i] is piece i + RT_FIRST_PIECE. A draw never crosses two pieces.
struct RtPiece {
  uint64_t handle = 0;
  uint32_t corners = 0;
  uint32_t number = 0;
};
constexpr uint32_t RT_PIECES = 31;
constexpr uint32_t RT_FIRST_PIECE = 2;
constexpr uint32_t RT_PIECE_SHIFT = 26;
constexpr uint32_t RT_PIECE_CORNER = (1u << RT_PIECE_SHIFT) - 1u;
constexpr uint32_t RT_NO_ROWS = 0xFFFFFFFFu;  // rt_compact_rows, rt_capture_rows: 0 is a place
// The test of a new device (rt_piece_test): what stands in each word of its buffer `number`, and rt_piece_answer = the first one's number <<
// RT_PIECE_ANSWER_SHIFT + which of the two the helper reads right.
constexpr uint32_t RT_PIECE_TEST_BYTES = 65536;
constexpr uint32_t RtPieceTestWord(uint32_t word, uint32_t number) { return (word + (number << 16)) * 0x9E3779B1u; }
constexpr uint32_t RT_PIECE_ANSWER_SHIFT = 2;
constexpr uint32_t RT_PIECE_READS = 1;
constexpr uint32_t RT_PIECE_READS_SMOKE = 2;

// A draw captured this frame (its key, its triangles' vertices in the vertex texture) or drawn this frame (key only).
struct RtCapture {
  uint64_t key = 0;
  uint32_t first_vertex = 0;
  uint32_t vertex_count = 0;
  uint32_t flags = 0;      // RT_TERRAIN, RT_DYNAMIC, RT_FOLIAGE, RT_INSTANCED
  // v10, with RT_INSTANCED. Of a dynamic one without it: the triangles of each drawn thing in it, at most 65,535 (a rope, a soldier: all
  // alike in one capture), so that no cluster holds two of them (rt_cluster_places.hpp ThingTriangles). 0: not told, as an older add-on's; an
  // older helper does not read it.
  uint32_t instances = 0;
};
// An alpha-tested draw's mask (v74): the game's own texture by its id (hit_textures.h; 0: none), the channel its shader tests,
// whether it keeps what is at or below the cut-off (else at or above) and its sampler's address modes (rt_material_forms.h
// MaterialAddress). Before v74 the same words held an atlas slice.
constexpr uint32_t RT_MASK_ID = 0xFFFF;
constexpr uint32_t RT_MASK_CHANNEL_SHIFT = 16;  // two bits
constexpr uint32_t RT_MASK_KEPT_BELOW = 1u << 18;
constexpr uint32_t RT_MASK_ADDRESS_U_SHIFT = 19;  // two bits each
constexpr uint32_t RT_MASK_ADDRESS_V_SHIFT = 21;
constexpr uint32_t RT_MASK_REWRITTEN = 1u << 23;  // the game wrote it after its first capture: alpha-tested alone, no micromap (as RTX Remix)
// Terrain: only in frames that draw it (its older levels of detail would shadow this one). Dynamic (units): captured
// every frame, in that frame's scene only. Foliage (leaves): alpha-tested against its opacity mask (the vertex
// texture's w its UV as two halves, rt_capture_slices its mask).
constexpr uint32_t RT_TERRAIN = 1;
constexpr uint32_t RT_DYNAMIC = 2;
constexpr uint32_t RT_FOLIAGE = 4;
// Instanced (v10): the vertices are the draw's first instance's; its `instances` instances' world rows follow them (four
// texels each: rows 0-2 acting on (position, 1), a fourth unused). The helper builds one BLAS and places it once per
// instance (each instance's rows times the first one's inverse). v14: keyed by the draw's geometry alone, `instances`
// from 1, placed where its draws put its instances (this capture's rows, then RtPlacement's); the helper keeps each
// instance a while after its last draw (off-screen casters), but those of meshes drawn moving.
constexpr uint32_t RT_INSTANCED = 8;
// A placed draw (v14) whose BLAS the helper has: its instances' rows this frame in the vertex texture (as RT_INSTANCED's).
// The game repacks its per-instance streams every frame it culls: keyed by those, every draw was a new mesh every frame.
struct RtPlacement {
  uint64_t key = 0;
  uint32_t first_vertex = 0;
  uint32_t instances = 0;
  uint32_t flags = 0;  // RT_PLACE_MOVING
  // v77: the draw's RtSurface in this frame's list + 1 (RT_SURFACE_NUMBER; 0: none), and its first instance's place in the instance
  // values (RT_VALUES_FIRST_SHIFT on; RT_NO_VALUES: it has none, all 0).
  uint32_t surface = 0;
};
constexpr uint32_t RT_SURFACE_NUMBER = 0xFFFu;
constexpr uint32_t RT_VALUES_FIRST_SHIFT = 12;
constexpr uint32_t RT_NO_VALUES = 0xFFFFFu;

// v77 (R-2386), what a hit's material is made of: Remix has one surface a draw [NV: dxvk-remix rtx_accel_manager.cpp:1080, :1612] and
// RTXPT finds an instance's by its place in the TLAS [NV: Donut DonutGeometryHelpers.hlsli:146].
// A material: MATERIAL_* form and its textures (rt_material_forms.h, PackMaterialTexture), the same for good under its number until
// rt_material_generation changes.
struct RtMaterial {
  uint32_t form = 0;
  uint32_t textures[38] = {};
  uint32_t padding = 0;
};
// A placed mesh that stands without its corners' values gets them now: `triangles` x 3 of rt_vertex_values from `first_corner` on.
struct RtAddedCorners {
  uint64_t key = 0;
  uint32_t first_corner = 0;
  uint32_t triangles = 0;
};
// A placed or a moving draw of this frame: its constants are the RT_SURFACE_REGISTERS registers at its own place in the constants' buffer, where
// `places_row` says which float is which (rt_material.hpp Map::places).
struct RtSurface {
  uint32_t material = 0;
  uint32_t constants_first = 0;  // register
  uint32_t registers = 0;
  uint32_t places_row = 0;
  uint32_t layout = 0;  // rt_material_inputs.hpp Layout; 0: none, its hits have no material
  uint32_t padding[2] = {};  // the helper's own
  uint32_t rock_blends = 0;  // MATERIAL_KIND_ROCK: rt_terrain_bake.hpp FrameOutput::rock_blends
  // Of a moving draw, 0 for a placed one: its first corner in the moving values (one behind the other, as its vertices) and an instance's corners.
  uint32_t first_value = 0;
  uint32_t instance_corners = 0;
  uint32_t first_vertex = 0;  // the helper's own
  uint32_t last_padding = 0;
};
// A draw of leaves or grass that the game mixes into its picture, streamed as it is drawn (see_through_capture.hpp): `corners` of them from
// `first_corner` on in rt_layer_corners (16 bytes each: the place in the world, the UV as two halves) and rt_layer_values (RT_VERTEX_VALUE_BYTES
// each), its instances' values from `first_instance` on in rt_instance_values. Its surface: RT_SURFACES + its own number in the material block.
struct RtLayerDraw {
  uint32_t first_corner = 0;
  uint32_t corners = 0;
  uint32_t first_instance = 0;
  uint32_t flags = 0;  // RT_LAYER_*
};
constexpr uint32_t RT_LAYER_BOTH_SIDES = 1;
constexpr uint32_t RT_LAYER_COUNTER_CLOCKWISE = 2;  // the side that is drawn (drawn_side.hpp)
// [OURS: the sizes, till a battle with Alpha Blend on has been counted. Grass has about 560 corners a square metre, all its instances one draw a patch.]
constexpr uint32_t RT_LAYER_DRAWS = 1024;
constexpr uint32_t RT_LAYER_CORNERS = 2u << 20;
constexpr uint32_t RT_LAYER_INSTANCES = 16384;
constexpr uint32_t RT_MATERIALS = 16384;
constexpr uint32_t RT_SURFACES = 3072;  // a frame; the battles counted had 2,306 at most
static_assert(RT_SURFACES <= RT_SURFACE_NUMBER);
// What moves and is captured as drawn (cloth, sails, ropes, what the game draws from a dynamic vertex buffer): its draws' surfaces have the numbers
// after the placed ones', in Shared::rt_capture_surfaces alone. Equal ones behind each other share one: at sea 4,032 ropes in one frame were the most
// counted, with 136.
constexpr uint32_t RT_MOVING_SURFACES = 1024;
constexpr uint32_t RT_ALL_SURFACES = RT_SURFACES + RT_MOVING_SURFACES;
static_assert(RT_LAYER_DRAWS <= RT_MOVING_SURFACES);  // the moving draws' places, which the helper has copied before a late request
static_assert(RT_ALL_SURFACES <= 0xFFFFu);  // half a word of rt_scene_data's (its captures' third row)
constexpr uint32_t RT_CONSTANT_ROWS = 1024;
constexpr uint32_t RT_CONSTANT_ROW_BYTES = 48;
constexpr uint32_t RT_SURFACE_REGISTERS = 32;
// The shared stream-output buffers: a corner's 8 words, an instance's 16, a surface's registers and behind the last surface's the
// frame's own values (RT_FRAME_*, each the game's bits: a float or its first, the weather an int).
constexpr uint32_t RT_VERTEX_VALUE_BYTES = 32;
constexpr uint32_t RT_VERTEX_VALUES = 64u * 1024u * 1024u / RT_VERTEX_VALUE_BYTES;
constexpr uint32_t RT_INSTANCE_VALUE_BYTES = 64;
constexpr uint32_t RT_INSTANCE_VALUES = 32u * 1024u * 1024u / RT_INSTANCE_VALUE_BYTES;
static_assert(RT_INSTANCE_VALUES < RT_NO_VALUES);
constexpr uint32_t RT_MOVING_VALUES = 64u * 1024u * 1024u / RT_VERTEX_VALUE_BYTES;  // corners of what moves, two frames' as a rule (rt_moving_values.hpp)
constexpr uint32_t RT_SURFACE_CONSTANT_BYTES = RT_SURFACE_REGISTERS * 16;
constexpr uint32_t RT_FRAME_CONSTANTS_FIRST = RT_ALL_SURFACES * RT_SURFACE_CONSTANT_BYTES;
// Behind the frame's values the ground's (rt_material_forms.h GROUND_CONSTANTS on), from v86.
constexpr uint32_t RT_GROUND_CONSTANTS_FIRST = RT_FRAME_CONSTANTS_FIRST + RT_SURFACE_CONSTANT_BYTES;
constexpr uint32_t RT_GROUND_CONSTANT_BYTES = 2538 * 16;
constexpr uint32_t RT_MATERIAL_CONSTANT_BYTES = RT_GROUND_CONSTANTS_FIRST + RT_GROUND_CONSTANT_BYTES;
// Behind them the registers of the see-through layers' draws (RtLayerDraw), as many a draw, where the add-on asks for their rays: the buffer is that
// much longer then.
constexpr uint32_t RT_LAYER_CONSTANTS_FIRST = RT_MATERIAL_CONSTANT_BYTES;
// The add-on's four buffers for the hits' materials (rt_vertex_values, rt_instance_values, rt_material_constants, rt_moving_values).
constexpr uint64_t RT_VALUE_BUFFER_BYTES = (uint64_t{RT_VERTEX_VALUES + RT_MOVING_VALUES} * RT_VERTEX_VALUE_BYTES)
                                           + (uint64_t{RT_INSTANCE_VALUES} * RT_INSTANCE_VALUE_BYTES) + RT_MATERIAL_CONSTANT_BYTES;
constexpr uint32_t RT_GROUND_SUMS = 3;
constexpr uint32_t RT_GROUND_LEVELS = 8;
constexpr uint32_t RT_GROUND_MAPS = 14;
constexpr uint32_t RT_GROUND_REFUSED = 0xFFFFFFFFu;  // Shared::rt_ground_held: this scene's hits read no materials, levels are of no use
constexpr uint32_t RT_GROUND_LEAST_SIZE = 1024;      // texels a side of the smallest levels (rt_material_table.hpp GroundSize)
// What `levels` of the ground's with `size` texels a side take on the card: the sums, and a depth each beside them, counted with its 32 bits, for
// every battle map recorded so far has more than 512 m of heights (rt_terrain_bake.hpp HALF_DEPTH_HEIGHT; the campaign's have 16).
constexpr uint64_t GroundLevelBytes(uint32_t size, uint32_t levels = RT_GROUND_LEVELS) { return uint64_t{size} * size * levels * ((8 * RT_GROUND_SUMS) + 4); }
constexpr uint32_t RT_FRAME_TIME = 0;
constexpr uint32_t RT_FRAME_WIND = 1;  // two
constexpr uint32_t RT_FRAME_SNOW = 3;
constexpr uint32_t RT_FRAME_WEATHER = 4;  // an int, 1: rain
constexpr uint32_t RT_FRAME_RAIN_GLOSS = 5;
constexpr uint32_t RT_FRAME_RAIN_SPECULAR = 6;
constexpr uint32_t RT_FRAME_GRASS_FADE = 7;  // the add-on's own: 1 / Grass Height Distance - 1 (0: the game's 100 m)
constexpr uint32_t RT_FRAME_LEAF_LIGHT = 8;  // the add-on's own: Light Through Leaves, 0 to 1
constexpr uint32_t RT_FRAME_VALUES = 9;
// The mapping <name>_materials.
struct RtMaterialData {
  RtMaterial materials[RT_MATERIALS] = {};
  RtSurface surfaces[RT_ALL_SURFACES] = {};  // the moving draws' from RT_SURFACES on
  uint8_t places[RT_CONSTANT_ROWS][RT_CONSTANT_ROW_BYTES] = {};
};
static_assert(sizeof(RtMaterial) == 160 && sizeof(RtSurface) == 48 && sizeof(RtMaterialData) == 2621440 + 196608 + 49152);
// The mesh was seen moving lately: its instances where they are now only (none kept from earlier draws).
constexpr uint32_t RT_PLACE_MOVING = 1;
// Its instances also drawn this frame as a compact draw (swaying leaves): placed hidden (no ray meets them), kept for
// when they are off-screen (shown again then).
constexpr uint32_t RT_PLACE_HIDDEN = 2;
// All of the mesh's instances this frame are in this frame's placements (helpers 59 on): a kept instance in view that was
// not placed again is gone (the game drew another level of detail there).
constexpr uint32_t RT_PLACE_WHOLE = 4;
// Rows from the shadow pass: rt_place takes them after every other draw's, so an instance both passes drew is the main
// pass's (its swaying copy's hidden one), the same every frame.
constexpr uint32_t RT_PLACE_CASCADE = 8;
// A far tree's cards (RT_SCENE_CARDS; the key is tree_species.h CardMeshKey): no corners come with it, the helper baked them. The helper
// knows them by the key's mesh and does not read this.
constexpr uint32_t RT_PLACE_CARD = 16;
// The add-on's list says where all instances of this mesh are, in every request: none is kept from an earlier one, and two whose rows
// put the mesh's first copy at one place (one turned round the world's origin) are two things [NV: dxvk-remix builds the scene from its
// list each frame, rtx_scene_manager.cpp:2750-2771]. Sent with RT_PLACE_MOVING: an older helper keeps none either.
constexpr uint32_t RT_PLACE_LISTED = 32;
// Compact draws (v16, to a helper that says rt_compact_ok: RTX Mega Geometry's clusters): a dynamic indexed draw's
// vertices streamed once each, in its mesh's cluster order: `instances` blocks of its set's `vertices` texels from
// `first_vertex`. Its cluster set (the mesh's index list split into clusters of at most RT_CLUSTER_TRIANGLES triangles
// over at most RT_CLUSTER_VERTICES vertices of the block) is sent once (rt_new_sets; its data in the second mapping,
// "<name>_clusters", RT_CLUSTER_DATA_BYTES). A soldier's triangle took three texels; its vertex now about one (4x unit
// size battles: the soldiers needed several times the frame's texels, ATN 2026-10-28).
constexpr uint32_t RT_COMPACT_DRAWS = 16384;
constexpr uint32_t RT_NEW_SETS = 512;
constexpr uint32_t RT_CLUSTER_DATA_BYTES = 16u << 20;
constexpr uint32_t RT_CLUSTER_TRIANGLES = 128;
constexpr uint32_t RT_CLUSTER_VERTICES = 128;
// The frame's dynamic triangles and clusters at most (every-frame captures and compact draws; what a helper takes of them
// ends at its card's free memory alone).
constexpr uint32_t RT_DYNAMIC_TRIANGLES = 32u << 20;
constexpr uint32_t RT_DYNAMIC_CLUSTERS = 1u << 20;
// An every-frame capture's clusters: this many triangles each (the last partial, and the last of each thing: RtCapture::instances).
constexpr uint32_t RT_CAPTURE_CLUSTER_TRIANGLES = 85;
// The frame's alpha-tested dynamic triangles' corners at most (their UVs: grass's and swaying leaves'); the helper says how
// many it takes (rt_dynamic_uvs: all; an older one half on 20 GB or less, a quarter on 12). Doubled since grass was
// left out by the share (~70M grass vertices a frame over it, ATN 2026-10-29).
constexpr uint32_t RT_DYNAMIC_UVS = 32u << 20;
struct RtCompactDraw {
  uint64_t set = 0;  // its cluster set's key
  uint32_t first_vertex = 0;
  uint32_t instances = 0;
  // RT_TERRAIN, RT_FOLIAGE (alpha-tested), RT_THIN, RT_GRASS; RT_INSTANCED (v18): a placed draw's swaying copy, its
  // instances' rows right after its blocks.
  uint32_t flags = 0;
  uint32_t slice = 0;  // a foliage draw's mask (RT_MASK_*; before v74 its atlas slice)
};
// A new cluster set's data at `offset` in the second mapping: its clusters (four uint32 each: its first vertex in the
// block, its vertices, its first triangle in the set, its triangles), then its triangles (three bytes each: vertices of
// their cluster). From RT_SET_POSES_VERSION on, at the next multiple of 4 behind them, its first pose: three floats a vertex
// of the block, where the first captured instance had it, a hint for its cluster templates. A pose with one part that is not finite
// (a vertex not captured is NaN) or past 200 km is no pose: the helper builds the templates without it.
constexpr uint32_t RT_SET_POSES_VERSION = 70;  // its own landing's number; a later one moves VERSION alone
static_assert(VERSION >= RT_SET_POSES_VERSION);
// From this one on the block holds the moving bodies' answers (rt_bodies_texture and what follows it).
constexpr uint32_t RT_BODIES_VERSION = 73;  // its own landing's number; a later one moves VERSION alone
static_assert(VERSION >= RT_BODIES_VERSION);
struct RtClusterSet {
  uint64_t key = 0;
  uint32_t vertices = 0;  // a block's
  uint32_t clusters = 0;
  uint32_t triangles = 0;
  uint32_t offset = 0;
};
// The bytes of a new set's data as an addon of `version` sends it.
constexpr uint64_t ClusterSetBytes(const RtClusterSet& set, uint32_t version) {
  const uint64_t bytes = (uint64_t{set.clusters} * 16) + (uint64_t{set.triangles} * 3);
  return (version >= RT_SET_POSES_VERSION) ? ((bytes + 3) / 4 * 4) + (uint64_t{set.vertices} * 12) : bytes;
}
// Thin (v11): cloth and sails; with RT_LEAF_LIGHT a share of the sun passes them.
constexpr uint32_t RT_THIN = 16;
// With RT_THIN: the game culls its back faces, so each side of the sheet has triangles of its own (older helpers ignore it).
constexpr uint32_t RT_THIN_TWICE = 8192;
// Smoke (with RT_DYNAMIC | RT_FOLIAGE): particles as quads facing the sun, one radius toward it, each corner's UV (+-1)
// times (1 + the particle's opacity, its radius); the sun's rays pass them dimmed, nothing else meets them.
constexpr uint32_t RT_SMOKE = 32;
// Grass (with RT_FOLIAGE): its own instances (placed) and clusters (swaying) apart from the leaves'; the sun's and the
// ambient's rays meet it (a blade blocks the sun), the others (point lights, fog, Light Bounce, path tracing,
// reflections) pass it (most of a frame's rays crossed whole fields of it, ATN's 2026-10-29 profile).
constexpr uint32_t RT_GRASS = 64;
// Met by the sun's rays alone (with RT_DYNAMIC | RT_FOLIAGE | RT_GRASS): sprite soldiers and far trees without baked cards (RT_PLACE_CARD), in the smoke's BLAS
// (among the units every ray crossed them: far trees took bounce from 5.5 to 11 ms, reflections from 1.9 to 3.8).
constexpr uint32_t RT_SUN_ONLY = 128;
// Its quads scattered over the map (far trees): a cluster each (85 triangles' boxes reached across whole tiles, trace 2.4 ->
// 6.2 ms).
constexpr uint32_t RT_SCATTERED = 256;
// A unit's or a rigid mesh's alpha-tested draw (with RT_FOLIAGE): where its test passes it blocks as a solid does (RECORD_GRASS), no
// light through it; a static one's instances are a group of their own (helper100: among the leaves before, counted as leaves).
constexpr uint32_t RT_SOLID_CUT_OUT = 512;
// Before v74: an alpha-tested draw (with RT_FOLIAGE) whose game cuts it at `rt_leaf_cutoff`, not at the helper's 0.5. Read of old
// recordings alone.
constexpr uint32_t RT_OWN_CUTOFF = 1024;
// A unit's compact draw (skinned soldiers and horses: a dynamic draw that is no grass, cloth or terrain): past
// `rt_units_range` its instances leave the scene (older helpers ignore it).
constexpr uint32_t RT_UNIT = 2048;
// A rope the game draws as a ribbon turned to its camera, a triangle strip with a pair of corners at each of the rope's places (with RT_DYNAMIC):
// the helper makes the round rope's strips of it (rt_rope_strips.hlsl). An older helper traces the ribbon (it ignores the flag).
constexpr uint32_t RT_ROPE = 524288;
// A draw whose corners' fourth number says what the game cuts off (a soldier's lost arm; rt_capture.hlsli RtSevered): below 0 on a solid
// part, RT_SEVERED_UV on an alpha-tested one. Other draws have UV halves or 1 there (older helpers ignore it).
constexpr uint32_t RT_SEVERED = 1048576;  // not 4096: RT_MADE (swaying grass made in the helper) has it in the same word
// A still mesh's (v84): it does not stand under its key yet. What does (its buffers went, their address came back) is another mesh: a
// refused capture takes that one out, too [OURS OP-352: one bit of Dawn's {id, generation} (src/dawn/wire/server/ObjectStorage.h:247-252);
// a capture that finds room replaces the old mesh anyway].
constexpr uint32_t RT_NEW_MESH = 8388608;
// A still capture the helper found no room for (v84).
struct RtRefused {
  uint64_t key = 0;
  uint32_t frame = 0;   // the rt_frame that brought it
  uint32_t stands = 0;  // 1: a mesh stands under this key all the same (the one before it, or this one from an earlier capture)
};
constexpr uint32_t RT_REFUSED = 256;  // a power of two; the helper holds more until these are read
// Shared::rt_room, above them how many entries of rt_refused are written.
// The helper takes no materials for the rays' hits: they are out for this scene, or wait until ReSTIR PT's memory is made (R-2987). While
// it stands the add-on sends none and holds no textures for them; once it goes, the scene comes in again with them.
constexpr uint32_t RT_ROOM_NO_MATERIALS = 1;
constexpr uint32_t RT_ROOM_NO_STRUCTURES = 2;  // no video memory for a still mesh's structure
constexpr uint32_t RT_ROOM_REFUSED_SHIFT = 2;
constexpr uint32_t RT_ROOM_COUNT = UINT32_MAX >> RT_ROOM_REFUSED_SHIFT;
// With RT_TERRAIN: the bed of the sea (R-2931), whose shader writes its own colour and no weighted layers: no terrain bake holds it.
constexpr uint32_t RT_SEA_FLOOR = 262144;
// With RT_DYNAMIC: a sheet of water (rt_water.hpp), solid, with a surface of its own that says what it mirrors and how much light a way under it
// takes. In a structure of its own that only the rays that ask for water meet (rt_scene.hlsli WATER_AT_HITS): every shadow ray passes it.
constexpr uint32_t RT_WATER = 131072;
// With RT_SMOKE: the corners' w hold smoke_words.hlsli, the game's own picture of each particle, in place of a disc's UV.
constexpr uint32_t RT_SMOKE_CARDS = 16384;
// With RT_SMOKE: no triangles for the sun, it has the smoke's map.
constexpr uint32_t RT_SMOKE_NOT_SUN = 32768;
// With RT_SUN_ONLY: soldiers as cards that stand upright, six corners a card: A (-, -), B (-, +), C (+, +), A, C, D (+, -) along the
// card's side and up, with the picture and the width the sun sees. Bit 0 of A's x as a float's bits: the man lies on the ground (his card
// stands beside his place; that bit alone, at most 0.03 mm). Only A and C hold their UVs (B has A's u and C's v, D the others). In their place B
// holds a picture's size in the atlas, two halves, and D the numbers the other seven pictures come from (rt_capture_imposter_picture.hlsli): a half,
// how much more his side is than his front (`deeper`); bits 16 to 28, the turn from where he looks to the sun, 1024 a picture; bit 29, set. Under
// RT_SCENE_SPRITES_EVERY_RAY every ray meets them, turned to it, with the picture he has on the side it comes from; without it they only tell a
// pixel's sun rays whose card is its own.
constexpr uint32_t RT_STANDING_CARDS = 65536;
// Request flags.
constexpr uint32_t RT_SUN_SHADOWS = 1;
constexpr uint32_t RT_AMBIENT_OCCLUSION = 2;
// The ambient visibility at a quarter of the rays: one pixel of each 2 x 2 block traced (another each frame) for the block.
constexpr uint32_t RT_AMBIENT_QUARTER = 4;
// The local lights' shadows (v9): rt_lights into rt_light_mask.
constexpr uint32_t RT_LOCAL_LIGHTS = 8;
// Light through cloth (v11): cloth and sails on the way to the sun let a share of it through; sent with RT_COLOURED_SHADOWS
// (helpers before Coloured Shadows took RTXDI's form let it through leaves too).
constexpr uint32_t RT_LEAF_LIGHT = 16;
// Fog shadows (v11): the sun's mean visibility along each camera ray into rt_fog (a quarter of the textures' size each
// way, R8: the texel's centre at render pixel 4 x + 2).
constexpr uint32_t RT_FOG_SHADOWS = 32;
// The Debug View's scene test (v14): placed instances only where this frame's draws put them (none kept).
constexpr uint32_t RT_NO_KEPT = 64;
// Leaf micromaps: new leaves' opacity micromaps baked (NVIDIA's OMM SDK in the helper) and built with their BLAS.
constexpr uint32_t RT_MICROMAPS = 128;
// Ray Reconstruction denoises the frame: soft sun shadows one ray toward a point of the sun's disk instead of the rays'
// soft-shadow filter (the ambient keeps its history: RR alone left ~20% of the AO's noise).
constexpr uint32_t RT_RECONSTRUCTED = 256;
// Torch and fire light in fog (v18, with RT_FOG_SHADOWS): along each camera ray the local lights' light too (one light a
// point, picked by what it gives there; through a shadow ray the smoke dims) into rt_fog_lights.
constexpr uint32_t RT_FOG_LIGHTS = 512;
// The addon's ray tracing profile (Record Ray Tracing Profile): the helper writes each request's costs into
// tw_rt_profile_helper.csv next to it (older helpers ignore it).
constexpr uint32_t RT_PROFILE = 1024;
// GPU Micromap Baking (on by default): new leaves' and grass sets' micromaps baked on the GPU by NVIDIA's OMM SDK in
// the trace's own commands (no read-back of their UVs and masks, no CPU bakes; helpers before 38 ignore it).
constexpr uint32_t RT_GPU_MICROMAPS = 2048;
// Off-Screen Sway off (v18): swaying placed draws' instances away from the view keep their placed (still) copies only.
constexpr uint32_t RT_SWAY_IN_VIEW = 4096;
// Fast Leaf Shadows (v18): the rays toward the sun, the ambient's and the lights' take micromapped leaves' unknown states
// as known (2-state: no alpha tests for them).
constexpr uint32_t RT_FAST_LEAVES = 8192;
// 64-bit Attila sends it no more; free for nobody.
// Importance-Sampled Torch Shadows (v18): two shadow rays a pixel toward the local lights, picked by what they give it
// (ReSTIR DI's candidates); the others keep their last bits.
constexpr uint32_t RT_LIGHT_IMPORTANCE = 16384;
// Coloured Shadows (v19, with RT_LEAF_LIGHT): the sun's light through cloth and sails takes their colour (where the
// screen shows them: Ray Reconstruction's diffuse albedo guide) into rt_tint.
constexpr uint32_t RT_COLOURED_SHADOWS = 32768;
// The drawn list (rt_drawn) holds the placed meshes drawn this frame too, also those not placed in it (helpers 58 on):
// a placed mesh the frame did not draw has its kept instances in view gone at once (the game drew another level of
// detail there; they darkened it for 16 frames).
constexpr uint32_t RT_DRAWN_PLACED = 65536;
// Log Details: the helper keeps its GPU times, status and log lines (none without), and its D3D12 device, made with this
// set (the flag is written then too), DRED's record of where a GPU reset stopped.
constexpr uint32_t RT_DETAILS = 131072;
// Ray-Traced Smoke Shadow Quality (two bits): the particles a sun ray counted, in helpers before R-854; newer ones count all of
// them and read the highest value, 3, alone: the fog's smoke by rays too, not from the map (v68).
constexpr uint32_t RT_SMOKE_QUALITY_SHIFT = 19;
// Denoiser NRD (without Ray Reconstruction; helpers without NRD or before 73 keep the built-in ones): soft sun shadows one
// ray toward a point of the sun's disk, denoised by NVIDIA's NRD (SIGMA) with its history (without this bit SIGMA too, without one); the
// ambient visibility denoised by its REBLUR instead of the helper's history (the addon then leaves its AO filter out).
constexpr uint32_t RT_NRD = 1u << 21;
// AO under Ray Reconstruction at REBLUR (v26, with RT_RECONSTRUCTED): the ambient visibility denoised by REBLUR instead of the
// history; the sun stays RR's. Helpers before 83 ignore it. (Bit 23: the helper's to its shaders; bit 22: RT_LIGHT_RATIO.) No add-on sends it
// since R-1994 (NVIDIA runs no NRD under Ray Reconstruction: NRD-Sample NRDSample.cpp:3888; ATN 12-17); the helper still
// reads it for old add-ons and the lab.
constexpr uint32_t RT_AO_REBLUR = 1u << 24;
// Rays Start Past Hidden Shapes (v27): a pixel's rays start past what the scene holds between it and the camera (rt_camera.hlsli StartPast).
constexpr uint32_t RT_START_PAST = 1u << 25;
// Reserved: Banners Without Self-Shadows (v29). Older add-ons send it; no helper reads it since R-3599.
constexpr uint32_t RT_SHEETS_UNSELFED = 1u << 26;
// One Level of Detail Out of View (helpers before 98 ignore it): a kept placed instance goes when the frame placed another mesh where it
// stands and not it (rt_place.cs_6_5.hlsl PLACE_ONE_AT_A_PLACE): the game draws another level of detail of the thing, or its ruin.
constexpr uint32_t RT_ONE_AT_A_PLACE = 1u << 27;
// 64-bit Attila sends it no more; free for nobody.
// Steady Torch Shadows (Experimental; helpers before 106 ignore it): rt_lights traces every light a pixel reaches every frame (no
// turns, Importance-Sampled picks or kept bits: nothing changing frame to frame), hard from helper108 on (106 / 107: each soft ray
// to the same point of the light's disk, a fixed dither: black dots).
constexpr uint32_t RT_LIGHT_STEADY = 1u << 28;
// Torch and Fire Light in the Light Bounce: gone; read by helpers of bridge 109 and before alone. The bit is never used again.
constexpr uint32_t RT_LIGHTS_IN_BOUNCE = 1u << 29;
// Torch and Fire Shadows from the Light Bounce: gone, no add-on of this file sends it, and the bit is never used again. From an older
// add-on, whose light shaders then read a mask word as a share of light but for one with its top bit set (RT_SCENE_LIGHT_BITS):
// rt_lights sets that bit in every word it writes (rt_lights_pixel.hlsli).
constexpr uint32_t RT_LIGHT_RATIO = 1u << 22;
// Path flags (v8).
constexpr uint32_t RT_PATH_TRACING = 1;
constexpr uint32_t RT_REFLECTIONS = 2;
constexpr uint32_t RT_SPECULAR_OCCLUSION = 4;
// Ray Reconstruction denoises the frame: the reflections also write their hit distance for it (rt_path.hlsli PATH_RAW).
// Their history and filter stay (RR alone left them noisy).
constexpr uint32_t RT_REFLECTIONS_RAW = 8;
// The path-traced Light Bounce's samples reused over time and between neighbours (ReSTIR GI; helpers before 21 ignore it).
constexpr uint32_t RT_PATH_REUSE = 16;
// Ray Reconstruction denoises the frame (v17): ReSTIR GI takes last frame's reservoir from a neighbouring texel, a
// different one each frame (it takes the samples as independent: NVIDIA's DLSS-RR integration guide).
constexpr uint32_t RT_PATH_RECONSTRUCTED = 32;
// Path-Traced Ambient: the bounce texels' paths that escape bring the sky's light too (the addon takes the game's
// ambient away; helpers before 37 ignore it).
constexpr uint32_t RT_PATH_AMBIENT = 64;
// Path-Traced Ambient: the frames after the last request with RT_PATH_AMBIENT in which the helper keeps its learned
// light (dlaa_helper rt_d3d12.hpp PATH_KEEP_LIGHT, its `path_ambient_frame_ + 2 >= frame`: test/tw_bounce_kept pins
// that literal to this). The add-on's kept Light Bounce ends within it (rt_core.hpp PATHS_KEPT_FRAMES).
constexpr uint32_t PATH_KEEP_LIGHT_FRAMES = 2;
// Path Tracing SER (v18, with the paths): DXR 1.2's shader execution reordering for their rays.
constexpr uint32_t RT_PATH_SER = 128;
// SHaRC Radiance Cache (v18, with the paths): NVIDIA's SHaRC in place of the helper's own world radiance cache for what
// the screen does not know. A reflections request's too (this year's helpers before it ignore it there): they read what the paths filled.
constexpr uint32_t RT_PATH_SHARC = 256;
// Reflection Reuse from ReSTIR GI (v19, a reflections request's, with the paths' ReSTIR GI this frame): the reflections'
// rougher lobes resample the Light Bounce's reservoir at their texel with their own rays' light.
constexpr uint32_t RT_REFLECTIONS_REUSE = 512;
// Own ReSTIR, a step of Reflection Reuse: gone; read by helpers of bridge 109 and before alone. The bit is never used again.
constexpr uint32_t RT_REFLECTIONS_OWN = 1024;
// A reflections request's: `rt_light` holds the light buffer as the reflection pass reads it, at the render pixels.
constexpr uint32_t RT_REFLECTIONS_LIGHT = 2048;
// Own Sky Rays: gone; read by helpers of bridge 109 and before alone. The bit is never used again.
constexpr uint32_t RT_PATH_SKY_APART = 4096;
// Denoiser NRD (a Light Bounce's or reflections request's; helpers without NRD or before 73 ignore it): NVIDIA's REBLUR on
// its light (the addon then leaves its Light Bounce denoiser out, or its reflections' SSR denoiser).
constexpr uint32_t RT_PATH_NRD = 8192;
// Reflections: GGX with alpha = roughness^2 (WH3's own BRDF: Schlick's k = roughness^2 / 2), not Attila's narrow lobe.
constexpr uint32_t RT_REFLECTIONS_SQUARED_LOBE = 16384;
// With RT_PATH_AMBIENT (v27): the light standing in for the game's ambient from the game's cube, not the one learned before it.
constexpr uint32_t RT_PATH_KEPT_CUBE = 32768;
// A Light Bounce request's without path tracing (v28; reflections after it): the paths' history, radiance cache and learned
// lighting from its prepared light, before the water's positions and guides replace the scene's, as path tracing does.
constexpr uint32_t RT_PATH_CACHE_FILL = 65536;
// The colour (`color`, last frame's when the paths read it) holds the light's square root (DLSS L, M, Ray Reconstruction).
constexpr uint32_t RT_PATH_COLOR_SQUARE_ROOT = 131072;
// The game's fog on the rays' ways (a reflections request's; helpers before 97 ignore it; a Light Bounce request's too, on every part of
// its paths and in the baked map of the sky form 2, with the cube below), by the numbers the addon wrote into the sun texture's texels
// 9-13 (rt_battle_fog.hlsli's head has all their forms).
constexpr uint32_t RT_REFLECTIONS_FOG = 262144;
// Steadier Water Reflections (a reflections request's; helpers before 105 ignore it): a reflection too smooth
// to be filtered (calm water) within the range its neighbours show (rt_reflect_filter.cs_6_5.hlsl).
constexpr uint32_t RT_REFLECTIONS_STEADY = 524288;
// Softer Water Reflections (a reflections request's; helpers before 105 ignore it): the positions hold the water's surface,
// written since the frame's first paths request took them (the riverbed's): the reflections' history from last frame's at
// this request.
constexpr uint32_t RT_REFLECTIONS_WATER_POSITIONS = 1048576;
// With RT_PATH_AMBIENT (helpers before 107 ignore it): the sun texture's texel 2 holds the game's sun light (its sun colour
// at its diffuse scale, rt_sun.cs_5_0.hlsl): the light a path's hit on the screen sends back is its base colour lit by that
// and the paths' own sky, as an unseen one's (not the screen's light, with the game's specular toward the camera), and the
// light learned from the screen stays as learned.
constexpr uint32_t RT_PATH_SUN_LIGHT = 2097152;
// The Light Bounce request's part of RT_LIGHTS_IN_BOUNCE and of RT_LIGHT_RATIO: gone; read by helpers of bridge 109 and before
// alone. The bits are never used again.
constexpr uint32_t RT_PATH_LIGHTS_IN_BOUNCE = 1u << 22;
constexpr uint32_t RT_PATH_LIGHT_RATIO = 1u << 23;
// Lean ReSTIR Reuse, Near ReSTIR Reuse and Balanced ReSTIR Light's own bit: the rows are gone, RTXDI's passes are ReSTIR GI's one form.
// Every request with path tracing sends the three: helpers of bridge 109 and before take those passes with all of them alone.
constexpr uint32_t RT_PATH_REUSE_LEAN = 1u << 24;
// RT_PATH_LIGHT_RATIO's shorter history: gone with it, as those bits.
constexpr uint32_t RT_PATH_RATIO_FOLLOW = 1u << 25;
constexpr uint32_t RT_PATH_REUSE_NEAR = 1u << 26;
// Torch Light in Path-Traced GI (Experimental; a path-traced Light Bounce request's with the trace's local lights, older
// helpers ignore it): the local lights on the screen's surfaces a path meets too, not only on those nobody saw. A reflections
// request's only with RT_PATH_SHARC.
constexpr uint32_t RT_PATH_TORCH_LIGHT = 1u << 27;
constexpr uint32_t RT_PATH_REUSE_BALANCED = 1u << 28;
// Balanced ReSTIR Light at Ray Traced (a path-traced Light Bounce request's with RT_PATH_REUSE; without it Basic): a neighbour could have
// made the merge's sample only where it sees the sample's surface (RTXDI's ray-traced bias correction, one shadow ray a neighbour), in the
// history's merge too.
constexpr uint32_t RT_PATH_REUSE_BALANCED_RAYTRACED = 1u << 29;
// Retired (R-1815): Sky Light at Path End's bit. No add-on sends it since the row went (a path now ends with one more
// ray, RTXPT's way); older add-ons may, and the helper's test-rows builds still read it. The value stays taken.
constexpr uint32_t RT_PATH_TAIL_SKY = 1u << 30;
// Short Ray Light Fix (Experimental; a path-traced Light Bounce request's, older helpers ignore it): a path's first surface
// nearer than 0.3 m takes the paths' own light (its sun and lights, the path going on), not the screen's, which lacks that
// face's own bounce at a narrow gap or junction; ReSTIR GI keeps such a sample's stored light (R-575 (b),
// dlaa_helper/rt_path.hlsli SHORT_RANGE).
constexpr uint32_t RT_PATH_SHORT_RANGE = 1u << 31;
// Reflection flags (Shared::rt_reflection_flags, a reflections request's; older helpers ignore them). Grazing-Angle
// Reflections (Experimental): a pixel's lobe turned toward the view up to n.v 0.05, not 1e-3 (the helper's reflection
// builds with rt_path.hlsli's BACK_FACING_COSINE at 0.05: RTXPT's start).
constexpr uint32_t RT_REFLECTION_GRAZE = 1;
// The unified mode's reflections stream (helpers from U1 on; helpers read it behind v33), and that stream alone back to the
// hybrid. In a bounce request RT_REFLECTION_UNIFIED asks ReSTIR PT for the surfaces' shine too (v76; with `specular_f0` and the
// environment's fields filled): it goes into `rt_reflection`, and its reflections request then draws the water alone. Its roughness guide
// must be the traced lobe's (RT_REFLECTION_LOBE_GUIDE's unit): the paths take its square as the lobe's width.
// 2, 4 and 8 are the RT reflections step's (rtrefl): kept free.
constexpr uint32_t RT_REFLECTION_UNIFIED = 16;
constexpr uint32_t RT_REFLECTION_UNIFIED_HYBRID = 32;
// The G-buffer guides' roughness holds the traced lobe's linear roughness, Ray Reconstruction's unit (Attila's aa_rr_guides
// since 3989d8a89: sqrt(ReflectAlphaOf(1 - gloss)), with Squared Lobe of GlossRoughness, 0 for a mirror (ReflectsAsMirror); water's
// raw), not the G-buffer's roughness:
// the helper takes it back to that before its lobe (rr_specular.hlsli ReflectRoughnessOf; R-2033: helpers before it map
// it a second time). Without it: the G-buffer's roughness (the other games' guides). [OURS: a bit per host: no NVIDIA
// guide carries a roughness unit (RR guide 3.4.4 and NRD's README both take linear roughness only), and a decode in the
// helper alone would map every raw-writer game's guide a second time.] 64 and 128 are R-1558's (r1558c_1210: Own
// ReSTIR (Glossy) and its temporal replay): kept free.
constexpr uint32_t RT_REFLECTION_LOBE_GUIDE = 256;
// What a bounce request asks for ReSTIR PT's shine with: the helper takes it with both bits alone (above).
constexpr uint32_t RT_SHINE_IN_PATHS = RT_REFLECTION_UNIFIED | RT_REFLECTION_LOBE_GUIDE;
// The host takes the reflections' own samples as they come (helpers before it ignore the bit): its game's blur after the
// pass leaves a ray-traced pixel alone, one centre tap [NV: RTXPT RTReflections.hlsl:13-14; NRD-Sample Composition.cs.hlsl:
// 96-109]. Under Ray Reconstruction no history, filter or clamp runs over them [NV: DLSS-RR Integration Guide 3.5]. Not
// for a game whose blur still mixes neighbours there. Needs an R16_FLOAT `rt_specular` (PrepareOptions::environment): on
// R8_UNORM the helper refuses the bit, said once, and keeps the split with its history and filter (R-2322 Y19 / Y26).
constexpr uint32_t RT_REFLECTION_WHOLE = 512;
// Far Water From Waves (R-2824, older helpers ignore the bit): rt_water_lobe was written in this frame. Its pixels' rays leave from facets drawn
// round the river's mean normal over the whole spread of its waves [NV: WaveWorks OceanSurfacePS.hlsl:495-544], not from one random wave.
constexpr uint32_t RT_REFLECTION_WATER_LOBE = 2048;
// The pass has a light buffer but no copy of it came (RT_REFLECTIONS_LIGHT off; older helpers ignore the bit): last frame's picture
// must not stand in for it (in Attila it is tone-mapped, other units than light); what no light of this frame covers asks the
// radiance cache, while the paths fill it (without them the picture stays: nothing else is there). A game that passes no light
// buffer never sets it.
constexpr uint32_t RT_REFLECTION_LIGHT_MISSING = 8192;
// The specular occlusion's rays go round the surface's normal, cosine-weighted and the same at every roughness [NV: RTXPT v1.9.0
// Rtxpt/Shaders/IntroSample/RTAOTrace.hlsl:63-93], `rt_reflection_range` theirs. Without it (older add-ons, the other games until
// their own port) they follow the reflection's lobe. Helpers before it ignore the bit.
constexpr uint32_t RT_REFLECTION_OCCLUSION_NORMAL = 16384;
// RT_RESTIR_WATER_BENT for the reflections' rays; the water that a mirror shows is a surface without it too.
constexpr uint32_t RT_REFLECTION_WATER_BENT = 32768;
// The shine is NVIDIA's material whole: its light comes with the Fresnel in it (`rt_reflection`'s alpha 2), so the game's reflection
// pass multiplies no strength of its own on. Without it the light is the game's to multiply.
constexpr uint32_t RT_REFLECTION_MATERIAL = 4096;
// Bits 16 to 23, with RT_REFLECTION_WHOLE and Squared Lobe: the linear roughness x 255 from which on a surface sends no reflection ray of
// its own (0: every surface sends one, as with older helpers) [NV: RTXPT IntroSample traces every surface; Omniverse RT 2.0 ends at 0.3, UE
// 4's RTX guide at 0.6]. In a bounce request: the reflections of the last frame were whole, and this frame's will ask the same.
constexpr uint32_t RT_REFLECTION_LIMIT_SHIFT = 16;
// Scene flags (Shared::rt_scene_flags, a trace request's). Smoke BLAS Fast Build (helpers before 113 ignore it): the smoke's
// BLAS, built anew each request, built for a fast build, not fast rays (helpers before R-854
// counted other particles then).
constexpr uint32_t RT_SCENE_SMOKE_FAST_BUILD = 1;
// The older add-on's light shaders read a mask word with its top bit set as bits under RT_LIGHT_RATIO: gone with it; read by helpers
// of bridge 109 and before alone. The bit is never used again.
constexpr uint32_t RT_SCENE_LIGHT_BITS = 2;
// Torch Shadow Sampling Gradient (the addon's only under Ray Reconstruction; older helpers ignore it: gradient noise
// always): rt_lights' soft-shadow threshold and spot turn as interleaved gradient noise, not NVIDIA's white noise.
constexpr uint32_t RT_SCENE_LIGHT_GRADIENT_NOISE = 4;
// TLAS Build: Fast Build (older helpers ignore it: always fast build): the TLAS built PREFER_FAST_BUILD, not
// PREFER_FAST_TRACE.
constexpr uint32_t RT_SCENE_TLAS_FAST_BUILD = 8;
// The shared `motion` holds this frame's motion, written before this request (anti_aliasing.hpp WriteTraceMotion; older
// helpers ignore it): the helper's NRD denoisers reproject by it, not by the camera alone.
constexpr uint32_t RT_SCENE_TRACE_MOTION = 16;
// Always sent: helpers from before 12-29 end the grass's ray at the first blade without it. Newer ones always take the nearest and read nothing.
constexpr uint32_t RT_SCENE_GRASS_NEAREST_BLOCKER = 32;
// NRD hit-distance AO (the add-on's default; Faster AO clears it; older helpers ignore it: the open share): under NRD's AO
// (RT_NRD, or RT_AO_REBLUR under RT_RECONSTRUCTED) each AO ray's hit distance over the AO range, averaged, as REBLUR's
// occlusion input [NV: NRD.hlsli:55-58, README.md:333-373], not the share of rays that escape
// (dlaa_helper/rt_trace.cs_6_5.hlsl, R-1820).
constexpr uint32_t RT_SCENE_AO_HIT_DISTANCE = 64;
// RT AO Rate Half Resolution (NVIDIA) (R-1994): RTXPT's RT AO, one ray a half-resolution texel, its spatial filter and its
// temporal upscale (dlaa_helper/rt_ao_half.hlsli). The add-on sends RT_AMBIENT_QUARTER with it: older helpers ignore this
// bit and run Quarter [OURS-11: an older helper runs its nearest form]. The G-buffer normal from the guides where
// RT_SCENE_AO_GUIDES says this frame's were written before the request.
constexpr uint32_t RT_SCENE_AO_HALF = 128;
// With RT_SCENE_AO_HALF: this frame's G-buffer guides were written before this trace request (the trace point's, or the
// sun light draws' where the trace runs there). Not `rt_guides`: on trace requests that keeps the last bounce or
// reflections request's value, which Coloured Shadows read as "last frame's albedo guide" (R-1994 H1 read MUST-1).
// Under RT_NRD without RT_RECONSTRUCTED too: NRD's normal and the AO rays' hemisphere are then the G-buffer's (R-2378); and with a soft
// sun without either bit, for SIGMA's normal and its "no ray where the sun gives no light" (OP-066);
// to be sent only to a helper that turns a card's normal to the seen side (rt_nrd_normal.hlsli).
constexpr uint32_t RT_SCENE_AO_GUIDES = 256;
// NRD's AO reaches as far as NVIDIA's: its hit distance parameters, 3 m + 0.1 of the view depth [NV: NRD-Sample
// NRDSample.cpp:3758-3759], for the rays and for REBLUR (R-2378). Without it (the older add-ons, and the player's own
// Ray-Traced AO Range) `rt_ambient_range` takes the place of the 3 m.
constexpr uint32_t RT_SCENE_AO_NRD_RANGE = 512;
// With RT_NRD's Light Bounce: REBLUR's SH mode, its light resolved at every render pixel's own normal, so the shared bounce
// holds a value each render pixel whatever rt_bounce_scale is (rt_nrd_finish_sh.hlsl), and the add-on draws it one to one.
// Only for the paths' requests with the G-buffer's guides, only while RT_NRD_OFF_BOUNCE_SH is off, and only to a helper that
// knows the bit (an older one leaves the texels and says nothing). Never without the bit: the add-on's request says which of
// the two it will read. A request the helper could not answer so holds rt_bounce_scale's texels: told from the resolved form
// by the shared bounce's own first pixel, whose w is below 0 (minus the camera distance) in that form alone.
constexpr uint32_t RT_SCENE_BOUNCE_SH = 1024;
// River Mirror in Rays (Experimental, R-2615; older helpers ignore it): Attila's battle rivers and lakes, where a ray meets
// them, mirror 2 % of the light straight down, real water's (index 1.33 [NV: dxvk-remix rtx_water_sim.h:77
// kWaterRefractiveIndex]), not what the game's own material stores for them (15 %, 10 % in its envmap builds), which goes in
// without the bit as a material's number does in NVIDIA's programs. The sea and the campaign's water store 2 % already. It
// holds for every ray of the frame: a Light Bounce or reflections request reads its frame's trace's.
constexpr uint32_t RT_SCENE_RIVER_REAL_WATER = 2048;
// Keep Buildings and Trees Out of View (R-2508; older helpers ignore it): the add-on says itself which rigid meshes move
// (RT_PLACE_MOVING), so rt_place judges a kept instance by that, not by its neighbours, and by its box in view, not its origin
// [NV: dxvk-remix rtx_draw_call_tracker.cpp:566-595]. [OURS: by mesh, not by object, for a stream of rows names no object: a
// mesh ever seen moving goes 300 frames after its last draw, and while it moves it takes every kept copy of the mesh with it;
// NVIDIA drops the one object that moved in its last frame (:577-583). A mesh drawn in one frame alone goes after 300 frames
// too, NVIDIA's at once (:563). At a jump of the camera everything stays, where NVIDIA drops all it does not see (:549, :565):
// it is the same battle; a new one is told by the loading screen.] Without it (Warhammer III's kept meshes) the old rules.
constexpr uint32_t RT_SCENE_OWN_MOTION = 1u << 20;
// Grass in Ray Tracing at Every Ray (R-2509; older helpers ignore it): the frame's rays without colour (torches, also in fog and
// smoke, the AO, a reflection's blocked or not) meet the blades as everything else, and no short ray of the AO's own asks them
// (dlaa_helper/rt_scene.hlsli SceneRays). Without it they are met by the sun's rays and that short one alone. The add-on sends it
// only where every blade in view is traced as it is drawn (rt_core.hpp GrassInEveryRay). It holds for every ray of the frame: a
// Light Bounce or reflections request reads its frame's trace's.
constexpr uint32_t RT_SCENE_GRASS_EVERY_RAY = 1u << 21;
// The camera moved more than 3 m since the last traced frame in a host of Unreal's (rt_core Host::unreal; older helpers ignore it):
// a placed instance this frame does not draw is gone, seen or not, where the Total War games keep it (RT_SCENE_OWN_MOTION) [NV:
// dxvk-remix rtx_draw_call_tracker.cpp:549, its cut rtx_camera.cpp:126-128]. A mesh captured as drawn stays its 300 frames.
constexpr uint32_t RT_SCENE_CAMERA_CUT = 1u << 22;
// Sprite Soldiers in Ray Tracing at Every Ray: the RT_STANDING_CARDS captures are in the scene of every ray, not in the sun's alone.
// Only where `rt_geo_normal` marks the soldiers' pixels this frame (Object Motion): a ray that starts on one has to know him.
// Older helpers ignore it.
constexpr uint32_t RT_SCENE_SPRITES_EVERY_RAY = 1u << 26;
// The helper this header is built with gives water at a ray's hit its own mirror (R-2386). Off, the add-on has no row for it.
constexpr bool RT_WATER_HITS = true;
// `jitter_x` / `jitter_y` are this frame's in the trace, Light Bounce and reflections requests too: what the depth was drawn
// with and `rt_view_projection` does not hold, for NRD's cameraJitter (R-2633). Without it (older add-ons and recordings) they
// still hold the last upscale's, a frame old, and are not read. Older helpers ignore the bit.
constexpr uint32_t RT_SCENE_JITTER = 8192;
// Ray Tracing Denoiser at AMD FSR Ray Regeneration (R-2413), from an add-on on an AMD card: in every ray tracing request while
// the row stands there, whatever rt_di_ok answers (a trace request without it says that the player moved the row, which makes
// the helper forget what it had refused). RT_NRD's bits stay beside it: NRD draws until AMD's picture may be shown, and where
// AMD's code can not run. It takes RT_SCENE_AO_GUIDES, RT_SCENE_TRACE_MOTION and RT_SCENE_JITTER too. Older helpers ignore it.
constexpr uint32_t RT_SCENE_RAY_REGENERATION = 4096;
// The shared `motion` has four channels and its z is viewZprev - viewZ [NV: NRD README.md:442]: with RT_SCENE_TRACE_MOTION, from
// the made texture's format and a finished write, never from a setting (anti_aliasing.hpp WriteTraceMotion). In world units, times
// 1 in NRD. Every reader of the motion in the helper that asks for a depth takes it; an older helper takes the camera's own change, as
// without it.
constexpr uint32_t RT_SCENE_MOTION_DEPTH = 16384;
// This frame has no last one: a camera cut, in every ray tracing request of the frame. RT_DI_RESET says the same to the trace request
// alone, for a DI request writes a word of its own over it. A gap between two frames the helper sees by rt_frame. Older helpers ignore it.
constexpr uint32_t RT_SCENE_RESET = 32768;
// rt_scene_flags (an older helper ignores it): last frame's top level and what moves in it are kept for the shadow rays of the torches
// and of the sun in their memory.
constexpr uint32_t RT_SCENE_KEEP_LAST = 65536;
// NRD Exact Light (off without it; older helpers ignore it): NRD's denoisers that hold light, the Light Bounce's, the torches' and the
// reflections', keep it in 32 bits [NV: NRDIntegration.h:203-204 promoteFloat16to32; NRD issue 83], and where NRD cleans ReSTIR GI with
// the ray-traced bias correction, its shares are weighed by RTXDI's ReSTIR PT rule and its bright spots held back by RTXDI's own filter
// (rt_gi_bridge.hlsli). [OURS OP-642: the three as one row; together they bring that light to .2 % of exact.]
// It holds for every request of the frame: they read their frame's trace's.
constexpr uint32_t RT_SCENE_NRD_EXACT = 1u << 30;
// The game's own sun draw takes the matte light of both sides of cloth and sails, by the share the helper writes into the alpha of rt_tint and
// rt_sun_share_tint (0: a solid, or cloth without the bit): with this frame's guides (RT_SCENE_AO_GUIDES) and the rays' sun shadows
// alone, for the game's shadow map holds the cloth's own shadow. The sun in the torches' memory is weighed so too. An older helper leaves the
// alpha at 0, or at 1 behind NRD's shadows, which the draw takes for none. 1 << 28 is held (skin_sun_colour_1226).
constexpr uint32_t RT_SCENE_SUN_SHEETS = 1u << 29;
// Paths follow this trace in its frame: it finds the awnings, tents and banners that the screen shows for them (dlaa_helper/rt_seen_cloth.hlsl).
// Older helpers ignore it: that cloth is solid to their first surface.
constexpr uint32_t RT_SCENE_PATHS_FOLLOW = 1u << 31;
// Far trees whose species the helper has baked (tree_species.h) come as placed cards every ray meets, and the 4th texel's w of a tree's rows
// is how much of it the game does not show, a float's bits: 0 is whole. Without it their cards stay out, kept ones too.
constexpr uint32_t RT_SCENE_CARDS = 1u << 24;
constexpr uint32_t RT_NRD_OFF_AMBIENT = 1;
constexpr uint32_t RT_NRD_OFF_BOUNCE = 2;
constexpr uint32_t RT_NRD_OFF_REFLECTIONS = 4;
// SH mode can not take a Light Bounce like the last one, asked or not: no guides, or no light direction that belongs to its
// light (ReSTIR GI in another form than RTXDI's, the test rows, the unified mode), or it failed (version 40).
constexpr uint32_t RT_NRD_OFF_BOUNCE_SH = 8;
// The game's environment came with RT_REFLECTION_WHOLE and the rays could not take it (no memory for its copy, a specular occlusion
// of 8 bits): the add-on sends the split's request until the textures are made again.
constexpr uint32_t RT_NRD_OFF_REFLECT_WHOLE = 16;
// The denoiser that takes the torches and the paths together (RT_DI_NRD, or RT_DI_UNIFIED with NRD) could not be made: the add-on
// asks neither until the textures are made again.
constexpr uint32_t RT_NRD_OFF_PAIR = 32;
// The upscaler (v22): NVIDIA's DLSS and Ray Reconstruction, AMD's FSR or Intel's XeSS (dlaa_helper/upscale_d3d12.hpp).
constexpr uint32_t UPSCALER_DLSS = 0;
constexpr uint32_t UPSCALER_FSR = 1;
constexpr uint32_t UPSCALER_XESS = 2;
// Shared::dlss_refused: DLSS could not start on this GPU (no nvngx_dlss.dll, NGX on a live GPU, the driver), for as long as the game
// runs; or NVIDIA's runtime refused it a feature (no video memory, say), until the addon asks again. The second too where DLSS could not
// start and Ray Reconstruction, which has a DLL of its own, was refused one size, preset or evaluation.
constexpr uint32_t DLSS_REFUSED_START = 1;
constexpr uint32_t DLSS_REFUSED_FEATURE = 2;
// Shared::fsr_masks' places, and the bits of Shared::fsr_inputs that ask for them (ffx_upscale.h:209-210
// FFX_API_QUERY_RESOURCE_INPUT_REACTIVEMASK, _TRANSPARENCYCOMPOSITION; upscale_d3d12.hpp compares them).
enum FsrMask : uint32_t { FSR_MASK_COMPOSITION, FSR_MASK_REACTIVE, FSR_MASKS };
constexpr uint32_t FSR_INPUT_REACTIVE = 1u << 4;
constexpr uint32_t FSR_INPUT_COMPOSITION = 1u << 5;
// Shared::fg_backend, fg_running. Auto is the helper's choice: DLSS on NVIDIA's GPUs that have it, XeSS on Intel's, else FSR.
constexpr uint32_t FG_BACKEND_DLSS = 0;
constexpr uint32_t FG_BACKEND_FSR = 1;
constexpr uint32_t FG_BACKEND_XESS = 2;
constexpr uint32_t FG_BACKEND_AUTO = 3;
// The running backends' names, by FG_BACKEND_* (the helper's log, the graphics page's lines).
constexpr std::array<const char*, 3> FG_BACKEND_NAMES = {"DLSS", "FSR", "XeSS"};

// Ray Reconstruction's optional inputs, as bits of Prepare's `rr_extra` and `rr_extra_written`, as places in `rr_extra`.
// RGBA16F: the particle layer (rgb premultiplied, alpha the blend) and the colour before particles (as the colour input).
// R16F: the depth of field guide.
enum RrExtraInput : uint32_t { RR_EXTRA_PARTICLE_LAYER, RR_EXTRA_COLOR_BEFORE, RR_EXTRA_DOF_GUIDE, RR_EXTRA_INPUTS };
// Shared::rr_last_guides.
constexpr uint32_t RR_LAST_FOG = 1;    // the battle fog, by this frame's numbers in rt_sun
constexpr uint32_t RR_LAST_GRAY = 2;   // the gray test arm
constexpr uint32_t RR_LAST_ROUGHNESS = 4;  // RTX Remix's factor on the shine guide, by the roughness guide
constexpr size_t RR_LAST_CAMERA = 22;  // rr_last_camera's numbers: the inverse view-projection, the eye, the gray arm's pixel angle, 1 / the render size

// Ray Reconstruction's specular hit distance where the reflection shows the sky, the cube or the sun (infinitely far;
// rt_path.hlsli SKY_HIT_DISTANCE, the bridge's fill without RT reflections) [OFFICIAL: RRG 3.4.9 p17 :539 "For sky
// pixels, use FP16_MAX (65504.0)"; NRD's miss value too (NRD README:531, NRD.hlsli:384)].
constexpr float RR_SKY_HIT_DISTANCE = 65504.f;

// NGX's render sizes for an output size (Shared::render_sizes): one feature's named modes, each with its optimal size
// and the range it takes [NV: PG 3.2.1 p10-11, 3.2.2 p11-12; Ray Reconstruction's own query: RRG 3.2 p13]. All 0: NGX
// gives no valid answer for that mode here.
struct RenderSizes {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t min_width = 0;
  uint32_t min_height = 0;
  uint32_t max_width = 0;
  uint32_t max_height = 0;
};
// What the settings will ask the helper for (Shared::warm_features).
constexpr uint32_t WARM_DLSS = 1u << 0;
constexpr uint32_t WARM_RECONSTRUCTION = 1u << 1;
constexpr uint32_t WARM_RAY_TRACING = 1u << 2;
constexpr uint32_t WARM_FRAME_GENERATION = 1u << 3;  // DLSS's (Streamline)
enum RenderSizesFeature : uint32_t { RENDER_SIZES_DLSS, RENDER_SIZES_RR, RENDER_SIZES_FEATURES };
enum RenderSizesMode : uint32_t {
  RENDER_SIZES_DLAA,
  RENDER_SIZES_QUALITY,
  RENDER_SIZES_BALANCED,
  RENDER_SIZES_PERFORMANCE,
  RENDER_SIZES_ULTRA_PERFORMANCE,
  RENDER_SIZES_ULTRA_QUALITY,  // v39
  RENDER_SIZES_MODES,
};
constexpr uint32_t RENDER_SIZES_V36_MODES = RENDER_SIZES_ULTRA_QUALITY;  // Shared::render_sizes' modes

// Shared::ready, the helper's: 0 starting; READY_UP its device is up (helpers before 12-04: requests from then on);
// READY_WARMING up, its warm-ahead or the question for NVIDIA's newer models running (the game goes on without the helper);
// READY_WARMED after it, ray tracing's programs may still be made then (its requests pass and rt_status says how far; up to
// 20.7 s on a cold driver, hs2_1204 T2). A harness waits for all of it in its first answer ("warm_whole", dlaa_bridge.hpp
// Start). Older addons take any value but 0 as ready.
constexpr uint32_t READY_UP = 1;
constexpr uint32_t READY_WARMING = 2;
constexpr uint32_t READY_WARMED = 3;

struct Shared {
  uint32_t version = VERSION;
  // The addon's.
  uint32_t generation = 0;  // a new set of textures to open (size changed)
  uint64_t color = 0;       // RGBA16F: this frame, linear (in)
  uint64_t depth = 0;       // R32F (a test switch's R16F): the scene's depth, 0 near (in)
  uint64_t motion = 0;      // RG16F, RG32F, (v38) RGBA32F or RGBA16F (the resource's): xy, pixels to where each pixel was last frame (in); z: RT_SCENE_MOTION_DEPTH
  uint64_t output = 0;      // RGBA16F (out)
  uint64_t fence = 0;       // the inputs are written at `value`; the helper signals `value` + 1
  uint64_t value = 0;
  uint32_t width = 0;   // the input's active size (its top-left; DLSS: the render size)
  uint32_t height = 0;
  float jitter_x = 0.f;  // pixels, x right, y down (RT_SCENE_JITTER: in the ray tracing requests too, the jitter less what rt_view_projection holds)
  float jitter_y = 0.f;
  uint32_t reset = 1;    // 1: no history (first frame, a cut)
  uint32_t preset = 0;   // NVSDK_NGX_DLSS_Hint_Render_Preset
  uint32_t adapter_luid_low = 0;
  int32_t adapter_luid_high = 0;
  // The helper's.
  uint32_t ready = 0;       // READY_*
  uint32_t evaluated = 0;   // 1: the last request ran
  uint64_t done_value = 0;  // the last request it answered
  char status[256] = {};
  // The addon's (v2): the output's size (the textures'); above `width` x `height`: DLSS upscales to it.
  uint32_t output_width = 0;
  uint32_t output_height = 0;
  // The addon's (v3): Ray Reconstruction (NVIDIA's denoising upscaler in place of DLAA / DLSS) when `ray_reconstruction`
  // is 1: its guides at the input's size (made with the other textures, opened with them: diffuse and specular albedo
  // R11G11B10F, RGBA8 before v80, world normals RGBA16F, roughness R8), its preset, and the camera (row vectors; view x right, y up, z forward).
  uint64_t diffuse_albedo = 0;
  uint64_t specular_albedo = 0;
  uint64_t normals = 0;
  uint64_t roughness = 0;
  uint32_t ray_reconstruction = 0;
  uint32_t ray_reconstruction_preset = 0;
  float world_to_view[16] = {};
  float view_to_clip[16] = {};
  // The addon's (v4): ray tracing in the helper (DXR on its own D3D12 device), a request of its own (`rt_request` 1, no
  // DLAA; 2 and 3 below; v35: 4 the DI request: Path-Traced Torch Light's RTXDI passes after the G-buffer's last write, the
  // addon's light-surface pack at the first main-view light draw, its fields `rt_di_flags`, `rt_frame`, `rt_width`,
  // `rt_height`; the order in a frame is trace, bounce, DI, reflections. The DI passes read the textures as they are at their
  // request: between the trace and it the addon may write the motion again (at the first request after the sun's light draws,
  // the units' motion in it) and the G-buffer guides (at the first of those draws), and packs the light surface; never the
  // positions, the sun, the vertices or the captures): its shared textures (opened with the others; 0: off), at the textures' size with
  // the active `rt_width` x `rt_height`: world positions (RGBA32F: x, y, z metres, view depth; 0: sky), the sun (RGBA32F
  // 2 x 1: toward the sun, w 1 valid; the camera) in, the sun's visibility and the ambient visibility (R8) out; the vertex
  // texture (RGBA32F, RT_TRANSFER_WIDTH x RT_TRANSFER_HEIGHT). The frame's new captures and the meshes it drew (both by key).
  uint64_t rt_vertices = 0;
  uint64_t rt_positions = 0;
  uint64_t rt_sun = 0;
  uint64_t rt_visibility = 0;
  uint64_t rt_ambient = 0;
  uint32_t rt_request = 0;
  uint32_t rt_flags = 0;  // RT_SUN_SHADOWS, RT_AMBIENT_OCCLUSION, RT_AMBIENT_QUARTER
  float rt_ambient_range = 0.f;  // metres
  uint32_t rt_ambient_rays = 0;
  uint32_t rt_frame = 0;  // an evaluation's: the frame whose shared paths' shine the picture shows (RT_REFLECTION_UNIFIED; UINT32_MAX: none)
  uint32_t rt_width = 0;
  uint32_t rt_height = 0;
  uint32_t rt_capture_count = 0;
  uint32_t rt_drawn_count = 0;
  // The addon's (in v4's padding; older addons 0: off): FSR's RCAS, 0-1.
  float fsr_sharpness = 0.f;
  RtCapture rt_captures[RT_CAPTURES] = {};
  uint64_t rt_drawn[RT_DRAWN] = {};
  // The helper's (v4): what the last trace found (a one-line status).
  char rt_status[256] = {};
  // The addon's (v5): frame generation (NVIDIA's DLSS Frame Generation through Streamline in the helper, presenting
  // into a child window over the game's: dlaa_helper/fg_d3d12.hpp), a request of its own at each present
  // (`fg_request` 1): the game's window, the frame as it is presented and the same frame before the UI (the HUD-less
  // image), both in `fg_format` (the swap chain's; HDR10 for an scRGB one: frame_generation.hpp) at the textures' size
  // (opened with the others: 0, none); the
  // depth and motion are the frame's DLAA inputs (`fg_inputs` 1: written this frame, their top-left `width` x `height`,
  // `jitter_x` / `jitter_y`, `reset`) and its camera (row vectors, without the jitter: view to clip, this frame's and
  // last frame's view-projection; position, right, up, forward; near and far, metres).
  uint64_t fg_window = 0;
  uint64_t fg_frame = 0;
  uint64_t fg_hudless = 0;
  uint32_t fg_format = 0;  // DXGI_FORMAT
  uint32_t fg_request = 0;
  uint32_t fg_multiplier = 0;  // frames presented per rendered frame (2-6; 1: Dynamic); 0: off, the window hidden
  uint32_t fg_inputs = 0;
  uint32_t fg_hudless_valid = 0;
  uint32_t fg_reflex_boost = 0;
  uint32_t fg_frame_index = 0;  // counts up by one each present
  uint32_t fg_frame_limit = 0;  // Reflex's or Xe Low Latency's frame rate limit, frames per second (0: none; older addons 0)
  float fg_view_to_clip[16] = {};
  float fg_view_projection[16] = {};
  float fg_previous_view_projection[16] = {};
  float fg_camera[12] = {};
  float fg_near = 0.f;
  float fg_far = 0.f;
  // The helper's (v5): 1 when frame generation cannot run here (the addon stops asking), and its state (one line).
  uint32_t fg_failed = 0;
  // The addon's (v21, in v5's padding): 1 the frames are SDR (gamma 2.2), in HDR10's format all the same.
  uint32_t fg_sdr = 0;
  char fg_status[256] = {};
  // The addon's (v6): soft shadows (the sun's disk, degrees; 0 hard); before v74 the leaves' opacity masks (rt_atlas: the R8
  // texture array, shared again with every set of textures; 0: none) with each capture's slice in it, since then its mask
  // (RT_MASK_*).
  float rt_sun_softness = 0.f;
  // The addon's (v18, in v6's padding): Grass Shadow Range: pixels farther (view depth, metres) trace without grass (0:
  // every pixel with it).
  float rt_grass_shadow_range = 0.f;
  uint64_t rt_atlas = 0;
  uint32_t rt_capture_slices[RT_CAPTURES] = {};
  // The addon's (v7): the ray-traced Light Bounce (light_bounce.hpp), a request of its own after the frame's trace
  // (`rt_request` 2, its scene): the prepared light (R11G11B10F, a texel for each `rt_bounce_scale` x `rt_bounce_scale`
  // render pixels, in its top-left `rt_bounce_width` x `rt_bounce_height`) in, the bounce (RGBA16F: the light arriving,
  // the texel's distance from the camera; 0 the sky) out, both at the textures' size (opened with the others; 0: off);
  // this frame's view-projection (the camera's registers: c + j column j of a row-vector matrix) to find where a ray's hit
  // is on screen, the rays per texel and their reach (metres).
  uint64_t rt_light = 0;
  uint64_t rt_bounce = 0;
  float rt_view_projection[16] = {};
  uint32_t rt_bounce_width = 0;
  uint32_t rt_bounce_height = 0;
  uint32_t rt_bounce_scale = 0;
  uint32_t rt_bounce_rays = 0;
  float rt_bounce_range = 0.f;
  // The addon's (in v7's padding; an older addon leaves it 0: none): Units Ray Tracing Range, RT_UNIT draws' instances whose
  // first vertex lies farther along the view (metres) out of the scene.
  float rt_units_range = 0.f;
  // The addon's (v8): path tracing, reflections and specular occlusion (dlaa_helper/rt_path.hlsli), RT_PATH_* in
  // `rt_path_flags` (0: v7's Light Bounce trace). With RT_PATH_TRACING the Light Bounce request (2) path traces its
  // texels (`rt_path_bounces` surfaces past the first, `rt_path_samples` paths a texel). A request of its own
  // (`rt_request` 3) traces the reflections (GGX samples of each render pixel's lobe, `rt_path_samples` of them) and the
  // specular occlusion (the share of its rays open within `rt_reflection_range` metres: RT_REFLECTION_OCCLUSION_NORMAL's round the
  // normal, else the lobe's) into `rt_reflection` (RGBA16F:
  // reflected light, the share of samples that met a surface) and `rt_specular` (R8: 1 open), both at the textures'
  // size (opened with the others; 0: off). Both read the Ray Reconstruction guides (`rt_guides` 1: written this frame)
  // and the DLAA input `color` (it still holds last frame's scene colour: hits last frame saw take theirs); the helper
  // keeps a world radiance cache and the learned lighting for what the screen never saw.
  uint64_t rt_reflection = 0;
  uint64_t rt_specular = 0;
  uint32_t rt_path_flags = 0;
  uint32_t rt_path_bounces = 0;
  uint32_t rt_path_samples = 0;
  float rt_reflection_range = 0.f;
  uint32_t rt_guides = 0;
  // The addon's (in v8's padding), before v74: RT_OWN_CUTOFF's alpha cut-off (0: 0.5).
  float rt_leaf_cutoff = 0.f;
  // The addon's (v9): the local lights' shadows with RT_LOCAL_LIGHTS in a trace request's flags: `rt_light_count` lights
  // (world position, reach in metres), a ray from each render pixel within a light's reach toward it; out in
  // `rt_light_mask` (R32_UINT at the textures' size, opened with the others; bit i: light i reaches the pixel unblocked).
  float rt_lights[RT_MAX_LIGHTS][4] = {};
  uint32_t rt_light_count = 0;
  // The addon's (in v9's padding; an older addon leaves it 0): RT_SCENE_* for a trace request's scene.
  uint32_t rt_scene_flags = 0;
  uint64_t rt_light_mask = 0;
  // The addon's (v11): the local lights' colours (as rt_lights), which light what the paths meet unseen by the screen.
  float rt_light_colours[RT_MAX_LIGHTS][4] = {};
  uint64_t rt_fog = 0;  // RT_FOG_SHADOWS' output
  // The addon's (v12): frame generation's preset (NVIDIA's A-C as 1-3, written into the driver profile of the helper's
  // exe, which DLSS-G reads when the helper starts it; 0: the driver's own) and the HUD's recomposition (1: the frame's
  // UI, where it differs from the HUD-less image, laid over the generated frames instead of warped with the scene).
  uint32_t fg_preset = 0;
  uint32_t fg_ui = 0;
  // The addon's (v13): frame generation's debug view (1: the HUD-less image presented, without a UI layer; 2: the UI
  // layer tinted magenta over the frame; 0: off).
  uint32_t fg_debug = 0;
  // The helper's (in v13's padding; a helper before 102 leaves it 0: unknown): what its frame generation backend last really did.
  // Bits 0-7: frames presented per rendered frame (0: none generated); bits 8-15: the most it presents here (FSR 2, XeSS and
  // DLSS by the GPU and driver; 0: not known yet); bit 16: the last present went out with V-Sync (an older helper: never); bit 17:
  // DLSS's Auto runs, Dynamic was asked for and this GPU has none (an older helper: never, it ran a fixed 2x).
  uint32_t fg_presented = 0;
  // The addon's (v14): a trace request's placed draws of known BLASes (RT_INSTANCED's every frame they are drawn).
  uint32_t rt_placement_count = 0;
  // The addon's (v18, in v14's padding): how far from the camera along the view swaying placed draws' instances keep
  // their swaying copies (metres; 0: everywhere); past it their placed (still) copies are traced. With the sign set (-0 too) it is
  // the grass's alone: trees keep theirs at every distance (older helpers: everywhere, trees and grass).
  float rt_sway_range = 0.f;
  RtPlacement rt_placements[RT_PLACEMENTS] = {};
  // The helper's (v15): its ray tracing devices so far, one more each time a GPU fault or hang removed the last (the new
  // one's scene is empty: the addon captures every mesh again); the triangles it left out so far (far off or stretched
  // past any part's size: garbage, which spread the scene's bounds until every ray met every instance) and the last
  // capture that had some (its key).
  uint32_t rt_device = 0;
  uint32_t rt_left_out = 0;
  uint64_t rt_left_out_key = 0;
  // The addon's (v16): a trace request's compact draws and the cluster sets new to the helper (their data in the second
  // mapping); the helper's: nonzero when it takes compact draws, one higher each time its full set pool dropped sets
  // (the addon sends the sets it draws again).
  uint32_t rt_compact_count = 0;
  uint32_t rt_new_set_count = 0;
  RtCompactDraw rt_compact[RT_COMPACT_DRAWS] = {};
  RtClusterSet rt_new_sets[RT_NEW_SETS] = {};
  uint32_t rt_compact_ok = 0;
  uint32_t rt_dynamic_uvs = 0;  // the helper's alpha-tested corners a request (RT_DYNAMIC_UVS; an older one's by its GPU's memory; 0: half)
  // The addon's (v17): Ray Reconstruction's specular hit distance (R16F at the textures' size, made with the reflections'
  // textures, opened with the others; 0: none), which a reflections request with RT_REFLECTIONS_RAW writes (metres to
  // what each pixel's reflection rays met; RR_SKY_HIT_DISTANCE where none met, rr_specular.hlsli
  // RrHitDistanceWithoutRay where none were traced). An evaluation with
  // `rr_hit_distance_written` 1 (written this frame, or the add-on's fill: Prepare's `hit_distance_fill`) gives it Ray
  // Reconstruction.
  uint64_t rr_hit_distance = 0;
  uint32_t rr_hit_distance_written = 0;
  // The addon's (in v17's padding; an older addon leaves it 0: AutoExposure): DLSS's exposure for presets J / K, 1 for a
  // display-referred input.
  float dlss_exposure = 0.f;
  // The addon's (v18): the local lights' radius in metres for soft shadows (with Ray Reconstruction each frame a ray to
  // a point of the light's disk; 0: hard), the rays a pixel toward the sun and each light (Ray Tracing at Output
  // Resolution below 100% render scale: the output pixels a render pixel stands for; 0 or 1: one).
  float rt_light_size = 0.f;
  uint32_t rt_shadow_rays = 0;
  uint64_t rt_fog_lights = 0;  // RT_FOG_LIGHTS' output (RGBA16F at rt_fog's size)
  // The addon's (v19): RT_COLOURED_SHADOWS' output (RGBA8 at rt_visibility's size: 1 - the sun light's colour filter, 0
  // none), which a trace with it writes every pixel.
  uint64_t rt_tint = 0;
  // The addon's (v22): which upscaler serves this set of textures (UPSCALER_*; a change makes a new set), which frame
  // generation backend (FG_BACKEND_*, v23: a change makes a new set; before it Streamline's). FSR and XeSS read `view_to_clip`
  // of every evaluation.
  uint32_t upscaler = 0;
  uint32_t fg_backend = 0;
  // The helper's (v23): the frame generation backend that serves this set (Auto's choice).
  uint32_t fg_running = 0;
  // The helper's (in v23's padding, an older helper leaves it 0): the signals asked for NRD that it could not run on
  // (RT_NRD_OFF_*): their built-in ways instead, the addon's own denoisers stay on them.
  uint32_t rt_nrd_off = 0;
  // v24: how many frames a placed mesh's undrawn instances stay and its BLAS is held, for one trace (0: RECENT_FRAMES and
  // RELEASE_FRAMES, the games without Host::keep_placed; 1 with a new scene: the old one's go at once).
  uint32_t rt_kept_frames = 0;
  // v25: Ray Reconstruction's optional inputs, by RR_EXTRA_* (shared at the textures' size, made only when the addon asks; 0:
  // none), and those written for this evaluation (the rest go to it as null).
  uint64_t rr_extra[RR_EXTRA_INPUTS] = {};
  uint32_t rr_extra_written = 0;
  // The helper's (in v25's padding; a helper before 108 leaves it 0): 1 when its last evaluation was asked for Ray
  // Reconstruction and ran DLSS without it (RR did not start, or refused the size, the preset or the evaluation: `status`
  // begins with its reason), so nothing denoises what the rays leave for RR.
  uint32_t rr_refused = 0;
  // The helper's (v30): the set it has open (`generation` as it opened it) and that set's fence as it last read it (at
  // each request and each second without one; all ones: none to read). The addon's watcher follows the helper's GPU work
  // by these (dlaa_bridge.hpp): it has no device of its own in the game.
  uint32_t fence_generation = 0;
  // The helper's (in v30's padding; older helpers leave it 0): why DLSS does not run (DLSS_REFUSED_*, 0: it does). The addon puts a
  // DLSS_REFUSED_FEATURE back to 0 to have DLSS asked again.
  uint32_t dlss_refused = 0;
  uint64_t fence_completed = 0;
  // The addon's (v31): the local lights past the first RT_MAX_LIGHTS (rt_light_count up to RT_ALL_LIGHTS), and the lit
  // mask's first tile row (its set's: the textures' height; 0: no tiles, a bit a light as before v31).
  float rt_lights_more[RT_ALL_LIGHTS - RT_MAX_LIGHTS][4] = {};
  float rt_light_colours_more[RT_ALL_LIGHTS - RT_MAX_LIGHTS][4] = {};
  uint32_t rt_light_tile_row = 0;
  // The addon's (in v31's padding; an older v31 addon leaves it 0: none): Grass Ray Tracing Range, grass (placed or drawn) whose
  // instance lies farther along the view (metres) out of the scene, its still and swaying copies alike.
  float rt_grass_range = 0.f;
  // The addon's (v32): each sent light's falloff (RT_LIGHT_*, as rt_lights / rt_lights_more; older addons: none, smooth).
  uint8_t rt_light_kinds[RT_ALL_LIGHTS] = {};
  // The addon's (v32): RT_DI_* in a trace request, RT_RESTIR_* in a Light Bounce request, and the G-buffer's light surface
  // for Path-Traced Torch Light (RGBA32_UINT at the textures' size: channels 1-3 and the light model selector as bytes;
  // made only when asked; 0: none).
  uint32_t rt_di_flags = 0;
  uint32_t rt_restir_flags = 0;
  uint64_t rt_light_surface = 0;
  // The helper's (v32; older helpers leave it 0): written for each request, RT_DI_OK_* (a set: test with &; the rules at
  // RT_DI_OK_LIGHTS). v35: the DI request sets RT_DI_OK_LIGHTS when it ran Path-Traced Torch Light (clear: it ran no DI:
  // the addon keeps the game's lights); v32-v34: the trace request did.
  uint32_t rt_di_ok = 0;
  // The addon's (v32): Rough Diffuse's roughness (vMF diffuse at the receivers, 0-1; 0: Lambert).
  float rt_diffuse_roughness = 0.f;
  // The addon's (v32; 0: none): Path-Traced Torch Light's two helper-written DI textures (RT_DI_LIGHTS' rules: slm,
  // skinlm: the game's two light models; no ambient occlusion on either), for the addon's composite. With RT_DI_NRD the first holds
  // both models' cleaned light (with RT_DI_BEFORE_BOUNCE their shine alone) and the second stays as the addon cleared it.
  uint64_t rt_di_light[2] = {};
  // The addon's (v33, at the start and with every request; older addons: none, 1): the game's view-space unit in
  // metres, FSR's viewSpaceToMetersFactor (src: FSR SDK 2.4.0 ffx_upscale.h:110, ffx_framegeneration.h:241, "The scale
  // factor to convert view space units to meters"): 1 for the games in metres (the Unreal games send metres too), 0.01 for
  // R.U.S.E.'s centimetres, WH3's campaign map 1 / its metre.
  float metres_per_unit = 1.f;
  // The addon's (in v33's padding; an older v33 addon leaves it 0: none): RT_REFLECTION_* in a reflections request.
  uint32_t rt_reflection_flags = 0;
  // v34 (R-899): an HDR screenshot. The addon's: its copy of the swap chain (a shared texture's handle in the helper, which
  // closes it; 0: none), its DXGI format and the shot's number. The helper's: the number of the last shot it read (the
  // addon's copy may go), its PNG written on a thread of its own.
  uint64_t shot_texture = 0;
  uint32_t shot_format = 0;
  uint32_t shot_serial = 0;
  uint32_t shot_read = 0;
  // The addon's (in v34's padding; an older addon and the harness leave it 0: RT_SHARC_SCENE_SCALE): Radiance Cache
  // Detail, SHaRC's scene scale (its voxels' 1 / size; rt_sharc.hlsli) in a Light Bounce request.
  float rt_sharc_scene_scale = 0.f;
  // v36 (R-2322). The addon's: DLSS's exposure as a 1x1 R16F texture [NV: PG 3.9 p25 "ExposureTexture", presets J
  // and K only; 3.10 p27 "the preferred method"], made and opened with the others (0: none), and whether it holds this
  // evaluation's exposure (else `dlss_exposure`, else AutoExposure). XeSS takes it too.
  uint64_t dlss_exposure_texture = 0;
  // The addon's: frame generation's own motion vectors (at the textures' size, format and units as `motion`'s; 0: none, it
  // takes `motion`) where `motion` holds vectors meant for the upscaler alone [NV: SL ProgrammingGuideDLSS_G.md 5.1 :267
  // "Dense motion vector field"], and whether they are this frame's.
  uint64_t fg_motion = 0;
  uint32_t dlss_exposure_written = 0;
  uint32_t fg_motion_written = 0;
  // The addon's, with each present: the game's sync interval, 1 at most (0: V-Sync off) [NV: ibid. 22.1-22.2 :1097-1127],
  // and 1 when the left mouse button went down this frame (Reflex's flash indicator, ProgrammingGuideReflex.md :142-147).
  uint32_t fg_sync_interval = 0;
  uint32_t fg_left_click = 0;
  // The addon's: a request of its own for NGX's render sizes, for bits 1 << RENDER_SIZES_* at `output_width` x
  // `output_height` (0: none). The helper's: the bits it has answered, the output size they are for, the sizes.
  uint32_t render_sizes_request = 0;
  uint32_t render_sizes_known = 0;
  uint32_t render_sizes_output_width = 0;
  uint32_t render_sizes_output_height = 0;
  RenderSizes render_sizes[RENDER_SIZES_FEATURES][RENDER_SIZES_V36_MODES] = {};
  // v37 (R-2322). The addon's, for a reflections request, a Light Bounce's with NVIDIA's Sky Light (RT_RESTIR_SKY_FORM_SHIFT) or
  // RT_REFLECTIONS_FOG and a DI request's with RT_DI_SUN beside that Sky Light: the cube the game's reflection pass (t4) and its sun draw
  // read, its six faces in the `rt_environment_size` square corner of each slice of a shared RT_ENVIRONMENT_SIZE square x 6 RGBA16F array, or x 12 with
  // the cube its fog reads in slices 6 to 11 (R-2417; a helper before it takes the first six) (0:
  // none), and how many times it wrote them (0: none, the rays' light stays split; the helper copies when it moved). Such a
  // host shares `rt_specular` as R16_FLOAT and sends RT_REFLECTION_WHOLE. That bit needs the R16_FLOAT `rt_specular` with
  // or without the cube (PrepareOptions::environment): on R8_UNORM the helper refuses it, said once (R-2322 Y19 / Y26).
  uint64_t rt_environment = 0;
  uint32_t rt_environment_count = 0;
  uint32_t rt_environment_size = 0;
  // The addon's: what a request for the screen-space reflections' denoiser cleans (0: not that request; 1 every pixel, 2 Half,
  // 3 Quarter). The helper's: 1 when it refused; the addon's own denoiser from the next frame on.
  uint32_t reflect_denoise = 0;
  uint32_t reflect_denoise_off = 0;
  // v39 (R-2382). The helper's, with `render_sizes`: each feature's sizes for NGX's Ultra Quality mode
  // [NV: nvsdk_ngx_defs.h:258 NVSDK_NGX_PerfQuality_Value_UltraQuality], all 0 where NGX gives none.
  RenderSizes render_sizes_ultra_quality[RENDER_SIZES_FEATURES] = {};
  // v41 (R-2647). The addon's: what its settings will ask for (WARM_*) at the display's size, written before any set and at
  // each change, then `warm_serial`; the helper makes it while nothing is asked of it (`ready` is READY_WARMING meanwhile).
  uint32_t warm_features = 0;
  uint32_t warm_output_width = 0;
  uint32_t warm_output_height = 0;
  uint32_t warm_serial = 0;
  // v43 (R-2381). The addon's, in every ray tracing request: the camera's place the shared positions are relative to
  // [NV: NRD-Sample NRDSample.cpp:33 CAMERA_RELATIVE] (xyz, w 1), or 0: they are from the map's origin. `rt_view_projection`, the
  // lights, the captures and frame generation's rows stay in the world.
  float rt_eye[4] = {};
  // The addon's: how far this frame's picture is moved past what `rt_view_projection` holds. xy: `jitter_x` / `jitter_y` under
  // RT_SCENE_JITTER, render pixels (x right, y down); zw: the rest of the game's own float32 sum, pixels x view depth, so a surface
  // at view depth z is moved by xy + zw / z. A place projected by `rt_view_projection` takes these alone: a game that keeps its
  // jitter in that matrix has its share there already.
  float rt_jitter[4] = {};
  // The addon's: the drawn triangles' own normals (R32_UINT, NVIDIA's ndirToOctUnorm32; 0 no normal), or 0: none (step N).
  uint64_t rt_geo_normal = 0;
  // v46, the whole list (Attila 64): the lights in the mapping <name>_lights (0: only the 128 above), RT_LIST_*,
  // the scene's middle grey (middle_grey.hpp; 0: none).
  uint32_t rt_light_total = 0;
  uint32_t rt_light_flags = 0;
  float rt_middle_grey = 0.f;
  uint32_t rt_light_fill = 0;
  // v65, frame generation. The addon's: where the origin of `fg_view_projection`, `fg_previous_view_projection` and `fg_camera`'s
  // position stands in the world, metres; 0: they are the world's own. A game that keeps its camera near 0 (UE's translated
  // world) hands its matrices over as they are, and the generators still get the camera's world position [NV: dxvk-remix
  // rtx_ngx_wrapper.cpp:1087-1102, the motion between the clips apart from cameraPos; AMD: frame-interpolation-ml.md "Camera
  // data"]. In world matrices float32 would lose up to 0.2 pixel at 1 km from the middle, 3 m away, 4K, near plane 0.1 m.
  float fg_world[4] = {};  // xyz, w 0 (v67's handles start on 8 bytes)
  // The addon's (v67; 0: none), both with UAV access at least at the render size, written by the DI request that answers
  // RT_DI_OK_SUN: the sun's share of each pixel (R16G16_FLOAT). x K: what the game's sun draw takes in place of its shadow (0
  // where the pixel's one pick was a torch, above 1 where it was the sun; no shadow map, no other reader). y V: how much of the
  // sun arrives, 0 to 1. Sky: both 1.
  uint64_t rt_sun_share = 0;
  // K's colour with Coloured Shadows (R8G8B8A8_UNORM: 1 - the filter, as rt_tint); rt_tint stays the trace's own ray's.
  uint64_t rt_sun_share_tint = 0;
  // v68, the fog's smoke (dlaa_helper/rt_smoke_map.hlsli): the smoke's nested maps seen from the sun (smoke_map.hpp; R16G16
  // array) and their places (RGBA32F, four texels a map, from the eye; radius 0: no smoke), or 0: the smoke lets the fog's
  // sun through.
  uint64_t rt_smoke_map = 0;
  uint64_t rt_smoke_views = 0;
  // v69 (R-2671), FSR's masks for what is see-through [AMD: super-resolution-upscaler.md:156-166]. The addon's: the two R8_UNORM
  // textures by FSR_MASK_* (the textures' size, their top-left render size written; 0: none) and whether they are this
  // evaluation's. The helper's: what the FSR version that runs takes (ffxQueryDescUpscaleGetResourceRequirements' required and
  // optional bits; 0: not known yet, or it did not say).
  uint64_t fsr_masks[FSR_MASKS] = {};
  uint32_t fsr_masks_written = 0;
  uint32_t fsr_inputs = 0;
  // v71, frame generation. The addon's: the finished picture's distortion field (fg_haze.cs_5_0.hlsl: RGBA16F at half the
  // textures' size; made and opened with the others, 0: none) where an output pass bends it after the depth and the motion were
  // taken, and whether it is this frame's [AMD: frame-interpolation-api.md "Distortion Field"; NV: SL
  // ProgrammingGuideDLSS_G.md 5.1 :270]. XeSS has no input for it.
  uint64_t fg_haze = 0;
  uint32_t fg_haze_written = 0;
  uint32_t fg_haze_end = 0;  // 0 (the block ends on 8 bytes)
  // v72, late light (R-2409; `rt_request` 5, sent after the frame's last late draws, answered in the same frame): the sun on what
  // the game draws over its finished sun light, traced from the surface the add-on drew into the first two. It needs the trace
  // of the same `rt_frame`, `rt_width` and `rt_height`; else nothing runs and the tint's alpha stays the add-on's 0. All four are of
  // the shared textures' size, the picture in their top-left corner; 0: none.
  uint64_t rt_late_depth = 0;       // R32_FLOAT, the surface's SV_Position.z (read where rt_late_surface's w is not 0)
  uint64_t rt_late_surface = 0;     // R16G16B16A16_SNORM: xyz the triangle's normal, world, toward the camera; w 1 (0: no surface)
  uint64_t rt_late_visibility = 0;  // R8_UNORM: the sun that arrives (1: all)
  uint64_t rt_late_tint = 0;        // R8G8B8A8_UNORM: rgb 1 - the light's colour filter, a 1: traced in this request
  float rt_late_unproject[16] = {};  // rt_positions.cs_5_0.hlsl's inverse_view_projection of this frame, its four rows
  // Which surfaces: each layer has a denoiser of its own [NV: RTXPT Sample.cpp:3598-3633]. RT_LATE_*.
  uint32_t rt_late_layer = 0;
  uint32_t rt_late_fill = 0;
  // v73, the light that bounces off a moving body. The addon's: its answers which of last frame's bodies is which of this one's (a
  // shared R32_UINT texture, dlaa_helper/rt_body_map.h BODY_ANSWERS_*; 0: none); its own number of the frame they are for, one higher
  // each frame (0: none); the records its soldiers and its rigid things took in that frame and in the one before; and by placement,
  // capture and compact draw above, its first instance's record (RT_NO_BODY: none).
  uint64_t rt_bodies_texture = 0;
  uint32_t rt_bodies_frame = 0;
  uint32_t rt_soldier_records_now = 0;
  uint32_t rt_soldier_records_last = 0;
  uint32_t rt_rigid_records_now = 0;
  uint32_t rt_rigid_records_last = 0;
  uint32_t rt_placement_bodies[RT_PLACEMENTS] = {};
  uint32_t rt_capture_bodies[RT_CAPTURES] = {};
  uint32_t rt_compact_bodies[RT_COMPACT_DRAWS] = {};
  uint32_t rt_bodies_end = 0;  // the block ends on 8 bytes
  // v74: the alpha cut-off of each capture's and each compact draw's mask, as rt_capture_slices and rt_compact.
  float rt_capture_cutoffs[RT_CAPTURES] = {};
  float rt_compact_cutoffs[RT_COMPACT_DRAWS] = {};
  // v75, torch light for smoke (RT_DI_LIGHT_VOLUME_SMOKE; dlaa_helper/rt_smoke_light.hlsl). The addon's: the two sets, texture arrays
  // of VolumeCells' cells and slices: the light (RGBA16F: r the brightness of the torches' as a white wall facing them shows it (real ones' x 1 / 64), g and b
  // its colour as Co and Cg, a the average of the sun's samples, each 0 or 1; or R16G16_FLOAT, a store of the sun alone: x that average, y
  // the share of frames with a sample), its age in frames (R8_UNORM, a share of 128); 0: none. And the step asked (RT_VOLUME_*).
  uint64_t rt_volume_light[2] = {};
  uint64_t rt_volume_age[2] = {};
  uint32_t rt_volume_quality = 0;
  // The helper's: what Auto is on this graphics card (RT_VOLUME_LOW to _ULTRA; 0: not known yet), for Smoke Light and for the page's
  // Auto RT/PT Quality, and the last frame it wrote a set with the torches in it (0: none).
  uint32_t rt_volume_auto = 0;
  uint32_t rt_volume_frame = 0;
  uint32_t rt_volume_fill = 0;  // from v89 the addon's: a float's bits, the level of the torches' light on smoke x Torch Glow
  // v76. The addon's: the G-buffer's specular F0 (R8G8B8A8_UNORM at the textures' size; 0: none): rgb the strength Ray
  // Reconstruction's guide takes, ^(1 / 2.2), the water's 0.02 too; a 1 where the water was drawn over it; 0 on the sky.
  uint64_t specular_f0 = 0;
  // v77, the materials of the placed draws (0 where no host fills them): the three stream-output buffers' handles (D3D11's legacy
  // ones, global numbers: nobody duplicates or closes them [NV: KickstartRT docs/SDK_Reference.md:451,
  // interop_d3d11/src/PersistentWorkingSet.cpp:84, :91]) and a number that changes with them.
  uint64_t rt_vertex_values = 0;
  uint64_t rt_instance_values = 0;
  uint64_t rt_material_constants = 0;
  uint32_t rt_values_generation = 0;
  uint32_t rt_material_generation = 0;  // changes when the materials' table starts again
  uint32_t rt_material_count = 0;
  uint32_t rt_surface_count = 0;
  uint32_t rt_place_row_count = 0;
  uint32_t rt_values_padding = 0;
  // As rt_captures: a new placed mesh's own draw as RtPlacement::surface, and its first corner in the vertex values (RT_NO_CORNERS). From v94 on
  // a moving capture's: its surface's number (RT_SURFACES + 1 on), and its first instance's place in the instance values (RT_NO_CORNERS: none);
  // one with a place there has its instances' rows in the vertex texture behind its corners, four texels each.
  uint32_t rt_capture_surfaces[RT_CAPTURES] = {};
  uint32_t rt_capture_values[RT_CAPTURES] = {};
  // v79, Far Water From Waves (RT_REFLECTION_WATER_LOBE). The addon's: a R32G32B32A32_UINT texture of the G-buffer's size, water_lobe.hlsli's
  // two words in xy where a river was drawn, 0 elsewhere; 0: none.
  uint64_t rt_water_lobe = 0;
  // v81. The addon's: Ray Reconstruction's diffuse albedo guide with what glows in it (rr_specular.hlsli RrGlowAlbedo;
  // R11G11B10_FLOAT, written with the other guides), or 0: it takes `diffuse_albedo`, which stays the rays' base colour.
  uint64_t rr_diffuse_albedo = 0;
  // v82. The addon's, with an empty set: 1, another set follows at once (the inputs' size or another option changed). The helper lets
  // the old textures go, its upscaler, Ray Reconstruction, frame generation's window and the scene stay [NV: RTXPT v1.9.0
  // Sample.cpp:2738-2757: only the render targets go]. 0: the anti-aliasing left, its NGX feature goes too.
  uint32_t set_exchange = 0;
  uint32_t set_exchange_end = 0;  // padding, the same end in both builds
  // v83. The addon's: the places' other textures (as rt_positions, which is number 0; these are 1 and 2; 0: none, then rt_positions
  // alone holds every frame's). By request: the one it reads, and the one with last frame's as that request compares with them
  // (RT_PLACES_NONE: none). PlacesTurn picks them.
  uint64_t rt_places[2] = {};
  uint32_t rt_places_now = 0;
  uint32_t rt_places_last = 0;
  // v84. The helper's answer after each trace [NV: RTXMG rtxmg/cluster_lod/streaming.cpp:20-37: the memory's owner decides, a refusal is
  // counted, never fatal, and told a few frames later]. rt_room: RT_ROOM_*, above them how many entries it has written into rt_refused.
  uint32_t rt_room = 0;
  uint32_t rt_refused_read = 0;     // the addon's: how many it has read
  uint32_t rt_room_frame = 0;       // the rt_frame all entries go up to; written behind them
  uint32_t rt_trace_frame = 0;      // the rt_frame of the last trace request the helper is done with, traced or not
  uint32_t rt_room_back = 0;        // what the traces up to this rt_frame let go of still meshes is back, their structures too
  uint32_t rt_room_left[3] = {};    // free: still meshes' records, triangles, alpha-tested corners
  uint32_t rt_room_run[2] = {};     // the longest free run of the last two: a mesh above it finds no place
  uint32_t rt_room_coming[3] = {};  // the three of rt_room_left on their way back
  uint32_t rt_room_cut = 0;         // the addon's: a placed mesh not drawn for more frames than this goes with this trace (0: none); the others' kept instances stay
  RtRefused rt_refused[RT_REFUSED] = {};
  // v86, the ground's material at a hit (rt_terrain_bake.hpp FrameOutput). The addon's: the sums' handles in a request that brings new ones
  // (the helper takes them, writes 0 here and closes them), the number of those textures and their side in texels (0: this frame has no
  // levels, the helper lets go of its own); the join's form + 1 (0: no join, no material), the whole-map layer's blends; the levels
  // (centre x, z, half width, sign); the join's textures (PackMaterialTexture, TERRAIN_MAP_*).
  uint64_t rt_ground_sums[RT_GROUND_SUMS] = {};
  uint32_t rt_ground_generation = 0;
  uint32_t rt_ground_size = 0;
  uint32_t rt_ground_join = 0;
  uint32_t rt_ground_blends = 0;
  float rt_ground_levels[RT_GROUND_LEVELS][4] = {};
  uint32_t rt_ground_maps[RT_GROUND_MAPS] = {};
  // The helper's: the number of the textures it holds (0: none; RT_GROUND_REFUSED).
  uint32_t rt_ground_held = 0;
  uint32_t rt_ground_padding = 0;  // the block ends on 8 bytes
  // v87. The addon's, beside rt_volume_light's two sets: the brightness of the torches at the same points without their shadows, averaged
  // alike (R16G16_FLOAT, the light's size; y the share of frames with a sample of the sun; x with real torches theirs), and the torches (R32G32B32A32_UINT,
  // RT_SMOKE_TABLE_WIDTH x RT_SMOKE_TABLE_HEIGHT); 0: none, as in a store of the sun alone.
  uint64_t rt_volume_all[2] = {};
  uint64_t rt_volume_torches[2] = {};
  // v89. The helper's: the last frame it wrote a set with the sun's share in it (0: none).
  uint32_t rt_volume_sun_frame = 0;
  float rt_smoke_brightness = 0.f;  // the addon's: VFX Brightness of smoke and flames, for those that reflections and the paths meet
  // v90. The addon's: NVIDIA's fog march (RT_DI_LIGHT_VOLUME), R16G16B16A16_FLOAT, ((width + 1) / 2) x ((height + 1) / 2) of the
  // textures' size, the request's half render size of it in use: rgb the torches' mean light in the fog, a the sun's share
  // (under 0: no fog on this frame's ray, rt_battle_fog.hlsli FogShareOf); 0: none.
  uint64_t rt_fog_march = 0;
  // Torch and Fire Shadow Range leaves torches out of rt_lights: the brightest of all the frame drew, for the older fog pass; places as
  // rt_lights'. The count 0: rt_lights serve.
  RtLight rt_air_lights[RT_MAX_LIGHTS] = {};
  uint32_t rt_air_light_count = 0;
  uint32_t rt_air_fill = 0;
  // RT_BOUNCE_STRENGTH_VERSION. The addon's: the Light Bounce's Strength, which the game's sun draw puts on the bounce, in a Light Bounce
  // request (0: 1). With RT_DI_NRD NRD weighs the light as the picture gets it.
  float rt_bounce_strength = 0.f;
  // The addon's (in its padding; an older addon leaves it 0: none, an older helper ignores it): Bounced Light Distance, a Light Bounce
  // request's: a surface farther from the camera (as rt_bounce_range) gets only the sky from its own paths' rays under Ray Reconstruction.
  float rt_bounce_camera_range = 0.f;
  // v94, the materials of what moves: how many surfaces it has this frame, and the stream-output buffer of its corners' values (as
  // rt_vertex_values, under the same rt_values_generation).
  uint32_t rt_moving_surface_count = 0;
  // The helper's (in v94's padding; an older one leaves it 0): how many GPU resets took ray tracing's device in this game session. The
  // addon hands the count on to the next helper (dlaa_bridge.hpp StopSession, Start).
  uint32_t rt_losses = 0;
  uint64_t rt_moving_values = 0;
  // RR_LAST_GUIDES_VERSION. The addon's, with Ray Reconstruction: b0 of its last pass over the two colour guides (aa_rr_guides_last.cs_5_0.hlsl
  // guides_camera), and which of its parts the helper runs behind what the mirrors show (RR_LAST_*; 0: none, or the addon has run it itself).
  float rr_last_camera[RR_LAST_CAMERA] = {};
  uint32_t rr_last_guides = 0;
  uint32_t rr_last_guides_fill = 0;
  // FG_HUD_ALPHA_VERSION, frame generation. The addon's: how much of the finished picture's light is the HUD's own (R8_UNORM of the
  // display's size, 0: no HUD, 1: nothing of the scene shows; made and opened with the others, 0: none), and whether it is this
  // frame's [NV: ProgrammingGuideDLSS_G.md 5.1 "UI Alpha"].
  uint64_t fg_hud_alpha = 0;
  uint32_t fg_hud_alpha_written = 0;
  uint32_t fg_hud_alpha_end = 0;  // 0 (the block ends on 8 bytes)
  // ADDED_CORNERS_VERSION, with the frame's materials (rt_surface_count or rt_moving_surface_count): the meshes that get their corners' values
  // without a capture. None of them is in rt_captures.
  uint32_t rt_added_count = 0;
  // The addon's (in this version's padding; an older addon leaves it 0: none, an older helper ignores it): Grass Fades Out, the last share of
  // rt_grass_range over which grass thins out (0 to .5).
  float rt_grass_fade = 0.f;
  RtAddedCorners rt_added_corners[RT_CAPTURES] = {};
  // SMOOTH_EDGES_VERSION, the addon's: Smooth Shadow Edges, RT_SMOOTH_EDGES_*.
  uint32_t rt_smooth_edges = 0;
  uint32_t rt_smooth_edges_end = 0;  // the block ends on 8 bytes
  // RT_LATE_BOUNCE_VERSION: the light that bounces onto the solid late surfaces, by the paths of the same frame's Light Bounce request
  // started from them. All three of the late textures' size, or 0: none. The add-on's draws write the first two (surface_export.hpp
  // Target, read by forward_surface.hlsli), and the add-on clears the third before each request that asks. Raw where that Light Bounce
  // request had RT_PATH_RECONSTRUCTED, else through a REBLUR of that layer's own (v112); no answer where that one can not be made.
  uint64_t rt_late_material = 0;  // R32G32B32A32_UINT
  uint64_t rt_late_drawn = 0;     // R32G32B32A32_UINT, xy written
  uint64_t rt_late_bounce = 0;    // R16G16B16A16_FLOAT: rgb as rt_bounce's, w 1: traced in this request (0: no answer)
  uint32_t rt_late_bounced = 0;   // this late request asks it (RT_LATE_SOLID's alone)
  uint32_t rt_late_bounce_fill = 0;
  // RT_LATE_REFLECTION_VERSION: the light their gloss reflects, by the rays of the same frame's reflections request started from them;
  // that request's REFLECT_WHOLE with RT_REFLECTIONS_RAW alone, the noise as Ray Reconstruction takes it. In the late textures' size, or
  // 0: none, and the add-on clears it before each request that asks.
  // R16G16B16A16_FLOAT: rgb the light with the surface's Fresnel in it, without the fog in front; w the distance the reflected light
  // came from (RR_SKY_HIT_DISTANCE: the sky), below 0: traced and no ray left the surface, 0: no answer.
  uint64_t rt_late_reflection = 0;
  uint32_t rt_late_reflected = 0;  // this late request asks it (RT_LATE_SOLID's alone)
  uint32_t rt_late_reflection_fill = 0;
  // RT_LATE_TORCHES_VERSION: the torches' light on them, by the lights and the settings of the same frame's DI request (RT_DI_LIGHTS, without
  // RT_DI_NRD), the noise as Ray Reconstruction takes it. In the late textures' size, or 0: none, and the add-on clears it before each
  // request that asks.
  uint64_t rt_late_torches = 0;   // R16G16B16A16_FLOAT: rgb the light, matte and shine together as rt_di_light's sum; w 1: worked out, 0: no answer
  uint32_t rt_late_torched = 0;   // this late request asks it (RT_LATE_SOLID's alone)
  uint32_t rt_late_torches_fill = 0;
  // RT_PIECES_VERSION. The addon's: every buffer that a request may name, each time (OURS OP-299); the rows' buffer; the smoke's squares'; the test's two
  // (0: no test asked); which of two sets of pieces this scene lies in.
  RtPiece rt_pieces[RT_PIECES] = {};
  RtPiece rt_rows_buffer = {};
  RtPiece rt_smoke_buffer = {};
  RtPiece rt_piece_test[2] = {};
  uint32_t rt_piece_set = 0;
  uint32_t rt_piece_answer = 0;  // the helper's
  // As rt_compact and rt_captures: where in the rows' buffer the draw's rows start, in texels (RT_NO_ROWS: it has none).
  uint32_t rt_compact_rows[RT_COMPACT_DRAWS] = {};
  uint32_t rt_capture_rows[RT_CAPTURES] = {};
  // RT_SEE_THROUGH_VERSION: a late request of RT_LATE_SEE_THROUGH, right before the pass that lays those leaves and grass over the scene. All three
  // of the render size, or 0: none. The add-on writes them before each such request (see_through_ask.cs_5_0.hlsl), the first one with "no answer".
  uint64_t rt_see_through = 0;        // R16G16B16A16_FLOAT, the helper's: rgb the layers' light, a what they let through; below 0: no answer
  uint64_t rt_see_through_alpha = 0;  // R8G8_UNORM: the nearest layer's alpha (0: no layer), then 1 where the rays lack a draw
  uint64_t rt_see_through_depth = 0;  // R32_FLOAT: the game's depth behind them, where the camera's rays end
  uint32_t rt_see_through_layers = 0;  // the most of them a pixel gets
  uint32_t rt_see_through_fill = 0;
  // RT_LAYERS_VERSION: that request's scene, the layers' draws of its frame alone. Two shared buffers of the add-on's, which it writes from their start
  // in every frame and the helper reads in this request alone. With it go the materials that are new since the last trace (rt_material_count,
  // rt_place_row_count and the two generations).
  uint64_t rt_layer_corners = 0;
  uint64_t rt_layer_values = 0;
  uint32_t rt_layer_generation = 0;  // goes up when they were made again
  uint32_t rt_layer_draw_count = 0;  // 0: no scene, nothing is answered
  uint32_t rt_layer_corner_count = 0;
  uint32_t rt_layer_fill = 0;
  RtLayerDraw rt_layer_draws[RT_LAYER_DRAWS] = {};
};
constexpr uint32_t RT_PLACES_NONE = 0xFFFFFFFFu;
// The places' textures in turn, so that last frame's need no copy [NV: RTX Remix rtx_resources.h:346, :525, :531-532: the world positions in
// two textures that change roles each frame; RTXDI FullSample Source/RenderTargets.cpp:292-304]. The water is a second surface with a last
// frame of its own [NV: RTXPT 1.9.0 Sample.h:498, Sample.cpp:3585-3594: a denoiser with its history for each layer of a pixel]: its
// reflections start on it, written after the frame's light was traced from the ground below, and the next frame compares with both.
// [OURS OP-402: three textures, not a pair for each surface: of last frame's two only one is still compared with once this frame's water is written.]
struct PlacesTurn {
  struct Written {
    uint32_t texture = RT_PLACES_NONE;
    uint32_t frame = 0;
    // Its texture, if `frame` is the one after it.
    [[nodiscard]] constexpr uint32_t Before(uint32_t next) const { return (frame + 1 == next) ? texture : RT_PLACES_NONE; }
  };
  uint32_t now = 0;          // the texture the next request reads
  uint32_t trace_last = RT_PLACES_NONE;
  uint32_t reflect_last = RT_PLACES_NONE;
  Written ground;            // a frame's trace's
  Written paths;             // a frame's first Light Bounce's or reflections request's
  Written paths_before;      // the frame before's
  Written water;             // a frame's reflections', from the water
  bool water_kept = false;   // `water` is what the next frame's reflections compare with (Softer Water Reflections)
  bool water_softer = false;  // this frame's asks that; kept once its request went to the helper

  // The first of `count` textures that is none of `held`, the last if all are; nothing names what it held any more.
  constexpr void Take(uint32_t count, std::initializer_list<uint32_t> held) {
    now = 0;
    while (now + 1 < count && std::ranges::find(held, now) != held.end()) ++now;
    for (Written* written : {&ground, &paths, &paths_before, &water}) {
      if (written->texture == now) written->texture = RT_PLACES_NONE;
    }
  }
  // The texture for `frame`'s places from the ground's depth.
  constexpr uint32_t TakeGround(uint32_t count, uint32_t frame) {
    if (ground.texture != RT_PLACES_NONE && ground.frame == frame) return now;
    Take(count, {ground.Before(frame), paths.Before(frame), water.Before(frame)});
    trace_last = ground.Before(frame);
    ground = {.texture = now, .frame = frame};
    return now;
  }
  // The texture for `frame`'s places from the water's depth, before its reflections; `kept`: Softer Water Reflections.
  constexpr uint32_t TakeWater(uint32_t count, uint32_t frame, bool kept) {
    const bool light_first = paths.texture != RT_PLACES_NONE && paths.frame == frame;
    reflect_last = (light_first ? paths_before : paths).Before(frame);
    if (light_first && kept && water_kept && water.frame + 1 == frame) {
      reflect_last = water.texture;  // none, if its texture went
    }
    // Without a third texture one of the two goes, and what compares with it finds none.
    Take(count, {ground.texture, reflect_last});
    if (reflect_last == now) {
      reflect_last = RT_PLACES_NONE;
    }
    water = {.texture = now, .frame = frame};
    water_kept = false;
    water_softer = light_first && kept;
    return now;
  }
  // `frame`'s Light Bounce or reflections go to the helper: what they compare with.
  constexpr uint32_t ForPaths(uint32_t frame) {
    const bool first = paths.texture == RT_PLACES_NONE || paths.frame != frame;
    if (first) {
      paths_before = paths;
      paths = {.texture = now, .frame = frame};
    }
    if (water.texture == now && water.frame == frame) {
      water_kept = water_softer;
      return reflect_last;
    }
    return paths_before.Before(frame);
  }
};
// The sun's and the torches' rays from round things: 0 from the flat triangle, 1 lifted near the shadow's edge, 2 always lifted (rt_scene.hlsli SMOOTH_EDGES_*).
constexpr uint32_t RT_SMOOTH_EDGES_VALUE = 3;
constexpr uint32_t RT_SMOOTH_EDGES_CORNERS_ALONE = 4;  // the materials came for their corners alone, without textures: no hit reads them
constexpr uint32_t RT_NO_BODY = 0xFFFFFFFFu;
constexpr uint32_t RT_LATE_WATER = 0;
constexpr uint32_t RT_LATE_SOLID = 1;  // what fades (R-2321)
constexpr uint32_t RT_LATE_LAYERS = 2;
constexpr uint32_t RT_LATE_SEE_THROUGH = 2;  // blended leaves and grass (rt_see_through): no surface, no sun denoiser
constexpr uint32_t RT_LATE_REQUESTS = 3;     // RT_LATE_LAYERS and that one
constexpr uint32_t RT_NO_CORNERS = 0xFFFFFFFFu;
// SHaRC's default scene scale: RTX Remix's voxelSize 0.02 [NV: dxvk-remix rtx_spatially_hashed_radiance_cache.h:113], the guide's
// start [NV: SHARC AGENTS.md:312].
constexpr float RT_SHARC_SCENE_SCALE = 50.f;

// The block's size for a version (an older addon's ends earlier).
constexpr size_t SharedBytes(uint32_t version) {
  if (version >= RT_LAYERS_VERSION) return sizeof(Shared);
  if (version >= RT_SEE_THROUGH_VERSION) return offsetof(Shared, rt_layer_corners);
  if (version >= RT_PIECES_VERSION) return offsetof(Shared, rt_see_through);
  if (version >= 114) return offsetof(Shared, rt_pieces);  // RT_LATE_TORCHES_VERSION's; v115: no bytes
  if (version >= RT_LATE_REFLECTION_VERSION) return offsetof(Shared, rt_late_torches);
  if (version >= RT_LATE_BOUNCE_VERSION) return offsetof(Shared, rt_late_reflection);  // v112: no bytes
  if (version >= 107) return offsetof(Shared, rt_late_material);  // v109: no bytes
  if (version >= 105) return offsetof(Shared, rt_smooth_edges);
  if (version >= 100) return offsetof(Shared, rt_added_count);
  if (version >= 96) return offsetof(Shared, fg_hud_alpha);
  if (version >= MOVING_VERSION) return offsetof(Shared, rr_last_camera);  // v95: no bytes
  if (version >= RT_BOUNCE_STRENGTH_VERSION) return offsetof(Shared, rt_moving_surface_count);
  if (version >= RT_FOG_MARCH_VERSION) return offsetof(Shared, rt_bounce_strength);
  if (version >= 89) return offsetof(Shared, rt_fog_march);
  if (version >= 87) return offsetof(Shared, rt_volume_sun_frame);  // v88: no bytes
  if (version >= 86) return offsetof(Shared, rt_volume_all);
  if (version >= 84) return offsetof(Shared, rt_ground_sums);  // v85: no bytes
  if (version >= 83) return offsetof(Shared, rt_room);
  if (version >= 82) return offsetof(Shared, rt_places);
  if (version >= 81) return offsetof(Shared, set_exchange);
  if (version >= 79) return offsetof(Shared, rr_diffuse_albedo);
  if (version >= 77) return offsetof(Shared, rt_water_lobe);  // v78: no bytes
  if (version >= 76) return offsetof(Shared, rt_vertex_values);
  if (version >= 75) return offsetof(Shared, specular_f0);
  if (version >= 74) return offsetof(Shared, rt_volume_light);
  if (version >= 73) return offsetof(Shared, rt_capture_cutoffs);
  if (version >= 72) return offsetof(Shared, rt_bodies_texture);
  if (version >= 71) return offsetof(Shared, rt_late_depth);
  if (version >= 69) return offsetof(Shared, fg_haze);  // v70: no bytes
  if (version >= 68) return offsetof(Shared, fsr_masks);
  if (version >= 67) return offsetof(Shared, rt_smoke_map);
  if (version >= 65) return offsetof(Shared, rt_sun_share);  // v66: no bytes
  if (version >= 46) return offsetof(Shared, fg_world);  // v64: no bytes
  if (version >= 43) return offsetof(Shared, rt_light_total);  // v44, v45: no bytes
  if (version >= 41) return offsetof(Shared, rt_eye);  // v42: no bytes
  if (version >= 39) return offsetof(Shared, warm_features);
  if (version >= 37) return offsetof(Shared, render_sizes_ultra_quality);  // v38: no bytes
  if (version == 36) return offsetof(Shared, rt_environment);
  if (version >= 34) return offsetof(Shared, dlss_exposure_texture);
  if (version == 33) return offsetof(Shared, shot_texture);
  if (version == 32) return offsetof(Shared, metres_per_unit);
  if (version == 31) return offsetof(Shared, rt_light_kinds);
  if (version == 30) return offsetof(Shared, rt_lights_more);
  if (version >= 25) return offsetof(Shared, fence_generation);
  if (version == 24) return offsetof(Shared, rr_extra);
  if (version == 23) return offsetof(Shared, rt_kept_frames);
  if (version == 22) return offsetof(Shared, fg_running);
  if (version >= 19) return offsetof(Shared, upscaler);
  if (version == 18) return offsetof(Shared, rt_tint);
  if (version == 17) return offsetof(Shared, rt_light_size);
  if (version == 16) return offsetof(Shared, rr_hit_distance);
  if (version == 15) return offsetof(Shared, rt_compact_count);
  if (version == 14) return offsetof(Shared, rt_device);
  if (version == 13) return offsetof(Shared, rt_placement_count);
  if (version == 12) return offsetof(Shared, fg_debug);
  if (version == 11) return offsetof(Shared, fg_preset);
  if (version >= 9) return offsetof(Shared, rt_light_colours);
  if (version == 8) return offsetof(Shared, rt_lights);
  if (version == 7) return offsetof(Shared, rt_reflection);
  if (version == 6) return offsetof(Shared, rt_light);
  if (version == 5) return offsetof(Shared, rt_sun_softness);
  if (version == 4) return offsetof(Shared, fg_window);
  return version == 3 ? offsetof(Shared, rt_vertices) : offsetof(Shared, diffuse_albedo);
}
static_assert(SharedBytes(31) == offsetof(Shared, rt_grass_range) + sizeof(float), "v32 starts right after v31's block");
static_assert(offsetof(Shared, rt_light_surface) == offsetof(Shared, rt_restir_flags) + sizeof(uint32_t),
              "no padding before v32's 64-bit handle in the 32- and 64-bit builds");
static_assert(SharedBytes(32) == offsetof(Shared, rt_di_light) + sizeof(Shared::rt_di_light),
              "v33 starts right after v32's block");
static_assert(SharedBytes(33) == offsetof(Shared, rt_reflection_flags) + sizeof(uint32_t),
              "v34 starts right after v33's block in both builds");
static_assert(SharedBytes(35) == offsetof(Shared, rt_sharc_scene_scale) + sizeof(float),
              "v36 starts right after v34's and v35's block in both builds");
static_assert(SharedBytes(36) == offsetof(Shared, render_sizes) + sizeof(Shared::render_sizes),
              "v37 starts right after v36's block in both builds");
static_assert(SharedBytes(38) == offsetof(Shared, reflect_denoise_off) + sizeof(uint32_t),
              "v39 starts right after v37's and v38's block in both builds");
static_assert(SharedBytes(39) == offsetof(Shared, render_sizes_ultra_quality) + sizeof(Shared::render_sizes_ultra_quality),
              "v41 starts right after v39's block in both builds");
static_assert(SharedBytes(42) == offsetof(Shared, warm_serial) + sizeof(uint32_t),
              "v43 starts right after v41's block in both builds");
static_assert(offsetof(Shared, rt_geo_normal) == offsetof(Shared, rt_jitter) + sizeof(Shared::rt_jitter),
              "no padding before v43's 64-bit handle in the 32- and 64-bit builds");
static_assert(SharedBytes(45) == offsetof(Shared, rt_geo_normal) + sizeof(uint64_t),
              "v46 starts right after v43's block in both builds");
static_assert(SharedBytes(46) == offsetof(Shared, rt_light_fill) + sizeof(uint32_t),
              "v65 starts right after v46's block in both builds");
static_assert(SharedBytes(65) == offsetof(Shared, fg_world) + sizeof(Shared::fg_world),
              "no padding before v67's 64-bit handles in the 32- and 64-bit builds");
static_assert(SharedBytes(67) == offsetof(Shared, rt_sun_share_tint) + sizeof(uint64_t),
              "v68 starts right after v67's block in both builds");
static_assert(SharedBytes(68) == offsetof(Shared, rt_smoke_views) + sizeof(uint64_t),
              "v69 starts right after v68's block in both builds");
static_assert(SharedBytes(69) == offsetof(Shared, fsr_inputs) + sizeof(uint32_t),
              "v71 starts right after v69's block in both builds");
static_assert(SharedBytes(71) == offsetof(Shared, fg_haze_end) + sizeof(uint32_t),
              "v72 starts right after v71's block in both builds");
static_assert(SharedBytes(72) == offsetof(Shared, rt_late_fill) + sizeof(uint32_t),
              "v73 starts right after v72's block in both builds");
static_assert(SharedBytes(73) == offsetof(Shared, rt_bodies_end) + sizeof(uint32_t),
              "v74 starts right after v73's block in both builds");
static_assert(SharedBytes(74) == offsetof(Shared, rt_compact_cutoffs) + sizeof(Shared::rt_compact_cutoffs),
              "v75 starts right after v74's block in both builds");
static_assert(SharedBytes(75) == offsetof(Shared, rt_volume_fill) + sizeof(uint32_t),
              "v76 starts right after v75's block in both builds");
static_assert(SharedBytes(76) == offsetof(Shared, specular_f0) + sizeof(uint64_t),
              "v77 starts right after v76's block in both builds");
static_assert(SharedBytes(78) == offsetof(Shared, rt_capture_values) + sizeof(Shared::rt_capture_values),
              "v79 starts right after v77's block in both builds");
static_assert(SharedBytes(79) == offsetof(Shared, rt_water_lobe) + sizeof(uint64_t),
              "v81 starts right after v79's block in both builds");
static_assert(SharedBytes(81) == offsetof(Shared, rr_diffuse_albedo) + sizeof(uint64_t),
              "v82 starts right after v81's block in both builds");
static_assert(SharedBytes(82) == offsetof(Shared, set_exchange_end) + sizeof(uint32_t),
              "v83 starts right after v82's block in both builds");
static_assert(SharedBytes(83) == offsetof(Shared, rt_places_last) + sizeof(uint32_t),
              "v84 starts right after v83's block in both builds");
static_assert(offsetof(Shared, rt_refused) == offsetof(Shared, rt_room_cut) + sizeof(uint32_t),
              "no padding before v84's entries in the 32- and 64-bit builds");
static_assert(SharedBytes(85) == offsetof(Shared, rt_refused) + sizeof(Shared::rt_refused),
              "v86 starts right after v84's block in both builds");
static_assert(SharedBytes(86) == offsetof(Shared, rt_ground_padding) + sizeof(uint32_t),
              "v87 starts right after v86's block in both builds");
static_assert(SharedBytes(88) == offsetof(Shared, rt_volume_torches) + sizeof(Shared::rt_volume_torches),
              "v89 starts right after v87's block in both builds");
static_assert(SharedBytes(89) == offsetof(Shared, rt_smoke_brightness) + sizeof(float),
              "v90 starts right after v89's block in both builds");
static_assert(SharedBytes(RT_FOG_MARCH_VERSION) == offsetof(Shared, rt_air_fill) + sizeof(uint32_t),
              "v91 starts right after v90's block in both builds");
static_assert(SharedBytes(RT_BOUNCE_STRENGTH_VERSION) == offsetof(Shared, rt_bounce_camera_range) + sizeof(float),
              "v94 starts right after v91's block in both builds");
static_assert(SharedBytes(MOVING_VERSION) == offsetof(Shared, rt_moving_values) + sizeof(uint64_t),
              "v96 starts right after v94's block in both builds");
static_assert(SharedBytes(96) == offsetof(Shared, rr_last_guides_fill) + sizeof(uint32_t),
              "v100 starts right after v96's block in both builds");
static_assert(SharedBytes(100) == offsetof(Shared, fg_hud_alpha_end) + sizeof(uint32_t),
              "v105 starts right after v100's block in both builds");
static_assert(SharedBytes(105) == offsetof(Shared, rt_added_corners) + sizeof(Shared::rt_added_corners),
              "v107 starts right after v105's block in both builds");
static_assert(SharedBytes(107) == offsetof(Shared, rt_smooth_edges_end) + sizeof(uint32_t),
              "v111 starts right after v107's block in both builds");
static_assert(SharedBytes(RT_LATE_BOUNCE_VERSION) == offsetof(Shared, rt_late_bounce_fill) + sizeof(uint32_t),
              "v113 starts right after v111's block in both builds");
static_assert(SharedBytes(RT_LATE_REFLECTION_VERSION) == offsetof(Shared, rt_late_reflection_fill) + sizeof(uint32_t),
              "v114 starts right after v113's block in both builds");
static_assert(SharedBytes(114) == offsetof(Shared, rt_late_torches_fill) + sizeof(uint32_t),
              "v116 starts right after v114's block in both builds");
static_assert(SharedBytes(RT_PIECES_VERSION) == offsetof(Shared, rt_capture_rows) + sizeof(Shared::rt_capture_rows),
              "v118 starts right after v116's block in both builds");
static_assert(SharedBytes(RT_SEE_THROUGH_VERSION) == offsetof(Shared, rt_see_through_fill) + sizeof(uint32_t),
              "v119 starts right after v118's block in both builds");
static_assert(sizeof(Shared) == offsetof(Shared, rt_layer_draws) + sizeof(Shared::rt_layer_draws),
              "the block ends at its last field in both builds");
static_assert(SharedBytes(VERSION) == sizeof(Shared), "VERSION's block is the whole one: a field came with its number");
// The battle recordings of 12-23 hold version 46's block: a later field goes behind rt_light_fill, with version 61 or higher.
static_assert(offsetof(Shared, rt_eye) == 964936 && offsetof(Shared, rt_light_total) == 964976 && SharedBytes(46) == 964992,
              "version 46's recordings could not be read");

// The helper's word (rt_status) where the graphics card or its driver has no DirectX Raytracing 1.1: no ray tracing on it, for good.
constexpr const char* NO_RAY_TRACING = "Ray tracing needs a GPU and driver with DXR 1.1";
// Its word after repeated failures, and what it adds, there and where its rays could not start, when the card's memory was full then
// [NV: dxvk-remix a437ee8 rtx_ngx_wrapper.cpp:158-164 "Likely cause: Video memory is full"].
constexpr const char* RAYS_OFF = "Ray tracing off after repeated failures (renodx-tw-dlaa64.log): restart the game";
constexpr const char* RAYS_OFF_MEMORY = ". Likely cause: the graphics card's memory is full";

// One reading of a full card: this process over Windows' budget, or less free on the card (nullopt: not known) than CARD_FULL_BYTES.
constexpr uint64_t CARD_FULL_BYTES = uint64_t{64} << 20;
constexpr bool VideoMemoryFull(uint64_t used, uint64_t budget, std::optional<uint64_t> card_free) {
  return used > budget || (card_free && *card_free < CARD_FULL_BYTES);
}
// Whether the card's memory is short, for the player's page: video memory refused, or the card found full, in the last WINDOW_MS [NV: dxvk-remix
// a437ee8 dxvk_memory_diagnostics.cpp:37, :174-179, for a refusal. OURS: for a full card too, or the note would come and go with each reading].
class ShortMemory {
 public:
  static constexpr uint64_t WINDOW_MS = 10000;
  // Any thread: the helper's workers are refused memory too.
  void Found(uint64_t now_ms, uint64_t for_ms = WINDOW_MS) {
    uint64_t until_ms = until_ms_.load(std::memory_order_relaxed);
    while (until_ms < now_ms + for_ms && !until_ms_.compare_exchange_weak(until_ms, now_ms + for_ms, std::memory_order_relaxed)) {
    }
  }
  [[nodiscard]] bool Now(uint64_t now_ms) const { return now_ms < until_ms_.load(std::memory_order_relaxed); }

 private:
  std::atomic<uint64_t> until_ms_ = 0;
};

// The helper's exit codes (not in the block: no version), each end of its own (dlaa_helper/main.cpp) and the addon's
// TerminateProcess; the addon logs them with HelperExitMeaning. Any other code is Windows' for a crash.
constexpr uint32_t HELPER_EXIT_DONE = 0;  // the game ended; a rescue: every fence signalled
constexpr uint32_t HELPER_EXIT_COMMAND_LINE = 1;
constexpr uint32_t HELPER_EXIT_NOT_FOUND = 2;     // the game's process, shared memory or events
constexpr uint32_t HELPER_EXIT_VERSION = 3;       // the block another version's
constexpr uint32_t HELPER_EXIT_NO_D3D11 = 4;      // no D3D11.4 device on the game's GPU
constexpr uint32_t HELPER_EXIT_D3D11_LOST = 5;    // its D3D11 device removed, no new one
constexpr uint32_t HELPER_EXIT_REQUEST_WAIT = 6;  // its wait for requests failed
constexpr uint32_t HELPER_EXIT_RESTART = 7;       // a GPU reset removed Streamline's devices: the addon starts a fresh one
// A game session's fresh helpers after GPU resets (the addon's "restarts <n>" argument, n so far): the last one runs
// without Streamline, so DLSS Frame Generation stays off until the game restarts (dlaa_helper/main.cpp).
constexpr uint32_t HELPER_RESTARTS = 3;
// The rescue's first failed step (its line in the helper's log has the value).
constexpr uint32_t HELPER_EXIT_RESCUE_GAME = 10;        // OpenProcess
constexpr uint32_t HELPER_EXIT_RESCUE_FACTORY = 11;     // CreateDXGIFactory1
constexpr uint32_t HELPER_EXIT_RESCUE_ADAPTER = 12;     // EnumAdapterByLuid
constexpr uint32_t HELPER_EXIT_RESCUE_DEVICE = 13;      // D3D12CreateDevice
constexpr uint32_t HELPER_EXIT_RESCUE_HANDLE = 14;      // DuplicateHandle
constexpr uint32_t HELPER_EXIT_RESCUE_FENCE = 15;       // OpenSharedHandle
constexpr uint32_t HELPER_EXIT_RESCUE_SIGNAL = 16;      // a Signal, registration or wait failed (after a failed set: the game's signal did not come in 2 s)
constexpr uint32_t HELPER_EXIT_GPU_UNFINISHED = 483;    // ERROR_DEVICE_HARDWARE_ERROR: unproven_gpu_completion
// The CRT's ends that skip the helper's exception filter (its handlers log them first).
constexpr uint32_t HELPER_EXIT_UNCAUGHT_EXCEPTION = 0xE0000001;
constexpr uint32_t HELPER_EXIT_PURE_CALL = 0xE0000002;
constexpr uint32_t HELPER_EXIT_INVALID_PARAMETER = 0xE0000003;
constexpr uint32_t HELPER_EXIT_ABORT = 0xE0000004;
constexpr uint32_t HELPER_EXIT_ENDED_BY_ADDON = 0xE0000010;  // the addon's TerminateProcess (stuck, no answer, the unload)

constexpr const char* HelperExitMeaning(uint32_t code) {
  switch (code) {
    case HELPER_EXIT_DONE:               return "ended normally";
    case HELPER_EXIT_COMMAND_LINE:       return "a bad command line (or an older helper's start-up failure)";
    case HELPER_EXIT_NOT_FOUND:          return "the game's process, shared memory or events not found";
    case HELPER_EXIT_VERSION:            return "another bridge version";
    case HELPER_EXIT_NO_D3D11:           return "no D3D11.4 device on the game's GPU";
    case HELPER_EXIT_D3D11_LOST:         return "its D3D11 device removed, no new one";
    case HELPER_EXIT_REQUEST_WAIT:       return "its wait for requests failed";
    case HELPER_EXIT_RESTART:            return "a GPU reset removed Streamline's devices: a fresh helper follows";
    case HELPER_EXIT_RESCUE_GAME:        return "the rescue could not open the game's process";
    case HELPER_EXIT_RESCUE_FACTORY:     return "the rescue had no DXGI factory";
    case HELPER_EXIT_RESCUE_ADAPTER:     return "the rescue did not find the game's GPU";
    case HELPER_EXIT_RESCUE_DEVICE:      return "the rescue had no D3D12 device";
    case HELPER_EXIT_RESCUE_HANDLE:      return "the rescue could not take a fence's handle";
    case HELPER_EXIT_RESCUE_FENCE:       return "the rescue could not open a fence";
    case HELPER_EXIT_RESCUE_SIGNAL:      return "the rescue could not signal a fence";
    case HELPER_EXIT_GPU_UNFINISHED:     return "its GPU work did not finish on a live device";
    case HELPER_EXIT_UNCAUGHT_EXCEPTION: return "an uncaught C++ exception";
    case HELPER_EXIT_PURE_CALL:          return "a pure virtual call";
    case HELPER_EXIT_INVALID_PARAMETER:  return "an invalid CRT parameter";
    case HELPER_EXIT_ABORT:              return "an abort";
    case HELPER_EXIT_ENDED_BY_ADDON:     return "ended by the addon";
    case 0x103:                          return "still running";  // STILL_ACTIVE
    case 0xC0000005:                     return "an access violation";
    case 0xC00000FD:                     return "a stack overflow";
    case 0xC0000374:                     return "a heap corruption";
    case 0xC0000409:                     return "a fast fail (a CRT or security check)";
    default:                             return "a crash or Windows' end";
  }
}

}  // namespace twattila::dlaa_bridge
