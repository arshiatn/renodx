/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's scene (dlaa_helper/rt_d3d12.hpp; D3D12): the TLAS, each geometry's record (its instance's
// InstanceID plus the geometry's index: static meshes one each, the frame's units one per draw), the leaves' UVs and
// opacity masks, every triangle's normal; traversal with the leaves' alpha test, and the passes' shared helpers. With
// DXR 1.2 (shader model 6.9) the leaves' opacity micromaps answer most of a leaf in hardware.
// World units: metres, y up.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_HLSLI_

#include "../stored_float.hlsli"
#include "../rt_capture_imposter_picture.hlsli"
#include "../torch_falloff.hlsli"
#include "./rt_corner_places.h"
#include "./rt_fade_word.hlsli"
#include "./rt_hit_textures.hlsli"
#include "./rt_surface_normal.hlsli"

RaytracingAccelerationStructure scene : register(t0);
RaytracingAccelerationStructure smoke_scene : register(t15);  // the smoke alone (SMOKE_MET: built)
// The passes that ask the last trace's scene (LAST_SCENE_PASS; none of them reads smoke): the host binds it at the smoke's
// root address. A hit in it answers whether something is there and whether it is opaque: its normals and UVs may be gone. Its bottom
// levels, clusters and micromap arrays live as long as it is asked (rays read the arrays: DXR Raytracing.md:4478); vertex
// and index buffers need not.
#if defined(DI_GRADIENT)
// This pass's rays meet the smoke too: the last trace's scene comes by the table (rt_d3d12.hpp SCENE_LAST; null while none is kept).
RaytracingAccelerationStructure scene_previous : register(t47);
#else
#define scene_previous smoke_scene
#endif
#if defined(LAST_SCENE_PASS) || defined(PT_LAST_SCENE_BUILD)
Buffer<uint4> records_last : register(t48);  // `records` as the last trace left them (rt_d3d12.hpp KeepLastRecords; no pass of a player's helper reads them now)
#endif
// The temporal pass of ReSTIR PT asks last frame's scene whole (-D PT_BODY_POINTS=3, PT_LAST_SCENE): its hits are read, by its own
// records and corners. The corners of what cannot change its shape are today's.
#if defined(PT_LAST_SCENE_BUILD)
#if defined(SMOKE_READ)
#error "PT_LAST_SCENE_BUILD: the smoke's address holds last frame's scene"
#endif
// 36 bytes a triangle at its normal's slot past PLACED_TRIANGLES, as position_pool has a still mesh's: the corners that last frame's
// scene had where a thing can change its shape. The host has to write them out of last frame's vertices (step C6h).
ByteAddressBuffer corners_last : register(t49);
#if !defined(PLACED_TRIANGLES)
#define PLACED_TRIANGLES CORNER_STATIC_TRIANGLES
#endif
static bool pt_asks_last = false;
static float3 pt_last_step = 0.f;  // from the eye that scene stands from to today's
#if !defined(PT_NOTE)
#define PT_NOTE(what, value)  // tests only: test\tw_rt_pt_reuse\last_scene.hlsl keeps `value` as `what`
#endif
#endif
Texture2D<float4> positions : register(t1);  // world position, its distance from the camera (rt_positions; 0: sky)
Texture2D<float4> sun : register(t2);        // [0] toward the sun (w 1: valid), [1] the camera
// The drawn triangles' own normals (the bridge's rt_geo_normal), and last frame's: slices 0 and 1 as previous_positions', 2 as ambient_positions; 0: none.
Texture2D<uint> geo_normals : register(t30);
Texture2DArray<uint> previous_geo_normals : register(t31);
// Per record: a still mesh's UV offset in uv_pool (0xFFFFFFFF: none, or it moves: TriangleUvs), its first triangle (rt_corner_places.h), its
// mask's id | flags << 16 (RECORD_*), the alpha cut-off (asfloat).
Buffer<uint4> records : register(t3);
Buffer<uint> uv_pool : register(t4);      // per vertex (three per triangle) of the still alpha-tested meshes: the UV as two halves
// A still mesh's triangles at 36 x their number: the three BLAS input vertices, fp32 x, y, z each (R-1974); behind them each
// record's place of its corners (rt_corner_places.h). TriangleCorners reads both.
ByteAddressBuffer position_pool : register(t18);
// The scene's vertices as its structures were built from them, 16 bytes each: x, y, z, and a leaf's UV as two halves or a soldier's cut
// (rt_capture.hlsli RtSevered).
ByteAddressBuffer scene_vertices : register(t7);
ByteAddressBuffer cluster_sets : register(t52);  // the compact draws' cluster sets (rt_compact.cs_6_5.hlsl `sets`)
// The scene a path asks: today's, or last frame's while pt_asks_last. Its record `index` and its rays; its
// corners behind TriangleCorners. Macros, so that every other build keeps its bytes.
#if defined(PT_LAST_SCENE_BUILD)
uint4 SceneRecord(uint index) {
  if (pt_asks_last) return records_last[index];
  return records[index];
}
#define SCENE_RECORD(index) SceneRecord(index)
#define SCENE_TRACE(query, ray_flags, instances, ray)                              \
  if (pt_asks_last) {                                                              \
    PT_NOTE(rays_last, 1u)                                                         \
    RayDesc query##_last = (ray);                                                  \
    query##_last.Origin -= pt_last_step;                                           \
    query.TraceRayInline(scene_previous, (ray_flags), (instances), query##_last);  \
  } else {                                                                         \
    PT_NOTE(rays_today, 1u)                                                        \
    query.TraceRayInline(scene, (ray_flags), (instances), (ray));                  \
  }
#else
#define SCENE_RECORD(index) records[index]
#define SCENE_TRACE(query, ray_flags, instances, ray) query.TraceRayInline(scene, (ray_flags), (instances), (ray));
#endif
SamplerState alpha_sampler : register(s0);  // linear, wrapping
// A mask's other address modes, linear too (rt_d3d12.hpp's static samplers): U or V clamped, both, both a border of 0, one alone a border. For the
// shader model 6.5 builds; the others take the mask's own sampler out of the heap (AlphaPasses).
SamplerState mask_clamp_u : register(s2);
SamplerState mask_clamp_v : register(s3);
SamplerState mask_clamp : register(s4);
SamplerState mask_border : register(s5);
SamplerState mask_border_wrap : register(s6);  // U a border of 0, V wrapping; so on
SamplerState mask_border_clamp : register(s7);
SamplerState mask_wrap_border : register(s8);
SamplerState mask_clamp_border : register(s9);
Texture2DArray<float2> sun_blue_noise : register(t17);  // rt_sun.hlsli's, and FadeNumber's; a null view: none

cbuffer Settings : register(b0) {
  uint frame;
  uint flags;  // SUN_SHADOWS, AMBIENT_OCCLUSION
  float ambient_range;
  uint ambient_rays;
  uint width;
  uint height;
  float sun_cone;     // tan of the sun's angular radius for soft shadows (0: hard)
  uint shadow_rays;   // rays a pixel toward the sun and each light (v18; Ray Tracing at Output Resolution)
  float light_size;   // the local lights' radius in metres for soft shadows under Ray Reconstruction (v18; 0: hard)
  // Grass Shadow Range (v18): rays from pixels farther (view depth, metres) pass grass; 0: none. A Light Bounce's or
  // reflections' request, which reads no such range: ReblurHitDistanceParameters' A.
  float grass_shadow_range;
  uint light_tile_row;       // the light mask's tiles' first row (v31, rt_lights; 0: none)
  uint settings_last;        // bits 0 to 7: `smooth_edges`; lab builds: a harness seed
};

// `smooth_edges`: Smooth Shadow Edges (SMOOTH_EDGES_*, 0: off), read only in a helper built for it (SMOOTH_EDGES_BUILD through build.ps1's
// RENODX_TW_CONTROL_DEFINES) until the row is a player's: the constant 0 takes the lift out of the rays' kernels.
#if defined(NOISE_SEED_TERM)
#define smooth_edges 0u
#define noise_seed settings_last  // lab builds: rt_d3d12.hpp RENODX_TW_NOISE_SEED (0: the game's noise), InterleavedGradientNoise's term
static const float NOISE_SEED_SLOPE = 1.f / 128.f;  // a seed's IGN tilt: at most half this many cycles a pixel each way (igs_spec.md)
#elif defined(SMOOTH_EDGES_BUILD) || defined(TEST_LIFT_PLANTED)
#define smooth_edges (settings_last & 0xFFu)
#else
#define smooth_edges 0u
#endif

static const uint SUN_SHADOWS = 1u;
static const uint AMBIENT_OCCLUSION = 2u;
static const uint AMBIENT_QUARTER = 4u;  // one pixel of each 2 x 2 block traces (another each frame) for the block
static const uint LOCAL_LIGHTS = 8u;     // the local lights' shadows (rt_trace.cs_6_5.hlsl)
static const uint CLOTH_LIGHT = 16u;     // Coloured Shadows: cloth and sails let the sun through (dlaa_bridge.h RT_LEAF_LIGHT)
static const uint RECONSTRUCTED = 256u;  // Ray Reconstruction denoises the frame (dlaa_bridge.h RT_RECONSTRUCTED)
static const uint FOG_LIGHTS = 512u;     // the local lights' light in the fog too (rt_fog.cs_6_5.hlsl; v18)
// Fast Leaf Shadows (v18, dlaa_bridge.h RT_FAST_LEAVES): the rays toward the sun, the ambient's and the lights' take
// micromapped leaves' unknown states as known (no alpha tests for them: SceneRayFlags).
static const uint FAST_LEAVES = 8192u;
// The level holds the flat far soldiers' boxes and every ray may meet them (the row Sprite Soldiers in Ray Tracing: Every Ray;
// rt_d3d12.hpp TRACE_CARDS_MET).
static const uint CARDS_MET = 1024u;
// The leaves have their opacity micromaps (dlaa_bridge.h RT_MICROMAPS, the player's Opacity Micromaps (Leaves), while the
// helper bakes them: rt_d3d12.hpp leaf_micromaps_). No kernel asks since R-2609 (TraceSurface); the bit stays the host's.
static const uint LEAF_MICROMAPS = 128u;
// Importance-Sampled Torch Shadows (v18, dlaa_bridge.h RT_LIGHT_IMPORTANCE): rt_lights traces a few lights a pixel, picked
// by what they give it (ReSTIR's candidates), the others keep their bits.
static const uint LIGHT_IMPORTANCE = 16384u;
static const uint LIGHT_STEADY = 268435456u;  // Steady Torch Shadows (dlaa_bridge.h RT_LIGHT_STEADY): rt_lights traces every reached light, hard (108 on)
#if defined(TORCHES_IN_BOUNCE)
// Torch and Fire Light in the Light Bounce (helper111, dlaa_bridge.h RT_LIGHTS_IN_BOUNCE): the first BOUNCE_LIGHTS lights
// go dark in rt_lights' bits, untraced; the paths' ReSTIR GI reservoir brings their light (rt_path.hlsli).
static const uint LIGHTS_IN_BOUNCE = 536870912u;
static const uint BOUNCE_LIGHTS = 32u;
// With LIGHTS_IN_BOUNCE, Torch and Fire Shadows from the Light Bounce (dlaa_bridge.h RT_LIGHT_RATIO): rt_lights writes each
// pixel's word as the last bounce's shadow ratio (rt_bounce's NRD_BOUNCE has this value in its own word).
static const uint LIGHT_RATIO = 4194304u;
#endif
static const uint NRD_SUN = 2097152u;      // RT_NRD: rt_trace's soft shadows for NRD (rt_nrd_front.hlsl)
static const uint NRD_BOUNCE = 4194304u;   // rt_bounce: its hit distance for NRD
static const uint NRD_AMBIENT = 8388608u;  // rt_trace: the ambient as traced for NRD, no history
// Under NRD_SUN the grass ray's blocker distance (rt_d3d12.hpp sets these in bits the trace's flags never carry otherwise):
// GRASS_BLOCKER_FIRST, Grass Shadow Fix (R-876 fix 1b: off with dlaa_bridge.h RT_SCENE_GRASS_NEAREST_BLOCKER),
// from the first passing blade the grass ray met; TEST_GRASS_BLOCKER_CAP (RENODX_TW_TEST_GRASS_BLOCKER_CAP, a test arm),
// from NearestBlocker over at most GRASS_BLOCKER_CANDIDATES blades (fix 1a); neither, from NearestBlocker.
static const uint TEST_GRASS_BLOCKER_CAP = 16777216u;
static const uint GRASS_BLOCKER_FIRST = 134217728u;
static const uint SUN_NOISE_STILL = 2048u;  // SIGMA without history: one slice of the blue noise for every frame [NV: NRD README.md:948]
// REBLUR's hit distance parameters (A, B, C) as nrd::ReblurHitDistanceParameters' defaults [NV: NRD 8f54396
// NRDSettings.h:216-226]: both ends of the pair must equal them, this constant (the Light Bounce's writers' scale) and
// rt_d3d12.hpp's REBLUR settings (nrd_settings.hpp NrdRadianceSettings); another value at one end would split the writers'
// distances from REBLUR's decode (D-25).
static const float3 REBLUR_HIT_DISTANCE_PARAMETERS = float3(3.f, 0.1f, 20.f);
// The same with A, 3 m, in world units as a Light Bounce's or reflections' request brings it: the campaign's unit is 25 m
// [NV: NRDSettings.h "if "unit" is not "meter", all default values must be converted"; NRD-Sample NRDSample.cpp:3759,
// hitDistScale x meterToUnitsMultiplier]. 0: a host that brings none, whose REBLUR has the 3 units above.
static float3 ReblurHitDistanceParameters() {
  return float3((grass_shadow_range > 0.f) ? grass_shadow_range : REBLUR_HIT_DISTANCE_PARAMETERS.x, REBLUR_HIT_DISTANCE_PARAMETERS.yz);
}
// The scale REBLUR compresses a hit distance by at roughness 1 (A + |viewZ| B with the request's A; C drops out there)
// [NV: NRD 8f54396 NRD.hlsli:574-579], at `position` seen through `view_row` (the caller's camera row 3: viewZ). Static: a
// library (rt_path_ser.lib_6_9) emits its external functions unused too, which moved its bytes in builds without it.
static float ReblurRequestHitNormalization(float3 position, float4 view_row) {
  const float3 parameters = ReblurHitDistanceParameters();
  return parameters.x + abs(dot(float4(position, 1.f), view_row)) * parameters.y;
}
// REBLUR's hit distance [NV: NRD 8f54396 NRD.hlsli:800-805 REBLUR_FrontEnd_CompressHitDist]: 0 to 2, 1 at `scale`, a miss
// (1e30) 2. Each ray's first, then their mean [NV: README.md:333-373]. A ray whose distance it takes ends nowhere, whatever
// range its light has [NV: NRD-Sample main a4f1be9 TraceOpaque.cs.hlsl:188 INF, Shared.hlsli:127].
static float ReblurCompressed(float distance, float scale) { return 2.f * (distance / (distance + scale)); }
static const float NRD_RAY_REACH = 1e5f;
static const uint SMOKE_MET = 262144u;  // Smoke Shadows' particles are in the scene (the helper: their instance built)
// Banners Without Self-Shadows (v29, dlaa_bridge.h RT_SHEETS_UNSELFED): cloth and sails don't shade themselves (rt_trace.cs_6_5.hlsl).
static const uint SHEETS_UNSELFED = 67108864u;
// Bits 19 and 20 both (dlaa_bridge.h RT_SMOKE_QUALITY_SHIFT, value 3): the fog's smoke by rays (rt_fog.cs_6_5.hlsl).
static const uint FOG_SMOKE_RAYS = 1572864u;
static const uint RECORD_MASKED = 1u;  // flags: alpha-tested (leaves)
static const uint RECORD_THIN = 2u;    // cloth and sails
static const uint RECORD_ENTRY = 4096u;  // its hits' entries are found by its word (rt_hit_materials.hlsli), not by their place in the TLAS
static const uint RECORD_THIN_TWICE = 16384u;  // with RECORD_THIN: each side by triangles of its own (its back faces culled)
static const uint RECORD_SMOKE = 4u;   // smoke (Smoke Shadows): dims the sun's rays, blocks none
static const uint RECORD_GRASS = 8u;   // grass and units' cut-outs (with RECORD_MASKED): block the sun's rays (no light through them)
static const uint RECORD_LEAF = 16u;   // a leaves' mesh (its instances LEAF_INSTANCE), not a swaying copy
// In a record's last word, beside its cut-off (never negative: rt_d3d12.hpp cutoff_of): a corner of the cluster is cut, or a solid soldier
// captured as drawn may be (dlaa_bridge.h RT_SEVERED).
static const uint RECORD_SEVERED = 0x80000000u;
static const uint RECORD_STANDING_CARDS = RECORD_GRASS | RECORD_LEAF;  // both: flat soldiers, whose corners B and D hold no UVs (dlaa_bridge.h)
// How its mask is read (dlaa_bridge.h RT_MASK_*, moved up as one; rt_d3d12.hpp RecordWord).
static const uint RECORD_CHANNEL_SHIFT = 5u;    // two bits
static const uint RECORD_KEPT_BELOW = 128u;     // kept at or below the cut-off, else at or above
static const uint RECORD_SMOKE_CARDS = 128u;    // with RECORD_SMOKE, which reads no mask: its UVs are ../smoke_words.hlsli's
static const uint RECORD_ADDRESS_U_SHIFT = 8u;  // two bits each: MASK_WRAP to MASK_BORDER
static const uint RECORD_ADDRESS_V_SHIFT = 10u;
// The same bits without RECORD_MASKED: (flags & (RECORD_MASKED | RECORD_GROUND)) == RECORD_GROUND.
static const uint RECORD_GROUND = 32u;
static const uint RECORD_SEA_FLOOR = 64u;  // with RECORD_GROUND: the sea's bed (dlaa_bridge.h RT_SEA_FLOOR)
static const uint MASK_WRAP = 0u;
static const uint MASK_MIRROR = 1u;
static const uint MASK_BORDER = 3u;
// The share of the sun a leaf lets through where a path meets it (rt_path.hlsli, rt_reference.hlsli); it blocks the sun's
// rays (rt_sun.hlsli SunRay) [NV: NRD-Sample Shared.hlsli:98 PT_LEAF_TRANSLUCENCY 0.25].
static const float LEAF_TRANSMITTANCE = 0.25f;
static const float THIN_TRANSMITTANCE = 0.35f;  // cloth and sails

// Light left through see-through things on a ray at which it counts as blocked [NV: vk_gltf_renderer
// raytracer_interface.h.slang MIN_TRANSMISSION].
static const float LEAST_LIGHT = 0.01f;
// What one hit on cloth or a sail of `colour` lets straight through [NV: RTXDI RAB_RTShaders.hlsli
// ConsiderTransparentMaterial, transmission x base colour]; the root of it where a ray crosses a sheet twice [NV: RTXPT
// BxDF.hlsli:722-725, "Use square root if we can assume the shaded object is intersected twice"].
float3 ThinFilter(uint record_flags, float3 colour) {
  const float3 share = THIN_TRANSMITTANCE * colour;
  return ((record_flags & RECORD_THIN_TWICE) != 0u) ? sqrt(share) : share;
}

// The cosine of a light in `direction` on a matte surface that lets the share `through` of what falls on it pass to its other side: the share
// of the side the light stands on x that side's cosine. A surface that lets nothing through (0): its front's.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/BSDFs/BxDF.hlsli:845-846, :216-221 (diffuse reflection x (1 - diffuse transmission), diffuse
// transmission x it, each by its side's cosine).
float SideCosine(float3 normal, float3 direction, float through) {
  const float cosine = dot(normal, direction);
  return (through > 0.f && cosine < 0.f) ? -through * cosine : (1.f - through) * max(cosine, 0.f);
}

// Torch Light in Path-Traced GI's builds (PATH_REGIR: build.ps1 with its RTXDI copy): NVIDIA's RTXDI-Library ReGIR
// parameters (rt_rtxdi_bridge.hlsli) after the lights, and the torch light rt_lights found at each render pixel.
#if defined(PATH_REGIR)
#define RTXDI_REGIR_MODE RTXDI_REGIR_ONION
#include "Rtxdi/ReGIR/ReGIRParameters.h"
#if defined(PATH_DI)
#include "Rtxdi/DI/ReSTIRDIParameters.h"
#endif
// rgb: the listed lights' light there (LightArriving x their bits); a: 1 where the tile listed every light reaching it.
RWTexture2D<float4> torch_irradiance : register(u75);
#endif

// The local lights (bridge v9; their colours v11, for the paths; up to 128 v31, the paths and the fog the first 32):
// world position and reach (metres), their count.
cbuffer Lights : register(b4) {
  float4 lights[128];
  uint light_count;
#if defined(PATH_REGIR)
  uint listed_lights;       // the whole list's torches this trace (lights_all below)
  uint listed_first;        // where its half begins: 0 or LISTED_ROOM
  uint listed_lights_last;  // the last trace's torches, in the other half
#endif
  float4 light_colours[128];  // rgb; w the brightness of a light for its shadow alone (LIGHT_SHADOW_ONLY)
  uint4 light_previous[8];    // each light's place in the last trace's list, a byte each (255: new)
  uint4 light_kinds[8];       // each light's falloff, a byte each (bridge v32 RT_LIGHT_*: 0 smooth, 1 linear; + 8 a real light, + 16 for its shadow alone)
#if defined(PATH_REGIR)
  ReGIR_Parameters regir;  // a paths request's onion around the camera (rt_d3d12.hpp REGIR_OFFSET)
#if defined(PATH_DI)
  RTXDI_Parameters di_settings;  // the direct-light memory's whole settings (rt_di_settings.hpp; rt_d3d12.hpp DI_SETTINGS_OFFSET)
#endif
#endif
};

static const uint LIGHT_LINEAR = 1u;  // dlaa_bridge.h RT_LIGHT_LINEAR
static const uint LIGHT_SHADOW_ONLY = 16u;  // dlaa_bridge.h RT_LIGHT_SHADOW_ONLY

#if defined(PATH_REGIR)
// The torches' whole list (R-2536; rt_light_list.hpp): every torch the add-on sends (dlaa_bridge.h RtLight), else b4's 128.
// Its numbers are not b4's (they are the same only while it is filled from b4's): RTXDI's picks, reservoirs and cells and the
// reference read this list alone; rt_lights' tiles, LocalLights, the bounce's own torch rays and the fog read b4.
// This trace's in one half, the last trace's in the other [NV: RTXDI fdbd9b3 FullSample PrepareLightsPass.cpp: one light
// buffer, the frames take its halves in turns].
struct ListedLight {
  float4 place;  // xyz its place, from its own trace's eye as that trace's surfaces, w its reach
  float3 colour;
  uint kind;  // dlaa_bridge.h RT_LIGHT_*
};
StructuredBuffer<ListedLight> lights_all : register(t32);
// Each torch's number in the other trace's list, or NO_LISTED_LIGHT: this trace's to the last one's from 0, back from LISTED_ROOM.
Buffer<uint> light_maps : register(t33);
static const uint LISTED_ROOM = 32768u;  // rt_light_list.hpp MAX_LISTED_TORCHES
static const uint NO_LISTED_LIGHT = 0xFFFFFFFFu;

// Torch `index` of this trace's list, or (`last`) of the last trace's as that trace had it.
ListedLight ListedLightOf(uint index, bool last) {
  return lights_all[(last ? LISTED_ROOM - listed_first : listed_first) + index];
}
// The torch `index` of the list of the scene a path asks, its place from today's eye.
#if defined(PT_LAST_SCENE_BUILD)
ListedLight SceneTorch(uint index) {
  ListedLight torch = ListedLightOf(index, pt_asks_last);
  if (pt_asks_last) torch.place.xyz += pt_last_step;
  return torch;
}
#define SCENE_TORCH(index) SceneTorch(index)
#define SCENE_TORCHES (pt_asks_last ? listed_lights_last : listed_lights)
#else
#define SCENE_TORCH(index) ListedLightOf(index, false)
#define SCENE_TORCHES listed_lights
#endif
// The number of this trace's torch `index` in the last trace's list (`to_last`), or of that list's torch in this one's.
uint OtherListed(uint index, bool to_last) {
  if (index >= (to_last ? listed_lights : listed_lights_last)) return NO_LISTED_LIGHT;
  return light_maps[(to_last ? 0u : LISTED_ROOM) + index];
}
#endif

// Light `index`'s kind byte (its word selected, not indexed).
uint LightKind(uint index) {
  const uint4 words = light_kinds[index >> 4u];
  const uint lane = (index >> 2u) & 3u;
  return (((lane == 0u) ? words.x : (lane == 1u) ? words.y : (lane == 2u) ? words.z : words.w) >> ((index & 3u) * 8u)) & 0xFFu;
}

// Whether light `index` falls off linearly, 1 - distance / reach, as the game's shader that drew it; else squared (smooth;
// an older addon's lights all). Each site picks between its linear form and its smooth one written as before the kinds, so
// the compiler orders the smooth lights' products as it did and their bytes stay.
bool LightLinear(uint index) { return (LightKind(index) & LIGHT_LINEAR) != 0u; }

// Whether light `index` is a real one (torch_falloff.hlsli): that falloff is then the one its brightness was fitted to.
bool LightReal(uint index) { return (LightKind(index) & TORCH_REAL) != 0u; }

// Where a ray toward a point `reach` away ends, a light's point too: two offsets short of it, so the wall a torch hangs on
// blocks its light [NV: RTXDI FullSample RtxdiApplicationBridge/RAB_VisibilityTest.hlsli:25]. Attila's torches stand in
// no mesh of their own (their stand ends 0.64 m below the lamp, what is nearer is a wall); one to three lamps in a hundred of a town
// sit inside a beam or wall of their house and lose most of their light (8,381 places in two recordings).
// A ray that shades [NV: the same, :84], and every ray toward a kept sample's surface: 0.001 is under the hit distance's own error on a
// large triangle (rt_gi_bridge.hlsli GI_VISIBILITY_END).
static const float SHADE_RAY_OFFSET = 0.01f;
static const float REUSE_RAY_OFFSET = 0.001f;  // a visibility test inside reuse [NV: the same, :19, :34] or at a path's hit [NV: RAB_PathTracer.hlsli:365]
// A path's first ray, the begin that belongs to OffsetRay's step [NV: vk_lod_clusters render_pathtrace_raygen.glsl:898-900]. RTXDI's 1e-5 belongs to its own,
// larger one (RAB_PathTracer.hlsli:146-173, AdjustRayOrigin).
static const float PATH_RAY_TMIN = 1e-4f;
// A light nearer than two offsets gets a ray of no length and is seen: NVIDIA's same text holds the end at the offset, where its
// rays begin (:24-25), so its ray is empty too; ours begin at 0. (Ended at the offset, they went past a near lamp's point into
// the lit wall itself: a wall 3 to 5 m from the eye lost 9/10 of the light of a 0.25 m torch less than that before it.)
float VisibilityReach(float reach, float offset) { return max(0.f, reach - 2.f * offset); }
// Where the draw gave its place and its triangle's normal (DrawnFace) a pixel's ray begins SHADE_RAY_OFFSET or REUSE_RAY_OFFSET along it [NV: the same,
// :19-29, :84] and ends no nearer than it begins (:25).
float PlaceReach(float reach, float offset) { return max(offset, reach - 2.f * offset); }
// The bounce's and the reflections' first ray, in metres [NV: RTXDI FullSample LightingPasses/BrdfRayTracing.hlsl:66-69].
float BounceRayTMin(float distance_to_camera) { return 0.001f * max(1.f, 0.1f * distance_to_camera); }
// The ambient's [NV: vk_lod_clusters render_pathtrace_raygen.glsl:343].
static const float AMBIENT_RAY_TMIN = 0.001f;
// Off the drawn place along its triangle's normal on the ray's side, by its distance from the eye [NV: vk_lod_clusters shaders/render_shading.glsl:548-562,
// for the sun, the ambient and the paths: render_pathtrace_raygen.glsl:314, :343, :898]. RTXDI's shadow and bounce rays leave from the place itself, whose own
// error past 3 km lets a third of them meet their own triangle.
float3 OffsetRay(float3 place, float3 face, float3 direction) {
  return place + ((dot(direction, face) >= 0.f) ? face : -face) * (length(place) / 65536.f);
}
// ours: the nearest a light's point may be to a ray's origin and still get a ray (metres; nearer, or a NaN distance, the ray
// has no direction): rt_lights' reach test leaves such a light its bit and DiVisible reads it visible, one value for both.
static const float LIGHT_RAY_FLOOR = 1.0003098e-3f;
// The nearest a light the game falls off to its centre may be to a surface and still light it (metres).
static const float LIGHT_CENTRE_FLOOR = 1e-3f;

float Luminance(float3 color) {
  return dot(color, float3(0.2126f, 0.7152f, 0.0722f));
}

// The sun texture's texel holding the game's sun colour at its diffuse scale (rt_sun.cs_5_0.hlsl, rt_core.hpp WriteSun; w 0:
// none). Its w: the scale the game's light shaders give the local lights' colours in their diffuse light, where the addon
// sends them unscaled (Attila's, Rome II's, Thrones': x 0.004 with g_hdr_on, as the sun's; 1 where its host scaled them,
// rt_core.hpp Host::local_light_scale).
static const uint SUN_LIGHT_TEXEL = 2u;

// A real light's falloff at `surface` toward `light_point`: a point LightPoint picked on its sphere, or its centre for no picked
// point (the two are the same where LightPoint gives the centre). `place` its centre and reach, `colour` with the diffuse scale.
float RealLightFalloff(float4 place, float3 colour, bool linear_falloff, float3 surface, float3 light_point) {
  if (!TorchGivesLight(colour)) return 0.f;
  const float center_distance = distance(place.xyz, surface);
  return all(light_point == place.xyz) ? TorchFalloff(linear_falloff, center_distance, place.w)
                                       : TorchFalloffAtPoint(linear_falloff, center_distance, place.w, light_size);
}

// LIGHT_ARRIVING's light of a real light, aimed at `light_point` as RealLightFalloff takes it.
float3 RealLightArriving(float4 place, float3 light_colour, bool linear_falloff, float3 surface, float3 normal, float3 light_point, out float3 direction, out float light_distance) {
  const float3 to_light = light_point - surface;
  light_distance = length(to_light);
  direction = to_light / max(light_distance, 1e-6f);
  const float n_dot_l = dot(normal, direction);
  if (n_dot_l <= 0.f) return 0.f;
  const float diffuse_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  const float3 colour = max(light_colour, 0.f) * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f);
  return colour * (RealLightFalloff(place, colour, linear_falloff, surface, light_point) * n_dot_l);
}

// What a local light at `place` (its reach w) gives a surface at `surface` facing `normal` (its colour at the game's diffuse
// scale, its shader's falloff, its angle; 0 out of reach or behind), its direction and distance. Unscaled, the paths'
// torch light in Attila came out 250 times the game's (walls blown out white, ATN's debug44). A real light has no reach
// (RealLightArriving). A macro, so that b4's builds without the list keep their bytes (rt_light_tiles.hlsli
// LIGHT_PREVIOUS_WORDS: dxc orders a called function's code anew).
#define LIGHT_ARRIVING(place, colour, linear_falloff)                                                                   \
  const float3 to_light = place.xyz - surface;                                                                          \
  light_distance = length(to_light);                                                                                    \
  direction = to_light / max(light_distance, 1e-6f);                                                                    \
  if (light_distance >= place.w || light_distance <= LIGHT_CENTRE_FLOOR) return 0.f;                                    \
  const float n_dot_l = dot(normal, direction);                                                                         \
  if (n_dot_l <= 0.f) return 0.f;                                                                                       \
  const float falloff = 1.f - light_distance / place.w;                                                                 \
  const float diffuse_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;                                                         \
  if (linear_falloff) {                                                                                                 \
    return max(colour.rgb, 0.f) * (falloff * n_dot_l) * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f);                  \
  }                                                                                                                     \
  return max(colour.rgb, 0.f) * (falloff * falloff * n_dot_l) * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f);

