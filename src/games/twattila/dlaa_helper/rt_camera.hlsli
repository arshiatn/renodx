/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's camera constants (b3): the paths' (rt_path.hlsli) and the trace's histories
// (rt_trace.cs_6_5.hlsl, rt_lights.cs_6_5.hlsl), with the projection of a world position by a camera's registers and
// where the last trace saw it (after rt_scene.hlsli: the size).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CAMERA_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CAMERA_HLSLI_

#include "../rr_specular.hlsli"  // ReflectAlphaOf, ReflectsAsMirror
#include "../rt_battle_fog.hlsli"

cbuffer Paths : register(b3) {
  float4 view_projection[4];           // this frame's camera registers: clip = (dot(position, [0]), ...)
  float4 previous_view_projection[4];  // last frame's
  uint bounce_width;
  uint bounce_height;
  uint bounce_scale;
  uint path_flags;  // PATH_* (rt_path.hlsli, and below)
  uint path_bounces;
  uint path_samples;
  float bounce_range;      // metres
  float reflection_range;  // metres (specular occlusion's reach)
  float sky_range;         // metres: what blocks Path-Traced Ambient's sky (the AO's reach, as Ray-Traced AO); the reflections'
                           // request with Reflection Reuse from ReSTIR GI: the reservoirs' reach (rt_d3d12.hpp reuse_reach_)
  uint previous_square_root;  // 1: last frame's colour holds the light's square root (rt_path.hlsli PreviousLight)
  uint previous_positions_slice;  // last frame's positions' slice of previous_positions (rt_path.hlsli)
  uint lights_in_bounce;          // Torch and Fire Light in the Light Bounce: LIGHTS_* below (rt_path.hlsli, rt_lights)
  uint reuse_tests;               // ReSTIR GI's test switches, REUSE_TEST_* (rt_reuse_bits.h; Balanced ReSTIR Light's kept light too; 0: none)
  float sharc_scene_scale;        // SHaRC's (rt_sharc.hlsli), a paths request's
// SHaRC's other numbers, run-time constants as in RTXPT and RTX Remix [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:35-62;
// dxvk-remix rtx_spatially_hashed_radiance_cache.h:94-163]: 48 bytes at 184 (rt_d3d12.hpp PathConstants).
  uint sharc_frames;           // frames a voxel's mean holds
  uint sharc_stale_frames;     // a voxel without samples for so many frames goes
  uint sharc_grid;             // the update's grid, one path a block: rt_sharc_host.hpp SharcGridWord
  uint sharc_flags;            // SHARC_* (rt_sharc_bits.h)
  float sharc_too_bright;      // a sample's limit in means of the voxel it is handed to (0: none)
  float sharc_cone_voxels;     // RTXPT's read gate's ray cone in voxels (0: RTX Remix's gate)
  float sharc_radiance_scale;  // the update's fixed point: counts for 1 of light
  float3 sharc_last_camera;    // the last update's camera (a global place)
  float2 sharc_jitter;         // this frame's pixel in every block (0 to 1)
// The firefly filter's two thresholds of NEE-AT (rt_neeat.hlsli), the frame's own and that of SHaRC's training paths:
// rt_neeat_host.hpp NeeatFrame's, in every request; 0: no filter. No register of their own: the root signature has no word left.
  float neeat_firefly_threshold;
  float neeat_firefly_training;
  // Fewer paths than pixels under Ray Reconstruction (rt_sub_sampling.hlsli): NVIDIA's scale, x | y << 8, and the pixels of it that trace
  // << 16; 0: every pixel. Bit 24 (SUB_SAMPLING_EVEN_FIRST_RAY): the first direction by NVIDIA's even numbers (rt_first_ray.hlsli).
  uint sub_sampling;
  uint probe_mode;  // RENODX_TW_PATH_PROBE (tests): rt_path.hlsli ProbeTexel's mode, its rays a texel << 8
  // The Light Bounce's paths at every second pixel under NVIDIA's denoiser: RTXDI's checkerboard field, Black's (1 in odd frames, 2 in
  // even ones of the number NRD gets), 0: every pixel [NV: RTXDI-Library ReSTIRDI.cpp:257-271, Checkerboard.hlsli:16-26].
  // A reflections request's: the field of the bounce's reservoirs it reuses (REFLECT_REUSE).
  uint bounce_field;
  uint smoke_store;  // what the smoke on a path's or a reflection's first way finds (rt_smoke_lit.hlsli, rt_d3d12.hpp SmokeStoreWord); 0: no smoke
  // At 256 (rt_d3d12.hpp PathConstants). Every place this frame's shaders read is `place - eye` [NV: NRD-Sample's
  // camera-relative scene, NRDSample.cpp:3925-3926].
  float4 eye;           // the camera's place this frame, w UnitsPerMetre's (1 in a battle); 0: the places are from the map's origin
  float4 history_step;  // from last frame's kept places (previous_positions, surface_origins) to this frame's: xyz, w 1; 0: none
  float4 trace_step;    // the same for LastTracePosition's
  float4 jitter;        // how far this frame's picture is moved: xy render pixels (x right, y down), zw pixels x view depth
  float4 last_jitter;   // the frame before's
  float4 jitter_words;  // xy: the part of jitter.xy `view_projection` does not hold, zw: of last_jitter.xy `previous_view_projection`
// Only in the builds that ask it: the row's size is in a build's bytes.
#if defined(REFLECT_WHOLE_FORM) || defined(BOUNCE_CAMERA_RANGE) || defined(LATE_SURFACE)
  float free_88;
  float reflection_limit;  // the linear roughness from which on a pixel sends no reflection ray of its own (PastShineLimit); 0: none
  uint shine_kept;         // 1: this frame's Light Bounce keeps its rays' shine (rt_path.hlsli shine_sample)
  float bounce_camera_range;  // Bounced Light Distance, as `positions`' w: a surface past it gets only the sky from the Light Bounce's own paths; 0: none
#endif
#if defined(LATE_SURFACE)
  // Behind PathConstants, in the late request's own buffer (rt_d3d12.hpp Late): rt_positions' rows, then which surfaces.
  float4 late_unproject[4];
  uint late_layer;  // rt_late_surface.hlsli LATE_SOLID
#endif
};