// b4's light `index`.
float3 LightArriving(uint index, float3 surface, float3 normal, out float3 direction, out float light_distance) {
  if (LightReal(index)) {
    return RealLightArriving(lights[index], light_colours[index].rgb, LightLinear(index), surface, normal, lights[index].xyz, direction,
                             light_distance);
  }
  LIGHT_ARRIVING(lights[index], light_colours[index], LightLinear(index))
}
#if defined(PATH_REGIR)
// Torch `index` of the whole list.
float3 ListedLightArriving(uint index, float3 surface, float3 normal, out float3 direction, out float light_distance) {
  const ListedLight torch = SCENE_TORCH(index);
  const bool linear_falloff = (torch.kind & LIGHT_LINEAR) != 0u;
  if ((torch.kind & TORCH_REAL) != 0u) {
    return RealLightArriving(torch.place, torch.colour, linear_falloff, surface, normal, torch.place.xyz, direction, light_distance);
  }
  LIGHT_ARRIVING(torch.place, torch.colour, linear_falloff)
}
// The same of a real one from `light_point`, the point of its sphere that LightPoint picked, over the point's chance.
float3 RealListedLightArriving(ListedLight torch, float3 surface, float3 normal, float3 light_point, out float3 direction, out float light_distance) {
  return RealLightArriving(torch.place, torch.colour, (torch.kind & LIGHT_LINEAR) != 0u, surface, normal, light_point, direction, light_distance);
}
#endif

// b4's light with the direction and the distance toward `light_point`, a point of its sphere (rt_light_point.hlsli LightPoint).
// The game's light stays the centre's; a real light is the point's, over its chance.
float3 LightArriving(uint index, float3 surface, float3 normal, float3 light_point, out float3 direction, out float light_distance) {
  if (LightReal(index)) {
    return RealLightArriving(lights[index], light_colours[index].rgb, LightLinear(index), surface, normal, light_point, direction, light_distance);
  }
  const float3 arriving = LightArriving(index, surface, normal, direction, light_distance);
  const float3 to_point = light_point - surface;
  light_distance = length(to_point);
  direction = to_point / max(light_distance, 1e-6f);
  return arriving;
}

#if defined(OPACITY_MICROMAPS)
#define SCENE_QUERY(query_flags) RayQuery<(query_flags), RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS>
#else
#define SCENE_QUERY(query_flags) RayQuery<(query_flags)>
#endif

float2 UnpackUv(uint packed) {
  return f16tof32(uint2(packed, packed >> 16));
}

// The runtime ray flags of Occluded and TRACE_NEAREST (the sun's, the ambient's and the lights' rays): with Fast Leaf
// Shadows 2-state micromaps (their unknown states opaque or transparent as they lean: no candidates from them).
static uint scene_ray_flags = RAY_FLAG_NONE;

void SceneRayFlags() {
#if defined(OPACITY_MICROMAPS)
  if ((flags & FAST_LEAVES) != 0u) scene_ray_flags = RAY_FLAG_FORCE_OMM_2_STATE;
#endif
}

// The three vertices (in scene_vertices) of a moving record's triangle. NVIDIA's lookup for skinned clusters: the instance's vertices by the
// cluster's own triangle indices [NV: vk_animated_clusters render_raytrace_clusters.rchit.glsl:94-106, :141-149, her clusters with vertices
// of their own; without index bytes three vertices a triangle in order, as dxvk-remix surface_interaction.slangh:302-318].
uint3 MovingVertices(uint record_index, uint primitive) {
  const uint2 place = position_pool.Load2(CORNER_PLACES_OFFSET + record_index * 8u);
  uint3 corner = primitive * 3u + uint3(0u, 1u, 2u);
  if (place.y != CORNERS_IN_ORDER) {
    // Its three bytes, from the two words around them (rt_compact.cs_6_5.hlsl reads them the same way).
    const uint at = place.y + primitive * 3u;
    const uint2 words = cluster_sets.Load2(at & ~3u);
    const uint shift = (at & 3u) * 8u;
    const uint packed = (shift == 0u) ? words.x : ((words.x >> shift) | (words.y << (32u - shift)));
    corner = uint3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu);
  }
  return place.x + corner;
}

// The fourth numbers of such vertices: a leaf's UV as two halves, a soldier's cut.
uint3 FourthNumbers(uint3 corner) {
  return uint3(scene_vertices.Load(corner.x * 16u + 12u), scene_vertices.Load(corner.y * 16u + 12u), scene_vertices.Load(corner.z * 16u + 12u));
}

// The UVs (UnpackUv) of a triangle's three corners, by the same vertices as TriangleCorners [NV: RTXPT DonutGeometryHelpers.hlsli:157,
// :181-184, for the alpha test DonutBridgeCommon.hlsli:79-125]; of a soldier's solid part its cut (StandsAt). A still mesh's vertices are gone
// after its build: its UVs are kept in uv_pool.
// Of the scene a path asks (SCENE_RECORD); for what moves in last frame's see AlphaPasses.
uint3 TriangleUvs(uint record_index, uint primitive) {
  const uint4 record = SCENE_RECORD(record_index);
  if (record.y + primitive < CORNER_STATIC_TRIANGLES) {
    const uint first = record.x + primitive * 3u;
    return uint3(uv_pool[first], uv_pool[first + 1u], uv_pool[first + 2u]);
  }
  uint3 corner = MovingVertices(record_index, primitive);
#if defined(MUTANT_UVS_SWAPPED)
  corner = corner.xzy;  // tests only
#endif
  return FourthNumbers(corner);
}

// Whether a soldier's cut may take something off this record (RECORD_SEVERED).
bool MayBeCut(uint4 record) {
#if defined(PT_LAST_SCENE_BUILD)
  if (pt_asks_last) return false;  // corners_last holds no fourth number yet: the step that writes it has to bring last frame's cuts
#endif
  return (record.w & RECORD_SEVERED) != 0u;
}