static const uint SMOKE_STORE_BOXES = 32u;  // smoke_store: this frame's smoke_scene holds the smoke's cards as boxes (rt_smoke_rays.hlsli)

// A place from the map's origin, the frame of what outlives this one (kept samples, the caches' and the lights' keys) and of
// heights [NV: NRD-Sample GetGlobalPos]; and one of those from this frame's eye.
float3 GlobalPlace(float3 place) {
  return (eye.w != 0.f) ? eye.xyz + place : place;
}
float3 EyePlace(float3 place) {
  return (eye.w != 0.f) ? place - eye.xyz : place;
}
// The world's units a metre: 1, on a campaign map its scale. A length written in metres is taken x it [NV: dxvk-remix
// raytrace_args.h:426 metersToWorldUnitScale, geometry_resolver.slangh:3306]; a share of the distance, a step of a number format and
// what the game itself gives in its units are not.
static float UnitsPerMetre() {
  return (eye.w != 0.f) ? eye.w : 1.f;
}

// Where a ray from RayStart begins: `metres` along it, one of rt_scene.hlsli's (SHADE_RAY_OFFSET ...); from a finished start (no drawn normal) 0.
float RayBegin(DrawnFace face, float metres) { return any(face.normal != 0.f) ? metres * UnitsPerMetre() : 0.f; }

// Whether a surface hides the kept sample at `hit` from a pixel, by the caller's own `direction` and `reach` from the pixel's kept `start`. From a drawn place
// the ray is aimed again from where it leaves [NV: RTXPT Rtxpt\RTXDI\RtxdiApplicationBridge.hlsli:572-590], begins `metres` along [NV: RTXDI FullSample
// RAB_VisibilityTest.hlsli:19-30, :82-84] and ends as far before the sample as the caller's. `hit_normal`: the sample's stored one (EndOn). A flat
// soldier's own card is passed over at both ends; `face` knows him by now (KnowSoldier). Static: a library emits unused functions too.
static bool SampleHidden(float3 start, DrawnFace face, float3 hit, float3 hit_normal, float3 direction, float reach, float metres) {
  if (any(face.normal != 0.f)) {
    const float left_out = distance(start, hit) - reach;
    start = RayStart(start, face, direction);
    direction = hit - start;
    reach = length(direction);
    direction /= max(reach, 1e-6f);
    reach = max(RayBegin(face, metres), reach - left_out);
  }
  const uint card_before = start_card;
  start_card = face.soldier - 1u;
  EndOn(hit, hit_normal);
  const bool hidden = SURFACE_OCCLUDED_FROM(start, direction, RayBegin(face, metres), reach);
  ends_on_card = false;
  start_card = card_before;
  return hidden;
}

// The part of a real torch's light the game's fog leaves on its way from `lamp`, the picked point of it, to `place` (both from
// the eye): on what the shadow ray lets through, light to surface, over the whole way [NV: dxvk-remix visibility.slangh:586-589].
// What is left is the game's own curve's [OURS OP-032]. 1 for the game's light, and without the fog's numbers.
float TorchFogLeft(bool real, float3 lamp, float3 place) {
  const float4 c = sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  if (!real || c.w != BATTLE_FOG_MARK) return 1.f;
  const float3 way = place - lamp;
  return 1.f - BattleFogOf(sun[uint2(BATTLE_FOG_TEXEL, 0)], sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)], c, length(way), length(way.xz), GlobalPlace(place).y).x;
}

// A kept place (w 0: none) by `eyes_step`, its writer's eye less this frame's.
float4 MovedPlace(float4 place, float4 eyes_step) {
  return (eyes_step.w != 0.f && place.w > 0.f) ? float4(place.xyz + eyes_step.xyz, place.w) : place;
}
// lights_in_bounce's LIGHTS_IN_PATHS (a paths request's, every build): Torch Light in Path-Traced GI, the local lights on
// every surface a path meets, the screen's as well as one nobody saw (rt_path.hlsli SeenDiffuseLight, UnseenLight).
static const uint LIGHTS_IN_PATHS = 128u;
// A paths request's too (PATH_REGIR builds, rt_scene.hlsli): its ReGIR cells built (u76), and torch_irradiance (u75)
// this frame's (rt_lights' twins write it).
static const uint LIGHTS_REGIR = 512u;
// NEE-AT picks the torches at the paths' hits (rt_neeat.hlsli; a request with it runs the PATH_NEEAT builds, no cells built then), from the
// lists this frame's trace made. The torches looked at for a ray, 3 bits, and the rays a surface, 2; how large those lists are, 2
// (rt_neeat_host.hpp NEEAT_LIST_SIZES).
static const uint LIGHTS_NEEAT_CANDIDATES_SHIFT = 16u;
static const uint LIGHTS_NEEAT_RAYS_SHIFT = 19u;
static const uint LIGHTS_NEEAT_LISTS_SHIFT = 2u;
static const uint LIGHTS_TORCH_IRRADIANCE = 1024u;
// A paths or reflections request's (every build; path_flags has no free bit): Sky Light at Path End (dlaa_bridge.h
// RT_PATH_TAIL_SKY; rt_path.hlsli PathRadiance's tail).
static const uint LIGHTS_TAIL_SKY = 2048u;
// A paths request's (every build): Short Ray Light Fix (dlaa_bridge.h RT_PATH_SHORT_RANGE; rt_path.hlsli SHORT_RANGE_ASKED).
static const uint LIGHTS_SHORT_RANGE = 4096u;
// A paths request's (every build): Ray Reconstruction denoises it (dlaa_bridge.h RT_PATH_RECONSTRUCTED; rt_path.hlsli
// the Own Sky Rays' white form, R-1819 C4).
static const uint LIGHTS_RECONSTRUCTED = 8192u;
// A trace's with Torch and Fire Lights "All": the first surfaces' torches are RTXDI's picks from the whole list's cells
// (rt_di_initial.hlsli), no tile's list bounds them.
static const uint LIGHTS_ALL = 32768u;
// A reflections request's: ReSTIR PT's paths brought this frame's shine and hit distances (PT_LOBES), of all but the water.
static const uint LIGHTS_SHINE_IN_PATHS = 1u << 24;
// A reflections request's (every build): the roughness guide holds the traced lobe's linear roughness (dlaa_bridge.h
// RT_REFLECTION_LOBE_GUIDE; GuideRoughness below).
static const uint LIGHTS_LOBE_GUIDE = 16384u;
// A reflections request's (every build): its occlusion's rays go round the normal (dlaa_bridge.h RT_REFLECTION_OCCLUSION_NORMAL).
static const uint LIGHTS_OCCLUSION_NORMAL = 1u << 25;
// A reflections request's (every build): water_lobe holds this frame's rivers (dlaa_bridge.h RT_REFLECTION_WATER_LOBE).
static const uint LIGHTS_WATER_LOBE = 1u << 26;
// A paths request's (every build): the Rays step's one ray (dlaa_bridge.h RT_RESTIR_ONE_RAY; rt_path.hlsli `roulette_runs`).
static const uint LIGHTS_ONE_RAY = 1u << 28;
#if defined(TORCHES_IN_BOUNCE)
// lights_in_bounce in the TORCHES_IN_BOUNCE builds: its mode (bits 0-1: 1
// a local light's sample a bounce texel, its light in the bounce; 2 the bounce only theirs, a measurement; 3 Torch and
// Fire Shadows from the Light Bounce: their shadow ratio into light_ratio, the bounce without them), the light_ratio set
// written (a bounce request's) or read (a trace's), last frame's set valid, the camera moved (RT_PATH_RATIO_FOLLOW: the
// ratio's history RATIO_FRAMES_MOVING then), the addon's light shaders read a word with its top bit set as bits (a
// trace's: RT_SCENE_LIGHT_BITS, rt_lights).
static const uint LIGHTS_MODE = 3u;
static const uint LIGHTS_RATIO_MODE = 3u;
static const uint LIGHTS_RATIO_SET = 16u;
static const uint LIGHTS_RATIO_VALID = 32u;
static const uint LIGHTS_RATIO_FOLLOW = 64u;
static const uint LIGHTS_RATIO_BITS = 256u;
static const float RATIO_FRAMES = 12.f;  // the shadow ratio's history (frames)
static const float RATIO_FRAMES_MOVING = 4.f;  // at Full; half of it at Half and below (a texel spans more of a moving view)
RWTexture2D<float4> light_ratio[2] : register(u56);  // at the bounce texels: shadowed, unshadowed torch light (luminance), frames, depth (0: none)
#endif
static const uint PATH_START_PAST = 2147483648u;  // RT_START_PAST: StartPast
static const uint PATH_AMBIENT_HISTORY = 16384u;  // path_flags in the trace: last trace's ambient and positions are valid
static const uint PATH_AMBIENT_PARITY = 32768u;   // its history read from set 1 (else 0)
static const uint PATH_LIGHT_HISTORY = 131072u;   // the last trace's positions and local lights' bits are valid
static const uint PATH_TINT = 1048576u;           // Coloured Shadows: the trace writes its filter (rt_trace's tint)
static const uint PATH_TINT_GUIDES = 2097152u;    // with the diffuse albedo guide's colours