// Whether that cut leaves this point of a triangle, by its corners' fourth numbers (`fourth`: TriangleUvs): the corners' value mixed by the
// barycentrics against the game's limit, at the hit [NV: RTX Remix a437ee8 opaque_surface_material_blending.slangh:73-74,
// visibility.slangh:392-433]. [OURS OP-312: the value less its limit in the corner's fourth number; Remix has it in a colour of its own, beside
// the UV in one interleaved buffer: interleave_geometry.h:154-163.]
bool StandsAt(uint3 fourth, bool leaf, float2 barycentrics) {
  // [OURS OP-313 TEMP: a leaf's whole triangle; its fourth number holds the UV]
  return select(leaf, all(fourth != RT_SEVERED_UV), !(dot(asfloat(fourth), float3(1.f - barycentrics.x - barycentrics.y, barycentrics)) < 0.f));
}

// `texel` of a texture at `uv` (changed) as the game's own sampler addresses it (`address`: MASK_WRAP to MASK_BORDER, U and V), for masks and
// materials. A mirror's coordinate is folded back, then clamped: the edge's texel is its own neighbour either way. A border on one axis
// alone has samplers of its own. A macro, so that the builds without materials keep their bytes.
#define SAMPLE_ADDRESSED(texel, view, address, uv, level)                                  \
  if (all(address == MASK_WRAP)) {                                                         \
    texel = view.SampleLevel(alpha_sampler, uv, level);                                    \
  } else if (all(address == MASK_BORDER)) {                                                \
    texel = view.SampleLevel(mask_border, uv, level);                                      \
  } else {                                                                                 \
    uv = select(address == MASK_MIRROR, 1.f - abs((frac(uv * 0.5f) * 2.f) - 1.f), uv);     \
    if (address.x == MASK_BORDER) {                                                        \
      if (address.y == MASK_WRAP) {                                                        \
        texel = view.SampleLevel(mask_border_wrap, uv, level);                             \
      } else {                                                                             \
        texel = view.SampleLevel(mask_border_clamp, uv, level);                            \
      }                                                                                    \
    } else if (address.y == MASK_BORDER) {                                                 \
      if (address.x == MASK_WRAP) {                                                        \
        texel = view.SampleLevel(mask_wrap_border, uv, level);                             \
      } else {                                                                             \
        texel = view.SampleLevel(mask_clamp_border, uv, level);                            \
      }                                                                                    \
    } else if (address.y == MASK_WRAP) {                                                   \
      texel = view.SampleLevel(mask_clamp_u, uv, level);                                   \
    } else if (address.x == MASK_WRAP) {                                                   \
      texel = view.SampleLevel(mask_clamp_v, uv, level);                                   \
    } else {                                                                               \
      texel = view.SampleLevel(mask_clamp, uv, level);                                     \
    }                                                                                      \
  }

float Random(uint4 lanes);  // below, with its hash

// The number that says whether a pixel's rays meet a thing that is fading: one a pixel and frame for all things and new rays [NV: dxvk-remix
// a437ee8 opaque_surface_material_interaction.slangh:567-573, :600; noise.slangh:149-157, :173-180, :227-242: blue noise at the dispatch's own
// index, moved by the 1033rd place of the R2 sequence, a place on every 64 frames, as n / 256]. So both sides of a closed wall ask the same
// one, and it lets through 1 - its share, not the square of that.
static const uint DIM_FADE = 58u << 12;  // of the numbers at DIM_PATH_DIRECTION: where the masks are not made, and the reference's
static uint2 fade_pixel = 0u;   // every kernel whose rays ask sets it first: its dispatch's own index
static uint fade_sample = 0u;  // the reference's sample + 1: it takes many in one frame
// FADE_NUMBER_KEPT (the kernels that reuse paths; without it every other kernel keeps its bytes):
// reuse asks for another path's sample: with the number that path was made with, for a path's random picks are part of it and go with
// it [NV: Lin et al. 2022, "Generalized Resampled Importance Sampling", 7.6 (a reconnection takes the picks of the path it moves), 8.1
// (a number taken over changes no density)]. Under 0: a new ray, the pixel's own.
#if defined(FADE_NUMBER_KEPT)
static float fade_number = -1.f;
#endif
float FadeNumber() {
#if defined(FADE_NUMBER_KEPT)
  if (fade_number >= 0.f) return fade_number;
#endif
  uint mask_width;
  uint mask_height;
  uint mask_slices;
  sun_blue_noise.GetDimensions(mask_width, mask_height, mask_slices);
  if (mask_width == 0u || fade_sample != 0u) return Random(uint4(fade_pixel, (fade_sample != 0u) ? fade_sample : frame, DIM_FADE));
  static const float R2 = 1.32471795724474602596f;
  const uint2 moved = uint2(frac(float(frame / 64u + 1033u) / float2(R2, R2 * R2)) * 128.f);
  // RTX Remix's 64 masks, two in a slice behind the denoisers' 12 (blue_noise\LICENSE.md).
  const float2 masks = sun_blue_noise[uint3((fade_pixel + moved) & 127u, 12u + (frame & 31u))];
  return (((frame & 32u) != 0u) ? masks.y : masks.x) * (255.f / 256.f);
}

// AlphaPassesAt: the picture's part, at a `uv` of `record`'s texture, which `mask` is the entry of; `share`: what is left of a thing that fades.
bool AlphaPassesAt(uint4 record, HitTextureEntry mask, float2 uv, float share) {
  const Texture2D<float4> view = hit_texture_views[NonUniformResourceIndex(mask.descriptor)];
  const uint record_flags = record.z >> 16;
#if defined(OPACITY_MICROMAPS)
  // The mask's own sampler by the record's two address modes (rt_d3d12.hpp mask_samplers_): one read for all of them [NV: falcor2
  // 897e642 texture_manager.slang:89-94, :118-124; RTX Remix a437ee8 texture.slangh:26-40, common_bindings.slangh:57].
  const SamplerState mask_sampler = SamplerDescriptorHeap[NonUniformResourceIndex((record_flags >> RECORD_ADDRESS_U_SHIFT) & 15u)];
  const float4 texel = view.SampleLevel(mask_sampler, uv, 0.f);
#else
  const uint2 address = uint2(record_flags >> RECORD_ADDRESS_U_SHIFT, record_flags >> RECORD_ADDRESS_V_SHIFT) & 3u;
  float4 texel;
  SAMPLE_ADDRESSED(texel, view, address, uv, 0.f)
#endif
  // The channel by two choices: the compiler makes an array of an indexed vector, one more in every ray loop.
  const uint channel = (record_flags >> RECORD_CHANNEL_SHIFT) & 3u;
  const float2 pair = ((channel & 2u) != 0u) ? texel.zw : texel.xy;
  const float value = ((channel & 1u) != 0u) ? pair.y : pair.x;
  const float cutoff = asfloat(record.w & ~RECORD_SEVERED);
  return or(mask.mips == 0u, select((record_flags & RECORD_KEPT_BELOW) != 0u, value <= cutoff, value * share >= cutoff));
}

// Whether a candidate (a leaf) is solid where the ray meets it: its material's own texture, channel and cut-off at level 0
// [NV: falcor2 intersector.slang:65-78; RTXPT OmmBuildQueue.cpp:79-84], the mip the micromaps are baked from [NV: OMM SDK
// integration_guide.md:343-352] (rt_d3d12.hpp BakeCutoff: the bake's same rule); level 0 is the finest mip that is there. Smoke never is solid (its UVs are no mask's: SmokeTransmittance reads them).
// A soldier's cut too: what has no test goes first [NV: RTXPT 303b408 DonutBridgeCommon.hlsli:86-88], then one read of the corners for a solid
// part and an alpha-tested one, and one answer for the mask and the cut in the last line [NV: RTX Remix a437ee8 surface_interaction.slangh:296-318,
// :857-885, the texture's opacity times the corners' value; opaque_surface_material_blending.slangh:27-50, one compare]. With a
// read and branches of its own the cut cost every ray, also where no man was cut (R-3475).
// `instance_word`: its instance's (rt_fade_word.hlsli). A thing that the game fades out is an alpha test against one number a pixel
// [NV: dxvk-remix a437ee8 rtx_instance_manager.cpp:1001-1007], for every ray alike: what does not meet it goes on by itself.
bool AlphaPasses(uint record_index, uint primitive, float2 barycentrics, uint instance_word) {
  const uint4 record = SCENE_RECORD(record_index);
  if (((record.z >> 16) & RECORD_SMOKE) != 0u) return false;
  const bool leaf = ((record.z >> 16) & RECORD_MASKED) != 0u;
  bool asks_mask = leaf;
  float share = 1.f;
  [branch] if ((instance_word & FADE_MARK) != 0u) {
    share = FadeShare(instance_word);
    if ((instance_word & FADE_BY_NUMBER) != 0u) {
      if (FadeNumber() >= share) return false;
      share = 1.f;
    }
    if ((instance_word & FADE_ASKS_MASK) == 0u) asks_mask = false;
  }
  if (!or(asks_mask, MayBeCut(record))) return true;  // cloth
  // No mip: its texture is not on the card yet, a surface without a test [NV: RTXPT 303b408 MaterialsBaker.cpp:1012-1013; falcor2
  // intersector.slang:72]. Asked in the last line: a branch here kept the UVs waiting for this read, one wait more for every
  // candidate; RTXPT has the texture's number in the record and no such wait (DonutBridgeCommon.hlsli:117-122). Such a row names the
  // empty view (rt_hit_textures.hpp MakeViews).
  const HitTextureEntry mask = hit_texture_table[record.z & 0xFFFFu];
#if defined(PT_LAST_SCENE_BUILD)
  // Last frame's vertices of what moves are written over by now: this frame's would be another plant's, and nothing would show it.
  // Without its test too, until the host keeps their places (step C6h).
  if (pt_asks_last && record.y + primitive >= PLACED_TRIANGLES) return true;
#endif
  const uint3 packed_uvs = TriangleUvs(record_index, primitive);  // a solid part's: its cut
  const bool passes = AlphaPassesAt(record, mask,
                                    UnpackUv(packed_uvs.x) * (1.f - barycentrics.x - barycentrics.y) + UnpackUv(packed_uvs.y) * barycentrics.x
                                        + UnpackUv(packed_uvs.z) * barycentrics.y,
                                    share);
  return and(StandsAt(packed_uvs, leaf, barycentrics), or(!asks_mask, passes));
}

#define CANDIDATE_PASSES(query) \
  AlphaPasses((query).CandidateInstanceID() + (query).CandidateGeometryIndex(), (query).CandidatePrimitiveIndex(), (query).CandidateTriangleBarycentrics(), \
              (query).CandidateInstanceContributionToHitGroupIndex())

// The game's flat far soldiers: each is one picture on an upright card, which the game turns to its camera. A ray meets a box for it
// (rt_cards.hlsl; -1 to 1 on each axis, z where the soldier looks, y up), and the card inside stands square to the ray's own flat way
// [NV: RTX Remix, the method alone: her upright strips are boxes too, billboard.slangh, rtx_accel_manager.cpp]. Hers have one picture, the game
// has eight of a man, one each 45 degrees with a width of its own: a ray meets the one of the side it comes from [REF: Tecchia, Loscos,
// Chrysanthou, "Visualizing Crowds in Real-Time", CGF 21(4) 2002, 5.1: a man's shadow takes the stored picture the light sees, not the
// viewer's]. [OURS OP-525: every other ray does so too, by its way; the pick is the game's own for its camera, so a ray from there meets
// the man as he is drawn.]
// A card's name is its first corner's place in scene_vertices: one number for all of this frame's readers.
static const uint NO_CARD = 0xFFFFFFFFu;
// The card a ray starts on: passed over, by its name [NV: Ray Tracing Gems 6.2.2.1; "Solving Self-Intersection Artifacts in DirectX
// Raytracing": a flat primitive is excluded by its identifier]. Set by whoever shoots, from the surface the ray leaves.
static uint start_card = NO_CARD;
// The rays of a pass that asks the sun's own cards (smoke_scene) too: never both forms for one ray.
static bool sun_cards_only = false;
// A ray toward a kept point: the point and its stored normal (EndOn).
static bool ends_on_card = false;
static float3 end_place = 0.f;
static float3 end_normal = 0.f;

// The runtime flags beside a loop's own: without boxes to meet their skip flag, in the loops that know boxes no template's.
uint CardRayFlags() {
#if defined(PT_LAST_SCENE_BUILD)
  if (pt_asks_last) return RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES;  // its cards' corners are gone: scene_vertices holds this frame's
#endif
  return (sun_cards_only || (flags & CARDS_MET) == 0u) ? RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES : RAY_FLAG_NONE;
}

uint CardName(uint record_index, uint number) { return position_pool.Load(CORNER_PLACES_OFFSET + record_index * 8u) + 6u * number; }
// A corner's fourth number, as the capture packed it. A card's six corners: A (-, -), B (-, +), C (+, +), then A C D (+, -): A's and C's UV,
// CARD_CELL, a picture's size in the atlas, and CARD_TURN, how he stands to the sun and how deep he is (dlaa_bridge.h RT_STANDING_CARDS).
uint CornerWord(uint place) { return scene_vertices.Load(place * 16u + 12u); }
static const uint CARD_CELL = 1u;
static const uint CARD_TURN = 5u;

// The card's right half for a ray, in the box's space (x, z): square to the ray's flat way, the right of who looks along it, as wide as the
// `picture` he has on the side it comes from. `turn`: the card's CARD_TURN. 0 straight up or down.
float2 CardSide(float3x4 object_to_world, uint turn, float3 direction, out uint picture) {
  const float2 from = -float2(direction.x * object_to_world[0].x + direction.z * object_to_world[2].x,
                              direction.x * object_to_world[0].z + direction.z * object_to_world[2].z);
  const float flat = dot(from, from);
  picture = 0u;
  if (!(flat > 0.f)) return 0.f;
  const float deeper = f16tof32(turn);
#if defined(CONTROL_CARDS_DRAWN_PICTURE)
  // Tests only: RTX Remix's form, the one picture the camera sees for every ray. Past 90 degrees from the camera its right side stays where it is drawn.
  const float3 to_camera = sun[uint2(1, 0)].xyz - float3(object_to_world[0].w, object_to_world[1].w, object_to_world[2].w);
  const float2 drawn_from = float2(to_camera.x * object_to_world[0].x + to_camera.z * object_to_world[2].x,
                                   to_camera.x * object_to_world[0].z + to_camera.z * object_to_world[2].z);
  picture = uint(RtSpritePicture(0.f, drawn_from));
  const float sense = (dot(from, drawn_from) < 0.f) ? -1.f : 1.f;
#else
  picture = uint(RtSpritePicture(0.f, from));
  const float sense = 1.f;
#endif
  return float2(-from.y, from.x) * (sense * RtSpriteWidth(picture, deeper) / (RtSpriteBox(deeper) * sqrt(flat)));
}

// Where a ray (`direction` its way in the world, `origin` and `way` it in the box's space, which keeps t) meets the card in a box: `at` -1 to 1
// to the right and up. DXR asks no distance of a box's hit, so this does.
bool CardMet(float3x4 object_to_world, uint turn, float3 direction, float3 origin, float3 way, float t_min, float t_max, out float2 at, out float t,
             out uint picture) {
  at = 0.f;
  t = 0.f;
  const float2 side = CardSide(object_to_world, turn, direction, picture);
  if (all(side == 0.f)) return false;
  t = -dot(origin.xz, way.xz) / dot(way.xz, way.xz);
  at = float2(dot(origin.xz, side) / dot(side, side), origin.y + way.y * t);
  return all(abs(at) < 1.f) && t >= t_min && t <= t_max;
}

// Whether a triangle of the sun's own cards (smoke_scene) is of the card the ray starts on: the two of a card share its six corners.
bool OfStartCard(uint record_index, uint primitive) {
#if defined(MUTANT_SUN_CARD_OWN)
  return false;  // tests only
#else
  return start_card != NO_CARD && CardName(record_index, 0u) + 3u * primitive - start_card < 6u;
#endif
}

// Whether `picture` is solid at the card's `at`. The atlas holds a man's eight one after the other to the left, on over its edge a picture higher at
// the other end [REF: the game's own vertex shader], and the corners the one the sun sees; 0.98 and 0.99 of each are the card's [REF: the same].
bool CardPasses(uint record_index, uint card, uint turn, uint picture, float2 at) {
  const uint4 record = records[record_index];
  if (((record.z >> 16) & RECORD_MASKED) == 0u) return true;
  const float2 cell = UnpackUv(CornerWord(card + CARD_CELL));
  float2 low_left = UnpackUv(CornerWord(card));
  low_left.x += (float((turn >> 26) & 7u) - float(picture)) * cell.x;
  const float row = (low_left.x < -0.48f * cell.x) ? 1.f : ((low_left.x > 1.f - 0.48f * cell.x) ? -1.f : 0.f);
  low_left += float2(row, -row * cell.y);
  return AlphaPassesAt(record, hit_texture_table[record.z & 0xFFFFu],
                       low_left + float2(0.5f + 0.5f * at.x, -0.5f - 0.5f * at.y) * cell * float2(0.98f, 0.99f), 1.f);
}
// The same of a triangle of the sun's own cards (smoke_scene): a flat soldier's by its corners A and C alone, a far tree's by its three.
bool SunCardPasses(uint record_index, uint primitive, float2 barycentrics, uint instance_word) {
  const uint4 record = records[record_index];
  if (((record.z >> 16) & RECORD_STANDING_CARDS) != RECORD_STANDING_CARDS) return AlphaPasses(record_index, primitive, barycentrics, instance_word);
  const uint card = CardName(record_index, primitive >> 1u);
  const float both = barycentrics.x + barycentrics.y;
  return AlphaPassesAt(record, hit_texture_table[record.z & 0xFFFFu],
                       lerp(UnpackUv(CornerWord(card)), UnpackUv(CornerWord(card + 2u)),
                            ((primitive & 1u) == 0u) ? float2(barycentrics.y, both) : float2(both, barycentrics.x)), 1.f);
}

// The end of the next rays: a kept point. A card's is known by its stored normal, always level: the ray that found it turned the card, so
// a ray from elsewhere would meet the soldier just before his own point. That the end's own primitive does not count is NVIDIA's rule [NV:
// "Solving Self-Intersection Artifacts in DirectX Raytracing", connection rays: by its identifier]. [OURS OP-465: which card it is: the one that,
// turned to that normal, with the picture he has on that side, holds the point within 5 cm; the reservoirs keep no identifier.]
void EndOn(float3 place, float3 normal) {
  end_place = place;
  end_normal = normal;
  ends_on_card = dot(normal, normal) > 0.25f && abs(normal.y) < 0.02f;
}
// Whether a path's first hit keeps its normal where the screen or a cache answers its light: the Light Bounce's (`bounce`), and a flat soldier's
// in the reflections too, for EndOn knows him by it alone. `start_card` is the hit's by now.
bool KeepsHitNormal(bool bounce) { return bounce || start_card != NO_CARD; }
bool CardHoldsEnd(float3x4 object_to_world, float3x4 world_to_object, uint turn) {
#if defined(MUTANT_CARD_END_RULE_OFF)
  return false;  // tests only
#else
  const float3 place = mul(world_to_object, float4(end_place, 1.f));
  uint picture;
  const float2 side = CardSide(object_to_world, turn, -end_normal, picture);
  const float half_box = length(float2(object_to_world[0].x, object_to_world[2].x));
  return abs(dot(place.xz, normalize(float2(side.y, -side.x)))) * half_box <= 0.05f && abs(dot(place.xz, side)) < dot(side, side) && abs(place.y) < 1.f;
#endif
}

// A loop's first question. A box is no thicket: it stands before the candidates are counted.
#define CARD_CANDIDATE(query)                                                                                                            \
  if ((query).CandidateType() == CANDIDATE_PROCEDURAL_PRIMITIVE) {                                                                       \
    float2 card_at;                                                                                                                      \
    float card_t;                                                                                                                        \
    uint card_picture;                                                                                                                   \
    const uint card_record = (query).CandidateInstanceID();                                                                              \
    const uint card_name = CardName(card_record, (query).CandidateInstanceContributionToHitGroupIndex());                                \
    const uint card_turn = CornerWord(card_name + CARD_TURN);                                                                            \
    if (card_name != start_card                                                                                                          \
        && CardMet((query).CandidateObjectToWorld3x4(), card_turn, (query).WorldRayDirection(), (query).CandidateObjectRayOrigin(),      \
                   (query).CandidateObjectRayDirection(), (query).RayTMin(), (query).CommittedRayT(), card_at, card_t, card_picture)     \
        && !(ends_on_card && CardHoldsEnd((query).CandidateObjectToWorld3x4(), (query).CandidateWorldToObject3x4(), card_turn))          \
        && CardPasses(card_record, card_name, card_turn, card_picture, card_at)) {                                                       \
      (query).CommitProceduralPrimitiveHit(card_t);                                                                                      \
    }                                                                                                                                    \
    continue;                                                                                                                            \
  }

// Alpha-tested surfaces a ray toward a light meets at most before it counts as blocked (dense grass at a grazing angle:
// each ray's cost bounded). Still so in Occluded, TRACE_NEAREST, the smoke's cards and their callers outside the trace
// pass (NearestBlocker stops there too, with the nearest pass so far); the trace pass's sun, ambient and Light Through
// Leaves rays (OCCLUDED_REACHING), the layers (TRACE_NEAREST_REACHING) and the kind-A rays outside the trace pass
// (OCCLUDED_KIND_A) go on to FAR_CANDIDATES instead; the Light Bounce's, the paths' and the reflections' alpha-tested
// rays (TRACE_SURFACE_TESTED) are uncapped (capped only under SURFACE_CAPPED, an Experimental row). [OURS OP-266: both caps, until
// R-927: RTXPT and RTXDI have none.]
static const uint MAX_CANDIDATES = 64u;
// The far cap of REACHING_LOOP's callers (G1-C dv1: 256 from G1's window crossings, a 4x bound a call).
static const uint FAR_CANDIDATES = 256u;

// The share of the light left at which smoke counts as dark: its ray goes no further [NV: RTX Remix a437ee8 rtx_options.h:719
// resolveOpaquenessThreshold, 254 / 255; visibility.slangh:415-436].
static const float SMOKE_OPAQUE = 1.f / 255.f;
// What such a ray hands a denoiser that reads distances: shown as 0, but not 0, which without a distance is a side turned away
// from the light (SIGMA_Common.hlsli IsBackfaced). [OURS OP-087: a mark.]
static const float SMOKE_DARK_SHARE = 1.f / 1024.f;
// AMD FSR Ray Regeneration's rays: its sun signal is one distance a pixel, with no place for a share (guide 2.5.8). So where the
// denoiser reads distances a puff stops the ray with the odds of its density, the nearest that does counts: the same mean, one bit
// a ray [NVIDIA: Falcor 2 897e642 render/intersector.slang:74-87, :220-245]. [OURS OP-264: that such a hit is AMD's distance; its own
// sample knows no see-through surface.] Only where the rays carry the smoke: at Shadow Map (smoke_map.hpp) AMD's sun knows solid
// things alone, and the map's share is multiplied in after its denoiser.
#if defined(WHITE_NOISE_SITES)
#define SMOKE_BY_CHANCE true
#else
#define SMOKE_BY_CHANCE false
#endif
// A puff's disc is clear past this share of its radius (SmokeTransmittance's fall-off).
static const float SMOKE_CORE = 0.75f;
// What a puff's rim may take without being asked (SmokeReach). Not SMOKE_OPAQUE's 1 / 255: the rims of 30 to 60 thin puffs on a ray
// added up to 0.02 of the light there, to 0.005 at the most here [OURS OP-272: the number; its form is the paper's].
static const float SMOKE_UNSEEN = 1.f / 1024.f;
// The light under which a sun ray through smoke goes on by chance alone, where the picture's noise is taken out (Ray
// Reconstruction): a twentieth [Pharr, Jakob, Humphreys: pbrt-v4 VolPathIntegrator::SampleLd, "Possibly terminate transmittance
// computation using Russian roulette", Tr < 0.05].
static const float SMOKE_FAINT = 0.05f;

// The TLAS's instance masks (rt_d3d12.hpp: solids 1, the leaves' meshes 4; the smoke's 2 is in a structure of its own,
// smoke_scene): every player's ray leaves grass and smoke out (NO_GRASS_SMOKE); the sun's and the ambient's meet grass with
// a second ray, the sun's and the fog's the smoke with one in its structure. All at once (ALL_INSTANCES): the reference
// alone. Light Through Leaves meets the leaves apart (NO_LEAVES, LEAVES).
static const uint ALL_INSTANCES = 0xFFu;
static const uint NO_LEAVES = 0xFBu;
static const uint SMOKE = 0x02u;
// In the smoke's own TLAS beside it: the sprite soldiers and far trees only the sun meets (dlaa_bridge.h RT_SUN_ONLY).
static const uint SUN_CARDS = 0x01u;
static const uint LEAVES = 0x04u;
// Grass's instances (0x08 placed and shown, 0x10 the swaying grass's cluster BLAS, 0x20 the still copies of what sways there)
// met only by the sun's rays (GRASS) and the ambient's short ones (GRASS_STILL: contact shade needs no sway, and these
// blades' rays cost a quarter of the clusters', ATN's river: 4 ms of the paths): the point lights', the fog's, the Light
// Bounce's, the paths' and the reflections' pass it (most of a frame's rays crossed whole fields of it: ATN's 2026-10-29
// profile, a 4K harness field of 3721 patches: reflections 11 ms). [OURS OP-267, until one ray meets everything as in RTXPT.]
static const uint NO_GRASS = 0xC7u;
static const uint NO_GRASS_SMOKE = 0xC5u;
// Metres toward the sun from a point in the air (the fog's, the smoke's), as from the ground (rt_sun.hlsli SunRay): a hill 1,500 m away shades both
// [NV: dx12_forest_ray_tracing 86e32b7 fog_common.h:335; RTX Remix a437ee8 distant_light.slangh:78 has 100,000].
static const float AIR_SUN_RANGE = 10000.f;
static const uint GRASS = 0x18u;
static const uint GRASS_STILL = 0x28u;
// A static solid cut-out's instances (rt_d3d12.hpp CUT_OUT_INSTANCE: a rigid mesh the game alpha-tests): every ray that
// meets the solids meets them, alpha-tested; the rays that cull alpha tests ask them apart (OccludedSolid).
static const uint CUT_OUTS = 0x40u;
static const uint SOLIDS = 0x01u;  // the flat soldiers' boxes among them
// Metres: grass's share of the ambient's rays (the AO's and PT AO's). LAB_GRASS_AMBIENT_RANGE=<metres> (tests only, a lab
// helper's RENODX_TW_CONTROL_DEFINES): NR11's truth for the screen AO, which sees grass at its real size (R-2354).
#if defined(LAB_GRASS_AMBIENT_RANGE)
static const float GRASS_AMBIENT_RANGE = LAB_GRASS_AMBIENT_RANGE;
#else
static const float GRASS_AMBIENT_RANGE = 0.5f;
#endif

// How far a puff's disc reaches, a share of its radius: to where what it takes falls under SMOKE_UNSEEN, less far for a thin puff.
// rt_scene_data makes its square only as large, so that few rays ask what lets all light through [NVIDIA: 3D Gaussian Ray Tracing,
// SIGGRAPH Asia 2024, 4.1 "adaptive clamping"]. The smoothstep of the disc turned round. `opacity`: as the puff's words hold it.
float SmokeReach(float opacity) {
  return SMOKE_CORE * (0.5f - sin(asin(2.f * saturate(SMOKE_UNSEEN / max(0.7f * opacity, 1.0000004e-6f)) - 1.f) / 3.f));
}

#include "./rt_smoke_rays.hlsli"

// The share of the light the smoke along a ray lets through (the sun's; the fog reads a map, rt_smoke_map.hlsli, but at Rays: Maximum),
// in the smoke's own TLAS:
// each particle lets its share through, all of them, so the light follows neither a count nor the order the BLAS, rebuilt
// each frame, hands them in (R-854) [NV: RTXDI fdbd9b3 FullSample RAB_VisibilityTest.hlsli:82-139 GetFinalVisibility +
// RAB_RTShaders.hlsli:33-38, throughput *= 1 - opacity, never a commit; for smoke itself Falcor 759aad0
// GridVolumeSampler.h:51, its default]. Needs
// one candidate a particle: NO_DUPLICATE_ANYHIT_INVOCATION (rt_d3d12.hpp, a masked capture's geometry).
// The smoke stays apart from the scene: as candidates of the main sun and fog rays it cost 138 and 143 ms (ATN's 2026-11-01
// Constantinople profile, 120K-235K particles; its own ray since helper63).
// `nearest`: the ray's denoiser reads the blocker's distance, so `stopped_at` is the nearest card's [NV: NRD README.md:526];
// 0: nothing solid met. Smoke alone never is a blocker, dark smoke neither: the last particle's distance would follow the
// BLAS's order [NV: RTXDI's sample above, never a commit]. By chance (SMOKE_BY_CHANCE) a puff that stops the ray is one, at its
// square, a radius toward the light of its centre. `ray_key`: the pixel, the frame, DIM_SMOKE + the ray.
// `faint`, `chance`: Russian roulette. A ray with less than `faint` of its light left goes on with the odds left / faint and then
// counts as `faint`: right on average, noise of at most `faint`. 1: stochastic transparency [NVIDIA: Enderton et al., I3D 2010;
// Falcor 2 897e642 render/intersector.slang:75-86, :227-238; vk_gltf_renderer ec55fd4 gltf_pathtrace.slang:1593-1595]. `chance` is
// one random number a ray: it ends at the puff that takes the light below faint x chance, which has the same odds as a number a
// puff (what the puff takes of what was left), and at the same light whatever the order of the puffs [Novak et al., SIGGRAPH 2018
// course, regular tracking: one number a ray says where it stops; pbrt-v4 integrators.cpp:1358 the 0.05]. 0: no roulette.
float SmokeTransmittance(float3 origin, float3 direction, float range, bool nearest, uint3 ray_key, out float stopped_at,
                         float faint = 0.f, float chance = 0.f) {
  stopped_at = 0.f;
  if ((flags & SMOKE_MET) == 0u) return 1.f;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(smoke_scene, RAY_FLAG_NONE, SMOKE | SUN_CARDS, ray);
  float transmittance = 1.f;
  const float dark = max(SMOKE_OPAQUE, faint * chance);
  // The sun-only cards: a far tree's card is mostly clear. Past MAX_CANDIDATES of them it counts as blocked, as Occluded does:
  // the same whatever their order (D-3 keeps it here).
  uint cards = 0u;
  while (query.Proceed()) {
    const uint record_index = query.CandidateInstanceID() + query.CandidateGeometryIndex();
    const uint4 record = records[record_index];
    if (((record.z >> 16) & RECORD_SMOKE) != 0u) {
      // The quad lies one radius toward the sun of the centre: a soft sphere, only the share of its chord ahead of the ray's
      // start dims (no straight edge where it meets the ground). The place on the quad from its two triangles' corners there
      // (CORNERS).
      const uint primitive = query.CandidatePrimitiveIndex();
      const float2 hit = query.CandidateTriangleBarycentrics();
      const float2 at = ((primitive & 1u) == 0u) ? float2(hit.x + hit.y, hit.y) : float2(hit.x, hit.x + hit.y);
      float density = 0.f;
      if (((record.z >> 16) & RECORD_SMOKE_CARDS) != 0u) {
        // The game's own picture [NV: RTXDI fdbd9b3 RAB_RTShaders.hlsli:26-38].
        const SmokeWords smoke = SmokeWordsAt(record_index, primitive >> 1u);
        density = SmokeOpacity(smoke, at) * SmokeAhead(query.CandidateTriangleRayT() - smoke.radius, smoke.radius, length(at * 2.f - 1.f));
      } else {
        // rt_smoke: corners +-(1 + opacity, radius), one read a puff.
        const float2 scale = abs(UnpackUv(TriangleUvs(record_index, primitive).x));
        const float across = SmokeReach(scale.x - 1.f) * length(2.f * at - 1.f);
        if (across < SMOKE_CORE) {
          const float half_chord = scale.y * sqrt(1.f - across * across);
          // The disc of smoke_map_splat.ps_5_0.hlsl: the mean opacity and fall-off of the game's smoke and dust pictures
          // [OURS OP-228, kept: for a game whose stream holds no cards].
          density = (scale.x - 1.f) * 0.7f * (1.f - smoothstep(0.f, SMOKE_CORE, across))
                    * saturate((query.CandidateTriangleRayT() - scale.y + half_chord) / (2.f * half_chord));
        }
      }
      if (density > 0.f) {
        if (SMOKE_BY_CHANCE && nearest) {
          // A number a puff: with one for the whole ray, puffs one behind the other let too much through (Falcor 2's note at :82).
          if (Random(uint4(ray_key, record.y + (primitive >> 1u))) < density) query.CommitNonOpaqueTriangleHit();
        } else {
          transmittance *= 1.f - density;
#if defined(CONTROL_SMOKE_TWICE)  // tests only: a particle met twice
          transmittance *= 1.f - density;
#endif
          if (transmittance <= dark) query.Abort();
        }
      }
    } else if (!OfStartCard(record_index, query.CandidatePrimitiveIndex())
               && (++cards > MAX_CANDIDATES
                   || SunCardPasses(record_index, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics(),
                                    query.CandidateInstanceContributionToHitGroupIndex()))) {
      // A sprite soldier or far tree with it (RT_SUN_ONLY) blocks where its alpha test passes.
      query.CommitNonOpaqueTriangleHit();
      if (!nearest || cards > MAX_CANDIDATES) query.Abort();
    }
  }
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    stopped_at = query.CommittedRayT();
    return 0.f;
  }
  if (transmittance > dark) return max(transmittance, faint);
  return nearest ? SMOKE_DARK_SHARE : 0.f;
}

// The light alone; by chance (`faint`, `chance`) in a form of its own: with their defaults here a call of the form before R-854,
// whose fourth argument was a count of particles (2u), would compile and give twice the sun's light.
float SmokeTransmittance(float3 origin, float3 direction, float range, float faint, float chance) {
  float stopped_at;
  return SmokeTransmittance(origin, direction, range, false, 0u, stopped_at, faint, chance);
}
float SmokeTransmittance(float3 origin, float3 direction, float range) { return SmokeTransmittance(origin, direction, range, 0.f, 0.f); }