RWTexture2D<float4> ambient_positions : register(u30);  // the last trace's positions (its histories'), but with PATH_AMBIENT_KEPT
// Last frame's world positions at slice previous_positions_slice (the paths'); the other slice takes this frame's for the
// next. With PATH_AMBIENT_KEPT in a trace's flags the last trace's positions are there, at that slice: its copy was the
// frame's Light Bounce's too (rt_d3d12.hpp: one copy a frame for both histories).
Texture2DArray<float4> previous_positions : register(t11);
static const uint PATH_AMBIENT_KEPT = 65536u;  // path_flags in the trace (the paths' PATH_PERMUTE: another request's word)

// The last trace's position (its distance from the camera in w, ..\rt_positions.cs_5_0.hlsl) at its pixel.
float4 LastTracePosition(uint2 pixel) {
  return MovedPlace(((path_flags & PATH_AMBIENT_KEPT) != 0u) ? previous_positions[uint3(pixel, previous_positions_slice)] : ambient_positions[pixel],
                    trace_step);
}

// The drawn triangle's normal there.
DrawnFace LastTraceFace(int2 pixel) {
  return DrawnFaceOf(previous_geo_normals[int3(pixel, ((path_flags & PATH_AMBIENT_KEPT) != 0u) ? previous_positions_slice : 2u)]);
}

// Last frame's drawn triangle at `pixel`, beside KeptPosition's place.
DrawnFace FaceBefore(int2 pixel) {
  return DrawnFaceOf(previous_geo_normals[int3(pixel, previous_positions_slice)], uint2(pixel), SOLDIER_BEFORE);
}

// Last frame's (the paths').
float4 KeptPosition(uint2 pixel) {
  return MovedPlace(previous_positions[uint3(pixel, previous_positions_slice)], history_step);
}

// LoadNeighbours' (rt_scene.hlsli) of last frame's.
Neighbours KeptNeighbours(int2 pixel) {
  const int2 last = int2(width, height) - 1;
  Neighbours neighbours;
  neighbours.left = KeptPosition(clamp(pixel - int2(1, 0), 0, last));
  neighbours.right = KeptPosition(clamp(pixel + int2(1, 0), 0, last));
  neighbours.above = KeptPosition(clamp(pixel - int2(0, 1), 0, last));
  neighbours.below = KeptPosition(clamp(pixel + int2(0, 1), 0, last));
  neighbours.left_2 = KeptPosition(clamp(pixel - int2(2, 0), 0, last));
  neighbours.right_2 = KeptPosition(clamp(pixel + int2(2, 0), 0, last));
  neighbours.above_2 = KeptPosition(clamp(pixel - int2(0, 2), 0, last));
  neighbours.below_2 = KeptPosition(clamp(pixel + int2(0, 2), 0, last));
  return neighbours;
}

// This frame's surface normal at a pixel: the drawn triangle's own, without one from the neighbours' places (rt_surface_normal.hlsli).
float3 SurfaceNormalOf(int2 pixel, float4 position, Neighbours neighbours) {
  float3 face;
  if (FaceNormal(pixel, face)) return face;
  return SurfaceNormalBy(pixel, int2(width, height), position, neighbours, view_projection, sun[uint2(1, 0)].xyz);
}

float3 SurfaceNormal(int2 pixel, float4 position) {
  float3 face;
  if (FaceNormal(pixel, face)) return face;  // the neighbours are not loaded then
  return SurfaceNormalOf(pixel, position, LoadNeighbours(pixel));
}

// Whether `surface_normal` (SurfaceNormalOf) is a real plane: the draw's own always [NV: RTXDI FullSample RasterizedGBuffer.hlsl:159 bends about the triangle's
// normal at every surface]; one made from the neighbours' places where they lie on it (PlaneTrusted; OP-283 ends here).
bool PlaneKnown(int2 pixel, float4 position, float3 surface_normal, Neighbours neighbours, bool near_sides) {
  float3 face;
  return FaceNormal(pixel, face) || PlaneTrusted(position, surface_normal, neighbours, near_sides);
}

float4 ClipOf(float3 world, float4 registers[4]) {
  const float4 position = float4(world, 1.f);
  return float4(dot(position, registers[0]), dot(position, registers[1]), dot(position, registers[2]), dot(position, registers[3]));
}

// What this frame's picture is moved by past `view_projection`, at view depth `view_z` (of 1 across the picture): the pixel of a
// place is where `view_projection` puts it plus this.
float2 PictureShift(float view_z) {
  return (jitter_words.xy + jitter.zw / view_z) / float2(width, height);
}