// Whether a sprite soldier or far tree only the sun meets (RT_SUN_ONLY) stands toward it: SmokeTransmittance without the
// smoke, for the fog, which reads the smoke from a map (rt_smoke_map.hlsli).
bool SunCardsBlock(float3 origin, float3 direction, float range) {
  if ((flags & SMOKE_MET) == 0u) return false;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(smoke_scene, RAY_FLAG_NONE, SUN_CARDS, ray);
  uint cards = 0u;
  while (query.Proceed()) {
    const uint record_index = query.CandidateInstanceID() + query.CandidateGeometryIndex();
    if (OfStartCard(record_index, query.CandidatePrimitiveIndex())) continue;
    if (++cards > MAX_CANDIDATES
        || SunCardPasses(record_index, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics(), query.CandidateInstanceContributionToHitGroupIndex())) {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// Whether anything among `instances` lies along `direction` from `origin` within `range` (alpha-tested: leaves, grass
// and cloth by their masks).
bool Occluded(float3 origin, float3 direction, float range, uint instances, float t_min = 0.f) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH) query;
  SCENE_TRACE(query, scene_ray_flags | CardRayFlags(), instances, ray)
  uint candidates = 0u;
  while (query.Proceed()) {
    CARD_CANDIDATE(query)
    if (++candidates > MAX_CANDIDATES || CANDIDATE_PASSES(query)) {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  return query.CommittedStatus() != COMMITTED_NOTHING;
}

// The nearest surface among `instances` along a ray toward the sun (alpha-tested as Occluded; its query, committed:
// CommittedStatus says whether one was). Past MAX_CANDIDATES alpha-tested surfaces the last counts: blocked, as
// Occluded's rays are. A player's rays ask it for the ambient's short way through grass alone (rt_trace.cs_6_5.hlsl);
// the others are the tests' (CONTROL_SURFACE_LEAVES_CULLED, START_CENSUS). The trace pass's sun, ambient and Light Through
// Leaves rays take OCCLUDED_REACHING instead of Occluded's rule (D-3).
#define TRACE_NEAREST(query, ray, instances)                                                       \
  SCENE_QUERY(RAY_FLAG_NONE) query;                                                                  \
  SCENE_TRACE(query, scene_ray_flags | CardRayFlags(), instances, ray)                               \
  {                                                                                                  \
    uint trace_candidates = 0u;                                                                      \
    while (query.Proceed()) {                                                                        \
      CARD_CANDIDATE(query)                                                                          \
      if (++trace_candidates > MAX_CANDIDATES || CANDIDATE_PASSES(query)) {                         \
        query.CommitNonOpaqueTriangleHit();                                                          \
      }                                                                                              \
    }                                                                                                \
  }

// An alpha-tested query's nearest passed hit (its query, committed): past `candidates` alpha-tested surfaces it ends
// with the nearest passed so far. TRACE_NEAREST_PASSED.
#define TRACE_TESTED(query, ray, ray_flags, instances, candidates)        \
  SCENE_QUERY(RAY_FLAG_NONE) query;                                       \
  SCENE_TRACE(query, (ray_flags) | CardRayFlags(), instances, ray)        \
  {                                                                       \
    uint tested_candidates = 0u;                                          \
    while (query.Proceed()) {                                             \
      CARD_CANDIDATE(query)                                               \
      if (++tested_candidates > (candidates)) {                           \
        query.Abort();                                                    \
      } else if (CANDIDATE_PASSES(query)) {                               \
        query.CommitNonOpaqueTriangleHit();                               \
      }                                                                   \
    }                                                                     \
  }

// TRACE_NEAREST for NRD's blocker distance (rt_trace's NearestBlocker; the soft sun and the sheets' and the leaves'
// layers take TRACE_NEAREST_REACHING, this only in its lab arms; under RR or hard shadows the sun takes
// OCCLUDED_REACHING): past MAX_CANDIDATES alpha-tested surfaces the query ends with the nearest passed so far, the one
// caller left that ends there (Q5 row 7 (4), cost_caps_q5.md: the last counting committed the 65th candidate and every
// later one, a blocker where none passed and the wrong NRD / soft-shadow distance). CONTROL_TRACE_NEAREST_65TH:
// TRACE_NEAREST, as before. TRACE_NEAREST_UNCAPPED (a lab arm for G1 and D-3, never a player's): TRACE_NEAREST_PASSED
// and OCCLUDED_REACHING without either cap, the exact alpha test along the ray: the reference the fixes and
// CONTROL_TRACE_NEAREST_65TH are judged against.
#if defined(TRACE_NEAREST_UNCAPPED)
static const uint TRACE_NEAREST_CANDIDATES = 0xFFFFFFFFu;
static const uint TRACE_NEAREST_FAR_CANDIDATES = 0xFFFFFFFFu;
#else
static const uint TRACE_NEAREST_CANDIDATES = MAX_CANDIDATES;
static const uint TRACE_NEAREST_FAR_CANDIDATES = FAR_CANDIDATES;
#endif
#if defined(CONTROL_TRACE_NEAREST_65TH)
#define TRACE_NEAREST_PASSED(query, ray, instances, candidates) TRACE_NEAREST(query, ray, instances)
#else
#define TRACE_NEAREST_PASSED(query, ray, instances, candidates) \
  TRACE_TESTED(query, ray, scene_ray_flags, instances, candidates)
#endif

// REACHING_LOOP: TRACE_NEAREST_PASSED's alpha test with a far cap and a culled re-trace (ours, G1 fallback C, g1fb_
// design rev 2), one loop for two kinds of call (D-3, d3_occluded_alpha_cap.md):
// - TRACE_NEAREST_REACHING, the nearest passed hit: the soft sun (rt_trace's SunRay: the call's answer is lit or not).
// - OCCLUDED_REACHING, accept-first as Occluded (blocked or not): the trace pass's sun under RR or hard shadows and
//   the ambient's. The first commit ends an accept-first search (DXR spec), so
//   there the commit-aware cut below never sees a committed hit: only the far cap acts.
// - TRACE_SURFACE_TESTED (P14, below), with its own values: the Light Bounce's, the paths' and the reflections' rays.
// A call with nothing committed by candidate `near_cap` + 1 goes on alpha-testing up to `far_cap`; still nothing
// there, its query is traced once more (`continues`) with the alpha-tested surfaces culled (one Proceed): a solid one.
// Calls that committed something by then, or met <= `near_cap`, are as TRACE_NEAREST_PASSED (OCCLUDED_REACHING: as
// Occluded). It changes only sparse-alpha stacks (edge-on fences, thin cards toward a low sun, leaves without
// micromaps: Opacity Micromaps (Leaves) off or no DXR 1.2), toward the uncapped test. Smoke is not among them since
// D-3 O-1 (5b625728c, rt_d3d12.hpp): every sun-alone capture is in the smoke's BLAS (SMOKE), which no caller's mask
// includes.
// Cost a capped call: up to 4x the alpha tests and one culled traversal. TRACE_SURFACE_TESTED's default has no cap: its cost is the scene's.
// Cut-outs without a baked micromap past the far cap are culled by the re-trace: still lit there. NearestBlocker (a
// distance only, after its callers set visibility; grass) keeps TRACE_NEAREST_PASSED; the grass rays,
// SmokeTransmittance and Occluded elsewhere keep MAX_CANDIDATES. The callers' contract (S3): ray_flags never holds
// FORCE_OPAQUE / FORCE_NON_OPAQUE / CULL_OPAQUE (OR'd with CULL_NON_OPAQUE: invalid, DXR spec); near_cap <= far_cap;
// side-effect-free arguments (the re-trace reads ray, ray_flags and instances again). ours:
// - dv1: NVIDIA's samples (RTXDI, RTXPT, NRD-Sample, Falcor) have no candidate cap. The far cap and the commit-aware cut
//   are ours: 256 from G1's w8 window crossings (quartiles 56 / 129 / 297), a 4x bound a call.
// - dv2: CULL_NON_OPAQUE, not FORCE_OPAQUE (every clear leaf would block: the old 65th rule).
// - dv3: one Proceed, as OccludedSolid / TraceSurface and RTXDI's GetConservativeVisibility: an OMM-unknown candidate
//   (only a non-conforming driver yields one: the spec culls unknown states under CULL_NON_OPAQUE) ends it with what it
//   has, lit if nothing was committed before it ("if unsure, visible"), never the unbounded walk the cap exists against.
// - dv4: the same RayQuery traced again (DXR spec: TraceRayInline may be called again at any time), only when nothing is
//   committed, so it drops nothing.
// - dv5 / dv6: the call's own instances and ray flags (2-state only under Fast Leaf Shadows, the player's own).
// - dv8: RTXDI's culled ray is a resampling-only test (its final shading is uncapped); here it is the final answer past
//   the far cap: the nearest hit for TRACE_NEAREST_REACHING (the sites read its distance), the first accepted for
//   OCCLUDED_REACHING.
// - A loop of its own beside TRACE_TESTED (design [N6]): the shared loop with a far cap changed rt_bounce.h's bytes
//   (DXC did not fold `t > 64 && (t > 64 || CommittedStatus())`), so every other shader keeps today's bytes this way.
// - The re-trace leaves the flat soldiers' boxes out too: their geometry is not opaque, as every cut-out's.
// - The re-trace's CULL_NON_OPAQUE is a dynamic flag (the template lacks it, so not the spec's template fast path, a
//   deviation from it and RTXDI's template flag; the callers read query.Committed*()); it costs only on calls with
//   nothing committed past the far cap.
// TRACE_NEAREST_UNCAPPED and CONTROL_TRACE_NEAREST_65TH: TRACE_NEAREST_REACHING is TRACE_NEAREST_PASSED's arm;
// OCCLUDED_REACHING stays the loop: without either cap under TRACE_NEAREST_UNCAPPED (the exact accept-first test),
// with the player's caps under CONTROL_TRACE_NEAREST_65TH (D-3's control arm is the base helper).
// CONTROL_TRACE_NEAREST_NO_CONTINUATION (a lab arm, G1 v3's fb_noc): the far cap without the re-trace, both callers.
#if defined(CONTROL_TRACE_NEAREST_NO_CONTINUATION)
static const bool TRACE_NEAREST_CONTINUES = false;
#else
static const bool TRACE_NEAREST_CONTINUES = true;
#endif
#define REACHING_LOOP(query, query_flags, ray, ray_flags, instances, near_cap, far_cap, continues)          \
  SCENE_QUERY(query_flags) query;                                                                           \
  SCENE_TRACE(query, (ray_flags) | CardRayFlags(), instances, ray)                                          \
  {                                                                                                         \
    uint reaching_candidates = 0u;                                                                          \
    while (query.Proceed()) {                                                                               \
      CARD_CANDIDATE(query)                                                                                 \
      if (++reaching_candidates > (near_cap)                                                                \
          && (reaching_candidates > (far_cap) || query.CommittedStatus() != COMMITTED_NOTHING)) {           \
        query.Abort();                                                                                      \
      } else if (CANDIDATE_PASSES(query)) {                                                                 \
        query.CommitNonOpaqueTriangleHit();                                                                 \
      }                                                                                                     \
    }                                                                                                       \
    if ((continues) && reaching_candidates > (far_cap) && query.CommittedStatus() == COMMITTED_NOTHING) {   \
      SCENE_TRACE(query, (ray_flags) | RAY_FLAG_CULL_NON_OPAQUE | CardRayFlags(), instances, ray)           \
      query.Proceed();                                                                                      \
    }                                                                                                       \
  }
#if defined(TRACE_NEAREST_UNCAPPED) || defined(CONTROL_TRACE_NEAREST_65TH)
#define TRACE_NEAREST_REACHING(query, ray, instances) TRACE_NEAREST_PASSED(query, ray, instances, TRACE_NEAREST_CANDIDATES)
#else
#define TRACE_NEAREST_REACHING(query, ray, instances)                                                       \
  REACHING_LOOP(query, RAY_FLAG_NONE, ray, scene_ray_flags, instances,                                      \
                TRACE_NEAREST_CANDIDATES, TRACE_NEAREST_FAR_CANDIDATES, TRACE_NEAREST_CONTINUES)
#endif
#define OCCLUDED_REACHING(query, ray, instances)                                                            \
  REACHING_LOOP(query, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, ray,                                       \
                scene_ray_flags, instances, TRACE_NEAREST_CANDIDATES, TRACE_NEAREST_FAR_CANDIDATES,         \
                TRACE_NEAREST_CONTINUES)

// Kind A outside the trace pass (D-3 O-2 / O-3 / O-5, d3_occluded_alpha_cap.md 1.2 and 6.4): the local lights' shadow
// rays (rt_lights, DiVisible, the paths' and the probe's NEE, ReuseTexel's lamp), the fog's light and sun rays, the paths'
// sun (SunLit) and the reflections' occlusion ray. They take OCCLUDED_REACHING's rule (alpha-tested to FAR_CANDIDATES,
// then culled), the trace pass's since D-3, in place of Occluded's blocked past MAX_CANDIDATES (gate G-KA, R-710 /
// R-711 / R-713; ATN 12-08 Q55 (b): everywhere, reflections too). CONTROL_KIND_A_CAPPED (a lab arm, never a
// player's): every site calls Occluded as before, the old bytes. The grass's GRASS_STILL rays and SmokeTransmittance
// keep the cap (the grass windows it exists for; ATN v40's order-free cards), as in the trace pass. SURFACE_OCCLUDED
// on cs_6_5 or Leaves off is D-3 O-5's other half (P14a, R-801). Static: a library (rt_path_ser.lib_6_9) emits
// unused external functions too.
#if !defined(CONTROL_KIND_A_CAPPED)
static bool OccludedReaching(float3 origin, float3 direction, float range, uint instances, float t_min = 0.f) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = range;
  OCCLUDED_REACHING(query, ray, instances)
  return query.CommittedStatus() != COMMITTED_NOTHING;
}
#define OCCLUDED_KIND_A(origin, direction, range, instances) OccludedReaching(origin, direction, range, instances)
#define OCCLUDED_KIND_A_FROM(origin, direction, t_min, range, instances) OccludedReaching(origin, direction, range, instances, t_min)
#else
#define OCCLUDED_KIND_A(origin, direction, range, instances) Occluded(origin, direction, range, instances)
#define OCCLUDED_KIND_A_FROM(origin, direction, t_min, range, instances) Occluded(origin, direction, range, instances, t_min)
#endif

// The old rays' (CONTROL_SURFACE_LEAVES_CULLED, CONTROL_SUN_START_TWO_STEPS), no player's since R-2609:
// whether a solid surface lies along a ray: alpha-tested ones are culled in the hardware (the solid parts of leaves with
// opacity micromaps stay), the smoke's and the grass's instances left out (a culled blade blocks nothing, and the ray
// walked every field it crossed). A ray goes on through every culled one (through a canopy 5x the cost of alpha tests
// ending at the first leaf), so the sun's only from surfaces facing away from it. Solid cut-outs (CUT_OUTS: a fence, a thatched
// house) block where their alpha test passes, in a query of their own: culled with the leaves, every part of a building
// without a known micromap state (its bake on its way; a wall's triangle over more than a texture's width is unknown
// opaque, rt_omm_uvs) let the sun through onto what faces away in its shadow (ATN's debug41). Told apart from leaves'
// candidates in one query's loop, dense leaves cost the paths 2 to 4 times as much (4K harness leaf storm).
bool OccludedSolid(float3 origin, float3 direction, float range, float t_min = 0.f) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  query.Proceed();
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT || Occluded(origin, direction, range, CUT_OUTS, t_min);
}

// TRACE_SURFACE's alpha-tested query: uncapped by default, NVIDIA's way (P14,
// ATN 12-11: audit_ours_designs_1211 #29). Every candidate is alpha-tested and every pass committed, so the call keeps
// the nearest pass, as RTXPT's scatter ray (src: RTXPT Rtxpt\Shaders\PathTracerBridgeDonut.hlsli :156-182,
// traceScatterRay's `while (rayQuery.Proceed())`) and RTXDI's final visibility (src: RTXDI
// Samples\FullSample\...\RAB_VisibilityTest.hlsli :107-121, GetFinalVisibility's loop) do. The old rule (the 65th
// candidate on as a miss: the sky in the paths and reflections, no light in the Light Bounce) is gone.
// SURFACE_CAPPED (flags; ATN 12-11: an Experimental row to compare both at the end, off by default): P14's cap
// (d_p14_1205 option C + rev 12-08 P14C), the nearest pass up to FAR_CANDIDATES, then the culled re-trace. [OURS] its
// one reason was a per-ray bound against a TDR (uncapped on the densest stress, T-P14's risk rows: no frame over 84 ms,
// 5-6 % slower than the cap there; normal views equal). The host sets it from rt_d3d12.hpp TRACE_SURFACE_CAPPED: the
// bit of RT_NO_KEPT (host-only), which the trace's flags then never carry, as RT_START_PAST is SHEETS_MET's.
// Lab arms (never a player's): CONTROL_SURFACE_CAPPED (the bit on in every dispatch); CONTROL_SURFACE_NO_CONTINUATION
// (the cap without the re-trace) and MUTANT_SURFACE_VISIBLE_AT_CAP (below) imply the cap; SURFACE_CULLED_AT_CAP
// (option A: the re-trace at the 65th); MUTANT_SURFACE_65TH (the 65th commits) and MUTANT_SURFACE_CAP_32 (a miss past
// 32): the mutants must fail G-P14's direction rule. -D SURFACE_UNCAPPED (G-P14's old exact arm) is a no-op: the
// default.
static const uint SURFACE_CAPPED = 64u;
#if defined(SURFACE_CULLED_AT_CAP)
static const uint SURFACE_CANDIDATES = MAX_CANDIDATES;
static const uint SURFACE_FAR_CANDIDATES = MAX_CANDIDATES;
#else
#if defined(CONTROL_SURFACE_CAPPED) || defined(CONTROL_SURFACE_NO_CONTINUATION) || defined(MUTANT_SURFACE_VISIBLE_AT_CAP)
#define SURFACE_CAP_ON true
#else
#define SURFACE_CAP_ON ((flags & SURFACE_CAPPED) != 0u)
#endif
// Off, no call's count reaches either: REACHING_LOOP's Abort and re-trace never run. Their callers read them into locals
// before the loop (one flag read a call).
#define SURFACE_CANDIDATES (SURFACE_CAP_ON ? MAX_CANDIDATES : 0xFFFFFFFFu)
#define SURFACE_FAR_CANDIDATES (SURFACE_CAP_ON ? FAR_CANDIDATES : 0xFFFFFFFFu)
#endif
#if defined(CONTROL_SURFACE_NO_CONTINUATION)
static const bool SURFACE_CONTINUES = false;
#else
static const bool SURFACE_CONTINUES = true;
#endif
#if defined(MUTANT_SURFACE_65TH)
#define TRACE_SURFACE_TESTED(query, ray) TRACE_NEAREST(query, ray, NO_GRASS_SMOKE)
#elif defined(MUTANT_SURFACE_CAP_32)
#define TRACE_SURFACE_TESTED(query, ray) TRACE_TESTED(query, ray, RAY_FLAG_NONE, NO_GRASS_SMOKE, 32u)
#else
#define TRACE_SURFACE_TESTED(query, ray)                                                                    \
  const uint query##_cap = SURFACE_FAR_CANDIDATES;                                                          \
  REACHING_LOOP(query, RAY_FLAG_NONE, ray, RAY_FLAG_NONE, NO_GRASS_SMOKE,                                   \
                query##_cap, query##_cap, SURFACE_CONTINUES)
#endif

// Whether kind B's alpha-tested scene blocks a ray: TRACE_SURFACE_TESTED's rule
// as an accept-first query, so a sample is validated under the rule that made it (X09, Lin et al. 2022). Uncapped, it
// is RTXPT's visibility ray (src: RTXPT Rtxpt\Shaders\PathTracerBridgeDonut.hlsli :119-142, traceVisibilityRay:
// accept-first, no cap) and tests every candidate up to the sample, as the sample's ray did. Under SURFACE_CAPPED one
// rule, not always one answer (d_p14 4.8a): past FAR_CANDIDATES the two queries may meet other candidates; its near cap
// SURFACE_CANDIDATES never acts there: the commit-aware cut needs a commit, and an accept-first search ends at its
// first one (src: DXR spec Raytracing.md :1175 [6]). scene_ray_flags as Occluded had (dv-P5: RAY_FLAG_NONE in every
// kernel that calls it). MUTANT_SURFACE_VISIBLE_AT_CAP (a lab arm, never a player's; it implies the cap): visible past
// MAX_CANDIDATES with nothing committed, no re-trace; it must fail G-P14's rule 4c. Static: a library (rt_path_ser.lib_6_9)
// emits unused external functions too.
static bool SurfaceTestedOccluded(float3 origin, float3 direction, float range, uint instances, float t_min = 0.f) {
#if defined(MUTANT_SURFACE_VISIBLE_AT_CAP)
  const uint far_candidates = MAX_CANDIDATES;
  const bool continues = false;
#else
  const uint far_candidates = SURFACE_FAR_CANDIDATES;
  const bool continues = SURFACE_CONTINUES;
#endif
  const uint near_candidates = SURFACE_CANDIDATES;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = range;
  REACHING_LOOP(query, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, ray,
                scene_ray_flags, instances, near_candidates, far_candidates, continues)
  return query.CommittedStatus() != COMMITTED_NOTHING;
}

// Whether TRACE_SURFACE's surfaces block a ray (the smoke and the grass left out): the visibility of the samples its rays
// found, the paths' and the reflections' (their validation, reuse, shift and final rays). src: Lin et al. 2022, "Generalized
// Resampled Importance Sampling" (one target function in every domain: a sample tested by another visibility than the one
// that made it biases its reuse; critic X09, fidelity rt_core F8 / B1): SurfaceTestedOccluded, TRACE_SURFACE's alpha test,
// uncapped as its rays (under SURFACE_CAPPED their cap and re-trace too, d_p14_1205). Until R-2609 OccludedSolid with opacity
// micromaps, as TRACE_SURFACE culled the leaves then. CONTROL_VISIBILITY_ALPHA_TESTED: Occluded in every build, as before X10;
// CONTROL_SURFACE_LEAVES_CULLED: OccludedSolid. A macro where it is one call: the call each site made before, so the controls
// compile to the same bytes.
#if defined(OPACITY_MICROMAPS) && !defined(CONTROL_VISIBILITY_ALPHA_TESTED) && defined(CONTROL_SURFACE_LEAVES_CULLED)
#define SURFACE_OCCLUDED(origin, direction, range) OccludedSolid((origin), (direction), (range))
#define SURFACE_OCCLUDED_FROM(origin, direction, t_min, range) OccludedSolid((origin), (direction), (range), (t_min))
#elif defined(CONTROL_VISIBILITY_ALPHA_TESTED)
#define SURFACE_OCCLUDED(origin, direction, range) Occluded((origin), (direction), (range), NO_GRASS_SMOKE)
#define SURFACE_OCCLUDED_FROM(origin, direction, t_min, range) Occluded((origin), (direction), (range), NO_GRASS_SMOKE, (t_min))
#else
#define SURFACE_OCCLUDED(origin, direction, range) SurfaceTestedOccluded((origin), (direction), (range), NO_GRASS_SMOKE)
#define SURFACE_OCCLUDED_FROM(origin, direction, t_min, range) SurfaceTestedOccluded((origin), (direction), (range), NO_GRASS_SMOKE, (t_min))
#endif

// The nearest surface along a ray of the Light Bounce, its paths or the reflections (its query, committed:
// CommittedStatus says whether one was; the smoke and the grass left out): alpha-tested, uncapped (TRACE_SURFACE_TESTED), in
// every build. R-2609: with opacity micromaps it was solid surfaces only, for the cost of the alpha tests (up to 30 ms a frame,
// ATN 2026-10-29, with the grass still in this query).
#if !defined(OPACITY_MICROMAPS) || !defined(CONTROL_SURFACE_CUT_OUTS_CULLED)
// TRACE_SURFACE's hit, read as a RayQuery's committed one (its callers' query.Committed*()): in every build, so that a hit can
// carry what no query answers: `card`, the flat soldier it lies on (NO_CARD: a triangle's). His barycentrics are the card's `at` (CardMet).
// At a miss every answer is 0, CommittedRayT too (a RayQuery's is the ray's TMax): ask the status first.
struct SurfaceHit {
  uint status;
  uint card;
  float ray_t;
  uint instance_id;
  uint instance_index;
  uint geometry_index;
  uint primitive_index;
  float3x4 object_to_world;
  float3x4 world_to_object;
  float2 barycentrics;
  uint CommittedStatus() { return status; }
  float CommittedRayT() { return ray_t; }
  uint CommittedInstanceID() { return instance_id; }
  uint CommittedInstanceIndex() { return instance_index; }
  uint CommittedGeometryIndex() { return geometry_index; }
  uint CommittedPrimitiveIndex() { return primitive_index; }
  float3x4 CommittedObjectToWorld3x4() { return object_to_world; }
  float3x4 CommittedWorldToObject3x4() { return world_to_object; }
  float2 CommittedTriangleBarycentrics() { return barycentrics; }
#if defined(START_CENSUS) && defined(PATH_PROBE)
  // R-1974's census (rt_path.hlsli START_CENSUS_ON): the object-space ray of the chain scale.
  float3 object_origin;
  float3 object_direction;
  float3 CommittedObjectRayOrigin() { return object_origin; }
  float3 CommittedObjectRayDirection() { return object_direction; }
#endif
};
#if defined(START_CENSUS) && defined(PATH_PROBE)
#define SURFACE_TAKE_CENSUS(hit, query)                     \
  hit.object_origin = query.CommittedObjectRayOrigin();     \
  hit.object_direction = query.CommittedObjectRayDirection();
#else
#define SURFACE_TAKE_CENSUS(hit, query)
#endif
// In the sorted builds TraceSurface also hands back the committed hit's HitObject, for PATH_SORT.
#if defined(PATH_REORDER)
#define SURFACE_HIT_OBJECT
// A box's hit is no triangle's: its kind and its attributes come from here [NV: DXR spec, HitObject::FromRayQuery's second form].
struct CardAttributes {
  float2 at;
};
#define SURFACE_TAKE_HIT_OBJECT(hit, query)                          \
  if (hit.card != NO_CARD) {                                         \
    CardAttributes card_attributes;                                  \
    card_attributes.at = hit.barycentrics;                           \
    hit_object = dx::HitObject::FromRayQuery(query, 0u, card_attributes); \
  } else {                                                           \
    hit_object = dx::HitObject::FromRayQuery(query);                 \
  }
#else
#define SURFACE_TAKE_HIT_OBJECT(hit, query)
#endif
// A query's committed hit into a SurfaceHit. The card's place is worked out again: a box's hit has no barycentrics.
#define SURFACE_TAKE(hit, query)                                \
  hit.status = query.CommittedStatus();                         \
  hit.ray_t = query.CommittedRayT();                            \
  hit.instance_id = query.CommittedInstanceID();                \
  hit.instance_index = query.CommittedInstanceIndex();          \
  hit.geometry_index = query.CommittedGeometryIndex();          \
  hit.object_to_world = query.CommittedObjectToWorld3x4();      \
  hit.world_to_object = query.CommittedWorldToObject3x4();      \
  if (hit.status == COMMITTED_PROCEDURAL_PRIMITIVE_HIT) {       \
    const uint card_number = query.CommittedInstanceContributionToHitGroupIndex(); \
    float card_t;                                               \
    uint card_picture;                                          \
    hit.card = CardName(hit.instance_id, card_number);          \
    CardMet(hit.object_to_world, CornerWord(hit.card + CARD_TURN), query.WorldRayDirection(), query.CommittedObjectRayOrigin(), \
            query.CommittedObjectRayDirection(), 0.f, 0.f, hit.barycentrics, card_t, card_picture); \
    hit.primitive_index = 2u * card_number;                     \
  } else {                                                      \
    hit.card = NO_CARD;                                         \
    hit.primitive_index = query.CommittedPrimitiveIndex();      \
    hit.barycentrics = query.CommittedTriangleBarycentrics();   \
  }                                                             \
  SURFACE_TAKE_CENSUS(hit, query)                               \
  SURFACE_TAKE_HIT_OBJECT(hit, query)

// R-2609: every candidate the micromaps do not decide is alpha-tested, the leaves' too [NV: RTXPT PathTracerBridgeDonut.hlsli
// :156-182 traceScatterRay, :119-154 traceVisibilityRay: mask 0xff, no cull; NRD-Sample RaytracingShared.hlsli CastRay]. Culled
// as non-opaque, the paths' rays passed 99.95 % of the leaves they met first (a leaf without a micromap, or with its solid
// parts unknown opaque, is a candidate): the bounce light 5.4 % too bright over the picture and twice as bright on leaves
// (Attila day1, 4K), the trees' crowns missing in the reflections.
// CONTROL_SURFACE_LEAVES_CULLED (tests): the culled query's nearest solid hit, then the solid cut-outs (CUT_OUTS) up to it,
// alpha-tested as TRACE_NEAREST, the nearer kept (X10, critic rt_core B2). CONTROL_SURFACE_CUT_OUTS_CULLED (tests): the culled
// query alone (and PathRadiance's sky test), today's macro to the byte.
#if defined(SURFACE_HIT_OBJECT)
SurfaceHit TraceSurface(RayDesc ray, out dx::HitObject hit_object) {
  hit_object = dx::HitObject::MakeNop();  // no hit
#else
SurfaceHit TraceSurface(RayDesc ray) {
#endif
  SurfaceHit hit = (SurfaceHit)0;
  hit.card = NO_CARD;
#if !defined(OPACITY_MICROMAPS) || !defined(CONTROL_SURFACE_LEAVES_CULLED)
  TRACE_SURFACE_TESTED(tested, ray)
  if (tested.CommittedStatus() != COMMITTED_NOTHING) {
    SURFACE_TAKE(hit, tested)
  }
#else
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) solid;
  solid.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  solid.Proceed();
  if (solid.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    SURFACE_TAKE(hit, solid)
    ray.TMax = hit.ray_t;
  }
  TRACE_NEAREST(cut_out, ray, CUT_OUTS)
  if (cut_out.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    SURFACE_TAKE(hit, cut_out)
  }
#endif
  return hit;
}
#if defined(SURFACE_HIT_OBJECT)
#define TRACE_SURFACE(query, ray) dx::HitObject query##_object; SurfaceHit query = TraceSurface(ray, query##_object);
#else
#define TRACE_SURFACE(query, ray) SurfaceHit query = TraceSurface(ray);
#endif
#define HIT_CARD(query) query.card
#else
#define HIT_CARD(query) NO_CARD  // its query skips the boxes
#define TRACE_SURFACE(query, ray)                                                    \
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query; \
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, (ray));                 \
  query.Proceed();
#endif

// Shader execution reordering at the surface TRACE_SURFACE's `query` met (PATH_REORDER: the builds as ray generation shaders), after
// a miss was shaded in place [NV: RTXPT 303b408 Rtxpt/Shaders/PathTracerSample.hlsl:127-156]. `ends`: the path stops at this
// surface, whatever it finds [NV: :148 isTerminatingAtNextBounce, PathTracerHandleHit.hlsli:396-414, :480-493]. A value written to
// a texture before it is not read back after it (hlsl-specs 0027, "Memory coherence and visibility"): hold it.
// dev: no shader table index (NV: SERUtils.hlsli:50, the hit's material shader), for every hit is shaded here, by no hit shader;
// hlsl-specs 0027 asks no valid record of a hit object from a RayQuery then. One statement, two or none: always in braces after an `if`.
// CONTROL_SER_NO_REORDER (tests): none; CONTROL_SER_NO_HINT (tests): the hit alone [NV: RTXPT_DISABLE_SER_TERMINATION_HINT].
// CONTROL_SER_TOLD (tests, not with NO_REORDER): a wrong `ends` or a sort at another place changes no light; here such a path shows 7.
// SER_CHECK(2u) stands at the exits that `ends` names and nowhere else: an exit found out after the sort (the cache's answer, a draw
// that keeps nothing) could not be told, and has none.
#if defined(PATH_REORDER) && defined(CONTROL_SER_TOLD)
static uint ser_told = 0u;  // this vertex: 0 not sorted, 1 told that the path goes on, 2 told that it ends
static bool ser_wrong = false;
#define SER_BEGIN ser_told = 0u;
#define SER_TELL(ends) ser_told = (ends) ? 2u : 1u;
#define SER_CHECK(told) ser_wrong = ser_wrong || ser_told != (told);
#define SER_MARK(light) if (ser_wrong) light = 7.f;
#else
#define SER_BEGIN
#define SER_TELL(ends)
#define SER_CHECK(told)
#define SER_MARK(light)
#endif
#if !defined(PATH_REORDER) || defined(CONTROL_SER_NO_REORDER)
#define PATH_SORT(ends)
#define PATH_SORT_BY_HIT
#else
#if defined(SURFACE_HIT_OBJECT)
#define PATH_HIT_OBJECT query_object
#else
#define PATH_HIT_OBJECT dx::HitObject::FromRayQuery(query)
#endif
// Where every path goes on: no hint bit [NV: SER white paper (2022), "Using coherence hint bits judiciously"].
#define PATH_SORT_BY_HIT SER_TELL(false) dx::MaybeReorderThread(PATH_HIT_OBJECT, 0u, 0u);
#if defined(CONTROL_SER_NO_HINT)
#define PATH_SORT(ends) SER_TELL(ends) dx::MaybeReorderThread(PATH_HIT_OBJECT, 0u, 0u);
#else
#define PATH_SORT(ends) SER_TELL(ends) dx::MaybeReorderThread(PATH_HIT_OBJECT, (ends) ? 1u : 0u, 1u);
#endif
#endif

// A normal's octahedral fold onto [-1, 1]^2 and its unfold (src: Cigolle et al. 2014, "A Survey of Efficient
// Representations for Independent Unit Vectors", JCGT 3(2), the octahedral map), the quantizers apart: OctahedralEncode /
// Decode's 16 + 16 and rt_path.hlsli's G4 8 + 8 (pd5r_: one fold for both). ours: macros, not functions, so Encode /
// Decode expand to the tokens they had and every header stays byte-equal (functions reordered the rt_path builds' phis,
// as LIGHT_PREVIOUS_* in rt_light_tiles.hlsli). OCTAHEDRAL_FOLD scales `normal` (a local) to |x| + |y| + |z| = 1 and
// declares `folded`; OCTAHEDRAL_UNFOLD declares `normal` from `folded`, not normalized.
#define OCTAHEDRAL_FOLD(normal, folded)                    \
  normal /= abs(normal.x) + abs(normal.y) + abs(normal.z); \
  float2 folded = normal.xy;                               \
  if (normal.z < 0.f) folded = (1.f - abs(normal.yx)) * select(normal.xy >= 0.f, 1.f, -1.f);
#define OCTAHEDRAL_UNFOLD(folded, normal)                              \
  float3 normal = float3(folded, 1.f - abs(folded.x) - abs(folded.y)); \
  if (normal.z < 0.f) normal.xy = (1.f - abs(normal.yx)) * select(normal.xy >= 0.f, 1.f, -1.f);

uint OctahedralEncode(float3 normal) {
  OCTAHEDRAL_FOLD(normal, encoded)
  const int2 quantized = int2(round(clamp(encoded, -1.f, 1.f) * 32767.f));
  return (uint(quantized.x) & 0xFFFFu) | (uint(quantized.y) << 16);
}

float3 OctahedralDecode(uint packed) {
  const float2 encoded = float2(int2(packed << 16, packed) >> 16) / 32767.f;
  OCTAHEDRAL_UNFOLD(encoded, normal)
  return normalize(normal);
}

// A running average's value as an f16 texture (R16F / RGBA16F) keeps it: the nearest half (X11), stored exactly. A
// typed store of the float rounds toward zero on the 5090 (pdi5_ 11-26, testbin\scratch\pdi5_\f16store: typed R16_FLOAT
// and R16G16B16A16_FLOAT, as f32tof16, D3D11.3 3.2.2), so each frame's lerp toward a steady value stopped short below
// it: a dark bias of ~0.5-1 f16 ULP / blend share (fidelity rt_core.md B3). CONTROL_F16_STORE_RAW: the plain store.
float4 StoredHalf(float4 value) {
#if defined(CONTROL_F16_STORE_RAW)
  return value;
#else
  return NearestHalf(value);
#endif
}

// A normal of the BLAS's space in the world, not of unit length: by the cofactors of the instance's transform (its inverse transpose
// times its determinant). By the transform itself, RTXPT's way (DonutGeometryHelpers.hlsli:216, :235), it is right only for one scale
// on all axes: Unreal's instances are stretched, up to 58 degrees off at 0.5 to 1.8 [NV: dxvk-remix rtx_instance_manager.cpp:301,
// falcor2 triangle_geometry.slang:477-485]. A mirrored one's sign turns: HitSurfacePoint faces it back along the ray.
float3 WorldNormal(float3 normal, float3x4 object_to_world) {
  const float3x3 turn = (float3x3)object_to_world;
  return mul(float3x3(cross(turn[1], turn[2]), cross(turn[2], turn[0]), cross(turn[0], turn[1])), normal);
}

// What counts as a garbage triangle [OURS OP-280: the numbers; that a corner that is no number leaves its triangle out is DXR's].
static const float MAX_COORDINATE = 2.0e5f;  // metres (battle maps: a few kilometres)
static const float MAX_PART = 200.f;         // a unit's, grass's or cloth's triangle edge at most

// NaN or infinity, by the bits: a comparison is false for a NaN, and a compiler may take a float for a number.
bool NotFinite(float3 corner) {
  return any((asuint(corner) & 0x7F800000u) == 0x7F800000u);
}

bool GarbageCorner(float3 corner) {
  return NotFinite(corner) || any(abs(corner) > MAX_COORDINATE);
}

// No triangle of the game's: a garbage corner, or an edge past `longest_edge`.
bool GarbageTriangle(float3 a, float3 b, float3 c, float longest_edge) {
  return GarbageCorner(a) || GarbageCorner(b) || GarbageCorner(c)
         || max(max(distance(a, b), distance(b, c)), distance(c, a)) > longest_edge;
}

// The three corners of triangle `primitive` of the record: what the structure was built from, bit for bit, with or without a hit
// (MovingVertices). A still mesh's vertices are gone after its build: its corners are kept in position_pool.
void TriangleCorners(uint record_index, uint primitive, out float3 v0, out float3 v1, out float3 v2) {
  const uint slot = records[record_index].y + primitive;
  if (slot < CORNER_STATIC_TRIANGLES) {
    v0 = asfloat(position_pool.Load3(slot * 36u));
    v1 = asfloat(position_pool.Load3(slot * 36u + 12u));
    v2 = asfloat(position_pool.Load3(slot * 36u + 24u));
  } else {
    uint3 places = MovingVertices(record_index, primitive);
#if defined(MUTANT_CORNERS_SWAPPED)
    places = places.xzy;  // tests only
#endif
    v0 = asfloat(scene_vertices.Load3(places.x * 16u));
    v1 = asfloat(scene_vertices.Load3(places.y * 16u));
    v2 = asfloat(scene_vertices.Load3(places.z * 16u));
  }
}

// The same of the scene a path asks (SCENE_RECORD).
#if defined(PT_LAST_SCENE_BUILD)
void SceneCorners(uint record_index, uint primitive, out float3 v0, out float3 v1, out float3 v2) {
  if (pt_asks_last) {
    const uint slot = records_last[record_index].y + primitive;
    float3x3 corners;
    if (slot >= PLACED_TRIANGLES) {
      const uint at = (slot - PLACED_TRIANGLES) * 36u;
      corners = float3x3(asfloat(corners_last.Load3(at)), asfloat(corners_last.Load3(at + 12u)), asfloat(corners_last.Load3(at + 24u)));
    } else {
      const uint at = slot * 36u;
      corners = float3x3(asfloat(position_pool.Load3(at)), asfloat(position_pool.Load3(at + 12u)), asfloat(position_pool.Load3(at + 24u)));
    }
    v0 = corners[0];
    v1 = corners[1];
    v2 = corners[2];
  } else {
    TriangleCorners(record_index, primitive, v0, v1, v2);
  }
}
#define SCENE_CORNERS(record_index, primitive, v0, v1, v2) SceneCorners(record_index, primitive, v0, v1, v2)
#else
#define SCENE_CORNERS(record_index, primitive, v0, v1, v2) TriangleCorners(record_index, primitive, v0, v1, v2)
#endif

// The flat normal of a triangle's three corners in the world, by their order: SafeNormalize(cross) in object space, into the world
// (WorldNormal), SafeNormalize again [NV: RTXPT DonutGeometryHelpers.hlsli:61-65, :193, :235]. Not normalize: a triangle without area
// gives 0, no NaN (which cost RTXPT the card: :199-202).
float3 FlatNormal(float3 v0, float3 v1, float3 v2, float3x4 object_to_world) {
  const float3 object_cross = cross(v1 - v0, v2 - v0);
  const float3 object_normal = object_cross * rsqrt(max(1.175494351e-38f, dot(object_cross, object_cross)));
  const float3 world_normal = WorldNormal(object_normal, object_to_world);
  return world_normal * rsqrt(max(1.175494351e-38f, dot(world_normal, world_normal)));
}

// RTXPT's surface point at a path hit (R-1974, d_r1974_1217.md): from the hit triangle's three vertices
// (TriangleCorners: the BLAS / CLAS inputs, in its vertex order) and the hit's barycentrics. src: RTXPT 1.9.0
// Rtxpt/Shaders: the object-space vertices interpolated with (1 - u - v, u, v) (DonutGeometryHelpers.hlsli:153-155,
// :161-164) through the instance's transform (PathTracerSurfaceBridgeDonut.hlsli:303); the error scale max(max |posW|,
// the vertices' per-axis max |v| through |M|) (:306-308); the face normal (FlatNormal) turned by its own dot with the ray
// (DonutGeometryHelpers.hlsli:237, PathTracerSurfaceBridgeDonut.hlsli:360). A degenerate triangle's zero cross stays zero
// (SafeNormalize): its starts are posW itself, as RTXPT's.
struct SurfacePoint {
  float3 position;     // posW
  float error_scale;   // LeavingOrigin's (rounded up to bfloat16 there)
  float3 face_normal;  // facing back along the ray that met it
#if defined(PT_BODY_POINTS)
  bool turned;         // the face normal is turned against the corners' order (rt_body_place.hlsli)
#endif
};

// `card` (HIT_CARD; NO_CARD: a triangle's): a flat soldier's point is the card's as this ray turned it, its normal level and toward the ray's
// start; the corners kept of him are turned to the sun, no ray's. His error scale: the place with his box's half sizes.
SurfacePoint HitSurfacePoint(uint record_index, uint primitive, float2 barycentrics, float3x4 object_to_world, float3 direction, uint card = NO_CARD) {
  SurfacePoint surface_point;
  if (card != NO_CARD) {
    uint picture;
    const float2 side = CardSide(object_to_world, CornerWord(card + CARD_TURN), direction, picture);
    surface_point.position = mul(object_to_world, float4(side.x * barycentrics.x, barycentrics.y, side.y * barycentrics.x, 1.f));
    const float3 half_sizes = mul(abs((float3x3)object_to_world), float3(1.f, 1.f, 1.f));
    surface_point.error_scale = max(abs(surface_point.position.x), max(abs(surface_point.position.y), abs(surface_point.position.z)))
                                + max(half_sizes.x, max(half_sizes.y, half_sizes.z));
    surface_point.face_normal = -float3(direction.x, 0.f, direction.z) / length(direction.xz);
#if defined(PT_BODY_POINTS)
    surface_point.turned = false;
#endif
    return surface_point;
  }
  float3 v0;
  float3 v1;
  float3 v2;
  SCENE_CORNERS(record_index, primitive, v0, v1, v2);
  const float3 object_position = v0 * (1.f - (barycentrics.x + barycentrics.y)) + v1 * barycentrics.x + v2 * barycentrics.y;
  surface_point.position = mul(object_to_world, float4(object_position, 1.f));
  const float3 extent = mul(abs((float3x3)object_to_world), max(abs(v0), max(abs(v1), abs(v2))));
  surface_point.error_scale = max(max(abs(surface_point.position.x), max(abs(surface_point.position.y), abs(surface_point.position.z))),
                                  max(extent.x, max(extent.y, extent.z)));
  const float3 flat_normal = FlatNormal(v0, v1, v2, object_to_world);
  surface_point.face_normal = (dot(-direction, flat_normal) >= 0.f) ? flat_normal : -flat_normal;
#if defined(PT_BODY_POINTS)
  surface_point.turned = !(dot(-direction, flat_normal) >= 0.f);
#endif
#if defined(PT_LAST_SCENE_BUILD)
  if (pt_asks_last) surface_point.position += pt_last_step;
#endif
  return surface_point;
}

// The drawn triangle's own normal out of its texel, an octahedron of 16 bits a part, 0 to 65534 [NV: Donut (MIT)
// include/donut/shaders/utils.hlsli:80-119 octToNdirUnorm32; RTXDI FullSample RAB_Surface.hlsli:130]. False: the draw gave none (0), or
// its plane is no surface of what it shows (from 0xFFFF0000 on, which no packed normal reaches: ../surface_targets.hpp FaceMark). Bit 16
// says whether the draw is a plant's (../rt_positions.cs_5_0.hlsl) and is read with the number: one step of its 65534 at most, which turns no normal by more than 0.75e-4 rad.
bool UnpackFace(uint texel, out float3 face) {
  const float2 octahedron = saturate(float2(texel & 0xFFFFu, texel >> 16) / 65534.f) * 2.f - 1.f;
  face = float3(octahedron, 1.f - abs(octahedron.x) - abs(octahedron.y));
  if (face.z < 0.f) face.xy = (1.f - abs(face.yx)) * select(face.xy >= 0.f, 1.f, -1.f);
  face = normalize(face);
  return texel != 0u && texel < 0xFFFF0000u;
}

// This frame's at a pixel. It looks to the camera's side: the draw's own derivatives gave it.
bool FaceNormal(int2 pixel, out float3 face) {
  return UnpackFace(geo_normals[pixel], face);
}

// What the draw gave a pixel's own rays: its triangle's normal, to the camera's side (0: none, then a start is a finished one and its ray begins at 0),
// and whether it is a plant's, whose matt light comes from both sides.
// `soldier`: the flat far soldier it shows: his card's name + 1, 0 none. Or a question, which costs a ray and so waits until its rays are
// shot (rt_camera.hlsli KnowSoldier): SOLDIER_ASK, the pixel in x and y << 15, SOLDIER_BEFORE: of last frame's picture.
struct DrawnFace {
  float3 normal;
  bool plant;
  uint soldier;
  float3 lift;  // TerminatorLift, for the rays toward the lights (rt_camera.hlsli LiftOf; 0: none)
};
static const uint SOLDIER_ASK = 1u << 31;
static const uint SOLDIER_BEFORE = 1u << 30;
static const DrawnFace NO_DRAWN_FACE = (DrawnFace)0;  // for a caller with a finished start
DrawnFace DrawnFaceOf(uint texel) {
  DrawnFace face;
  if (!UnpackFace(texel, face.normal)) face.normal = 0.f;
  face.lift = 0.f;
  face.plant = texel == 0xFFFFFFFFu || (texel < 0xFFFF0000u && (texel & 0x10000u) != 0u);  // a far tree's card is one without a normal
  face.soldier = 0u;
  return face;
}
static const uint TEXEL_FLAT_SOLDIER = 0xFFFFFFFEu;  // ../surface_targets.hpp FaceMark
// The same of a pixel, whose flat soldier can be asked for then (KnowSoldier). `picture`: SOLDIER_BEFORE last frame's, 0 this one's.
DrawnFace DrawnFaceOf(uint texel, uint2 pixel, uint picture) {
  DrawnFace face = DrawnFaceOf(texel);
  if (texel == TEXEL_FLAT_SOLDIER) face.soldier = SOLDIER_ASK | picture | (pixel.y << 15) | pixel.x;
  return face;
}
// Whether `direction` leaves under the drawn triangle.
bool UnderTriangle(DrawnFace face, float3 direction) { return any(face.normal != 0.f) && dot(direction, face.normal) <= 0.f; }
// A solid takes no light from under its triangle, whatever its shading normal says [NV: RTXDI FullSample RAB_Surface.hlsli:230, :316]. A plant's
// matt light may come through it, its shine asks UnderTriangle
// [NV: dx12_forest scene\light_sampling.h:141-187, a torch by the triangle's normal: a leaf's matt light alone; NRD-Sample_1222 RaytracingShared.hlsli:1037, :1229 the same by the vertex normal].
bool UnderFace(DrawnFace face, float3 direction) { return !face.plant && UnderTriangle(face, direction); }
// The triangle for a ray toward `direction` off a surface that lets the share `through` pass (0: none): on a sheet's other side it is turned, so that the rule above asks
// each side by itself [NV: RTXDI FullSample RAB_Surface.hlsli:316, by both normals on one side].
DrawnFace FaceToward(DrawnFace face, float3 normal, float3 direction, float through) {
  if (through > 0.f && dot(normal, direction) < 0.f) face.normal = -face.normal;
  return face;
}
// Where a pixel's ray leaves from (where it begins: rt_camera.hlsli RayBegin): `start` its kept start (at the drawn place: that place).
// A ray toward a point is aimed again from there, its length too [NV: RTXPT Rtxpt\RTXDI\RtxdiApplicationBridge.hlsli:572-590], else it goes through
// the point's own surface.
float3 RayStart(float3 start, DrawnFace face, float3 direction) { return any(face.normal != 0.f) ? OffsetRay(start, face.normal, direction) : start; }
// The start of a ray toward a lamp or the sun at the surface on screen, and nowhere else, on a flat triangle that is painted round (R-2638): NVIDIA's lift, how
// much of it a ray takes by Blender Cycles' rule. For the ray's start alone: the light, its chance and its distance stay those of the place itself
// [NV: vk_gltf_renderer gltf_pathtrace.slang:823-841]. `toward`: of length 1.

// How far the round surface stands over the triangle at `weights`, along the corners' blended normal: length and direction in one vector
// [NV: RTX Remix surface_interaction.slangh:172-201, :481-505, :520-521; the same formula without Remix's two size limits: vk_lod_clusters
// render_shading.glsl:568-585, vk_gltf_renderer get_hit.h.slang:142-152 (Hanika 2021, "Hacking the Shadow Terminator")].
// `corners`, `normals`: the triangle's, in the rays' space, normals of any length; `face`: DrawnFace::normal, toward the camera.
float3 TerminatorLift(float3 corners[3], float3 normals[3], float3 weights, float3 face) {
  const float3 place = corners[0] * weights.x + corners[1] * weights.y + corners[2] * weights.z;
  float3 lift = 0.f;
  float3 painted = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 3u; ++corner) {
    const float size = dot(normals[corner], normals[corner]);
    float3 normal = (size > 1e-12f) ? (normals[corner] * rsqrt(size)) : face;  // none, or no number: the triangle's [NV: Remix :489-496]
    if (dot(normal, face) < 0.f) normal = -normal;                             // [NV: Remix :499-502]
    lift -= weights[corner] * min(0.f, dot(place - corners[corner], normal)) * normal;
    painted += weights[corner] * normal;
  }
  painted = (dot(painted, painted) > 1e-12f) ? normalize(painted) : face;  // [NV: Remix :504 safeNormalize]
  return max(0.f, dot(lift, painted)) * painted;
}