// What last frame's picture was moved by past `previous_view_projection`, at view depth `view_z` (of 1 across the picture).
float2 LastPictureShift(float view_z) {
  return (jitter_words.zw + last_jitter.zw / view_z) / float2(width, height);
}

// The pixel of last frame's picture that shows what `pixel` shows: the middle of a pixel, moved by `motion` (xy pixels without
// either picture's jitter, z the change of `view_z`) and by the two pictures' jitters.
bool LastPixel(uint2 pixel, float view_z, float3 motion, out uint2 last) {
  const float2 at = floor(float2(pixel) + 0.5f + motion.xy + (last_jitter.xy + last_jitter.zw / (view_z + motion.z)) - (jitter.xy + jitter.zw / view_z));
  last = 0u;
  if (any(at < 0.f) || any(at >= float2(width, height))) return false;
  last = uint2(at);
  return true;
}

// Where `world` lies on the trace's pixels (continuous) through `registers` without the jitter's shear: rows 0 and 1 less
// their part along row 3 (nrd_d3d12.hpp Run's decomposition), which holds under a rigid, symmetric view.
float2 UnshearedScreen(float3 world, float4 registers[4]) {
  const float4 position = float4(world, 1.f);
  const float3 forward = registers[3].xyz;
  const float4 right = registers[0] - (dot(registers[0].xyz, forward) / dot(forward, forward)) * registers[3];
  const float4 up = registers[1] - (dot(registers[1].xyz, forward) / dot(forward, forward)) * registers[3];
  return (float2(dot(position, right), dot(position, up)) / dot(position, registers[3]) * float2(0.5f, -0.5f) + 0.5f) * float2(width, height);
}

// Where the last trace saw `world` (its pixel), if it saw the same surface there.
bool SeenByLastTrace(float3 world, out uint2 seen_pixel) {
  seen_pixel = 0u;
  const float4 clip = ClipOf(world, previous_view_projection);
  const float2 uv = clip.xy / max(clip.w, 9.998928e-7f) * float2(0.5f, -0.5f) + 0.5f + LastPictureShift(max(clip.w, 9.998928e-7f));
  if (clip.w <= 0.f || any(uv < 0.f) || any(uv >= 1.f)) return false;
  seen_pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = LastTracePosition(seen_pixel);
  return seen.w > 0.f && distance(seen.xyz, world) < 0.030005185f + 0.01f * seen.w;
}

static const uint PATH_SQUARED_LOBE = 536870912u;  // reflections: alpha = roughness^2 (ReflectAlpha)
// A reflections request's: the game's environment and the lobes' mean weight are there (rt_path.hlsli SkyThroughFog,
// LobeMeanWeight), so a traced pixel holds its whole light (share 1) and the others only their specular occlusion. The
// Light Bounce's PATH_PERMUTE: another request's word.
static const uint PATH_REFLECT_ENVIRONMENT = 65536u;
// A reflections request's, with PATH_REFLECT_ENVIRONMENT: the light comes with NVIDIA's material in it (dlaa_bridge.h
// RT_REFLECTION_MATERIAL; the G-buffer's F0 is at t35, not on water: its alpha 1). The Light Bounce's PATH_SKY_APART: another
// request's word, which nothing in a reflections request reads.
static const uint PATH_REFLECT_MATERIAL = 134217728u;

// A reflection's lobe by the G-buffer's roughness, and whether it is a mirror: rr_specular.hlsli, the formulas the
// add-ons' Ray Reconstruction roughness guide takes too.
float ReflectAlpha(float roughness) {
  return ReflectAlphaOf(roughness, (path_flags & PATH_SQUARED_LOBE) != 0u);
}
bool ReflectsMirror(float roughness) {
  return ReflectsAsMirror(roughness, (path_flags & PATH_SQUARED_LOBE) != 0u);
}

// The G-buffer roughness of a roughness guide's `guide` (rr_specular.hlsli ReflectRoughnessOf), what ReflectAlpha,
// ReflectsMirror and ROUGH_LIMIT take.
float GuideRoughness(float guide) {
  return ReflectRoughnessOf(guide, (lights_in_bounce & LIGHTS_LOBE_GUIDE) != 0u, (path_flags & PATH_SQUARED_LOBE) != 0u);
}

// Far Water From Waves: a river's waves in each pixel (../water_lobe.hlsli); null without them.
Texture2D<uint2> water_lobe : register(t88);
uint2 WaterLobeWords(uint2 pixel) {
  return ((lights_in_bounce & LIGHTS_WATER_LOBE) != 0u) ? water_lobe[pixel] : 0u;
}

// The linear roughness of the lobe a pixel's reflection rays were drawn from, by its roughness guide: what the denoisers and the filter take.
// A river's waves are in the guide as they are; ReflectAlpha stops at the 0.32 of the opaque surfaces' lobe.
float TracedLobeRoughness(uint2 pixel, float guide) {
  return (WaterLobeWords(pixel).x != 0u) ? guide : sqrt(ReflectAlpha(GuideRoughness(guide)));
}