// The share of `lift` a ray along `toward` takes: all where the flat side looks away from the light, none from 0.1 (about 6 degrees) inside
// its lit half on: a lifted ray there starts past the small things that stand on the surface. [Blender Cycles, Apache-2.0:
// kernel/light/sample.h shadow_ray_offset; 0.1 is its default.] 0 where the light is behind the painted surface [NV: gltf_pathtrace.slang:826-828].
static const uint SMOOTH_EDGES_RULE = 1u;    // `smooth_edges` (b0's last word; 0: off): the edge rule
static const uint SMOOTH_EDGES_NVIDIA = 2u;  // the whole lift
static const uint SMOOTH_EDGES_KEPT = 4u;    // terminator_lift has two slices, this trace's and the last one's
static const uint SMOOTH_EDGES_FRESH = 8u;   // the last one's is of no use: rt_lift.hlsl clears it
float LiftShare(float3 lift, float3 face, float3 toward) {
  if (!any(lift != 0.f)) return 0.f;
  const float painted_side = dot(normalize(lift), toward);
  if (painted_side <= 0.f) return 0.f;
  if ((smooth_edges & 3u) == SMOOTH_EDGES_NVIDIA) return 1.f;  // the row's second choice: NVIDIA's lift alone
  static const float EDGE = 0.1f;
  const float flat_side = dot(face, toward);
  return saturate((painted_side < EDGE) ? (2.f - (flat_side + painted_side) / EDGE) : (1.f - flat_side / EDGE));
}

// RayStart with the lift. A lifted ray's step off the face goes to the camera's side, not to the ray's
// [NV: gltf_pathtrace.slang:826-829; Remix ray.slangh:50-60]: on the ray's side it is back under the facets beside it from about 100 m on.
float3 LightRayStart(float3 start, DrawnFace face, float3 toward) {
  const float share = LiftShare(face.lift, face.normal, toward);
  return (share > 0.f) ? (OffsetRay(start, face.normal, face.normal) + face.lift * share) : RayStart(start, face, toward);
}

// UnderFace for a light: a lifted surface asks its painted side, as Remix does
// [NV: RtxdiApplicationBridge.slangh:873, :903 with surface_interaction.slangh:505-507, :524].
bool UnderLitFace(DrawnFace face, float3 toward) {
  return UnderFace(face, toward) && !(LiftShare(face.lift, face.normal, toward) > 0.f);
}

Neighbours LoadNeighbours(int2 pixel) {
  const int2 last = int2(width, height) - 1;
  Neighbours neighbours;
  neighbours.left = positions[clamp(pixel - int2(1, 0), 0, last)];
  neighbours.right = positions[clamp(pixel + int2(1, 0), 0, last)];
  neighbours.above = positions[clamp(pixel - int2(0, 1), 0, last)];
  neighbours.below = positions[clamp(pixel + int2(0, 1), 0, last)];
  neighbours.left_2 = positions[clamp(pixel - int2(2, 0), 0, last)];
  neighbours.right_2 = positions[clamp(pixel + int2(2, 0), 0, last)];
  neighbours.above_2 = positions[clamp(pixel - int2(0, 2), 0, last)];
  neighbours.below_2 = positions[clamp(pixel + int2(0, 2), 0, last)];
  return neighbours;
}

// Off a surface by 3 mm plus 0.1% of the depth (depth precision and coarser far geometry grow with distance). The rays leave
// by this along the normal and again toward the sun: at 2 cm they started past cheek guards and helmet rims, the sun came
// through them (ATN's debug35).
// R-933 test switches (build.ps1 RENODX_TW_CONTROL_DEFINES; unset: today's): SURFACE_OFFSET_SCALE=<x> that offset x
// times (the 4K arms 0.25 / 0.5); SURFACE_OFFSET_DERIVED the offset from the position's own error instead (times
// SURFACE_OFFSET_SCALE when both): the depth's step at that distance, t^2 / (n 2^24) for a 24-bit UNORM depth with the
// near plane n ([REF: D3D11.3 functional spec, FLOAT -> UNORM round to nearest]; Attila's projection: standard depth,
// n 1 m, far 12987 m, its depth D24 (w1_harn_1207 depth_fit v2 on night1_battle); a float32 depth has the same step for
// z >= 0.5), 4 steps [OURS: rt_positions' float32 unprojection moved the depth 1.25-1.63 steps (median, depth_fit v2),
// doubled for its tail, plus the half step of the rounding]; and 16 float32 ulps of the farthest the position can lie
// from the world's origin (the camera's distance from it plus t), the unprojection's and the ray test's own rounding
// across the ray [REF: Waechter and Binder 2019, "A Fast and Robust Method for Avoiding Self-Intersection", Ray Tracing
// Gems ch. 6: offsets in ulps of the position's magnitude; OURS: 16, not their 256 for hit points from a transformed
// ray (ours come from the depth), no local copy of the chapter]. The near plane (1 m in the step's 2^-24 / n) is
// Attila's: another game's needs its own (the host's projection) before this ships.
#if defined(SURFACE_OFFSET_DERIVED) && !defined(SURFACE_OFFSET_SCALE)
#define SURFACE_OFFSET_SCALE 1.f
#endif
float SurfaceOffset(float depth) {
#if defined(SURFACE_OFFSET_DERIVED)
  return SURFACE_OFFSET_SCALE
         * (depth * depth * (4.f / 16777216.f) + (length(sun[uint2(1, 0)].xyz) + depth) * (16.f / 8388608.f));
#elif defined(SURFACE_OFFSET_SCALE)
  return SURFACE_OFFSET_SCALE * (0.0029994224f + depth * 0.001f);
#else
  return 0.0029994224f + depth * 0.001f;
#endif
}

// Where a path's next ray (TMin 0) starts from a surface it met at `position`: NVIDIA's start, 4 fp32 ulps of
// max(1/1024, `error_scale`) along the face normal `leaving_normal` on the side the ray leaves (the back side for a ray
// through a leaf or a sheet). src: RTXPT 1.9.0 Rtxpt/Shaders/PathTracer/PathTracerHelpers.hlsli:22-32 ComputeRayOrigin
// (from Remix ray_utilities.h calculateRayOffset) with ShadingData's PosErrorScale(), at every scatter
// (PathTracerHandleHit.hlsli:75, ShadingData.hlsli:132-135: reflection and transmission side) and NEE start
// (PathTracerNEE.hlsli:181), TMin 0 (PathState.hlsli:266-269). The error scale is rounded up to bfloat16 (fp32's top 16
// bits: never below the computed scale, at most 2^-7 above), as ShadingData stores it and every start reads it
// (ShadingData.hlsli:47-51, SetMaterialIDAndPosErrorScale / PosErrorScale; R-1970, 12-17). At a path hit `position`,
// `error_scale` and `leaving_normal` are HitSurfacePoint's (posW, its scale, its face normal: R-1974, 12-17); at a point
// without a triangle the caller passes max |position| (RTXPT's overload for world-space points, PathTracerHelpers.hlsli
// :34-38). R-1941 (ATN 12-16): replaces R-593's start (SurfaceOffset along the normal, then back along the incoming ray),
// which no NVIDIA tracer has; in ATN's street recordings NVIDIA's lost no more paths (R-1941 read E).
float3 LeavingOrigin(float3 position, float3 leaving_normal, float error_scale) {
  const float stored_scale = asfloat((asuint(error_scale) + 0xFFFFu) & 0xFFFF0000u);
  return position + leaving_normal * (max(1.f / 1024.f, stored_scale) * (4.f / 8388608.f));
}

// Whether the four neighbours lie on the pixel's surface (`normal`: its plane): not a corner, crack or edge, where the
// normal from the depth can be wrong.
bool PlanarOf(float4 position, float3 normal, Neighbours neighbours) {
  const float4 sides[4] = {neighbours.left, neighbours.right, neighbours.above, neighbours.below};
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    const float4 neighbour = sides[side];
    const float3 to_neighbour = neighbour.xyz - position.xyz;
    if (neighbour.w <= 0.f || abs(dot(to_neighbour, normal)) > 0.2f * length(to_neighbour)) return false;
  }
  return true;
}