// Whether a pixel shows a thin card of `instances` (grass, a tree's leaves): one of theirs crosses the camera's way within
// the surface's offsets of the pixel's place.
static bool ShowsCard(float4 position, uint instances) {
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  const float reach = 2.f * SurfaceOffset(position.w);
  RayDesc ray;
  ray.Origin = position.xyz + to_camera * reach;
  ray.Direction = -to_camera;
  ray.TMin = 0.f;
  ray.TMax = 2.f * reach;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, instances, ray);
  // A card there is enough, no alpha test: the pixel passed the game's own.
  if (query.Proceed()) query.CommitNonOpaqueTriangleHit();
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// How far along the way to the camera StartPast looks (metres): more than a trunk's difference, less than a wall's thickness matters.
static const float START_PAST_REACH = 1.5f;

// A pixel the camera sees has nothing before it on that way, but a placed mesh is one instance's shape at every place: another instance's trunk
// can stand thinner inside it (ATN's debug8: AO 0 on a trunk with a good normal, every ray hit; the same trunks without Placed Objects: none). A
// start inside sees only that shape's inside. With Rays Start Past Hidden Shapes it starts past it, the way the camera came
// [NV: UE5 Raytracing Guideline v5.4, p. 6-7: a longer trace distance where the drawn and the traced shape differ].
float3 StartPast(float3 origin, float4 position) {
  if ((path_flags & PATH_START_PAST) == 0u) return origin;
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = to_camera;
  ray.TMin = 0.f;
  ray.TMax = min(START_PAST_REACH * UnitsPerMetre(), 0.5f * StartDistance(position));
  // Solid shapes alone: no alpha test, and a leaf or blade that swayed before the pixel is nothing to start past.
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE & ~LEAVES, ray);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return origin;
  return origin + to_camera * (query.CommittedRayT() + SurfaceOffset(StartDistance(position)));
}

#include "./rt_start_place.hlsli"

// This frame's QuarterPixel (rt_scene.hlsli).
float QuarterPixel(float3 position) {
  return QuarterPixel(position, view_projection[1], view_projection[3]);
}

// The pixel's place, past a hidden shape around it, which is looked for from the camera's side of the surface (PixelRayStart).
float3 PastHidden(float4 position) {
  if ((path_flags & PATH_START_PAST) == 0u) return position.xyz;
  const float3 before = position.xyz + normalize(sun[uint2(1, 0)].xyz - position.xyz) * (2.f * SurfaceOffset(StartDistance(position)));
  const float3 past = StartPast(before, position);
  return any(past != before) ? past : position.xyz;
}

// What the draw gave this frame's pixel. With a normal its rays leave from the drawn place (RayStart).
DrawnFace DrawnFaceAt(int2 pixel, float4 start_place) {
  DrawnFace face = NO_DRAWN_FACE;
  if (!OnTracedGround(start_place)) face = DrawnFaceOf(geo_normals[pixel], uint2(pixel), 0u);
  return face;
}

// Asks for the soldier of `face` where that is still open (SOLDIER_ASK): right before its rays are shot, never while neighbours are only looked
// at. Last frame's pixel by last frame's camera, whose way through a place its clip rows give; asked of this frame's level, where the rays go.
void KnowSoldier(inout DrawnFace face) {
  if ((face.soldier & SOLDIER_ASK) == 0u) return;
  const uint2 pixel = uint2(face.soldier & 0x7FFFu, (face.soldier >> 15) & 0x7FFFu);
  const bool before = (face.soldier & SOLDIER_BEFORE) != 0u;
  face.soldier = 0u;
  if ((flags & CARDS_MET) == 0u) return;
  const float4 position = before ? KeptPosition(pixel) : positions[pixel];
  float3 way = position.xyz - sun[uint2(1, 0)].xyz;
  if (before) {
    const float4 clip = ClipOf(position.xyz, previous_view_projection);
    way = cross(previous_view_projection[0].xyz - clip.x / clip.w * previous_view_projection[3].xyz,
                previous_view_projection[1].xyz - clip.y / clip.w * previous_view_projection[3].xyz);
    if (dot(way, previous_view_projection[3].xyz) < 0.f) way = -way;  // away from the camera: SoldierCardAt takes the first along it
  }
  face.soldier = SoldierCardAt(position, way) + 1u;
}

// rt_lift.hlsl's TerminatorLift of each pixel: one slice, or this trace's and the last one's (SMOOTH_EDGES_KEPT).
Texture2DArray<float4> terminator_lift : register(t89);

// terminator_lift's slice of this trace, or of the last one: di_origin's turn while both are kept.
uint LiftSlice(bool last) {
  if ((smooth_edges & SMOOTH_EDGES_KEPT) == 0u) return 0u;
  return (((path_flags & PATH_AMBIENT_PARITY) != 0u) != last) ? 0u : 1u;
}

// A pixel's DrawnFace::lift. 0 where its rays do not start at the drawn place: `moved` = kept start - place.
float3 LiftOf(uint2 pixel, bool last, DrawnFace face, float3 moved) {
  if (smooth_edges == 0u || !any(face.normal != 0.f) || any(moved != 0.f)) return 0.f;
  return terminator_lift[uint3(pixel, LiftSlice(last))].xyz;
}