// Whether the depth's normal is a real plane's (water, the ground): at concave corners it mixes two faces. The neighbours on the
// surface only (the sky and those past a depth edge left out, 10 % of the depth): water beside a wading unit, a hull or the horizon
// still has its plane. None without a neighbour on each axis (a tree's tip before the sky; at the screen's edge one is the pixel
// itself); `near_sides`: without one on the surface itself on each axis: between the blades of grass, ropes and spears the plane was
// built across the gap. [OURS OP-283: NVIDIA's plane is the triangle's normal, which the G-buffer has not; ends with R-2381 / R-2725.]
bool PlaneTrusted(float4 position, float3 surface_normal, Neighbours neighbours, bool near_sides) {
  bool trusted = true;
  bool2 beside = false;
  const float4 sides[4] = {neighbours.left, neighbours.right, neighbours.above, neighbours.below};
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    const float3 to_neighbour = sides[side].xyz - position.xyz;
    beside[side / 2u] = beside[side / 2u] || (sides[side].w > 0.f && any(to_neighbour != 0.f));
    if (sides[side].w > 0.f && abs(sides[side].w - position.w) <= 0.1f * position.w
        && abs(dot(to_neighbour, surface_normal)) > 0.2f * length(to_neighbour)) {
      trusted = false;
    }
  }
  trusted = trusted && all(beside);
#if !defined(CONTROL_PLANE_ACROSS_GAPS)  // tests: a plane also across a gap in the depth
  if (near_sides) {
    // Of its own, not a term above: the split's builds keep their bytes.
    bool2 near = false;
    [unroll]
    for (uint near_side = 0u; near_side < 4u; ++near_side) {
      near[near_side / 2u] = near[near_side / 2u]
                             || (sides[near_side].w > 0.f && any(sides[near_side].xyz != position.xyz) && abs(sides[near_side].w - position.w) <= 0.1f * position.w);
    }
    trusted = trusted && all(near);
  }
#endif
  return trusted;
}

// PlanarOf's with each neighbour loaded only when the one before passed.
bool Planar(int2 pixel, float4 position, float3 normal) {
  static const int2 SIDES[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
  const int2 last = int2(width, height) - 1;
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    const float4 neighbour = positions[clamp(pixel + SIDES[side], 0, last)];
    const float3 to_neighbour = neighbour.xyz - position.xyz;
    if (neighbour.w <= 0.f || abs(dot(to_neighbour, normal)) > 0.2f * length(to_neighbour)) return false;
  }
  return true;
}

// A StartPlace (rt_start_place.hlsli) holds its distance to the camera in w, below 0 where it lies on the traced ground: only in the
// builds that start there.
bool OnTracedGround(float4 start_place) {
#if defined(GROUND_START_TRACED)
  return start_place.w < 0.f;
#else
  return false;
#endif
}
float StartDistance(float4 start_place) {
#if defined(GROUND_START_TRACED)
  return abs(start_place.w);
#else
  return start_place.w;
#endif
}

// Where a pixel's own rays leave from: off its surface along the normal where it is planar, else toward the camera,
// whose way is clear (along a wrong normal a start can land in or past the geometry beside it: light in the cracks
// where wall parts meet, ATN 2026-10-29). A StartPlace on the traced ground is the start itself.
float3 RayOrigin(float4 position, float3 normal, bool planar) {
  if (OnTracedGround(position)) return position.xyz;
  return position.xyz + (planar ? normal : normalize(sun[uint2(1, 0)].xyz - position.xyz)) * SurfaceOffset(position.w);
}

// A quarter of a pixel at `position` (metres), by the clip rows y and w of the camera that saw it [NV: NRD-Sample_1222
// Shared.hlsli:89-90 PT_SHADOW_RAY_OFFSET and PT_BOUNCE_RAY_OFFSET, RaytracingShared.hlsli:56-62].
float QuarterPixel(float3 position, float4 row_y, float4 row_w) {
  return 0.25f * abs(dot(float4(position, 1.f), row_w)) * 2.f / (float(height) * length(row_y.xyz));
}

// Whether this frame's places are from its eye (rt_positions_eye.cs_5_0.hlsl: the camera, texel 1, is 0 then).
bool PlacesFromEye() {
  return all(sun[uint2(1, 0)].xyz == 0.f);
}

// Where a pixel's bounce and reflection rays leave from: a quarter of a pixel along the normal [NV: NRD-Sample_1222 GetXoffset,
// RaytracingShared.hlsli:56-62; its mirror ray, TraceOpaque.cs.hlsl:374]. NRD-Sample's scene stands round its camera
// (NRDSample.cpp:3925-3926). A host that still sends places from the map's origin has them through an inverse stored in float32,
// about a depth step off for the whole frame, as much as this step (R-2609): RayOrigin there, until its places are from the eye.
// A 24-bit depth with its near plane at 1 m rounds a place by up to d^2 / 2^25 m, more than this step beyond 4.9 km at 2160 lines, 7.4 km
// at 1440: what faces the camera there loses light until the place itself is exact (R-2381).
float3 BounceOrigin(float4 position, float3 normal, bool planar, float4 row_y, float4 row_w) {
  if (OnTracedGround(position) || !PlacesFromEye()) return RayOrigin(position, normal, planar);
  return position.xyz + normal * QuarterPixel(position.xyz, row_y, row_w);
}

// Interleaved gradient noise (Jimenez 2014, "Next Generation Post Processing in Call of Duty: Advanced Warfare"): a value
// per pixel that is even over every few neighbours, moved each frame.
#if defined(NOISE_SEED_TERM)
// `position`: the caller's pixel without its frame terms (the one-argument form passes `pixel`).
// NOISE_SEED_TERM (lab builds only: build.ps1 RENODX_TW_CONTROL_DEFINES; a player's helper has none): a harness seed
// (noise_seed; 0: the game's noise) adds its term inside the outer frac: a screen-uniform turn, NVIDIA MathLib's
// Sequence::Weyl1D(0, seed) (NRD-Sample shifts its blue noise per index so), and a tilt of `position`,
// (Weyl2D(0.5, seed) - 0.5) x NOISE_SEED_SLOPE cycles a pixel. ours, the tilt: IGN reads the pixel through one dot
// product, so a toroidal pixel shift is a turn too, and seeds a turn apart stay correlated over the picture; tilted, two
// seeds differ by a plane wave of turns, which a mean over the picture's pixels averages out (igs_spec.md). Seed 0's
// term is + 0 (each product 0, Weyl2D(0.5, 0) - 0.5 = 0): x + 0 = x, the game's bits.
float InterleavedGradientNoise(float2 pixel, float2 position) {
  pixel += 5.588238f * (float)(frame & 63u);
  return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f)))
              + dot(float3(position, 1.f),
                    float3((frac(0.5f + float2(float(noise_seed * 12664745u), float(noise_seed * 9560333u)) / 16777216.f) - 0.5f) * NOISE_SEED_SLOPE,
                           frac(float(noise_seed * 10368889u) / 16777216.f))));
}

float InterleavedGradientNoise(float2 pixel) {
  return InterleavedGradientNoise(pixel, pixel);
}
#else
float InterleavedGradientNoise(float2 pixel) {
  pixel += 5.588238f * (float)(frame & 63u);
  return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}
#endif

// A point of a disk of `radius` facing `axis` (`u` in 0-1 each: uniform over it), from its centre: the sun's disk (its
// tan) for a jittered sun ray, a light's for a soft shadow.
float3 DiskPoint(float3 axis, float radius, float2 u) {
  const float3 tangent = normalize(cross((abs(axis.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), axis));
  const float angle = u.y * 6.28318531f;
  return (tangent * cos(angle) + cross(axis, tangent) * sin(angle)) * (sqrt(u.x) * radius);
}

// A spot of the surface a planar pixel shows, `spot` (each -0.5 to 0.5) across it, from its centre: several rays a pixel
// (Ray Tracing at Output Resolution) start from the output pixels it stands for. Half its neighbours' span each way.
// Several spots a pixel [Cook 1984, Distributed Ray Tracing]. On the drawn triangle's own plane where there is one, else a spot between two triangles starts under its own.
float3 PixelSpot(int2 pixel, float2 spot, DrawnFace face) {
  const int2 last = int2(width, height) - 1;
  const float3 across = positions[clamp(pixel + int2(1, 0), 0, last)].xyz - positions[clamp(pixel - int2(1, 0), 0, last)].xyz;
  const float3 down = positions[clamp(pixel + int2(0, 1), 0, last)].xyz - positions[clamp(pixel - int2(0, 1), 0, last)].xyz;
  const float3 off = (across * spot.x + down * spot.y) * 0.5f;
  return off - face.normal * dot(off, face.normal);
}

// The `ray`th of a pixel's spots (R2 sequence turned by `turn`), each axis -0.5 to 0.5.
float2 SpotOf(uint ray, float turn) {
  return frac(float2(0.5f, 0.5f) + (float)ray * float2(0.7548777f, 0.5698403f) + turn) - 0.5f;
}

// pcg4d (Jarzynski and Olano 2020, "Hash Functions for GPU Rendering"): four 32-bit values from four. Its lanes multiply
// each other, so no linear relation between the inputs (a frame against a dimension) gives equal results.
uint4 Pcg4d(uint4 value) {
  value = value * 1664525u + 1013904223u;
  value.x += value.y * value.w;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value.w += value.y * value.z;
  value ^= value >> 16u;
  value.x += value.y * value.w;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value.w += value.y * value.z;
  return value;
}

// Random's dimensions: a kind (DIM_*, shifted by 12) plus its index there, below 4096, given at the site. The frame is a
// lane of its own, never in the dimension: a linear seed of frame x stride + dimension gave the rays past 8 last frame's
// numbers. Path ids (PathRadiance's `path`): a bounce path's 0-15, a reflection sample's 16-31, the reflections'
// reservoir texel's 32, the paths' probe's rays 33 on (up to 94 rays); a path's vertex numbers at path id x 32 + vertex x 2
// (+ 1: a second number; vertices 0-8).
static const uint DIM_PATH_DIRECTION = 1u << 12;     // rt_path.hlsli PathRadiance: a vertex's next direction
static const uint DIM_PATH_THROUGH = 2u << 12;       // a vertex's pass through a leaf or cloth
static const uint DIM_PATH_RELEARN = 3u << 12;       // a vertex's CACHE_RELEARN
static const uint DIM_PATH_LIGHTS = 4u << 12;        // a vertex's LocalLights picks (+ 0 / 1)
static const uint DIM_FIRST_DIRECTION = 5u << 12;    // PathTraceTexel: a path's first direction (path x 2 + 0 / 1)
static const uint DIM_FIRST_MERGE = 6u << 12;        // its sample into the reservoir (path x 2)
static const uint DIM_BAND_JITTER = 7u << 12;        // the sky rays' band jitter (+ 1: free; was SKY_TURN_WHITE's)
static const uint DIM_HISTORY_MERGE = 8u << 12;      // last frame's reservoir merged
static const uint DIM_PROBE_DIRECTION = 9u << 12;    // ProbeTexel: a ray's direction (ray x 2 + 0 / 1)
static const uint DIM_PROBE_LIGHTS = 10u << 12;      // its LocalLights picks (ray x 2 + 0 / 1)
static const uint DIM_REUSE_OWN = 11u << 12;         // ReuseTexel: its own reservoir merged
static const uint DIM_REUSE_NEIGHBOUR = 12u << 12;   // a neighbour's angle, radius (neighbour x 2 + 0 / 1)
static const uint DIM_REUSE_MERGE = 13u << 12;       // a neighbour's reservoir merged (neighbour)
static const uint DIM_REUSE_LIGHT = 14u << 12;       // a local light's point of its sphere (light x 3 + 0 / 1), its pick (+ 2)
static const uint DIM_TEXEL_DIRECTION = 15u << 12;   // ReflectReservoirTexel: its direction (0 / 1)
static const uint DIM_TEXEL_MERGE = 16u << 12;       // its sample (0), last frame's reservoir (1) merged
static const uint DIM_GGX = 17u << 12;               // ReflectPixel: a sample's direction (redraw x 32 + sample x 2 + 0 / 1)
static const uint DIM_SEEN_SHEET = 18u << 12;        // PathTraceTexel: the side of a sheet a path leaves on (path)
static const uint DIM_REFLECT_NEIGHBOUR = 19u << 12; // a neighbour's angle, radius (neighbour x 2 + 0 / 1)
static const uint DIM_REFLECT_MERGE = 20u << 12;     // a neighbour's reservoir merged (index)
static const uint DIM_SEEN_LIGHTS = 21u << 12;       // HitLight's SeenDiffuseLight picks (0 / 1): lanes the hit's bits, no frame
static const uint DIM_SUN_DISK = 22u << 12;          // rt_trace: a ray's point of the sun's disk (ray x 2 + 0 / 1)
                                                     // under RR its spots' turn (+ 2048)
static const uint DIM_AO_JITTER = 23u << 12;         // rt_trace: Ray-Traced AO's band jitter (+ 1: its turn under RR;
                                                     // + 2 + ray x 2 + 0 / 1: R-1931's W arm, NRD_SAMPLER_ARMS)
static const uint DIM_LIGHT_DISK = 24u << 12;        // rt_lights: a ray's point of a light's sphere (light x 16 + ray x 2 + 0 / 1)
                                                     // under RR its X20 threshold (+ 2048 + light) and turn (+ 2176)
static const uint DIM_LIGHT_IMPORTANCE = 25u << 12;  // rt_lights: the importance picks' start (lanes the pixel's; + 1 its
                                                     // turn)
static const uint DIM_FOG_JITTER = 26u << 12;        // rt_fog: the points' jitter
static const uint DIM_FOG_LIGHT = 27u << 12;         // rt_fog: a point's light pick (point)
static const uint DIM_BOUNCE_DIRECTION = 28u << 12;  // rt_bounce: a ray's direction (ray x 2 + 0 / 1)
static const uint DIM_SHARC_PICK = 29u << 12;        // rt_sharc_update: the block's pixel (0 / 1; SHARC_RANDOM_PIXEL)
static const uint DIM_SHARC_THROUGH = 30u << 12;     // a vertex's pass through a leaf or cloth (vertex x 2)
static const uint DIM_SHARC_HIT = 31u << 12;         // a vertex's SharcUpdateHit (vertex x 2)
static const uint DIM_SHARC_DIRECTION = 32u << 12;   // a vertex's next direction (vertex x 2 + 0 / 1)
static const uint DIM_SHARC_LIGHTS = 33u << 12;      // a vertex's LocalLights picks (vertex x 2 + 0 / 1)
static const uint DIM_CACHE_LIGHTS = 34u << 12;      // rt_cache_fill: a cell's SeenDiffuseLight picks (0 / 1)
static const uint DIM_RTXDI_GI_SPATIAL = 35u << 12;  // ReuseTexel's RTXDI GI contest: its RTXDI sampler's seed (Pcg4d lane .y)
static const uint DIM_REGIR_BUILD = 36u << 12;       // rt_regir_presample: a ReGIR cell slot's RTXDI sampler (lanes the slot's)
// Path-Traced Torch Light's RTXDI samplers (PT DI step 4c; Pcg4d lane .y, rt_rtxdi_bridge.hlsli RabSampler): a pixel's
// in each of its passes (rt_di_shade draws none: its final ray goes to the reservoir's point).
static const uint DIM_DI_INITIAL = 37u << 12;   // rt_di_initial: its candidates and the pick
static const uint DIM_DI_TEMPORAL = 38u << 12;  // rt_di_temporal
static const uint DIM_DI_SPATIAL = 39u << 12;   // rt_di_spatial
static const uint DIM_KEPT_SKY_SEARCH = 40u << 12;  // rt_path.hlsli ScreenSky: its search's start (lanes the pixel, frame)
static const uint DIM_SUBSAMPLE = 41u << 12;  // PathTraceTexel's CONTROL_SUBSAMPLE coin (U0r, unified_pt.md A2.3 row 20)
// The unified mode's GI (U3, A2.3: the next free kinds; its -D UNIFIED_PT twins only):
// ReuseNeighbourTexel's paired transform a frame (lanes 0, 0, frame: one for every texel; item 4).
static const uint DIM_PAIR_FRAME = 42u << 12;
// PathTraceTexel's hashed history permutation (lanes the 2 x 2 block taken, frame; item 5).
static const uint DIM_GI_PERMUTE = 43u << 12;
// PathTraceTexel's RTXDI temporal search start (R-1849 arm 1, UNIFIED_RTXDI_TEMPORAL_SEARCH; lanes the texel, frame).
static const uint DIM_GI_TEMPORAL_SEARCH = 44u << 12;
// 45u << 12: RT AO at Half Resolution (NVIDIA)'s rays (rt_ao_half.hlsl DIM_AO_HALF, ray x 2 + 0 / 1), declared there.
// ReSTIR GI's passes in RTXDI's form (rt_gi_bridge.hlsli GiSampler; Pcg4d lane .y).
static const uint DIM_GI_TEMPORAL = 46u << 12;  // rt_gi_temporal
static const uint DIM_GI_SPATIAL = 47u << 12;   // rt_gi_spatial
// The Light Bounce's roulette (rt_path.hlsli RouletteEnds): a path vertex's (path x 32 + RTXPT's vertex number).
static const uint DIM_AO_LEAF = 49u << 12;  // rt_trace (NRD_AO_HIT_DISTANCE): whether a leaf's draw goes through it (ray)
static const uint DIM_PATH_ROULETTE = 48u << 12;
static const uint DIM_SMOKE_TORCH = 56u << 12;  // rt_di_surface.hlsli TorchSmokeLeft's roulette (+ NEE-AT's ray)
static const uint DIM_SMOKE = 57u << 12;  // SmokeTransmittance by chance (in the frame's lane's place + the ray; the last lane the puff's)
// Torch Light in Path-Traced GI's ReGIR picks (rt_path.hlsli TorchLight): its caller's seed with the kind moved up by this,
// so each caller's kind k takes kind k + 64 of its own (every kind above stays below 64).
static const uint TORCH_KIND_SHIFT = 64u << 12;
// Where a path hit's torch ray aims: two numbers, kinds k + 128 and k + 192 (rt_path.hlsli HitTorchLight, SHaRC's builds); a real
// torch's: a sampler on kind k + 128 (PickTorchLight's points).
static const uint LIGHT_POINT_KIND_SHIFT = 128u << 12;
// A path hit's point of the sun's disk, on the lanes of its light picks (rt_path.hlsli HitSunDisk): kind k + 256, + 0 / 1.
static const uint HIT_SUN_KIND_SHIFT = 256u << 12;

// A number in [0, 1) of lanes (x, y, frame, dimension): pcg4d's lane .y (the reference's RefRandom reads lane .x, a
// stream of its own).
float Random(uint4 lanes) {
#if defined(NOISE_SEED_TERM)
  lanes.w ^= noise_seed * 0x9E3779B9u;  // a harness seed (lab builds; 0: the game's numbers)
#endif
  return (float)(Pcg4d(lanes).y >> 8) * (1.f / 16777216.f);
}

// A cosine-weighted direction around `normal`.
float3 CosineDirection(float3 normal, float u, float v) {
  const float3 helper = (abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
  const float3 tangent = normalize(cross(helper, normal));
  const float3 bitangent = cross(normal, tangent);
  const float radius = sqrt(u);
  const float angle = 6.2831853f * v;
  return normalize(tangent * (radius * cos(angle)) + bitangent * (radius * sin(angle)) + normal * sqrt(saturate(1.f - u)));
}

#if defined(NRD_SAMPLER_ARMS)
#include "./rt_nrd_sampler.hlsli"
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_HLSLI_