// Whether the surface the last trace showed at `place` (w its distance), its rays' start `start`, is gone from there in this
// trace's picture: a body that moved, what RTX Remix has from its objects (hasStaticObjectMotion, rtxdi_temporal_reuse.comp.slang:93).
// From its last place its own body blocks its rays now, so they start at this trace's [NV: RTX Remix
// RtxdiApplicationBridge.slangh:1026-1050]. [OURS OP-010: the test for it; no object is known here (R-2381).] It is still there where one
// of the four pixels around the place has it on its plane, within half of what the start stands off it: the start's part along the
// normal, not its length, for a start toward a low sun runs along the surface and a step under half that length already covers it.
// No nearer than either place is known (DepthPlaceError, along the camera's way; between two drawn places float32's part alone). A place off this picture says nothing: still, as
// Remix's objects without a motion. Asked of the history's own surface: of a pixel's last place instead, every place just uncovered
// counts as moved (0.8 % of the torches' light lost there under a moving camera). `face`: its own (NO_DRAWN_FACE: `start` is a finished one); with a
// normal its kept start is the place, and the step is the one its rays take (OffsetRay).
bool SurfaceGone(float4 place, float3 start, DrawnFace face) {
  const float4 clip = ClipOf(place.xyz, view_projection);
  if (!(clip.w > 0.f)) return false;
  const float2 seen = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f) * float2(width, height) - 0.5f + jitter_words.xy + jitter.zw / clip.w;
  const int2 last = int2(width, height) - 1;
  if (any(seen < 0.f) || any(seen > (float2)last)) return false;
  const float3 error = normalize(sun[uint2(1, 0)].xyz - place.xyz) * DepthPlaceError(place.w);
  const int2 nearest = int2(seen + 0.5f);
  const int2 beside = select(seen > (float2)nearest, 1, -1);
  for (int corner = 0; corner < 4; ++corner) {
    const int2 at = clamp(nearest + int2(corner & 1, corner >> 1) * beside, 0, last);
    const float4 now = positions[at];
    if (!(now.w > 0.f)) continue;
    const float3 normal = SurfaceNormal(at, now);  // the depth's, no normal map in it
    const float stands_off = any(face.normal != 0.f) ? length(place.xyz) / 65536.f : min(abs(dot(start - place.xyz, normal)), SurfaceOffset(place.w));
    // Between two drawn places the depth's error has no part: it would pass a body that came 10 mm at 200 m, where a start stands 3 mm off, and the ray would start
    // inside that body. What float32 loses of the map's coordinates is left: 2 steps of them (0.2 mm 900 m from the map's middle). [OURS OP-010]
    const bool exact = any(face.normal != 0.f) && any(DrawnFaceAt(at, now).normal != 0.f);
    // Another triangle's plane passes a place inside the body by chance (far men, triangles about a pixel wide): between two drawn places the same
    // triangle alone tells. 0.045 rad: two drawn normals, each up to 1.3 degrees off. [OURS OP-010]
    if (exact && dot(normal, face.normal) < 0.999f) continue;
    const float known = exact ? (length(eye.xyz) + length(sun[uint2(1, 0)].xyz) + place.w) * (2.f / 8388608.f) : abs(dot(error, normal));
    if (abs(dot(now.xyz - place.xyz, normal)) <= max(0.5f * stands_off, known)) return false;
  }
  return true;
}

// Where a ray leaves the surface a pixel shows: from the pixel's own place along `offset_direction` (the sun's direction for the
// sun's ray) [NV: NRD-Sample GetXoffset, RaytracingShared.hlsli:126-132; TraceOpaque.cs.hlsl:665-666], by
// - a quarter of a pixel at its depth;
// - and the depth's own error: NRD-Sample traces its first hit and has none. An amount that grows with the distance and its
//   square is NVIDIA's for places from a rasterised G-buffer [NV: KickstartRT offset_ray, Reflection_Bindings.hlsli:180-189;
//   Shadows_rt.hlsli:315]. [OURS: its numbers, which NVIDIA's guide has each game try (SDK_Integration_Guide.md:760-764; the
//   defaults are 4 m at 200 m): DepthPlaceError lies along the camera's way, twice of it clears a surface up to twice as
//   edge-on to the ray as to the camera.]
// A hidden shape around the place (Rays Start Past Hidden Shapes) is looked for from the camera's side of the surface: from a
// start on its far side the way to the camera meets the surface itself, and a sail with the sun behind it read blocked (38 % of
// sea1's; the game's light is 0 there).
// On the traced ground (StartPlace) the start is on its surface already: no offset.
float3 PixelRayStart(float4 position, float3 offset_direction) {
  const float3 place = PastHidden(position);
  if (OnTracedGround(position)) return place;
  return place + offset_direction * (QuarterPixel(position.xyz) + 2.f * DepthPlaceError(position.w));
}

// Nearer than this (metres) the sun's ray also leaves its surface along the normal: PixelSunStart.
static const float SUN_START_NORMAL_REACH = 60.f;

// Where a pixel's sun ray starts: PixelRayStart along `toward`, nearer than SUN_START_NORMAL_REACH a quarter of a pixel along the
// depth's `normal` too, on the sun's side (a surface turned away leaves on its far side [NV: Falcor MinimalPathTracer.rt.slang:277
// flips the normal so]) [NV: NRD-Sample's other offset: its bounce rays, TraceOpaque.cs.hlsl:522, and its light through
// surfaces, RaytracingShared.hlsli:706].
// Exactly NVIDIA's start for a place from a depth buffer can not be used here (R-2609, eight 4K views, the same pixels; mean
// distance of the sun's visibility from the traced surface's own ray, and solids wrongly dark: today's start 0.106, 84 000
// pixels; this 0.068, 46 000):
// - RTXPT's for the sun, the place + normal x max(0.1 mm, 1e-4 x distance), TMin 0 (IntroSample DirectLightingPass.hlsl:94-98):
//   0.075, 132 000. Its depth is 32-bit float; one step of the game's 24-bit depth is 6 cm at 1 km, its offset 10 cm: night1's
//   lit solids shade themselves in stripes, 8 % at 500 to 1000 m, 15 % at 1 to 2 km (today 1.0 and 0.7 %, this 0.5 and 0.3 %).
//   With twice the depth's error added along the sun 0.073, 55 000.
// - RTXDI's for shadow rays, the place with TMin 1 mm (FullSample RAB_VisibilityTest.hlsli:19-29): 0.097; its BRDF rays' TMin
//   0.001 x max(1, 0.1 x distance) (BrdfRayTracing.hlsl:66-69): 0.068, but 195 000. 73 and 68 % of day1_low's lit solids at 20
//   to 60 m shade themselves: the drawn place lies about 0.1 pixel under the traced triangle there (30 depth steps: not the
//   depth's rounding).
// - KickstartRT's, (normal - view) x (c + l d + q d^2) (KickstartRT_inl.h:283-285): 0.169: its step toward the camera leaves
//   blades and leaves behind it and the sun comes through them.
// - vk_lod_clusters' for a rasterised first hit, no depth at all: the raster names the triangle (a visibility buffer), the start is
//   the camera's ray x that triangle, TMin 1 mm x (1 + distance) (5da505b render_hybridpath_hit.glsl:32-112,
//   render_pathtrace_raygen.glsl:313-314). The game's raster names none.
// Those numbers are from recordings whose places were made with the camera's inverse in float32: the whole picture 0.05 to 0.3 m
// too deep on night1 past 600 m, 0.14 pixel sideways on day1_low. With exact places and the ground as drawn: RTXPT's 0.0433,
// 136 000 wrongly dark, RTXDI's (1 cm) 0.0430, 820 000: what is left is the 24-bit depth itself, which the draw's own depth ends
// (R-2381 step V).
// [OURS: both of NRD-Sample's quarters at once, and the 60 m: at every distance the normal's step passed leaves again
// (stress_1220 0.207, without it 0.141, today 0.229).] Without the normal's step 11 % of day1_low's solids at 20 to 60 m shaded
// themselves, with it 0.7 % (today 0.2 %). The switch shows no line: the class means move by at most 0.009 there.
// Known: past 60 m a solid whose drawn place lies more than 0.05 pixel under its triangle shades itself, 6 % at 130 to 250 m
// (today 2 %), 1.0 % at 250 to 500 m (0.3 %); worst, a flat wall in grazing sun, 41 % (0.7 %).
// Worked out from the eight views' recorded values, not played: from the traced surface itself, left along its face, 0.057, that flat wall 0 %.
float3 PixelSunStart(float4 position, float3 normal, float3 toward) {
  const float3 start = PixelRayStart(position, toward);
  if (OnTracedGround(position) || !(position.w < SUN_START_NORMAL_REACH)) return start;  // the traced ground: no step along the normal
  return start + ((dot(normal, toward) >= 0.f) ? normal : -normal) * QuarterPixel(position.xyz);
}

// The same with its ray's begin, `t_min`: where the draw gave its place and its triangle's normal off that place, elsewhere the start above and 0.
// No question whether the sun stands under the triangle: the ray decides, as in the sample the start comes from [NV: vk_lod_clusters
// render_pathtrace_raygen.glsl:835, :849, render_raytrace_clusters_hit.glsl:203-212: the shading normal alone, then the ray from offsetRay's start]. The
// game multiplies with its own normal, and that question would paint a sail's coarse triangles black where it still sees the sun.
float3 PixelSunStart(int2 pixel, float4 position, float3 normal, float3 toward, out float t_min) {
  DrawnFace face = DrawnFaceAt(pixel, position);
  if (any(face.normal != 0.f)) {
    t_min = RayBegin(face, SHADE_RAY_OFFSET);
    const float3 place = PastHidden(position);
    face.lift = LiftOf(uint2(pixel), false, face, place - position.xyz);
    return LightRayStart(place, face, toward);
  }
  t_min = 0.f;
  return PixelSunStart(position, normal, toward);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CAMERA_HLSLI_
