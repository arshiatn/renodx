/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RTXDI ReSTIR PT's application bridge (RAB) over the helper's path tracer (the unified mode's module, R-1865 step P-0,
// b_u3d_1215 section 13): the RAB_* types and functions NVIDIA's RTXDI-Library 3.2 ReSTIR PT module calls
// (Include\Rtxdi\PT; NVIDIA RTX SDKs License; build.ps1 compiles its headers from the unmodified copy in
// build\downloads\rtxdi: not part of this file; the helper's notices, credits.hpp, carry NVIDIA's sentence). This software
// contains source code provided by NVIDIA Corporation.
// src: spec:rtxdi@fdbd9b3:Doc/RestirPT.md:27-82 (RAB_PathTrace and the path tracer context's calls),
// spec:rtxdi@fdbd9b3:Doc/ShaderAPI-RestirPT.md:85-90 (the bridge contract); the bridge's layout and loop as RTXDI
// FullSample's RtxdiApplicationBridge\PathTracer\RAB_PathTracer.hlsli:499-559 (RAB_PathTrace), written for our scene,
// not copied.
// It feeds no radiance cache (FullSample's paths feed none): until R-2380's own update pass only the screen and the reflections' paths
// (rt_path.hlsli AddUnseenLight) fill it, for the reflections that read it.
// The path is FullSample's: at every surface the sun, the sky and the local lights (NEE), then the next ray, to the last bounce or a
// miss; no light of the screen or of a cache ends it; its rays have no end; FullSample's minimum throughput and Russian
// roulette; the primary surface's real base colour in the throughput and the target; the primary's own sky is a path's only
// where no direct light brings it (PT_SKY_FIRST). Its pieces are the helper's shared functions (rt_path.hlsli: TRACE_SURFACE,
// HitAlbedo, SurfaceTransmittance, EscapedSky, FirstSkyOpen; rt_scene.hlsli: Occluded, a light's shadow ray; rt_sun_point.hlsli,
// rt_light_point.hlsli, rt_env.hlsli); its one light a surface is RTXDI's pick over the torches, the sun and the sky (PtPickLight). The sky
// past the first surface comes two ways, by the pick and by a ray that leaves, each with its share of the two chances
// (RAB_GetMISWeightForNEE, PtLeavingSky); the first surface takes no
// pick, so its first ray's sky is whole, and so is a mirror's, and every one in a frame without the sky's map.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_MISCallbacks.hlsli:21-51, :103-121.
// MUTANT_BRIDGE_PATHRADIANCE_SUN_REACH and _REACH reach the module, _LOCAL_PICK and _TORCH_PICK, on the hybrid's own picks, do not; _SKY
// reaches the first ray's sky alone.
// Still ours, each with its end:
//  - [OURS OP-007] 35 the base colour of a primary without shine is at least 0.04 a channel (rt_pt_common.hlsli PtBaseColour);
//  - [OURS OP-005] a path's surfaces are matte in the builds without the hits' materials (RT_HIT_MATERIALS has the game's own,
//    rt_material_slot.hlsli); a primary shines where the add-on sends its F0 (PT_LOBES);
//  - with Game's Look a shiny primary has two skies: the game's ambient for the matte part, its reflection cube for the shine
//    (PtSkies, OpenUSD's light multipliers per lobe); with NVIDIA's Sky Light both come from that cube;
//  - [OURS OP-003] what a sharp first ray meets has the screen's own colour where the screen shows that face (HitColour), without the hits' materials;
//  - [OURS] 23 a path's surface has the base colour learned from the screen (HitAlbedo), until R-2386's textures;
//    the builds with the hits' materials have them;
//  - [OURS OP-024] 41 a torch of the Game's Look gives its centre's light while its shadow ray goes to a point of its sphere: with every
//    denoiser, as FullSample's; at the first surfaces under Ray Reconstruction alone (rt_rtxdi_bridge.hlsli). Real torches are the way
//    out;
//  - 22b the torch tries come from RTXDI's ReGIR cells, as FullSample's BRDF path pass takes them (LightingPasses.cpp:56-60), not even or
//    from power tiles as its ReSTIR PT presets do; how many is its presets' (rt_pt_host.hpp SetPtQuality). They are taken at every surface
//    wherever the trace has the torches' list, whatever Torch Light in Path-Traced GI says;
//  - [OURS OP-256] only where the draw gave no normal: the primary then has the face rule only where it shines, by the plane through its
//    neighbours' positions where they lie on one (PlaneTrusted); else by its drawn triangle, shining or not (a plant's matt light: none);
//  - [OURS OP-004] 40 the sky's light is scaled by the normal of the surface that takes it (SkyCalibration; with the map's Game's Look
//    EnvReceiver), until NVIDIA's form of the map. A shift that moves that surface works it out anew, a leaving ray's share with it
//    (RAB_GetPTSampleTargetPdfForSurface).
// Path length (the unit rule, [OURS] 25): RTXDI counts the primary surface as vertex 1, a path's surfaces from 2
// (PathTracerState.hlsli:158) and a light sample as a vertex of its own (InitialSamplingPathTracerContext.hlsli:200-203);
// the depth convention and its counts at PT_MAX_BOUNCE_DEPTH below.
// Included instead of rt_path.hlsli (it includes rt_path.hlsli itself): PT DI's bridge (rt_rtxdi_bridge.hlsli, through
// rt_path.hlsli's PATH_REGIR) keeps its bytes and its RAB_Surface / RAB_LightSample / RAB_LoadLightInfo, renamed here for
// this translation unit only (their ReGIR is the torch light's pick below); ReSTIR PT takes the PT types below, its own
// overloads beside PT DI's, so the three functions PT DI keeps as stubs (RAB_LightSampleSolidAnglePdf,
// RAB_SurfaceEvaluateBrdfPdf, RAB_SurfaceImportanceSampleBrdf) have real bodies for ReSTIR PT's types. RAB_LightInfo and
// RegirLights are PT DI's, shared. Compiled with -enable-16bit-types (the module's uint16_t).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_

#if defined(SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_)
#error "rt_rtxdi_pt_bridge.hlsli includes rt_path.hlsli itself (PT DI's RAB types renamed around it)"
#endif
#if !defined(PATH_REGIR) || defined(PATH_DI)
#error "ReSTIR PT's bridge needs RTXDI (PATH_REGIR) and no other RAB_Surface (PATH_DI)"
#endif

// The PT bodies (b_u3d_1215 3.1; the three PT DI keeps as stubs among them) only in the unified mode's builds: PT DI's
// headers keep their bytes.
#if defined(UNIFIED_PT)

#define RAB_Surface RabRegirSurface
#define RAB_LightSample RabRegirLightSample
#define RAB_EmptyLightSample RabRegirEmptyLightSample
#define RAB_LoadLightInfo RabRegirLoadLightInfo
// The sky's map at MIP 0 at every vertex, as RTXDI's paths read theirs [NV: RTXDI FullSample RAB_LightSampling.hlsli:133]: a kept
// sky is read again for each surface that takes it over (RAB_GetPTSampleTargetPdfForSurface, PtShift), where no bounce is counted, and a
// surface's pick and its leaving ray have to weigh one sky (PtSkyToward).
#define SKY_MIP_0
#define FADE_NUMBER_KEPT  // rt_scene.hlsli
// CONTROL_SKY_TILES (the whole build, rt_d3d12.hpp too; tests only until its picture is judged): the new paths take the sky from the tiles of
// rt_sky_tiles.hlsl, as RTXDI FullSample, in place of a walk down the map a pick. A kept point that is drawn again from its path's numbers
// (PT_BODY_POINTS 3) needs the walk: the tile is gone by then.
#if defined(CONTROL_SKY_TILES) && defined(PT_INITIAL_PASS) && PT_BODY_POINTS != 3
#define PT_SKY_TILES
#endif
#include "./rt_path.hlsli"
#undef RAB_Surface
#undef RAB_LightSample
#undef RAB_EmptyLightSample
#undef RAB_LoadLightInfo
#include "./rt_pt_common.hlsli"
#include "./rt_pt_psr.hlsli"
#include "./rt_lobe_normal.hlsli"
#include "../material_shine.hlsli"
#if defined(RT_HIT_MATERIALS)
#include "../rr_specular.hlsli"
#endif
#include "Rtxdi/Utils/BrdfRaySample.hlsli"
#include "Rtxdi/Utils/Color.hlsli"
// A path's one number for the things that fade (rt_scene.hlsli FadeNumber), out of the path's own seed: every move of the path finds it again, a
// replayed one [NV: RTXDI Doc/RestirPT.md:40-52] and one that is joined at its first hit [NV: Lin et al. 2022, "Generalized Resampled Importance
// Sampling", 7.6: a reconnection takes the path's random picks over; 8.1: a number taken over changes no density]. [OURS OP-543: the paper's
// picks are lobes, not things that fade.] Of a stream of its own, so the path's directions stay as they are.
// `path_numbers`: RTXDI_GetRngForShading's place.
float PtFadeNumber(RTXDI_RandomSamplerState path_numbers) { return Random(uint4(path_numbers.seed, path_numbers.index, 0u, DIM_FADE)); }
// -D PT_BODY_POINTS=1 (R-2735): a hit on a thing that can move is kept as a triangle of its body and moves with it, as Falcor's
// ReSTIR PT, the paper's code, keeps every hit (rt_pt_reservoir.hlsli). [OURS] a, storage only: the ground and the meshes the
// processor places, which can not move, and clusters without a number keep their place in the world: the same point. =2: every
// hit, Falcor's letter (tests). =3: Falcor's option for moving scenes: every hit but a cluster's without a number, with the light
// it was lit by, so that the temporal pass can trace that light anew and ask last frame's scene (PT_LAST_SCENE).
// With the hits' materials (PT_POINT_VALUES) such a point keeps what arrives there, and every move reads its material again as the
// surface before it sees it (rt_pt_point_material.hlsli).
#if defined(PT_BODY_POINTS) && defined(RT_HIT_MATERIALS)
#if PT_BODY_POINTS == 3
#define PT_POINT_VALUES
#else
#error "PT_BODY_POINTS 1 and 2 ask a kept point's density as a matte answer: with a hit's material it needs the point's material read again (rt_pt_reservoir.hlsli)"
#endif
#endif
#if defined(PT_BODY_POINTS)
#define BODIES_SAME_SCENE ((g_Const.flags & PT_BODIES_SAME_SCENE) != 0u)
#define BODIES_KNOWN      ((g_Const.flags & PT_BODIES) != 0u)
#include "./rt_body_place.hlsli"
static const uint PT_BODY_MOVES = 1u;  // RAB_Surface::body.w: the point is a triangle of a body
static const uint PT_BODY_BACK = 2u;   // its normal is turned against the corners' order
static const uint PT_BODY_NEW = 4u;    // its body was not in last frame's scene; never stored
#if defined(PT_POINT_VALUES)
// RAB_PathTrace's `matte_before` as the path met the point, by which it may answer without its shine (PtShineless). Kept with the path as
// Falcor keeps its lobes' kinds, none made anew by a move (Falcor@759aad0:Source/Modules/ReSTIRPathTracing/Shift.slang:356-359).
static const uint PT_BODY_AFTER_MATTE = 8u;
// The draw that left the point took its shine: the kind of its lobe, which a move keeps too. Nothing where the path ends at a light seen from
// the point.
static const uint PT_BODY_SHINE_DRAWN = 16u;
#endif
// What the library's calls have no room for: the body of the surface it names last (RAB_GetSurfaceWorldPos, for the new path's
// point: PT\InitialSampling.hlsli:34-49), the direction of the light arriving at the path's point and that surface's odds of it,
// the same for the new path's kept sample, the kind of the point the resampling took last, and whether last frame's pixel is asked.
static uint4 pt_named_body;
static uint pt_main_arriving;
static uint pt_named_arriving;
#if defined(PT_POINT_VALUES)
// With materials PtPointValue's in place of the odds, worked out in the loop: the surface itself kept until RTXDI_MakePTReservoir would
// carry 12 numbers more round it (R-1952). pt_main_chance: the chance of the draw that left the point.
static float3 pt_main_value;
static float pt_main_chance;
static bool pt_main_shine_drawn;
static float3 pt_named_value;
static bool pt_named_shine_drawn;
// The depth at which the path being walked met water as a surface last (0: never), and whether its kept sample's way did so behind the kept point:
// the walk that makes a kept light anew (PtShiftToPoint) goes straight through sheets, so such a point stays a place in the world, its light the one
// it was kept with. Told with the sample, for the library names the point's surface again after the walk.
static uint pt_water_depth = 0u;
static bool pt_named_crossed = false;
#else
static float pt_main_share;
static float pt_named_share;
#endif
static uint pt_chosen_body;
static bool pt_way_back;
#if PT_BODY_POINTS == 3
// The number of the light the new path's kept sample ends at, and what its sampling divided it by.
static uint pt_named_light;
static float pt_named_odds;
static const uint PT_SKY_LIGHT = 0xFFFFu;  // the path went to the sky by its own ray; the picked one is PT_PICKED_SKY
static const uint PT_LIGHT_GONE = 0xFFFEu;  // a kept path's lamp is not in today's list: no light
// A kept path's light is looked up at the path's own point of its disk or sphere, or its half shadow would come out hard and its darker
// half black. The point's 32 bits have no room in a triangle's words, so it is drawn again from the path's stored seed, as Falcor draws the
// light of a kept point again (Falcor@759aad0:Source/Modules/ReSTIRPathTracing/PathReservoir.slang:316 rcNextVertexBounceSeed,
// PathTracer.slang:309, HybridShiftTraceRays.slang:205-213). The points have a stream of their own at each surface, begun from the
// path's numbers, as Falcor's several tries have (Source/RenderPasses/PathTracer/PathTracer.slang:998, LightTileRISHelper.slang:69).
// `path_numbers`: RTXDI_GetRngForShading's place. `surface`: whose light it is, by RTXDI's count (the primary 1): the path's length - 1.
RTXDI_RandomSamplerState PtPointNumbers(RTXDI_RandomSamplerState path_numbers, uint surface) {
  return RTXDI_CreateRandomSamplerFromDirectSeed(Pcg4d(uint4(path_numbers.seed, path_numbers.index, LIGHT_POINT_KIND_SHIFT, surface)).y, 0u);
}
// Which of its surface's points the light sample asked now has (0 to 15), and the new path's kept sample.
static uint pt_point_draw = 0u;
static uint pt_named_draw = 0u;
// A point's number has 4 bits in a kept path: a torch's is its try's (six at most: rt_pt_host.hpp SetPtQuality), 15 is the sky's.
static const uint PT_SUN_DRAW = 14u;
static const uint PT_SKY_DRAW = 15u;
// The chance the map drew that point with, 1 for a light without a map: it stays out of the kept odds, for the light is drawn again from the
// map of the frame that asks (PtLightPoint) [NV: Falcor@759aad0:Source/RenderPasses/PathTracer/PathTracer.slang:366-398].
static float pt_point_chance = 1.f;
static const uint PT_BODY_GEOMETRIES = 256u;  // body.w's bits 8 to 15: the triangle's geometry in its instance
// The chance of the ray that left the point, where the path went on from there (PtSampleLight, the sky).
#if defined(PT_POINT_VALUES)
float PtOddsPast(float factor) { return (pt_main_chance > 0.f) ? factor / pt_main_chance : 0.f; }
#else
float PtOddsPast(float factor) { return (pt_main_share > 0.f) ? factor / pt_main_share : 0.f; }
#endif
#endif
#if defined(PT_LAST_SCENE_BUILD)
static bool pt_way_back_known = false;  // the way back of the kept path is its stored target: the library's calls after it change nothing
#endif
#endif

// The torches' indices are the whole list's, 0 to LISTED_ROOM - 1; the sun's just past them, then the sky's, whose point is its direction in
// EnvSquare's square.
static const uint PT_POINT_LIGHTS = LISTED_ROOM;  // the whole list's torches (rt_scene.hlsli lights_all); rt_light_list.hpp SUN_LIGHT
static const uint PT_SUN_LIGHT = PT_POINT_LIGHTS;
static const uint PT_PICKED_SKY = PT_SUN_LIGHT + 1u;  // rt_light_list.hpp SKY_LIGHT
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/PolymorphicLight.hlsli:21 (DISTANT_LIGHT_DISTANCE 1e7): where a
// sky or sun sample's vertex stands.
#define RAB_DISTANT_LIGHT_DISTANCE 1.0e7f
// The module's maxBounceDepth by the unit rule ([OURS] 25): the lab kernel's; the host's is rt_pt_host.hpp's, the same. The
// depth convention, stated here only: for PATH_BOUNCES b (the player's Bounces - 1; PROBE_REFERENCE_BOUNCES 6 for the
// reference kinds) a path from the primary surface (RTXDI depth 1) meets b + 1 surfaces past it (depths 2 .. b + 2,
// PathRadiance's vertices 0 .. b), each with its NEE (the last one's light vertex at path length b + 3 =
// maxBounceDepth), then one ray more (depth b + 3): its miss brings the sky, its hit nothing (NVIDIA's context takes no
// light vertex past maxBounceDepth). The furnace counts those b + 1 surfaces: K1's N = b + 1 (k1h: b 3, N 4; k1h7: 6, 7).
// RTXPT's count for the same paths (PathTracer.hlsli:36-41: a path stops once its diffuse bounces pass
// DiffuseBounceCount) is DiffuseBounceCount = b + 1. The player's row is one more than b (rt_pt_host.hpp SetPtQuality), so
// its Bounces n is RTXPT's DiffuseBounceCount n (default 2, SampleUI.h:226); Ultra adds one.
// MUTANT_BRIDGE_DEPTH_M1 (K-U9-0's control, tests only): the mapping one short (k1h then reads E a (1 - a^3) / (1 - a)
// = 0.875 at a = 0.5 instead of N = 4's 0.9375).
#if defined(MUTANT_BRIDGE_DEPTH_M1)
#define PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 2u)
#else
#define PT_MAX_BOUNCE_DEPTH (PATH_BOUNCES + 3u)
#endif
// Tests only: the sky read 5 degrees off about x, or with its z mirrored, its calibration right (test\tw_rt_pt, part sky).
#if defined(MUTANT_SKY_TURNED_X)
#define PT_SKY_DIRECTION(direction) float3((direction).x, 0.99619470f * (direction).y - 0.08715574f * (direction).z, 0.08715574f * (direction).y + 0.99619470f * (direction).z)
#elif defined(MUTANT_SKY_MIRROR_Z)
#define PT_SKY_DIRECTION(direction) ((direction) * float3(1.f, 1.f, -1.f))
#else
#define PT_SKY_DIRECTION(direction) (direction)
#endif
// No NvReorderThread in the shift: compute kernels (PT\HybridShift.hlsli:357-360). RAB_PathTrace sorts by the hit instead (PATH_SORT).
#define RTXDI_PATHTRACER_USE_REORDERING 0

// A vertex of a path: the primary surface (a render pixel's, RAB_GetGBufferSurface) or a surface a path met.
struct RAB_Surface {
  float3 position;        // on the surface (metres)
  float3 origin;          // where its rays (its sun and torch rays too) leave on the side the path came from
  float3 behind;          // where they leave on the other side (through a leaf, cloth or sail; toward a sun behind it)
  float3 normal;          // facing that side
  float3 face_normal;     // a path surface's triangle's own, a primary's drawn one (a plant's none) or a shiny primary's plane, facing that side; 0: no face rule
  float3 shine_normal;    // a primary's shine stands about it: `normal` itself but on grass and leaves (cloth too where no draw names it)
  float3 shine_plane;     // a shiny primary's plane, toward the eye: its shine can not leave through it, its rays start by it; 0: not known
  float3 view_direction;  // toward the camera or the vertex before
  float3 albedo;          // the G-buffer's base colour at the primary surface, HitAlbedo's at a path's
  float3 specular_f0;     // the primary surface's (linear); 0: matte, as every path surface
  float roughness;        // the primary surface's (the G-buffer's guide)
  float transmittance;    // leaves, cloth and sails pass this share through (at the primary surface cloth and sails alone: rt_path.hlsli SeenSheet)
  float view_depth;       // the primary surface's view Z (RTXDI's linear depth); 0 at a path's surface
#if defined(RT_HIT_MATERIALS)
  uint slot;  // a path's surface: its material's kind, whether it is plain, and its opacity (PtSlotWord); 0 at the primary. Its albedo, F0,
              // roughness and transmittance are the slot's too (PtSlotOf): nobody else may ask them of it
#endif
  DrawnFace face;         // the primary surface's drawn triangle; with one `origin` and `behind` are its place (RayStart); none at a path's surface
#if defined(PT_BODY_POINTS)
  uint4 body;  // a new path's surface: {body, triangle, barycentrics (rt_body_place.hlsli), PT_BODY_*}; w 0: a place in the world
#endif
};
#if defined(PT_LAST_NUMBERS)
// The temporal pass's pixel: its surface today and whether it moved by itself.
#define SURFACE_GAME_MOTION ((g_Const.flags & PT_GAME_MOTION) != 0u)
#define SURFACE_GAME_DEPTH  ((g_Const.flags & PT_GAME_DEPTH) != 0u)
#include "./rt_surface_moved.hlsli"
static RAB_Surface pt_today;
static bool pt_today_moved;
// With last frame's scene last frame's surface is asked as it was, as Falcor's (TemporalResampling.cs.slang:175).
#if defined(PT_LAST_SCENE_BUILD)
#define PT_KEEPS_LAST_PLACE ((g_Const.flags & PT_LAST_SCENE) == 0u)
#else
#define PT_KEEPS_LAST_PLACE true
#endif
#endif

// A light's point and what it gives the surface it was sampled for. ours: `radiance` holds the light arriving with its
// angle (and its falloff), so the surface's response is its base colour times it
// (RAB_GetReflectedBsdfRadianceForSurface).
struct RAB_LightSample {
  float3 position;
#if defined(RT_HIT_MATERIALS)
  float3 shown;  // where its light comes from: the point, but for a torch of the Game's Look its centre. `radiance` is without its angle then
#endif
  float3 radiance;
  uint light;   // PT_SUN_LIGHT, PT_PICKED_SKY, a point light, or RTXDI_InvalidLightIndex
  float share;  // the pick's part of the light, for the surface it was sampled for: 1 where no ray meets the light (RAB_GetMISWeightForNEE)
};

struct RAB_RayPayload {
  float hit_distance;  // 0: the ray met nothing
};

// What RAB_PathTrace is called for (RTXDI_PTPathTraceInvocationType_*), and the sky the initial paths' first rays found
// (own_sky's: FullSample's user data carries its own state across the initial samples the same way), and what a mirror shows.
struct RAB_PathTracerUserData {
  uint path_type;
  float3 sky_sum;
#if defined(PT_NRD)
  float nrd_distance;  // what NRD is told of the pixel's light (rt_pt_initial.hlsl), world units
#endif
  float first_distance;  // the last path's first segment, metres (SKY_HIT_DISTANCE: it met nothing, grass either; 0: no ray left); not the ways back
  bool first_matte;      // and the matte lobe drew it
  PtPsr psr;             // what the mirrors of the last path that made a record show (rt_pt_psr.hlsli)
  // The haze's own light on the new paths' parts, summed beside the reservoir (rt_pt_initial.hlsl) [NV: dx12_forest_ray_tracing
  // raytrace_beauty_gi.rgen.hlsl:1204, which has no reservoir; OURS OP-442: beside one].
  float3 haze_matte;
#if !defined(PT_MATTE)
  float3 haze_shine;
#endif
};
#if defined(PT_NRD)
static const float PT_NRD_FAR = 65504.f;  // no first ray met anything, grass either (rt_pt_initial.hlsl); R16_FLOAT's largest
#endif

void RAB_PathTracerUserDataSetPathType(inout RAB_PathTracerUserData user_data, uint path_type) {
  user_data.path_type = path_type;
#if defined(PT_PSR_LIGHT)
  // A shift that walks no path records nothing: without this its joint would change what the walk before it left (RAB_ReconnectionDenoiserCallback).
  user_data.psr.enabled = false;
#endif
#if defined(PT_BODY_POINTS)
  pt_way_back = path_type == RTXDI_PTPathTraceInvocationType_TemporalInverse;
#endif
}

RAB_Surface RAB_EmptySurface() { return (RAB_Surface)0; }
bool RAB_IsSurfaceValid(RAB_Surface surface) { return surface.view_depth > 0.f; }
// Where a path leaves `surface` from, for the library's geometry: a primary surface's is its rays' own start, in
// the new path and in every move of one, NVIDIA's form (RTXPT 1.9.0 Rtxpt/RTXDI/RtxdiApplicationBridge.hlsli:298-304
// RAB_GetSurfaceWorldPos = ComputeNewRayOrigin(); Falcor@759aad0:Source/Modules/ReSTIRPathTracing/PathTracer.slang:271, :573 and
// Shift.slang:266 dstPrimarySd.posW = computeRayOrigin()). From the surface point (CONTROL_SURFACE_PLACE, tests only) a path counts with a
// density its ray did not have, off by about the start's height over the hit's own height above the surface's plane, and a neighbour that
// takes the path keeps the sender's error: at most 0.1 % of the light with a quarter of a pixel and the joint's least distance. With every point
// joined, a box that walks away from the ground it sees lost 2.6 % of its light, a third of it at its foot, and the ground behind it
// gained 24 %; from the start 0.5 +- 0.5 % and 1.6 +- 1.8 % (test\tw_rt_pt_reuse body_last_why).
// Through a sheet or a shiny leaf the ray leaves from `behind` and is counted from `origin` all the same: the density of what it meets is off by about
// 4 x the start's step / that thing's height behind the leaf, about 1 % at the joint's least distance, and only for a neighbour that stands at another angle.
#if !defined(CONTROL_SURFACE_PLACE)
#define PT_LEAVING_PLACE(surface) (RAB_IsSurfaceValid(surface) ? (surface).origin : (surface).position)
#else
#define PT_LEAVING_PLACE(surface) ((surface).position)
#endif
#if defined(RT_HIT_MATERIALS)
// What the water leaves of the light that comes to `surface` along `direction` from `reach` metres away. Nothing of it is carried over the path: a part's
// share hangs on its two ends alone, so a shift works it out again and is exact. The path, the joint and every sky ask it by these same ends
// [NV: RTXDI fdbd9b3 FullSample RAB_PathTracer.hlsli:175-223, straight through, no vertex; there the share is collected and never used].
// From water itself by its own numbers (BehindWater).
// Where the water is a surface no joint and no pick goes through a sheet [REF: Lin et al. 2022; Falcor 759aad0 ReSTIRPathTracing\Shift.slang:384-407, the
// joint's ray stops at glass; NV: RTXPT 303b408 MaterialsBaker.h:173, so do its light rays].
static const uint PT_SLOT_WATER = 16u;        // a path's surface is water: no slot of its own (PtSkyBehindWater, WaterDraw)
static const uint PT_SLOT_WATER_NEXT = 32u;   // a second sheet behind the first: the path goes on as it came
static const uint PT_SLOT_WATER_MATTE = 64u;  // the skies that the surface before the water may still get (PtSkyBehindWater)
static const uint PT_SLOT_WATER_SHINE = 128u;
#define PT_FROM_WATER(surface) (((surface).slot & PT_SLOT_WATER) != 0u)  // 0 at the primary
#if defined(MUTANT_WATER_JOINED)
#define PT_WATER_CLOSED false  // tests only: joints and picks go through a bending sheet
#else
#define PT_WATER_CLOSED ((g_Const.flags & PT_WATER_BENT) != 0u)
#endif
float3 PtWaterCrossed(RAB_Surface surface, float3 direction, float reach, out bool crossed) {
  crossed = false;
#if !defined(MUTANT_WATER_OWN_WAY)  // tests only: a query from the sheet itself
  if (PT_FROM_WATER(surface)) {
    const Water water = {surface.shine_plane, surface.transmittance};
    return BehindWater(water, direction, reach);
  }
#endif
  const bool before = way_crossed_water;  // the path's own, which goes on
  way_crossed_water = false;
  const float3 left = PathWaterLeft(RAB_IsSurfaceValid(surface), PT_LEAVING_PLACE(surface), direction, reach);
  crossed = way_crossed_water;
  way_crossed_water = before;
  return (crossed && PT_WATER_CLOSED) ? 0.f : left;
}
float3 PtWaterLeft(RAB_Surface surface, float3 direction, float reach) {
  bool crossed;
  return PtWaterCrossed(surface, direction, reach, crossed);
}
#endif
// A primary's normal, with -D PT_BODY_POINTS=3 as the next frame reads it back (pt_previous_normals): NVIDIA's sample takes either
// frame's from the packed G-buffer.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Surface.hlsli:130-131.
#if PT_BODY_POINTS == 3
#define PT_KEPT_NORMAL(normal) OctahedralDecode(OctahedralEncode(normal))
#else
#define PT_KEPT_NORMAL(normal) (normal)
#endif
// The library's places, its eyes (PtConstants) and the kept vertices are from the map's origin, a surface's from this frame's eye.
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) {
#if defined(PT_BODY_POINTS)
  pt_named_body = surface.body;
#endif
  return GlobalPlace(PT_LEAVING_PLACE(surface));
}
void RAB_SetSurfaceWorldPos(inout RAB_Surface surface, float3 position) {
#if defined(PT_BODY_POINTS) && !defined(MUTANT_BODY_OF_THE_SKY)
  surface.body = 0u;  // the library makes the sky's point of the last surface
#endif
  // precise, back to the library's own sum for the sky's point: its two roundings are PtSkyVertexDirection's.
  precise const float3 place = EyePlace(position);
  surface.position = place;
  surface.face = NO_DRAWN_FACE;  // a sky's or a joint's place is no pixel's
  surface.origin = place;
}
// [OURS OP-256, until last frame's drawn triangles are kept (N2b)]: a leaf's is the normal the game drew, in the first surface's footprint too
// (PathReconnectibility.hlsli:37), where NVIDIA's is the bent one, never edge-on to the eye (RasterizedGBuffer.hlsl:159). Edge-on the bar has
// no end: the path joins later or not at all. No light is lost: a new path and its moves read the same normal, last frame's is stored. The
// shine's own normal is not the same in both frames yet.
#if defined(RT_HIT_MATERIALS)
// The library asks a path's vertex for its normal only where the shape counts: both halves of the shift's Jacobian and the footprints. So it gets the
// triangle's, not the material's [NV: Falcor 759aad0 ReSTIRPathTracing\ReSTIRPT.slang:259, Shift.slang:307: faceN in both halves; PathTracer.slang:509]; RTXDI
// FullSample gives it the mapped one, and the move is off by what the two lean apart. The lobes read `normal` themselves. A primary's stays its shading
// normal: by it the library compares pixels.
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return RAB_IsSurfaceValid(surface) ? surface.normal : surface.face_normal; }
void RAB_SetSurfaceNormal(inout RAB_Surface surface, float3 normal) {
  if (RAB_IsSurfaceValid(surface)) {
    surface.normal = normal;
  } else {
    surface.face_normal = normal;
  }
}
#else
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return surface.normal; }
void RAB_SetSurfaceNormal(inout RAB_Surface surface, float3 normal) { surface.normal = normal; }
#endif
float3 RAB_GetSurfaceViewDir(RAB_Surface surface) { return surface.view_direction; }
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) { return surface.view_depth; }
// Roughness 1 for every surface. Its one reader is the fixed reconnection mode, which is not ours.
float RAB_GetSurfaceRoughness(RAB_Surface surface) { return 1.f; }
RAB_Material RAB_GetMaterial(RAB_Surface surface) {
  RAB_Material material;
  material.diffuse_albedo = surface.albedo;
  material.specular_f0 = surface.specular_f0;
  material.roughness = surface.roughness;
  return material;
}
float RAB_RayPayloadGetCommittedHitT(RAB_RayPayload payload) { return payload.hit_distance; }

// A primary surface that shines.
bool PtShines(RAB_Surface surface) {
#if defined(PT_MATTE)
  return false;
#elif defined(RT_HIT_MATERIALS)
  return RAB_IsSurfaceValid(surface) && any(surface.specular_f0 > 0.f);  // a path's surface shines by its slot
#else
  return any(surface.specular_f0 > 0.f);
#endif
}

// Whether grass, leaves or cloth is on the pixel, by the add-on's mark (material_id.hlsli: NRD's id 2).
bool PtStrand(uint2 pixel) { return NrdMaterialId(guide_normals[pixel].a) == 2.f; }

// The base colour of the surface's matte lobe: a primary's PtBaseColour, which the final pass divides out again; a shiny one's as it
// is, for the shine is light of its own and needs no floor.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Material.hlsli:79 and
// RAB_LightSampling.hlsli:96.
float3 PtLobeColour(RAB_Surface surface) {
  return (RAB_IsSurfaceValid(surface) && !PtShines(surface)) ? PtBaseColour(surface.albedo) : surface.albedo;
}

// Whether `direction` leaves the surface on the same side by its shading normal and by its face's: between the two planes no
// light comes or goes (a ray there would meet its own surface).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Surface.hlsli:310-317
// RAB_SurfaceEvaluateBsdfTimesNoL (the odds of the direction, :382-399, stay as they are).
bool PtClearOfFace(RAB_Surface surface, float3 direction) {
#if defined(MUTANT_NO_FACE_RULE)
  return true;
#endif
  return !any(surface.face_normal != 0.f) || dot(direction, surface.normal) * dot(direction, surface.face_normal) > 0.f;
}
// The same for a shiny primary's shine, whose normal and plane may be others (RAB_GetGBufferSurface).
bool PtShineClearOfFace(RAB_Surface surface, float3 direction) {
#if defined(MUTANT_NO_FACE_RULE)
  return true;
#endif
  return !any(surface.shine_plane != 0.f) || dot(direction, surface.shine_normal) * dot(direction, surface.shine_plane) > 0.f;
}

// The normal by which a ray's direction says on which side of the surface it starts: a shiny primary's plane where it is known.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:161-168, :487
// (the geometry's normal).
float3 PtSideNormal(RAB_Surface surface) {
#if !defined(PT_MATTE) && !defined(MUTANT_START_BY_NORMAL)  // the second: tests only
  if (any(surface.shine_plane != 0.f)) return surface.shine_plane;
#endif
  return surface.normal;
}

// The game's matte sky along `direction` for the side of a surface that it lies on: the map at MIP 0, or the learned shade without it.
float3 PtDome(float3 normal, float3 direction) {
  const float3 shade = (env_fit[0].form != 0u) ? 0.f : KeptShade();  // up to eight reads that the map's sky does not ask for (SkyLight)
  return SkyLight(PT_SKY_DIRECTION(direction), shade, 0.f) * SkyCalibration((dot(direction, normal) < 0.f) ? -normal : normal);
}

#if defined(RT_HIT_MATERIALS)
// A path's surface answers by its material's slot (rt_material_slot.hlsli), which is made of the surface where a function needs it: a value
// more kept over the paths' loop once took 18 % of its pass (R-1952).
static const uint PT_SLOT_KIND = 3u;
static const uint PT_SLOT_PLAIN = 4u;
static const uint PT_SLOT_SHINELESS = 8u;  // SlotWithoutShine (PT_NO_CAUSTICS)
// The normal that says on which side of a surface its rays leave: a path's by its slot (SlotSide), a first surface's by its plane (PtSideNormal).
#define PT_SIDE_NORMAL(surface) (RAB_IsSurfaceValid(surface) ? PtSideNormal(surface) : SlotSide((surface).slot & PT_SLOT_KIND, (surface).normal, (surface).face_normal))
uint PtSlotWord(MaterialSlot slot, float opacity) { return slot.kind | (slot.plain ? PT_SLOT_PLAIN : 0u) | ((uint)(saturate(opacity) * 65535.f + 0.5f) << 16); }
MaterialSlot PtSlotOf(RAB_Surface surface) {
  const MaterialNormals normals = {surface.face_normal, surface.normal};
  const bool water = PT_FROM_WATER(surface);  // whose albedo and transmittance are other words (PtSkyBehindWater)
  MaterialSlot slot = MakeSlot(surface.slot & PT_SLOT_KIND, (surface.slot & PT_SLOT_PLAIN) != 0u, water ? 0.f : surface.albedo, surface.specular_f0, surface.roughness,
                               (float)(surface.slot >> 16) / 65535.f, water ? 0.f : surface.transmittance, hit_frame[0].leaf_light, normals, surface.view_direction);
  if ((surface.slot & PT_SLOT_SHINELESS) != 0u) SlotWithoutShine(slot);
  return slot;
}
// The sky along `direction` from `start` as such a surface sends it on (SlotValue's units): its two lobes have the two skies of a shiny primary (PtSkies)
// until R-2383's environment map, or a mirror seen in a mirror would show another sky than the mirror. FullSample has one for both
// (RAB_PathTracer.hlsli:542-547): with that row on, hits have it too, by the same lines.
float3 PtSlotSky(MaterialSlot slot, float3 view, float3 start, float3 direction) {
  return SlotSky(slot, view, start, direction, PtDome(slot.normal, direction));
}
#if defined(PT_POINT_VALUES)
// Whether a path that a matte or a rough lobe sent on before (`matte_before`) takes this hit without its shine (PT_NO_CAUSTICS).
bool PtShineless(MaterialSlot slot, bool matte_before) {
  return (g_Const.flags & PT_NO_CAUSTICS) != 0u && matte_before && !slot.plain && slot.roughness <= PT_CAUSTIC_ROUGHNESS;
}
// A hit's material at the barycentrics that a kept point has room for, in every walk: the first reading and all later ones are of one place.
#define PT_HIT_BARYCENTRICS(query) BodyPoint(BodyBarycentrics((query).CommittedTriangleBarycentrics()))
#define PT_READ_HIT_MATERIAL(query, surface_point, ray, cone)                                                                                    \
  ReadHitMaterial((query).CommittedInstanceIndex(), (query).CommittedInstanceID() + (query).CommittedGeometryIndex(),                            \
                  (query).CommittedPrimitiveIndex(), PT_HIT_BARYCENTRICS(query), (float3x3)(query).CommittedObjectToWorld3x4(), (surface_point), \
                  (ray), (cone).width, (query).CommittedRayT(), HIT_CARD(query) != NO_CARD)
#define PT_HIT_FLAGS(query) \
  FlagsAt((query).CommittedInstanceID() + (query).CommittedGeometryIndex(), (query).CommittedPrimitiveIndex(), PT_HIT_BARYCENTRICS(query))
#else
#define PT_READ_HIT_MATERIAL READ_HIT_MATERIAL
#define PT_HIT_FLAGS         COMMITTED_FLAGS
#endif
// The sky that a ray brings which met nothing behind water: whole, for no pick goes through a sheet, and the crossing has no density [NV: RTXPT 303b408
// PathTracer.hlsli HandleMiss: `misInfo.LightSamplingEnabled && bsdfScatterPdf != 0`, else the weight stays 1]. By the last surface that was no water,
// `normal` and `share` in the water's own words: its answer to the direction it sent the ray in is in the path's weight, of which its matte lobe has
// `share`, the shine the rest. A sky that another part of the frame brings to a first surface has no bit.
float3 PtSkyBehindWater(RAB_Surface water, float3 direction) {
  float3 sky = 0.f;
  if ((water.slot & PT_SLOT_WATER_MATTE) != 0u) sky += water.albedo * PtDome(water.shine_normal, direction);
  if ((water.slot & PT_SLOT_WATER_SHINE) != 0u) sky += (1.f - water.albedo) * PT_SHINE_SKY(PT_LEAVING_PLACE(water), direction, false);
  return sky;
}
#else
#define PT_SIDE_NORMAL(surface) PtSideNormal(surface)
#endif

// A shiny primary's two lobes, the shine's in the frame of its own normal: `matte` the chance of the cosine lobe's draw, by the luminances
// of the base colour and of the shine at the view's own angle; `mirror` a surface so smooth that its lobe is one direction.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Surface.hlsli:102-108 (the odds), :311-402
// (value, draw, density); the lobe is RTXPT's (material_shine.hlsli), and so is where it becomes a mirror, alpha 0.0016
// (spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/BSDFs/BxDF.hlsli:742). The join of the two is OURS.
struct PtLobes {
  float3x3 basis;
  float3 view;
  float3 mirrored;  // the shine's strength at the view's own angle
  float alpha;
  float matte;
  bool mirror;
#if defined(LOBE_SHARES)
  MaterialSplit split;  // how the two share the light
#endif
};
PtLobes PtLobesOf(RAB_Surface surface) {
  PtLobes lobes;
  lobes.basis = Basis(surface.shine_normal);
  lobes.view = mul(lobes.basis, surface.view_direction);
  lobes.mirrored = MaterialShineFresnel(surface.specular_f0, saturate(lobes.view.z));  // under 0 on a surface that turned since last frame
  lobes.alpha = surface.roughness * surface.roughness;
  lobes.mirror = surface.roughness < 0.04f;
  const float matte = RTXDI_Luminance(surface.albedo);
  const float both = matte + RTXDI_Luminance(lobes.mirrored);
  lobes.matte = (both < 1e-7f) ? 1.f : matte / both;
#if defined(LOBE_SHARES)
  lobes.split = MaterialSplitOf(MaterialBrightness(surface.albedo), surface.specular_f0, surface.roughness, LobeShares(saturate(lobes.view.z), lobes.alpha));
#endif
  return lobes;
}

// What a shiny primary sends toward the eye of the light from `direction`, x the cosine: each lobe's own, and the chance of the draw.
// A mirror's own draw is not here (PtWeigh): no other direction shows it.
struct PtShares {
  float3 matte;
  float3 shine;
  float density;
};
// The matte lobe's cosine each way, over pi: in front the share that does not go through, behind the one that does.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/BSDFs/BxDF.hlsli:845-846.
float PtMatteShare(RAB_Surface surface, float cosine) {
  return ((cosine >= 0.f) ? (1.f - surface.transmittance) * cosine : -surface.transmittance * cosine) * (1.f / 3.14159265f);
}
// The matte part alone in one place: Lambert's, less what the shine takes from the light on its way in and out. The view's half stands in the
// shine's frame [NV: as her coat's share, bsdf.h.slang:407-411, about the coat's own normal], the light's about the matte light's own normal:
// grass, leaves and cloth have two [OURS OP-650: the light's half; her coat has none].
// src: vk_gltf_renderer 2026.12 shaders/bsdf/bsdf_math.h.slang:447-474, bsdf.h.slang:533-547.
float3 PtMatteValue(RAB_Surface surface, PtLobes lobes, float3 direction, float cosine) {
  const float3 lambert = surface.albedo * PtMatteShare(surface, cosine);
#if defined(LOBE_SHARES)
  float3 left = MaterialMatteBehind(lobes.split, saturate(lobes.view.z));
  if (cosine >= 0.f) {
    left = MaterialMatteFront(lobes.split, LobeShares(saturate(cosine), lobes.alpha), surface.albedo, lobes.alpha, surface.normal, surface.view_direction, direction);
  }
  return lambert * left * MaterialMatteWhole(lobes.split);
#else
  return lambert;
#endif
}
PtShares PtSharesOf(RAB_Surface surface, PtLobes lobes, float3 direction) {
  const float3 light = mul(lobes.basis, direction);
  const float cosine = dot(surface.normal, direction);
  PtShares shares;
  shares.density = lobes.matte * PtMatteShare(surface, cosine)
                   + (lobes.mirror ? 0.f : (1.f - lobes.matte) * MaterialShineDensity(lobes.view, light, lobes.alpha));
  shares.matte = PtClearOfFace(surface, direction) ? PtMatteValue(surface, lobes, direction, cosine) : 0.f;
#if defined(LOBE_SHARES)
  shares.shine = (!lobes.mirror && PtShineClearOfFace(surface, direction)) ? MaterialShineSplit(lobes.view, light, lobes.alpha, surface.specular_f0, lobes.split) : 0.f;
#else
  shares.shine = (!lobes.mirror && PtShineClearOfFace(surface, direction)) ? MaterialShine(lobes.view, light, lobes.alpha, surface.specular_f0) : 0.f;
#endif
  return shares;
}

#if !defined(PT_MATTE)
// The strength the game multiplies onto a pixel's reflection with Game's Look, and the lobe's mean weight with it: it comes out of the
// shine again, as in the hybrid's (rt_path.hlsli ReflectPixel). 1 where the shine leaves with its Fresnel.
float3 PtShineStrength(RAB_Surface surface, PtLobes lobes, float3 direction, bool mirrored) {
  if ((g_Const.flags & PT_SHINE_WHOLE) != 0u) return 1.f;
  if (mirrored) return lobes.mirrored;
  const float n_dot_v = saturate(lobes.view.z);
  return MaterialShineOwn(surface.specular_f0, lobes.split.f0_square, lobes.split.lost, dot(surface.view_direction, normalize(surface.view_direction + direction)))
         * LobeMeanWeight(n_dot_v, lobes.alpha);
}
// The two textures' shares of a new path's light by its first direction, PtSplit's rule (rt_pt_final.hlsl).
void PtHazeShares(RAB_Surface surface, float3 direction, bool mirrored, out float3 matte, out float3 shine) {
  matte = 1.f;
  shine = 0.f;
  if (!PtShines(surface)) return;
  const PtLobes lobes = PtLobesOf(surface);
  if (mirrored) {
    matte = 0.f;
    shine = 1.f;
  } else {
    const PtShares shares = PtSharesOf(surface, lobes, direction);
    const float3 both = shares.matte + shares.shine;
    matte = select(both > 0.f, shares.matte / both, 0.f);
    shine = select(both > 0.f, shares.shine / both, 0.f);
  }
  const float3 strength = PtShineStrength(surface, lobes, direction, mirrored);
  shine = select(strength > 0.f, shine / strength, 0.f);
}
#endif
#if defined(PT_INITIAL_PASS) || defined(PT_FINAL_PASS)
// Whether rt_pt_initial.hlsl leaves the first way's own light (the haze's, the smoke's) in the two outputs for rt_pt_final.hlsl.
bool PtWayLight() { return (path_flags & PATH_REFLECT_FOG) != 0u || (smoke_store & SMOKE_STORE_BOXES) != 0u; }
// How much of the fires a primary's shine shows: whole in a smooth surface, none in a rough one, as the reflections' own rays (rt_path.hlsli ReflectPixel)
// [NV: Quake II RTX f2526e9 indirect_lighting.rgen:114-117, :243].
float PtFlames(RAB_Surface surface) { return PtShines(surface) ? 1.f - smoothstep(0.16f, 0.2f, surface.roughness) : 0.f; }
#endif

// The surface's lobe: cosine-weighted around its normal, or (a leaf's, cloth's or sail's transmittance share) around
// the back of it (PathRadiance's pass-through), its base colour / pi in each. A shiny primary's: the chance of both its lobes, the
// shine's never a mirror's, for the library's tests need a finite number (PT\HybridShift.hlsli:187).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md RAB_SurfaceEvaluateBrdfPdf (the solid-angle pdf of `direction`).
float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface surface, float3 direction) {
#if defined(RT_HIT_MATERIALS)
  if (!RAB_IsSurfaceValid(surface)) {
    // What the library asks of a path's surface, a mirror among them [NV: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/
    // RtxdiApplicationBridge/RAB_Surface.hlsli:273-279]: with 0 there a neighbour's path would be joined at a mirror and never refused.
    MaterialSlot slot = PtSlotOf(surface);
#if !defined(MUTANT_SLOT_MIRROR_DENSITY_0)
    slot.roughness = max(slot.roughness, 0.04f);
    slot.mirror = false;
#endif
    return SlotDensity(slot, surface.view_direction, direction);
  }
#endif
  if (PtShines(surface)) {
    PtLobes lobes = PtLobesOf(surface);
    lobes.alpha = max(lobes.alpha, 0.0016f);
    lobes.mirror = false;
    return PtSharesOf(surface, lobes, direction).density;
  }
  return PtMatteShare(surface, dot(surface.normal, direction));
}

// A primary's draw with PT_LOBES. Three numbers at every primary, shiny or not: a path that moves from the one to the other finds its
// later numbers in place. False: under the horizon, the draw brings nothing.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Surface.hlsli:347-385.
bool PtDraw(RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out float3 direction, out RTXDI_BrdfRaySampleProperties properties) {
  properties = RTXDI_DefaultBrdfRaySampleProperties();
  const float pick = RTXDI_GetNextRandom(rng);
  const float u = RTXDI_GetNextRandom(rng);
  const float w = RTXDI_GetNextRandom(rng);
  float matte_odds = 1.f;
  if (PtShines(surface)) {
    const PtLobes lobes = PtLobesOf(surface);
    if (pick >= lobes.matte) {
      properties.SetSpecular();
      if (lobes.mirror) {
        properties.SetDelta();
        direction = reflect(-surface.view_direction, surface.shine_normal);
      } else {
        direction = mul(MaterialShineDirection(lobes.view, lobes.alpha, float2(u, w)), lobes.basis);
      }
      return dot(direction, surface.shine_normal) > 0.f;
    }
    matte_odds = lobes.matte;
  }
  // The first number picks the matte light's side too. src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/BSDFs/BxDF.hlsli:884-897.
  const bool through = pick < matte_odds * surface.transmittance;  // 0 never passes
  direction = CosineDirection(through ? -surface.normal : surface.normal, u, w);
  return true;
}

// A shiny primary's draw weighed: a mirror's has chance 1 and the strength over its lobe's odds (RTXPT's: spec:rtxpt@303b408:Rtxpt/
// Shaders/PathTracer/BSDFs/BxDF.hlsli:321-332, :902-916; FullSample divides by the odds twice, RAB_Surface.hlsli:400).
void PtWeigh(RAB_Surface surface, inout RTXDI_BrdfRaySample ray_sample) {
  const PtLobes lobes = PtLobesOf(surface);
  if (ray_sample.properties.IsDelta()) {
    // precise: else dxc 1.9.2609.5 now and then leaves the mark for exact sums out here, and the same file gives other bytes from one compile
    // to the next.
    precise const bool sent = dot(ray_sample.outDirection, surface.shine_normal) > 0.f && PtShineClearOfFace(surface, ray_sample.outDirection);
    ray_sample.outPdf = 1.f;
    ray_sample.brdfTimesNoL = sent ? lobes.mirrored / (1.f - lobes.matte) : 0.f;
    return;
  }
  const PtShares shares = PtSharesOf(surface, lobes, ray_sample.outDirection);
  ray_sample.outPdf = shares.density;
  ray_sample.brdfTimesNoL = shares.matte + shares.shine;
}

// The sky a shiny primary's first ray brings along `direction`: `matte` the paths' sky (rt_env.hlsli), as every matte surface's (only where
// the paths bring it, PT_FIRST_SKY), `shine` the cube the game's own reflections read, through the game's fog (SkyThroughFog).
// With NVIDIA's Sky Light the matte sky is that cube's too, through the same fog, one sky for both as RTXDI FullSample's
// (RAB_PathTracer.hlsli:542-547); the map has no place, so its fog is one fixed place's and the way's alone (rt_env_bake.hlsl). With
// Game's Look it is the game's ambient. [REF: OpenUSD UsdLux LightAPI inputs:diffuse,
// inputs:specular (schema.usda): a light has its own strength for each lobe; NVIDIA Omniverse RTX, Lighting, "Common Light Properties": the
// same two]: the game's ambient is then a dome with 1 and 0, its cube one with 0 and 1.
// `dome`: PtSkyToward's along `direction`, 0 without PT_FIRST_SKY.
void PtSkies(RAB_Surface surface, float3 direction, float3 dome, out float3 matte, out float3 shine) {
  matte = dome;
  shine = PT_DIRECT_SKY ? 0.f : PT_SHINE_SKY(PT_LEAVING_PLACE(surface), direction, RAB_IsSurfaceValid(surface));
#if defined(RT_HIT_MATERIALS)
  [branch] if (any(shine > 0.f)) shine *= PtWaterLeft(surface, direction, PT_REACH);
#endif
#if defined(MUTANT_SHINE_SKY_MATTE)
  shine = matte;  // tests only
#endif
}

// PathRadiance's draw: the pass-through coin, then the cosine direction. Three numbers at every surface, also where nothing passes: a path
// that is walked again over the other kind of surface finds its later numbers in place. With two at a wall and three at a leaf the direction
// to the joint had its first number in the walk before it too, and what a neighbour lent was no fair share (Lin et al. 2022, 8.1 "Mixing
// PSS and path space shifts": numbers and paths one to one).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Surface.hlsli:343-348 (three at every surface).
bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface surface, inout RTXDI_RandomSamplerState rng, out float3 direction) {
#if defined(MUTANT_LEAF_COIN)
  const bool through = RTXDI_GetNextRandom(rng) >= 1.f - surface.transmittance;  // tests only
#elif defined(MUTANT_LEAF_NUMBERS)
  const bool through = surface.transmittance > 0.f && RTXDI_GetNextRandom(rng) < surface.transmittance;  // tests only: no number at a wall
#else
  const bool through = RTXDI_GetNextRandom(rng) < surface.transmittance;  // 0 never passes
#endif
  const float u = RTXDI_GetNextRandom(rng);
  direction = CosineDirection(through ? -surface.normal : surface.normal, u, RTXDI_GetNextRandom(rng));
  return true;
}

// The sky that a ray which leaves `surface` along `direction` brings, or a pick of it: whoever takes it multiplies by the surface's answer.
// The join of the two is ours: FullSample weighs one sky's pick against its surface's lobes (RAB_MISCallbacks.hlsli:21-51, :103-121), a hit
// here has two skies until R-2383's map, and a share each of the two ways adds up to one light only where both ways see the same pair.
float3 PtSkyToward(RAB_Surface surface, float3 direction) {
#if defined(RT_HIT_MATERIALS)
  // A hit with a shine has two skies, one for each lobe: they come as the one that its whole answer makes of both (PtSlotSky).
  if (!RAB_IsSurfaceValid(surface)) {
    const MaterialSlot slot = PtSlotOf(surface);
    if (slot.matte < 1.f) {
      const float3 value = SlotValue(slot, surface.view_direction, direction);
      return select(value > 0.f, PtSlotSky(slot, surface.view_direction, PT_LEAVING_PLACE(surface), direction) / value, 0.f) * PtWaterLeft(surface, direction, PT_REACH);
    }
  }
  return PtDome(surface.normal, direction) * PtWaterLeft(surface, direction, PT_REACH);
#else
  return PtDome(surface.normal, direction);
#endif
}
// The chance over solid angle that a surface's one try picks the sky at `direction`; 0 where nothing picks it: without the map, or under a
// black one.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RenderPasses/LightingPasses/LightingPasses.cpp:103 (one try), :107 (by the map's importance).
#if defined(CONTROL_SKY_BY_RAYS)
#define PT_SKY_PICKED false  // tests only: no pick, the leaving rays bring the whole sky. The same light in the mean.
#else
#define PT_SKY_PICKED (env_fit[0].form != 0u)
#endif
float PtSkyChance(float3 direction) { return PT_SKY_PICKED ? EnvPdf(direction) : 0.f; }
// The part of PtSkyToward that a ray drawn along `direction` with `density` brings from a path's surface; the surface's pick has the rest.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_MISCallbacks.hlsli:103-121
// GetMISWeightForEnvironmentMap.
float3 PtLeavingPart(float3 sky, float3 direction, float density) {
  return (density > 0.f) ? sky * (density / (PtSkyChance(direction) + density)) : 0.f;
}
float3 PtLeavingSky(RAB_Surface surface, float3 direction, float density) { return PtLeavingPart(PtSkyToward(surface, direction), direction, density); }
#if defined(PT_POINT_VALUES)
// What the kept point `surface` sends back of the light that arrives from `direction`, in SlotValue's units: Falcor's f_k by the point's own
// material and view. `at_point`: the path's light `light` is seen from the point itself. The sky's then has a sky of each lobe and the
// share between its two ways, both of which hang on the view: they stand here, and what arrives is a number without them.
// src: Falcor@759aad0:Source/Modules/ReSTIRPathTracing/Shift.slang:362-379 (the weight of the two ways made anew, then f_k).
float3 PtPointValue(RAB_Surface surface, float3 direction, uint light, bool at_point) {
  const MaterialSlot slot = PtSlotOf(surface);
  const bool picked = light == PT_PICKED_SKY;
  [branch] if (!at_point || !(picked || light == PT_SKY_LIGHT)) return SlotValue(slot, surface.view_direction, direction);
  const float density = SlotDensity(slot, surface.view_direction, direction);
  const float3 sky = PtSlotSky(slot, surface.view_direction, PT_LEAVING_PLACE(surface), direction);
  if (!picked) return PtLeavingPart(sky, direction, density);
  const float chance = PtSkyChance(direction);
  return (chance > 0.f && density > 0.f) ? sky * (chance / (chance + density)) : 0.f;
}
#endif
// The direction of the sky's vertex `vertex` from where the path left `surface`. The new path and every asker of the kept one take it from here,
// so that they read one texel of the map, whose chance jumps from texel to texel.
float3 PtSkyVertexDirection(float3 vertex, RAB_Surface surface) {
  precise const float3 to_vertex = EyePlace(vertex) - PT_LEAVING_PLACE(surface);
  precise const float3 direction = to_vertex / length(to_vertex);
  return direction;
}

RAB_LightSample RAB_EmptyLightSample() {
  RAB_LightSample light_sample = (RAB_LightSample)0;
  light_sample.light = RTXDI_InvalidLightIndex;
  light_sample.share = 1.f;
  return light_sample;
}
#if defined(RT_HIT_MATERIALS)
#define PT_LIGHT_SHOWN(light_sample) (light_sample).shown
#else
#define PT_LIGHT_SHOWN(light_sample) (light_sample).position
#endif
float3 RAB_LightSamplePosition(RAB_LightSample light_sample) { return GlobalPlace(PT_LIGHT_SHOWN(light_sample)); }
float3 RAB_LightSampleRadiance(RAB_LightSample light_sample) { return light_sample.radiance; }
// [NV: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/PolymorphicLight.hlsli:251-256] RAB_LightSampleSolidAnglePdf:
// 1 for the point lights, their radiance the limit radiance / pdf (flux / d^2 there, LightArriving here). A sphere's and the
// sun's disk's radiance here is the light over its point's even chance (FullSample's sun: 1 / solidAngle, :614), so 1 too. The sky's is light
// per solid angle and its try is weighed by the whole chance (PtPickLight), so 1 as well. A shift
// onto the same light keeps Jacobian 1 (HybridShift.hlsli:312) and the target is the light's response (:286).
float RAB_LightSampleSolidAnglePdf(RAB_LightSample light_sample) { return 1.f; }

// The light `index` of this trace's list, whichever frame the shift asks for: the library translates the index to this frame
// before it loads it, so the last frame's list would be another light.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_LightInfo.hlsli:30-33 (one
// buffer, the flag unread); spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/HybridShift.hlsli:239-265, :275.
RAB_LightInfo RAB_LoadLightInfo(uint index, bool previous) {
#if defined(MUTANT_LIGHT_PREVIOUS)
  // tests only: a loader that reads the last frame's list, a list whose lights stand one place on.
  if (previous && index < PT_POINT_LIGHTS) index = (index + 1u) % max(listed_lights, 1u);
#endif
  return (RAB_LightInfo)index;
}

// The sun (PT_SUN_LIGHT), the sky (PT_PICKED_SKY) or torch `light` as seen from `surface`, from its point `uv`: what that point gives it at
// base colour 1, without a shadow ray; 0 without it (no sun light known, out of reach). A light's light here is the whole of it over its
// point's even chance, so that chance counts as 1 (RAB_LightSampleSolidAnglePdf). The sky's is the light per solid angle, as a leaving ray's:
// what it brings x the lobe's density; its share asks the map for the point as it is kept, in the pick and in every shift alike.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:160 RAB_SamplePolymorphicLight; Samples/FullSample/Shaders/
// PolymorphicLight.hlsli:589-614 (the sun: a point of its disk, its share by the surface's angle to that point), :757-792 (the sky).
RAB_LightSample RAB_SamplePolymorphicLight(RAB_LightInfo light, RAB_Surface surface, float2 uv) {
#if defined(MUTANT_POINT_LOST)
  uv = 0.f;  // tests only: a shift that does not land on the path's own point
#endif
  RAB_LightSample light_sample = RAB_EmptyLightSample();
  if (light.index == PT_SUN_LIGHT) {
    const float4 centre = sun[uint2(0, 0)];
    const float3 direction = SunLightPoint(centre.xyz, uv);
#if defined(RT_HIT_MATERIALS)
    light_sample.position = surface.position + direction * RAB_DISTANT_LIGHT_DISTANCE;
#if defined(MUTANT_SLOT_SUN_CENTRE)
    light_sample.shown = surface.position + centre.xyz * RAB_DISTANT_LIGHT_DISTANCE;  // tests only: another point for the angle than for the ray
#else
    light_sample.shown = light_sample.position;
#endif
    light_sample.light = PT_SUN_LIGHT;
    if (centre.w != 0.f && light_kept[1].w > 0.f) light_sample.radiance = light_kept[1].rgb;  // its angle: RAB_GetReflectedBsdfRadianceForSurface
#else
    const float n_dot_l = dot(surface.normal, direction);
    const float share = (n_dot_l > 0.f) ? (n_dot_l * FrontShare(surface.transmittance)) : (-n_dot_l * surface.transmittance);  // SunLit's
    light_sample.position = surface.position + direction * RAB_DISTANT_LIGHT_DISTANCE;
    light_sample.light = PT_SUN_LIGHT;
    if (centre.w != 0.f && share > 0.f && light_kept[1].w > 0.f) light_sample.radiance = light_kept[1].rgb * share;
#endif
    return light_sample;
  }
  if (light.index == PT_PICKED_SKY) {
    const float3 direction = EnvDirection(uv);
#if defined(RT_HIT_MATERIALS)
    // The chance of the surface's own draw, by which its leaving ray's share goes too. RAB_SurfaceEvaluateBrdfPdf tells the library of a
    // lobe that a mirror does not draw from: beside a mirror's direction the pick would leave light to a ray that never comes.
    const float density = SlotDensity(PtSlotOf(surface), surface.view_direction, direction);
#else
    const float density = RAB_SurfaceEvaluateBrdfPdf(surface, direction);
#endif
    const float chance = PtSkyChance(direction);
    light_sample.position = surface.position + direction * RAB_DISTANT_LIGHT_DISTANCE;
    // A replay whose ray met nothing hands over an empty surface: without a normal the game's scale of the sky is no number, and the pixel that
    // asked would lose the path it had (RTXDI_FinalizePTResampling).
#if defined(RT_HIT_MATERIALS)
    light_sample.shown = light_sample.position;
    // Without its angle, as the sun's; over pi, for the answer's unit is pi x f x cosine (rt_material_slot.hlsli) and this is a light per solid angle.
    light_sample.radiance = 0.f;
    [branch] if (density > 0.f) light_sample.radiance = PtSkyToward(surface, direction) * (1.f / 3.14159265f);
#else
    light_sample.radiance = (density > 0.f) ? PtSkyToward(surface, direction) * density : 0.f;
#endif
    light_sample.light = PT_PICKED_SKY;
    light_sample.share = (chance > 0.f) ? chance / (chance + density) : 0.f;
    return light_sample;
  }
  if (light.index >= SCENE_TORCHES) return light_sample;
  float3 direction;
  float light_distance;
  float chance;
  float share;
  const ListedLight torch = SCENE_TORCH(light.index);
  const bool real = (torch.kind & TORCH_REAL) != 0u;
  light_sample.position = LightPoint(surface.origin, torch.place.xyz, light_size, uv, real, chance);
#if defined(RT_HIT_MATERIALS)
  // Without its angle, which is the surface's to give; a torch of the Game's Look gives its centre's light, by the centre's direction.
  light_sample.shown = real ? light_sample.position : torch.place.xyz;
  const float3 side = normalize(light_sample.shown - surface.origin);
  share = 1.f;
#else
  // A torch of the Game's Look gives its centre's light, from the centre's side.
  const float3 side = LitSide(surface.origin, surface.normal, surface.transmittance, real ? light_sample.position : torch.place.xyz, share);
#endif
  if (real) {
    // The fog on its way belongs to the sample: a shift works it out again for its own surface.
    light_sample.radiance = RealListedLightArriving(torch, surface.origin, side, light_sample.position, direction, light_distance)
                            * TorchFogLeft(true, light_sample.position, surface.origin);
  } else {
    light_sample.radiance = ListedLightArriving(light.index, surface.origin, side, direction, light_distance);
  }
  light_sample.radiance *= share;
  light_sample.light = light.index;
  return light_sample;
}

// The surface's response to a light sample: its base colour times the light arriving (RAB_LightSample's radiance).
float3 RAB_GetReflectedBsdfRadianceForSurface(float3 light_position, float3 light_radiance, RAB_Surface surface) {
#if defined(MUTANT_SUN_AS_SKY)
  // tests only: the sun's vertex, which lies as far as the sky's, read as the sky.
  const float3 to_light = EyePlace(light_position) - surface.position;
  if (length(to_light) >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE) light_radiance = SkyLight(normalize(to_light), KeptShade(), 0.f) * SkyCalibration(surface.normal);
#endif
#if defined(RT_HIT_MATERIALS)
  // The radiance is the light's without an angle: here the one factor of a pick, for either side.
  const float3 toward = normalize(EyePlace(light_position) - surface.position);
  if (!RAB_IsSurfaceValid(surface)) return SlotValue(PtSlotOf(surface), surface.view_direction, toward) * light_radiance;
  light_radiance *= max(dot(surface.normal, toward), 0.f);  // nothing goes through a primary
#endif
  return PtClearOfFace(surface, EyePlace(light_position) - surface.position) ? PtLobeColour(surface) * light_radiance : 0.f;
}

#if defined(PT_LAB_IDENTITY)
// The identity kernel asks a vertex's visibility again along the direction the path drew: the same start, mask and reach.
static float3 pt_drawn_direction = 0.f;  // 0: the vertex's own
static float3 pt_asked_direction = 0.f;  // the last vertex ray's
static float3 pt_drawn_rays[16];         // the initial path's own directions, by the length of the vertex each went to
static float pt_drawn_chance = 0.f;      // and the chance its surface's pick had for the sky it left to (PtSkyChance)
#if defined(MUTANT_VERTEX_RAY_BACK)
#define PT_VERTEX_DIRECTION(direction) (pt_asked_direction = any(pt_drawn_direction != 0.f) ? pt_drawn_direction : -(direction))  // tests only: away from the vertex
#else
#define PT_VERTEX_DIRECTION(direction) (pt_asked_direction = any(pt_drawn_direction != 0.f) ? pt_drawn_direction : (direction))
#endif
#else
#define PT_VERTEX_DIRECTION(direction) (direction)
#endif

// Where a ray from a surface to the vertex at `position` (from the eye) starts: its back toward a point behind a leaf, RayStart's step off a
// drawn triangle.
float3 PtVertexStart(RAB_Surface surface, float3 position) {
#if defined(MUTANT_LEAF_START)
  const float3 side = surface.origin;  // tests only: from a leaf's front, also toward a vertex behind it
#elif defined(MUTANT_VERTEX_START_UNDER)
  const float3 side = surface.origin - surface.normal * 0.02f;  // tests only: inside the solid the surface bounds
#else
  const float3 side = (dot(position - PT_LEAVING_PLACE(surface), PT_SIDE_NORMAL(surface)) >= 0.f) ? surface.origin : surface.behind;
#endif
  return RayStart(side, surface.face, position - PT_LEAVING_PLACE(surface));
}

// A light sample's shadow ray toward its point. One ray for every kind of light, as NVIDIA's: the kind says where it starts, where it goes and
// how far, nothing else. Each place that starts a ray is a whole copy of the walk through leaves and cloth in the program, and a shift asks this
// twice a pass.
// The sun's start and length are SunReaches', a torch's LightReaches' and LitFrom's, the sky's a leaving ray's, or the pick and that ray would see
// two skies. The sky is picked at a path's own surfaces alone, never at the first one: no grass near the start blocks it (the form below).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_VisibilityTest.hlsli:18-39 (the ray's setup, then
// its one trace), :63-65; Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility. The walk, where hers culls every see-through triangle:
// spec:rtxpt@303b408:Rtxpt/Shaders/PathTracerBridgeDonut.hlsli:119-142 traceVisibilityRay.
bool RAB_GetConservativeVisibility(RAB_Surface surface, RAB_LightSample light_sample) {
#if defined(MUTANT_BRIDGE_VIS_1)
  return true;
#endif
  KnowSoldier(surface.face);
  const uint card_before = start_card;
  start_card = surface.face.soldier - 1u;
  const float begin = RayBegin(surface.face, REUSE_RAY_OFFSET);
  float3 start;
  float3 direction;
  float range;
  if (light_sample.light == PT_PICKED_SKY) {
    const float3 position = EyePlace(RAB_LightSamplePosition(light_sample));
    start = PtVertexStart(surface, position);
    direction = PT_VERTEX_DIRECTION(normalize(position - PT_LEAVING_PLACE(surface)));
    range = PT_REACH;
  } else if (light_sample.light == PT_SUN_LIGHT) {
    direction = normalize(light_sample.position - surface.position);
#if defined(RT_HIT_MATERIALS) && defined(MUTANT_SLOT_START_FRONT)
    start = surface.origin;  // tests only
#else
    start = (dot(PT_SIDE_NORMAL(surface), direction) > 0.f) ? surface.origin : surface.behind;
#endif
    start = RayStart(start, surface.face, direction);
    range = 1.0e4f;
  } else {
    float light_distance = distance(light_sample.position, surface.origin);
    direction = (light_sample.position - surface.origin) / max(light_distance, 1e-6f);
#if defined(RT_HIT_MATERIALS)
    // As SlotStart; nothing goes through a primary.
#if defined(MUTANT_SLOT_START_FRONT)
    const bool at_back = false;  // tests only
#else
    const bool at_back = !RAB_IsSurfaceValid(surface) && SlotBehind(surface.slot & PT_SLOT_KIND, surface.normal, surface.face_normal, direction);
#endif
    start = at_back ? surface.behind : surface.origin;
#else
    start = LitFrom(surface.origin, surface.behind, surface.normal, surface.transmittance, direction);
#endif
    if (any(surface.face.normal != 0.f)) {  // a drawn place: aimed again from where the ray leaves
      start = RayStart(start, surface.face, direction);
      direction = light_sample.position - start;
      light_distance = length(direction);
      direction /= max(light_distance, 1e-6f);
    }
    range = (begin > 0.f) ? PlaceReach(light_distance, begin) : VisibilityReach(light_distance, REUSE_RAY_OFFSET);
  }
#if defined(CONTROL_SURFACE_LEAVES_CULLED) || defined(START_CENSUS_ON)
  // Tests only: these give the lamps' rays and the paths' another walk each, so each kind keeps its own.
  bool reaches;
  if (light_sample.light == PT_PICKED_SKY) {
    reaches = !SURFACE_OCCLUDED_FROM(start, direction, begin, range);
  } else {
    reaches = !NEE_OCCLUDED_FROM(start, direction, begin, range, PATH_RAYS_UNTIL_ROUND_2);
  }
#else
  bool reaches = !Occluded(start, direction, range, PATH_RAYS_UNTIL_ROUND_2, begin);
#endif
  start_card = card_before;
#if defined(MUTANT_BRIDGE_PATHRADIANCE_SUN_REACH)
  if (MUTANT_LIVE && light_sample.light == PT_SUN_LIGHT) reaches = !reaches;  // as SunReaches
#endif
#if defined(MUTANT_BRIDGE_PATHRADIANCE_REACH)
  if (MUTANT_LIVE && light_sample.light < PT_POINT_LIGHTS) reaches = !reaches;  // as LightReaches
#endif
  return reaches;
}

// How far short of a vertex its visibility ray stops: NVIDIA's 2 mm.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_VisibilityTest.hlsli:18-30.
#if !defined(PT_VERTEX_CLEARANCE)
#define PT_VERTEX_CLEARANCE 0.002f
#endif

// A reconnection segment's visibility: from the surface's ray origin (the back one toward a point behind a leaf) to the
// vertex at `position`; the sky's vertex (RAB_DISTANT_LIGHT_DISTANCE) is open when nothing lies within a ray's reach.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility (the position form,
// PT\SpatialResampling.hlsli:159, PT\TemporalResampling.hlsli:244), with the vertex's stored normal `vertex_normal`, which those calls leave out:
// a flat soldier's own card is passed over at both ends (rt_scene.hlsli EndOn). The passes name it so round the library's resampling, behind
// its HybridShift.hlsli, whose call is the light sample's form above.
bool PtVertexVisible(RAB_Surface surface, float3 position, float3 vertex_normal) {
#if defined(MUTANT_BRIDGE_VIS_1)
  return true;
#endif
#if defined(PT_LAST_SCENE_BUILD)
  if (pt_way_back_known) return true;
#endif
  position = EyePlace(position);
  KnowSoldier(surface.face);
  start_card = surface.face.soldier - 1u;
  const float3 start = PtVertexStart(surface, position);
  const float begin = RayBegin(surface.face, REUSE_RAY_OFFSET);
  const float vertex_distance = distance(position, start);
  if (vertex_distance >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE) {
    // The sky's vertex stands for a direction, taken from where the path left as it was made there and as NVIDIA's ray takes it.
    // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/InitialSamplingPathTracerContext.hlsli:271; spec:rtxdi@fdbd9b3:Samples/
    // FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_VisibilityTest.hlsli:21-26.
    const float3 direction = PT_VERTEX_DIRECTION(normalize(position - PT_LEAVING_PLACE(surface)));
    // Grass near the start blocks the first surface's sky, as when its ray brought it (EscapedSky).
    if (PT_AMBIENT_SKY && RAB_IsSurfaceValid(surface) && !FirstSkyOpen(start, direction, PT_REACH, begin)) return false;
    return !SURFACE_OCCLUDED_FROM(start, direction, begin, PT_REACH);
  }
  const float3 direction = PT_VERTEX_DIRECTION((position - start) / max(vertex_distance, 1e-6f));
#if defined(MUTANT_FAR_END_RELATIVE)
  return !SURFACE_OCCLUDED_FROM(start, direction, begin, vertex_distance * 0.9985f);  // tests only: RTXPT's end, 30 cm short at 200 m
#endif
  EndOn(position, vertex_normal);
  const bool blocked = SURFACE_OCCLUDED_FROM(start, direction, begin, max(begin, vertex_distance - PT_VERTEX_CLEARANCE));
  ends_on_card = false;
  return !blocked;
}

// The light a reconnected vertex at `position` sends (`radiance`) as `surface` takes it: its lobe's base colour / pi x
// the cosine (RAB_SurfaceEvaluateBrdfPdf's share). [OURS] 44: past a shortened reach none, but the sky's: the surface's own
// rays end there, so such a vertex is outside its paths.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_LightSampling.hlsli:96
// RAB_GetPTSampleTargetPdfForSurface (the reflected radiance, BSDF x cosine).
// The sky's light is worked out for `surface`, whoever brings the first surface's, not taken as stored [OURS OP-004, 40: the game gives its sky
// by the receiver's normal, so the two planes of a roof get different light from one direction; NVIDIA's sample keeps the stored
// light, right for a sky by direction alone]. Only a sky's vertex lies that far here: the passes leave the lights' samples
// out (PT\TemporalResampling.hlsli:228-231, PT\SpatialResampling.hlsli:145-148). The rule itself is NVIDIA's newest: a kept
// endpoint, its light worked out for each receiver.
// src: NVlabs falcor2@897e642:docs/design/lighting-and-sampling.md:140 "Retained endpoints"; Falcor@759aad0:Source/Modules/
// ReSTIRPathTracing/HybridShiftTraceRays.slang:302-307 (its option temporalUpdateForDynamicScene, off as shipped).
// Past the first surface that light is a leaving ray's part, for `surface` and its own density: with the part of the surface it was drawn at,
// as FullSample keeps it, that part and the pick's do not add up to one sky where the two surfaces' normals differ.
// [NV: Falcor@759aad0 Source/Modules/ReSTIRPathTracing/Shift.slang:322, :325, :350-352; ReSTIRPT.slang:484-497 (the sky is kept bare)]
static bool pt_sky_refused = false;  // the shift under way may not join its receiver to the sky (RAB_ReconnectionDenoiserCallback)
float3 RAB_GetPTSampleTargetPdfForSurface(float3 position, float3 radiance, RAB_Surface surface) {
#if defined(PT_LAST_SCENE_BUILD)
  if (pt_way_back_known) return 1.f;
#endif
#if defined(PT_BODY_POINTS)
  // Last frame's pixel had no way to a body that was not there: a path that can not be moved over is not in the other frame's
  // set [Lin et al. 2022, GRIS].
  if (pt_way_back && (pt_chosen_body & PT_BODY_NEW) != 0u) return 0.f;
#endif
  const float3 vertex = position;
  position = EyePlace(position);
  const float3 to_vertex = position - PT_LEAVING_PLACE(surface);
  const float vertex_distance = length(to_vertex);
#if !defined(MUTANT_TARGET_PAST_RANGE)
  if (distance(position, surface.origin) > PT_REACH && vertex_distance < 0.5f * RAB_DISTANT_LIGHT_DISTANCE) return 0.f;
#endif
  // What the game's haze leaves on the way to the vertex, this surface's own, never the stored one's [NV: Lin et al. 2021, Volumetric
  // ReSTIR; ReSTIR course 2023, 6.7]. The sky's vertex: in PtSkies. The lights' samples never come here (their way: TorchFogLeft).
  float3 left = 1.f;
  if (vertex_distance < 0.5f * RAB_DISTANT_LIGHT_DISTANCE) left = FogBetween(PT_LEAVING_PLACE(surface), position, RAB_IsSurfaceValid(surface)).left;
#if defined(RT_HIT_MATERIALS)
  // The water on it too; the sky's comes with PtSkyToward and PtSkies.
  [branch] if (vertex_distance < 0.5f * RAB_DISTANT_LIGHT_DISTANCE) left *= PtWaterLeft(surface, to_vertex / max(vertex_distance, 1e-6f), vertex_distance);
  if (!RAB_IsSurfaceValid(surface)) {
    // A path's surface: by its slot; the sky as its own ray would bring it (RAB_PathTrace's miss), or a path's target would not be its light.
    const bool sky = vertex_distance >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE;
    if (sky && pt_sky_refused) return 0.f;
    const MaterialSlot slot = PtSlotOf(surface);
    const float3 direction = sky ? PtSkyVertexDirection(vertex, surface) : (to_vertex / max(vertex_distance, 1e-6f));
    if (sky) {
      radiance = PtLeavingSky(surface, direction, SlotDensity(slot, surface.view_direction, direction));
    }
    precise const float3 slot_target = max(SlotValue(slot, surface.view_direction, direction) * radiance * (1.f / 3.14159265f) * left, 0.f);
    return slot_target;
  }
#endif
#if defined(MUTANT_TARGET_WHITE)
  const float3 colour = RAB_IsSurfaceValid(surface) ? 1.f : surface.albedo;
#else
  const float3 colour = PtLobeColour(surface);
#endif
  const bool to_sky = vertex_distance >= 0.5f * RAB_DISTANT_LIGHT_DISTANCE;
  if (PtShines(surface)) {
    if (pt_sky_refused) return 0.f;
#if !defined(MUTANT_MATTE_TAKES_SKY)
  } else if (!PT_FIRST_SKY && RAB_IsSurfaceValid(surface) && to_sky) {
    // A matte surface's sky comes with its first ray (PT_SKY_FIRST), with the direct light's memory (PT_SKY_DIRECT) or with the game's
    // ambient. A shiny neighbour's kept sky is the neighbour's shine: here it would come on top of that.
    return 0.f;
#endif
  }
  const float3 direction = to_vertex / max(vertex_distance, 1e-6f);
  // The matte sky from one place for every kind of surface: each place is a whole copy of it in the program, and a pass makes two moves.
  // A shiny surface asks it by the direction of its shares: PtSkyVertexDirection's, divided by the bare length, has other last bits on the
  // card, with every sum as written too (test\tw_rt_pt part sky_same).
  float3 sky_direction = direction;
  if (!PtShines(surface)) sky_direction = PtSkyVertexDirection(vertex, surface);
  float3 sky = 0.f;
  if (to_sky && (PT_FIRST_SKY || !PtShines(surface))) sky = PtSkyToward(surface, sky_direction);
  if (PtShines(surface)) {
    const PtShares shares = PtSharesOf(surface, PtLobesOf(surface), direction);
    float3 matte_light = radiance;
    float3 shine_light = radiance;
    if (to_sky) PtSkies(surface, direction, sky, matte_light, shine_light);
    precise const float3 shiny_target = max((shares.matte * matte_light + shares.shine * shine_light) * left, 0.f);
    return shiny_target;
  }
  float lobe = PtClearOfFace(surface, to_vertex) ? RAB_SurfaceEvaluateBrdfPdf(surface, direction) : 0.f;
#if !defined(MUTANT_SENDERS_SKY)
  if (to_sky) radiance = RAB_IsSurfaceValid(surface) ? sky : PtLeavingPart(sky, sky_direction, lobe);
#endif
  // precise: the initial path's and the shift's targets must contract alike (K-U9-0's identity, relative 1e-5).
  precise const float3 target = max(colour * radiance * lobe * left, 0.f);
  return target;
}

// The pick's part of a light that a ray can bring too: the sky's n p_l / (n p_l + p_ray), 1 for the sun and the torches, which no ray meets.
// Worked out with the sample, for the surface at hand: the library hands over a density of 0 but in its footprint mode (HybridShift.hlsli:318-322).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_MISCallbacks.hlsli:21-51.
float RAB_GetMISWeightForNEE(uint light, RAB_LightSample light_sample, float3 light_direction, float light_pdf, float scatter_pdf) {
  return light_sample.share;
}

#if defined(PT_PSR_LIGHT)
// The surface that a mirror shows is joined to its light at once: that way is what NRD hears of it.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_DenoiserCallbacks.hlsli:47-61, :75-88.
void PtPsrJoined(float3 to_light, inout PtPsr psr) {
  if (!psr.enabled || !psr.active || !psr.recorded) return;
  psr.light = PtPsrLight(psr, normalize(to_light));
  if (psr.light_distance == 0.f) psr.light_distance = min(length(to_light), PT_NRD_FAR);
}
#endif
// Only NRD takes the seen surface's light direction.
void RAB_LastBounceDenoiserCallback(float3 light_position, RAB_Surface surface, inout RAB_PathTracerUserData user_data) {
#if defined(PT_PSR_LIGHT)
  PtPsrJoined(light_position - RAB_GetSurfaceWorldPos(surface), user_data.psr);
#endif
}

// This trace's light index as the last trace's or back (light_maps); -1: none. The sun is the sun, the sky the sky: without its map a kept
// pick of it has no light.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139 RAB_TranslateLightIndex.
int RAB_TranslateLightIndex(uint index, bool current_to_previous) {
  if (index == PT_SUN_LIGHT || index == PT_PICKED_SKY) return (int)index;
  return (int)OtherListed(index, current_to_previous);  // NO_LISTED_LIGHT is -1
}

// The primary surface at render pixel `pixel` (the module runs at a texel a pixel), or the last trace's there (`previous`:
// the previous G-buffer, while PT_HISTORY); an empty one off the screen, on the sky or without a last trace. Its rays start
// where the bounce's and the reflections' do (StartPlace seen from its frame's eye; BounceOrigin), without Path Start Past the
// Surface, which no NVIDIA path has.
// Its view depth is the view Z (rt_positions' w is the distance): RTXDI's linear depth, motion .z its change. The view
// matrix's jitter leaves it alone, so the last frame's own matrix gives the last frame's own depth again.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Surface.hlsli:110-160 (each
// frame's surface looks toward its own eye); spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:73, :103.
RAB_Surface RAB_GetGBufferSurface(int2 pixel, bool previous) {
  RAB_Surface surface = RAB_EmptySurface();
  if (any(pixel < 0) || any(pixel >= int2(width, height)) || (previous && (g_Const.flags & PT_HISTORY) == 0u)) return surface;
  const uint2 at = uint2(pixel);
  float4 position;
  float3 eye;
  bool planar;
  bool strand;
  bool sheet;
  Neighbours neighbours;
  surface.specular_f0 = 0.f;
  if (previous) {
    position = KeptPosition(at);
    neighbours = KeptNeighbours(pixel);
    eye = EyePlace(PT_PREVIOUS_EYE);
    surface.normal = OctahedralDecode(pt_previous_normals[at]);
    const uint2 words = uint2(pt_previous_base_colour[at], pt_previous_specular_rough[at]);
    planar = (words.x & PT_PLANAR) != 0u;
#if defined(MUTANT_LAST_STRAND_LOST)
    strand = false;  // tests only
#else
    strand = (words.x & PT_STRAND) != 0u;
#endif
    sheet = (words.x & PT_SHEET) != 0u;
#if defined(MUTANT_PREV_MATERIAL_NOW)
    surface.albedo = guide_albedo[at].rgb;
    surface.roughness = guide_roughness[at];
    if (PT_SHINE_ON) surface.specular_f0 = PtLinearF0(PT_GUIDE_F0(at));
#else
    const RAB_Material material = PtUnpackMaterial(words);
    surface.albedo = material.diffuse_albedo;
    surface.roughness = material.roughness;
#if !defined(MUTANT_LAST_F0_LOST)
    if (PT_SHINE_ON) surface.specular_f0 = material.specular_f0;
#endif
#endif
  } else {
    position = positions[at];
    eye = EyePlace(PT_EYE);
    neighbours = LoadNeighbours(pixel);
    surface.normal = PT_KEPT_NORMAL(PixelNormalOf(at, position, GuideNormal(at), neighbours));
    planar = PlanarOf(position, surface.normal, neighbours);
    strand = PtStrand(at);
    sheet = SeenSheet(at);
#if defined(MUTANT_GUIDE_COLOUR)
    surface.albedo = guide_albedo[at].rgb;
#else
    // In PtPackMaterial's eight bits, as the next frame reads it back: the guide is finer (R11G11B10_FLOAT), and a colour under
    // half a step would have a lobe now and none then.
    surface.albedo = round(saturate(guide_albedo[at].rgb) * 255.f) / 255.f;
#endif
    surface.roughness = guide_roughness[at];
    if (PT_SHINE_ON) surface.specular_f0 = PtLinearF0(PT_GUIDE_F0(at));
  }
  if (position.w <= 0.f) return RAB_EmptySurface();
  const float4 start_place = StartPlaceFrom(position, eye);
  surface.position = start_place.xyz;  // on drawn ground the traced ground's, as NVIDIA's G-buffer holds the traced hit
  surface.view_direction = normalize(eye - position.xyz);
  // A sheet's sky and bounced light, both or neither. Only while the paths or the direct light's memory (rt_rtxdi_bridge.hlsli, both its sides)
  // bring the first surface's sky. The game's own ambient (a battle's first frames, beside another mod's sun shader) gives the front's, whole, and
  // knows no back; the bounced light is what stands in that sky's way, so it is the front's then too: shared alone, a sheet that lies flat between
  // sky and ground gives 1.35 from above and 0.65 from below. Last frame's surface by its own bit (rt_pt_final.hlsl PT_SHEET), not by this frame's sky.
  surface.transmittance = (sheet && (previous || PT_AMBIENT_SKY)) ? THIN_TRANSMITTANCE : 0.f;
  if (!OnTracedGround(start_place)) {
    if (previous) {
      surface.face = FaceBefore(pixel);
    } else {
      surface.face = DrawnFaceOf(geo_normals[pixel], at, 0u);
    }
  }
  const bool drawn = any(surface.face.normal != 0.f);
  // The draw's own word says what is a plant (a far tree's card has it without a normal): branches and cloth, which the guide marks as plants
  // too (PtStrand), are none [NV: dx12_forest raytrace_beauty_gi.rgen.hlsl:512-524: leaf and needle, not bark].
  if (drawn || surface.face.plant) strand = surface.face.plant;
  // Every drawn solid's, matte or not, as TexelSurface's: one sheet seen from behind turned, then bent until the eye's mirror stays over its triangle
  // [NV: RTXDI FullSample RasterizedGBuffer.hlsl:159; RTX Remix opaque_surface_material_interaction.slangh:1053]. Last frame's was kept so: not again.
#if !defined(MUTANT_NO_SHEET_TURN)
  if (drawn && !strand && !previous) surface.normal = PT_KEPT_NORMAL(LobeNormal(surface.normal, surface.face.normal, surface.view_direction));
#endif
  // [OURS OP-256]: where the draw gave no normal a primary has the face rule only where it shines. NVIDIA's own (RAB_Surface.hlsli:316) asks every
  // surface, with the triangle's normal in its G-buffer, as here where it is drawn. The game gives grass an upright normal on standing cards: that
  // light is meant for the normal, not for the card, and the rule took 23 to 30 % of it on a day field (design_recheck_5, M6). A path's surfaces keep
  // the rule. Grass that shines (the ground's F0 under its blades) and leaves stay without it too, but for their matte light alone (cloth as well where
  // no draw says that it is none). Their shine stands
  // about the reflections' own normal, turned, bent and ruled by the plane as every other surface's. NVIDIA has one normal for both lobes
  // (RasterizedGBuffer.hlsl:159), and one of its own for a coat (nvpro bsdf_functions.h:1003 mat.Nc). A leaf holds a normal within 33 degrees
  // of up on both sides (0x75F9138C, 0.65 of it): turned or bent, its matte light would come from another side than the game's.
#if defined(MUTANT_STRAND_FACE)
  strand = false;  // tests only
#endif
  // Where it shines its lobes stand about the reflections' own normal (LobeNormal, rt_path.hlsli ReflectPixel), but its rays start
  // along the plane, or along the normal as it was drawn, never along the bent one. Last frame's normal was kept bent: not again, but
  // for grass, leaves and cloth, whose drawn one is kept: their shine's is made again, by that frame's eye and plane.
  float3 leaving = surface.normal;
  surface.shine_normal = surface.normal;
  if (PtShines(surface)) {
    float3 plane = surface.face.normal;
    if (!drawn) {
      plane = previous ? SurfaceNormalBy(pixel, int2(width, height), position, neighbours, previous_view_projection, eye)
                       : SurfaceNormalOf(pixel, position, neighbours);
      if (!PlaneTrusted(position, plane, neighbours, true)) plane = 0.f;
    }
    if (any(plane != 0.f)) {
      surface.shine_plane = plane;
      leaving = plane;
      planar = PlanarOf(position, plane, neighbours);
    }
    if (strand) {
#if defined(MUTANT_STRAND_SHINE_PULLED)
      surface.shine_plane = 0.f;  // tests only: no plane, RTXPT's pull alone
      leaving = surface.normal;
#endif
      surface.shine_normal = LobeNormal(surface.normal, surface.shine_plane, surface.view_direction);
#if defined(MUTANT_STRAND_ONE_NORMAL)
      surface.normal = surface.shine_normal;  // tests only: the matte light about the shine's normal
#endif
    } else {
      surface.face_normal = surface.shine_plane;
      if (!previous && !drawn) surface.normal = PT_KEPT_NORMAL(LobeNormal(surface.normal, surface.face_normal, surface.view_direction));  // a drawn one is bent above
      surface.shine_normal = surface.normal;
    }
  }
  // BounceOrigin's, each frame by its own camera.
  const bool from_eye = PlacesFromEye();
  const float step_off = !from_eye ? SurfaceOffset(position.w)
                                   : (previous ? QuarterPixel(position.xyz, previous_view_projection[1], previous_view_projection[3])
                                               : QuarterPixel(position.xyz));
  surface.origin = OnTracedGround(start_place) ? start_place.xyz
                                               : position.xyz + ((planar || from_eye) ? leaving : surface.view_direction) * step_off;
  surface.behind = start_place.xyz - leaving * step_off;
  if (drawn) {
    surface.origin = surface.behind = start_place.xyz;  // the place; RayStart takes the step where a ray is made
#if !defined(MUTANT_NO_FIRST_FACE_RULE)
    surface.face_normal = strand ? 0.f : surface.face.normal;  // the rule at every solid, shining or not
#endif
  }
  surface.view_depth = previous ? ClipOf(position.xyz, previous_view_projection).w : ClipOf(position.xyz, view_projection).w;
#if defined(MUTANT_PREV_DEPTH_W)
  if (previous) surface.view_depth = position.w;  // tests only: the distance the positions hold
#endif
#if defined(MUTANT_PREV_START_0)
  if (previous) surface.origin = surface.behind = float3(0.f, -1.f, 0.f);  // tests only: 0, off the test picture's ground
#endif
#if defined(PT_LAST_NUMBERS)
  // A pixel whose surface moved asks from where that surface is now, in today's scene, with last frame's normal: RTX Remix's
  // (dxvk-remix RtxdiApplicationBridge.slangh:1026-1050; its material is today's, here last frame's), until the draw names the triangle and Falcor's own hit is known.
  if (PT_KEEPS_LAST_PLACE && previous && RAB_IsSurfaceValid(pt_today) && (pt_today_moved || SurfaceGone(position, surface.origin, surface.face))) {
    surface.position = pt_today.position;
    surface.origin = pt_today.origin;
    surface.behind = pt_today.behind;
    surface.face = pt_today.face;  // its flat soldier with it: today's man stands there now, not last frame's
    surface.face_normal = pt_today.face_normal;
    surface.view_direction = pt_today.view_direction;
    if (PtShines(surface)) {
      surface.shine_plane = any(pt_today.face.normal != 0.f) ? pt_today.face.normal : pt_today.shine_plane;  // today's surface may not shine
      if (strand) surface.shine_normal = LobeNormal(surface.normal, surface.shine_plane, surface.view_direction);
    }
  }
#endif
  return surface;
}

// Whether what the pixel's mirror shows stands for the pixel in the reuse: which neighbours it takes, and where it looks for its path of
// last frame. Only where the mirror is the surface's one lobe, as RTXPT lets a mirror stand for what it shows (spec:rtxpt@303b408:Rtxpt/
// Shaders/PathTracer/PathTracerDenoisingLayersHandleHit.hlsli:131-133, :181-186; its reuse goes by the motion that surface leaves, :284-316,
// Rtxpt/RTXDI/TemporalResampling.hlsl:63). Beside a matte lobe the pixel's own draw decides whether there is a record, and a choice may
// hang only on what no draw changes [Junkins et al. 2026, Compatibility-Guided Neighbor Selection for ReSTIR, 4.3]. With every record,
// RTXDI FullSample's, polished stone lost a tenth of its shine to its matte part by the neighbours, and under a moving eye a 25th by last
// frame's place: only from the picture's place can a mirror's path be made again as it was, and only its own few draws looked there
// (test\tw_rt_pt shine).
#if defined(RT_HIT_MATERIALS)
// The same asked at every mirror of the way, for the hits shine too: false where the pixel's surface is no lone mirror, or they show the sky.
bool PtPictureOf(uint2 pixel, RAB_Surface surface, out float3 normal, out float3 place) {
  const float4 picture = PT_PSR_ON ? pt_psr_picture[pixel] : 0.f;
  normal = picture.xyz;
  place = surface.position - picture.w * surface.view_direction;
  return picture.w > 0.f;
}
#else
bool PtPictureStands(uint2 pixel, RAB_Surface surface) { return PtPsrStands(pixel) && PtLobesOf(surface).matte <= 1e-5f; }
#endif

// Compatibility-guided neighbour selection's G-buffer read (Matched ReSTIR Neighbours, Q10 (c)): false off the screen
// or on the sky. The surface's own place, not its rays' start.
// src: spec:rtxdi@fdbd9b3:Doc/ShaderAPI-RestirPT.md:89 RAB_GetNeighborSelectionSurface; Samples/FullSample/Shaders/LightingPasses/
// RtxdiApplicationBridge/RAB_NeighborSelection.hlsli:21-31 (the G-buffer's place). A mirror's is what it shows (PtPictureStands), at the
// point of the pixel's view ray with that depth: PT/GenerateInitialSamples.hlsl:83-89.
bool RAB_GetNeighborSelectionSurface(int2 pixel, out float3 world_normal, out float3 world_position, out float view_depth) {
  const RAB_Surface surface = RAB_GetGBufferSurface(pixel, false);
  world_normal = surface.normal;
  world_position = GlobalPlace(surface.position);
  view_depth = surface.view_depth;
  if (!RAB_IsSurfaceValid(surface)) return false;
#if defined(RT_HIT_MATERIALS)
  float3 normal, place;
  if (PtPictureOf(uint2(pixel), surface, normal, place)) {
    world_normal = normal;
    world_position = GlobalPlace(place);
    view_depth = ClipOf(place, view_projection).w;
  }
#else
#if defined(MUTANT_PSR_CHOICE_BY_DRAW)
  if (PtPsrStands(uint2(pixel))) {  // tests only: FullSample's, every record
#elif defined(MUTANT_PSR_CHOICE_NEVER)
  if (false) {  // tests only: the mirror's own surface, always
#else
  if (PtPictureStands(uint2(pixel), surface)) {
#endif
    const float3 eye = EyePlace(PT_EYE);
    world_normal = pt_psr_normal[pixel].xyz;
    view_depth = pt_psr_depth[pixel];
    world_position = GlobalPlace(eye + (surface.position - eye) * (view_depth / surface.view_depth));
  }
#endif
  return true;
}

#include "Rtxdi/PT/ReSTIRPTParameters.h"
#if defined(PT_BODY_POINTS)
#include "./rt_pt_reservoir.hlsli"
#else
#include "Rtxdi/PT/Reservoir.hlsli"
#endif

#include "Rtxdi/Utils/SampledLightData.hlsli"
#include "Rtxdi/PT/PathTracerContext.hlsli"
#include "Rtxdi/PT/PathTracerRandomContext.hlsli"
#include "Rtxdi/PT/PathReconnectibility.hlsli"

// No denoiser guides from the shift. The library calls it between a shift's joint and that joint's light, so it is also where
// a joint to the sky asks its receiver: a surface may be joined to the sky only where its own draw would have been, or the neighbour's
// path comes on top of the pixel's own unjoined one. The library asks that for a joint in mid-path only (HybridShift.hlsli:205-212).
// src: Lin et al. 2026, ReSTIR PT Enhanced, 4.2 ("The roughness threshold also handles reconnection to environment lights"), supplemental 4;
// Falcor@759aad0:Source/Modules/ReSTIRPathTracing/Shift.slang:341-342, :373. The path's own threshold, drawn as the library draws it.
void RAB_ReconnectionDenoiserCallback(RTXDI_PTReservoir neighbor_sample, RAB_Surface surface, inout RAB_PathTracerUserData user_data) {
  pt_sky_refused = false;
#if defined(PT_PSR_LIGHT)
  PtPsrJoined(neighbor_sample.translatedWorldPosition - RAB_GetSurfaceWorldPos(surface), user_data.psr);
#endif
#if !defined(MUTANT_SHINE_SKY_APART)
  const float3 to_vertex = EyePlace(neighbor_sample.translatedWorldPosition) - PT_LEAVING_PLACE(surface);
  const float vertex_distance = length(to_vertex);
#if defined(RT_HIT_MATERIALS)
  // A path's surface can shine too, so its own draw can be too sharp for that joint; a matte one's never is.
  const bool by_slot = !RAB_IsSurfaceValid(surface);
#if defined(MUTANT_SLOT_SKY_JOINED)
  if (by_slot) return;  // tests only
#endif
  if (vertex_distance < 0.5f * RAB_DISTANT_LIGHT_DISTANCE || (by_slot ? (PtSlotOf(surface).matte >= 1.f) : !PtShines(surface))) return;
#else
  if (!PtShines(surface) || vertex_distance < 0.5f * RAB_DISTANT_LIGHT_DISTANCE) return;
#endif
  RTXDI_PathTracerRandomContext random = (RTXDI_PathTracerRandomContext)0;
  random.replayRandomSamplerState = RTXDI_CreateRandomSamplerFromDirectSeed(neighbor_sample.randomSeed, neighbor_sample.randomIndex);
  float least_footprint = 0.f;
  float most_density = 0.f;
  RTXDI_CalculateFootprintParameters(g_Const.restirPT.reconnection, (RTXDI_PTReconnectionRuntimeParameters)0, surface, random, least_footprint, most_density);
  // The density the receiver's own draw has (PtWeigh), which decides over its own joint.
#if defined(RT_HIT_MATERIALS)
  if (by_slot) {
    pt_sky_refused = SlotDensity(PtSlotOf(surface), surface.view_direction, to_vertex / vertex_distance) > most_density;
    return;
  }
#endif
  pt_sky_refused = PtSharesOf(surface, PtLobesOf(surface), to_vertex / vertex_distance).density > most_density;
#endif
}

#if defined(PT_PSR_LIGHT)
static float4 pt_light_taken = 0.f;  // the light the path's last surface gave it: the direction there, metres (0: none was kept)
#endif
// The light a path takes at `surface`: `picked`'s, at its own point, over its odds (weightSum), after the one shadow ray. The words of
// its number and its point go on as they are: a shift reads the same ones and so lands on the same point, and asks the same three
// functions for the light (HybridShift.hlsli:267-287), so both agree.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli
// :359-374 CalculateNEE (the scatter pdf toward the light sample's position), :403-413.
template <typename PTContextType>
void PtSampleLight(inout RTXDI_PathTracerContext<PTContextType> ctx, RAB_Surface surface, RTXDI_DIReservoir picked, float3 suffix_left, inout RTXDI_RandomSamplerState rng) {
  if (!(picked.weightSum > 0.f)) return;
  RTXDI_SampledLightData light_data = RTXDI_SampledLightData_CreateInvalidData();
  light_data.lightData = picked.lightData;
  light_data.uvData = picked.uvData;
  const uint index = RTXDI_SampledLightData_GetLightIndex(light_data);
  const float factor = picked.weightSum;
  const RAB_LightSample light_sample =
      RAB_SamplePolymorphicLight(RAB_LoadLightInfo(index, false), surface, RTXDI_SampledLightData_GetUVDataFloat2(light_data));
  float3 light = RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(light_sample), light_sample.radiance, surface) * factor * suffix_left;
  if (!any(light > 0.f) || !RAB_GetConservativeVisibility(surface, light_sample)) return;
  const float3 direction = normalize(PT_LIGHT_SHOWN(light_sample) - surface.position);
  const float scatter = RAB_SurfaceEvaluateBrdfPdf(surface, direction);
  light *= RAB_GetMISWeightForNEE(index, light_sample, direction, RAB_LightSampleSolidAnglePdf(light_sample), scatter);
#if defined(MUTANT_RECORD_POINT_LOST)
  light_data.uvData = 0u;  // tests only: the path forgets the point it was lit from
#endif
#if defined(PT_BODY_POINTS)
  if (ctx.RecordNeeLightSample(light_data, light, 1.f / factor, scatter, light_sample, rng)) {
    // The direction in which light arrives at the kept point: this light's where the point is this surface, else the path's way on
    // from its point (Falcor PathReservoir.slang:580). A replay's are read by nobody.
    pt_named_arriving = pt_main_arriving;
#if defined(PT_POINT_VALUES)
    pt_named_value = pt_main_value;
    pt_named_shine_drawn = pt_main_shine_drawn;
    pt_named_crossed = pt_water_depth > ctx.GetSelectedRcVertexLength();
#else
    pt_named_share = pt_main_share;
#endif
    if (ctx.GetSelectedRcVertexLength() == ctx.GetSelectedPathLength() - 1u) {
      pt_named_arriving = OctahedralEncode(direction);
#if defined(PT_POINT_VALUES)
      pt_named_value = PtPointValue(surface, OctahedralDecode(pt_named_arriving), index, true);
      pt_named_shine_drawn = false;
#else
      pt_named_share = RAB_SurfaceEvaluateBrdfPdf(surface, OctahedralDecode(pt_named_arriving));
#endif
    }
#if PT_BODY_POINTS == 3
    pt_named_light = index;
    pt_named_draw = pt_point_draw;
    pt_named_odds = pt_point_chance * ((ctx.GetSelectedRcVertexLength() == ctx.GetSelectedPathLength() - 1u) ? factor : PtOddsPast(factor));
#endif
  }
#elif defined(PT_PSR_LIGHT)
  if (ctx.RecordNeeLightSample(light_data, light, 1.f / factor, scatter, light_sample, rng)) {
    pt_light_taken = float4(direction, min(distance(PT_LIGHT_SHOWN(light_sample), surface.position), PT_NRD_FAR));
  }
#else
  ctx.RecordNeeLightSample(light_data, light, 1.f / factor, scatter, light_sample, rng);
#endif
}

// What a try of light `index` at its point `uv` is weighed by: the brightness of what it would send on, without its shadow ray, as the
// kept light and a shift work it out.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_LightSampling.hlsli
// RAB_GetLightSampleTargetPdfForSurface.
float PtTryTarget(uint index, RAB_Surface surface, float2 uv) {
  const RAB_LightSample tried = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(index, false), surface, uv);
  return Luminance(RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(tried), tried.radiance, surface));
}

// One light and one shadow ray at a path's surface: PT_TORCH_TRIES torches, the sun once and the sky once, each at a point of its own, one of
// them kept by what it would give; the kept sky then has its share of that (RAB_PathTracer.hlsli:403-416). The torches come wherever the
// trace has their list, as FullSample's from every light of its scene
// (RAB_PathTracer.hlsli:305-321): UnseenLocalLights leaves them out where the light of the screen answers for a surface once it is
// seen, and no path here takes the screen's light. Their tries are the surface's ReGIR cell's, else even over the whole list.
// `rng` is the path's initial stream, `coherent_rng` the tile's (:355): a replay takes no pick.
// src: the same file:345-374; spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RenderPasses/LightingPasses/LightingPasses.cpp:56-60, :102-108;
// spec:rtxdi-lib@b67f61c:Include/Rtxdi/DI/InitialSampling.hlsli:225-300 (the tries), :592-668 (the join).
template <typename PTContextType>
void PtPickLight(inout RTXDI_PathTracerContext<PTContextType> ctx, RAB_Surface surface, float3 suffix_left,
#if PT_BODY_POINTS == 3
                 RTXDI_RandomSamplerState path_numbers,
#endif
                 inout RTXDI_RandomSamplerState rng, inout RTXDI_RandomSamplerState coherent_rng) {
#if PT_BODY_POINTS == 3
  // The points' own stream at this surface, two numbers each, which a kept path finds again.
  const RTXDI_RandomSamplerState point_numbers = PtPointNumbers(path_numbers, (uint)ctx.GetBounceDepth());
  RTXDI_RandomSamplerState points = point_numbers;
  uint draw = 0u;  // the kept light's point
#endif
  RTXDI_DIReservoir torches = RTXDI_EmptyDIReservoir();
  const uint tries = PT_TORCH_TRIES;
#if defined(MUTANT_LAMPS_BY_ROW)
  if (UnseenLocalLights() && listed_lights != 0u && tries != 0u) {  // tests only: none with Path-Traced Ambient on and Torch Light in Path-Traced GI off
#else
  if ((path_flags & PATH_LOCAL_LIGHTS) != 0u && listed_lights != 0u && tries != 0u) {
#endif
    RTXDI_LocalLightSelectionContext source;
    if (TORCH_REGIR) {
      const RabRegirSurface at = {surface.origin, surface.normal};
      source = RTXDI_InitializeLocalLightSelectionContextReGIRRIS(coherent_rng, RegirLights(), RegirLightTiles(), regir, at);
    } else {
      source = RTXDI_InitializeLocalLightSelectionContextUniform(RegirLights());
    }
    [loop]
    for (uint number = 0u; number < tries; ++number) {
      RAB_LightInfo light;
      uint index;
      float factor;
      RTXDI_SelectNextLocalLight(source, (RTXDI_GetNextRandom(rng) + (float)number) / (float)tries, light, index, factor);
#if PT_BODY_POINTS == 3
      points.index = 2u * number;
      const float2 uv = RTXDI_RandomlySelectLocalLightUV(points);
#else
      const float2 uv = RTXDI_RandomlySelectLocalLightUV(rng);
#endif
      float target = 0.f;  // a cell's empty place (factor 0); left unset, dxc carries the last one round the loop (R-1952)
      if (factor > 0.f && index < PT_POINT_LIGHTS) target = PtTryTarget(index, surface, uv);
      const bool kept = RTXDI_StreamSample(torches, index, uv, RTXDI_GetNextRandom(rng), target, factor);
#if PT_BODY_POINTS == 3
      if (kept) draw = number;
#endif
    }
#if defined(MUTANT_TRIES_DIVISOR)
    RTXDI_FinalizeResampling(torches, 1.f, 1.f);  // tests only: the tries' sum in place of their mean
#else
    RTXDI_FinalizeResampling(torches, 1.f, (float)tries);  // a try without light counts
#endif
    torches.M = 1.f;
  }
  RTXDI_DIReservoir sun_pick = RTXDI_EmptyDIReservoir();
#if PT_BODY_POINTS == 3
  points.index = 2u * PT_SUN_DRAW;
  const float2 sun_uv = RTXDI_RandomlySelectLocalLightUV(points);
#else
  const float2 sun_uv = RTXDI_RandomlySelectLocalLightUV(rng);
#endif
  RTXDI_StreamSample(sun_pick, PT_SUN_LIGHT, sun_uv, RTXDI_GetNextRandom(rng), PtTryTarget(PT_SUN_LIGHT, surface, sun_uv), 1.f);
#if defined(MUTANT_SUN_WEIGHT)
  RTXDI_FinalizeResampling(sun_pick, 1.f, 2.f);  // tests only: the sun as one of two tries
#else
  RTXDI_FinalizeResampling(sun_pick, 1.f, 1.f);
#endif
  RTXDI_DIReservoir sky_pick = RTXDI_EmptyDIReservoir();
#if defined(PT_SKY_TILES)
  // The sky, by its map's importance: one entry of the frame's tiles, the tile by the pixels' group [NV: spec:rtxdi@fdbd9b3:Samples/FullSample/
  // Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:313-321, spec:rtxdi-lib@b67f61c:Include/Rtxdi/DI/
  // InitialSampling.hlsli:458-489]. Not by RTXDI_SampleEnvironmentMap: that one has the direct light's surface, and our target is light per
  // solid angle, so the entry's 1 / (the texel's chance) goes over a texel's angle here. 0: a black map.
  if (PT_SKY_PICKED) {
    float2 uv;
    float inverse_chance;
    const RTXDI_RISTileInfo tile = RTXDI_RandomlySelectRISTile(coherent_rng, SkyTiles());
    RTXDI_RandomlySelectEnvironmentLightUVFromRISTile(rng, tile, uv, inverse_chance);
    if (inverse_chance > 0.f) {
      RTXDI_StreamSample(sky_pick, PT_PICKED_SKY, uv, RTXDI_GetNextRandom(rng), PtTryTarget(PT_PICKED_SKY, surface, uv), inverse_chance / SKY_TEXEL_DENSITY);
      RTXDI_FinalizeResampling(sky_pick, 1.f, 1.f);
    }
  }
#else
  // The sky, by its map's importance: drawn straight from the map [NV: spec:rtxpt@303b408:Rtxpt/Shaders/IntroSample/
  // IntroReSTIRDICommon.hlsli:211], where FullSample takes from tiles that a pass drew by the same chances (LightingPasses.cpp:107;
  // Include/Rtxdi/DI/InitialSampling.hlsli:458-489): no tile that many pixels share, no pass, no memory. The try is weighed by the chance the
  // draw had, never by its kept point's: that one is rounded to 16 bits a side.
  EnvLightSample drawn = (EnvLightSample)0;
  if (PT_SKY_PICKED) {
#if PT_BODY_POINTS == 3
    points.index = 2u * PT_SKY_DRAW;
    drawn = EnvSample(RTXDI_RandomlySelectLocalLightUV(points));
#else
    drawn = EnvSample(RTXDI_RandomlySelectLocalLightUV(rng));
#endif
    if (drawn.pdf > 0.f) {
      const float2 uv = EnvSquare(drawn.direction);
      RTXDI_StreamSample(sky_pick, PT_PICKED_SKY, uv, RTXDI_GetNextRandom(rng), PtTryTarget(PT_PICKED_SKY, surface, uv), 1.f / drawn.pdf);
      RTXDI_FinalizeResampling(sky_pick, 1.f, 1.f);
    }
  }
#endif
#if defined(CONTROL_TWO_RAYS)
  // Tests only: every kind's light, a ray each. The same light in the mean.
#if PT_BODY_POINTS == 3
  pt_point_draw = draw;
#endif
  PtSampleLight(ctx, surface, torches, suffix_left, rng);
#if PT_BODY_POINTS == 3
  pt_point_draw = PT_SUN_DRAW;
#endif
  PtSampleLight(ctx, surface, sun_pick, suffix_left, rng);
#if PT_BODY_POINTS == 3
  pt_point_draw = PT_SKY_DRAW;
  pt_point_chance = drawn.pdf;
#endif
  PtSampleLight(ctx, surface, sky_pick, suffix_left, rng);
#if PT_BODY_POINTS == 3
  pt_point_chance = 1.f;
#endif
#elif defined(CONTROL_EVERY_LIGHT)
  // Tests only: no pick: every torch of the list, then the sun, each whole and with a ray of its own, and the sky's try; nothing of the others above.
  [loop]
  for (uint each = 0u; each <= listed_lights; ++each) {
    const float2 uv = RTXDI_RandomlySelectLocalLightUV(rng);
    RTXDI_DIReservoir one = RTXDI_EmptyDIReservoir();
    RTXDI_StreamSample(one, (each == listed_lights) ? PT_SUN_LIGHT : each, uv, RTXDI_GetNextRandom(rng), 1.f, 1.f);
    RTXDI_FinalizeResampling(one, 1.f, 1.f);
    PtSampleLight(ctx, surface, one, suffix_left, rng);
  }
  if (PT_SKY_PICKED) PtSampleLight(ctx, surface, sky_pick, suffix_left, rng);
#else
  RTXDI_DIReservoir joined = RTXDI_EmptyDIReservoir();
  RTXDI_CombineDIReservoirs(joined, torches, 0.5f, torches.targetPdf);
  const bool sun_kept = RTXDI_CombineDIReservoirs(joined, sun_pick, RTXDI_GetNextRandom(rng), sun_pick.targetPdf);
  bool sky_kept = false;
  if (PT_SKY_PICKED) sky_kept = RTXDI_CombineDIReservoirs(joined, sky_pick, RTXDI_GetNextRandom(rng), sky_pick.targetPdf);
  RTXDI_FinalizeResampling(joined, 1.f, 1.f);
  joined.M = 1.f;
#if defined(MUTANT_JOIN_WEIGHT)
  joined.weightSum = sky_kept ? sky_pick.weightSum : sun_kept ? sun_pick.weightSum : torches.weightSum;  // tests only: as if the other kinds had not been asked
#endif
#if PT_BODY_POINTS == 3
  if (sun_kept) draw = PT_SUN_DRAW;
  if (sky_kept) draw = PT_SKY_DRAW;
  pt_point_draw = draw;
  pt_point_chance = sky_kept ? drawn.pdf : 1.f;
#if defined(PT_POINT_PROOF)
  // Tests only (0; its own planted fault 2): the kept light's point is the one its number gives again, or the light is b0's last word
  // times as strong (the test's 1 or 1000, so that one shader draws both pictures; no build with NOISE_SEED_TERM).
  RTXDI_RandomSamplerState again = point_numbers;
  again.index = 2u * draw + PT_POINT_PROOF;
  if (joined.weightSum > 0.f && !sky_kept && TorchPointWord(again) != joined.uvData) joined.weightSum *= (float)settings_last;
#endif
#endif
  PtSampleLight(ctx, surface, joined, suffix_left, rng);
#endif
}

// The path from the context's surface (the primary one, or the replay's start) through RTXDI's path tracer context, as
// FullSample's: at each surface one light of the sun, the sky and the torches, then the next ray; a miss brings its share of the sky.
// The directions and pass-throughs come from the replay sampler (a random replay walks the same path), the light's pick and
// the roulette from the initial one (RTXDI's split, RestirPT.md:43-60). During a replay the context takes no light but the
// replayed path's (ShouldSampleNee false) and the shift does the last bounce to an NEE light itself
// (HybridShift.hlsli:289-336).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:499-559.
#if defined(PT_PICTURE_KEPT) && defined(PATH_REORDER)
static float4 pt_kept_picture = 0.f;  // pt_psr_picture's, stored once behind the paths: a sort may stand between two stores (hlsl-specs 0027)
#define PT_PICTURE_STORE pt_kept_picture
#else
#define PT_PICTURE_STORE pt_psr_picture[fade_pixel]
#endif
#if defined(PT_POINT_VALUES)
// The cone at the surface a move joins the kept point from: a replay leaves its own where it stops (rt_pt_point_material.hlsli).
static PathCone pt_cone;
// The cone's start is the pixel's at its own eye: last frame's on the way back, whichever scene the rays ask
// (Falcor@759aad0:Source/Modules/ReSTIRPathTracing/HybridShiftTraceRays.slang:64-71).
PathCone PtStartCone(RAB_Surface surface) {
  PathCone cone = CameraCone();
  ConeReaches(distance(surface.position, pt_way_back ? EyePlace(PT_PREVIOUS_EYE) : Camera()), cone);
  return cone;
}
#endif
template <typename PTContextType>
void RAB_PathTrace(inout RTXDI_PathTracerContext<PTContextType> ctx, inout RTXDI_PathTracerRandomContext random,
                   inout RAB_PathTracerUserData user_data) {
  const bool initial = user_data.path_type == RTXDI_PTPathTraceInvocationType_Initial;
#if PT_BODY_POINTS == 3
  const RTXDI_RandomSamplerState path_numbers = random.replayRandomSamplerState;  // behind the library's four: RTXDI_GetRngForShading's place
#endif
  fade_number = PtFadeNumber(random.replayRandomSamplerState);  // behind the library's four: RTXDI_GetRngForShading's place
#if defined(MUTANT_REPLAY_SEED)
  // K-U9-0's control (b_u3d_1215 5.4): a replay one draw off its seed walks another path (must break the "> 2" class).
  if (!initial) RTXDI_GetNextRandom(random.replayRandomSamplerState);
#endif
#if defined(RT_HIT_MATERIALS)
  // The path's ray cone, for its textures' level: a pixel's at the surface it starts from, wider with each ray and draw.
#if defined(PT_POINT_VALUES)
  pt_water_depth = 0u;
  PathCone cone = PtStartCone(ctx.GetIntersectionSurface());
#else
  PathCone cone = CameraCone();
  ConeReaches(distance(ctx.GetIntersectionSurface().position, Camera()), cone);
#endif
#endif
  // Which walks record what a mirror shows: the pixel's first new path that meets one, and the moved ones, never a way back.
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:104-134; called there from the top of RAB_PathTrace
  // (RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:508).
  user_data.psr.enabled = PT_PSR_ON
                          && (initial ? !user_data.psr.recorded
                                      : ((g_Const.flags & PT_PSR_RESAMPLED) != 0u
                                         && (user_data.path_type == RTXDI_PTPathTraceInvocationType_Temporal
                                             || user_data.path_type == RTXDI_PTPathTraceInvocationType_Spatial)));
#if defined(MUTANT_PSR_NOT_EMPTIED)
  if (user_data.psr.enabled && !any(user_data.psr.mirror[0] != 0.f)) {  // tests only: once a pixel, not before each walk
#else
  if (user_data.psr.enabled) {
#endif
    user_data.psr.length = 0.f;
#if defined(PT_BODY_POINTS) && PT_BODY_POINTS == 3
    user_data.psr.moved = 0.f;
#endif
    user_data.psr.mirror = float3x3(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f);
    user_data.psr.active = false;
    user_data.psr.recorded = false;
#if defined(PT_PSR_LIGHT)
    user_data.psr.light_distance = 0.f;
    user_data.psr.light = 0u;
    user_data.psr.main_distance = 0.f;
    user_data.psr.main_light = 0u;
#endif
#if defined(PT_PICTURE_KEPT)
    user_data.psr.sky = 0.f;
#endif
  }
  // What the haze leaves on the parts past the kept point: it goes into every light handed to the library, for MultiplyPathThroughput
  // changes the path's weight alone, never the light the reservoir keeps (InitialSamplingPathTracerContext.hlsli:50-53, :348).
  float3 suffix_left = 1.f;
#if !defined(PT_MATTE)
  float3 haze_matte_share = 1.f;
  float3 haze_shine_share = 0.f;
#endif
#if defined(RT_HIT_MATERIALS)
  // Every surface can be a mirror: without a budget two that face each other would send a path to and fro as long as anything is left of it.
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:87-98, :506.
  uint mirror_budget = PT_MIRROR_BOUNCES;
  // PT_NO_CAUSTICS: a surface before this one sent the path on by a matte lobe, or by a shine rougher than PT_CAUSTIC_ROUGHNESS [NV: Falcor
  // PathTracer.slang:457-468]. A matte lobe to the far side counts too [OURS OP-691: Falcor counts it as a transmission; the joint behind a
  // leaf would then ask a pixel's own path before it].
  bool matte_before = false;
  bool shineless = false;  // and so this hit has its matte part alone
  bool mirrors_only = false;  // every draw so far was a mirror's or water's; not the record's word, which is off in the ways back
#if defined(PT_PICTURE_KEPT)
  bool lone = false;  // every surface so far was a mirror without another lobe (pt_psr_picture)
#endif
#endif
#if defined(CONTROL_WALK_UNCOUNTED)
  [loop]
  while (ctx.GetBounceDepth() <= ctx.GetMaxPathBounce()) {  // tests only: FullSample's own head, as before
#else
  // The loop's counter ends the path, as in NVIDIA's path tracers (spec:nrd-sample@6fac9cc:Shaders/TraceOpaque.cs.hlsl:143-144). It starts and
  // ends where FullSample's head does (RAB_PathTracer.hlsli:511), which asks the library's depth. That one stays for what the library asks
  // inside a round, and every round that comes back here has raised it once (IncreaseBounceDepth): the two are always the same number.
  // With FullSample's head NVIDIA's driver 595.79 gets the spatial pass wrong where pixels share a group: some come out up to 1.9 times too
  // bright, one read a hit's corners at a made-up address (a lost card). tw_rt_pt's part hits asks after every change here whether it is right.
  [loop]
  for (uint depth = ctx.GetBounceDepth(); depth <= ctx.GetMaxPathBounce(); ++depth) {
#endif
    SER_BEGIN
    ctx.BeginPathState();
    RAB_Surface from = ctx.GetIntersectionSurface();
    const bool primary = RAB_IsSurfaceValid(from);
    RTXDI_BrdfRaySample ray_sample = RTXDI_EmptyBrdfRaySample();
    const bool shiny = primary && PtShines(from);
    bool sends = true;
#if defined(RT_HIT_MATERIALS)
    float lobe_roughness = 1.f;
    float lobe_share = 1.f;
    if (!primary) {
#if defined(MUTANT_SLOT_NUMBERS)
      float pick = 0.f;  // tests only: no first number at a plain wall, so that a path walked again finds its later ones elsewhere
      if ((from.slot & PT_SLOT_PLAIN) == 0u || from.transmittance > 0.f) pick = RTXDI_GetNextRandom(random.replayRandomSamplerState);
#else
      const float pick = RTXDI_GetNextRandom(random.replayRandomSamplerState);
#endif
      const float u = RTXDI_GetNextRandom(random.replayRandomSamplerState);
      const float w = RTXDI_GetNextRandom(random.replayRandomSamplerState);
      [branch] if (PT_FROM_WATER(from)) {
#if defined(MUTANT_WATER_TWICE)
        ray_sample.outDirection = WaterDraw(from.normal, from.view_direction, from.specular_f0.r, pick);  // tests only: a second sheet bends too
#else
        ray_sample.outDirection = ((from.slot & PT_SLOT_WATER_NEXT) != 0u) ? -from.view_direction : WaterDraw(from.normal, from.view_direction, from.specular_f0.r, pick);
#endif
        ray_sample.outPdf = 1.f;
        ray_sample.brdfTimesNoL = 1.f;
        ray_sample.properties.SetSpecular();
        ray_sample.properties.SetDelta();
      } else {
      const MaterialSlot slot = PtSlotOf(from);
      bool delta;
      const float3 kept = SlotDraw(slot, from.view_direction, float3(pick, u, w), ray_sample.outDirection, ray_sample.outPdf, lobe_share, delta);
      ray_sample.brdfTimesNoL = kept * ray_sample.outPdf;
      if (slot_unified && pick >= slot.matte) {
        ray_sample.properties.SetSpecular();
        lobe_roughness = slot.roughness;
      }
      if (delta) ray_sample.properties.SetDelta();
      }
    } else
#endif
    if (primary && PT_SHINE_ON) {
      sends = PtDraw(from, random.replayRandomSamplerState, ray_sample.outDirection, ray_sample.properties);
    } else {
      RAB_SurfaceImportanceSampleBrdf(from, random.replayRandomSamplerState, ray_sample.outDirection);
    }
    if (shiny) {
      PtWeigh(from, ray_sample);
      // A draw under its own lobe's horizon brings nothing. src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/
      // RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:74-82 (validOutDir). By PtWeigh alone it would: a shine's is not in the
      // density there, but a matte lobe about another normal may reach it.
      if (!sends) ray_sample.brdfTimesNoL = 0.f;
#if defined(RT_HIT_MATERIALS)
    } else if (primary) {
#else
    } else {
#endif
      ray_sample.outPdf = RAB_SurfaceEvaluateBrdfPdf(from, ray_sample.outDirection);
      ray_sample.brdfTimesNoL = PtClearOfFace(from, ray_sample.outDirection) ? PtLobeColour(from) * ray_sample.outPdf : 0.f;
    }
    ctx.SetBrdfRaySample(ray_sample);
#if defined(RT_HIT_MATERIALS)
    matte_before = matte_before || !ray_sample.properties.IsSpecular() || from.roughness > PT_CAUSTIC_ROUGHNESS;
#endif
    const bool mirrored = ray_sample.properties.IsDelta();
#if defined(PT_PSR_LIGHT)
    // The first draw that is no mirror's leaves the surface the mirrors show [NV: PSRUtils.hlsli:167-170, :183-188].
    if (user_data.psr.enabled && !mirrored) {
      if (user_data.psr.main_distance == 0.f) user_data.psr.main_distance = -1.f;
#if defined(MUTANT_PSR_LIGHT_UNTURNED)
      if (user_data.psr.active && user_data.psr.recorded) user_data.psr.main_light = max(OctahedralEncode(ray_sample.outDirection), 1u);  // tests only
#else
      if (user_data.psr.active && user_data.psr.recorded) user_data.psr.main_light = PtPsrLight(user_data.psr, ray_sample.outDirection);
#endif
    }
#endif
    // From the first draw on, as long as every one is a mirror's: PSRUtils.hlsli:157-191.
#if defined(RT_HIT_MATERIALS)
    // The water that a mirror shows is its record, whichever way the path goes on [NV: RTXPT 303b408 MaterialsBaker.h:176-180, a clear thing's surface is
    // its main layer].
    if (user_data.psr.enabled) user_data.psr.active = mirrored && !PT_FROM_WATER(from) && (primary || user_data.psr.active);
    mirrors_only = mirrored && (primary || mirrors_only);
#else
    if (user_data.psr.enabled) user_data.psr.active = mirrored && (primary || user_data.psr.active);
#endif
#if defined(PT_PICTURE_KEPT)
    if (primary) lone = mirrored && PtLobesOf(from).matte <= 1e-5f;
#endif
    // A mirror's path may go on for one bounce more.
    // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:86-98.
#if defined(RT_HIT_MATERIALS) && !defined(MUTANT_SLOT_MIRROR_ENDLESS)
    // Water has had its own where it was met.
#if defined(MUTANT_WATER_LATE_BUDGET)
    const bool one_more = mirrored && initial && mirror_budget > 0u;  // tests only
#else
    const bool one_more = mirrored && initial && mirror_budget > 0u && !PT_FROM_WATER(from);
#endif
    if (one_more) --mirror_budget;
    if (one_more) {
#else
    if (mirrored && initial && PT_MIRROR_BOUNCES > 0u) {
#endif
      ctx.SetMaxPathBounce((uint16_t)(ctx.GetMaxPathBounce() + 1u));
      ctx.SetMaxRcVertexLengthIfUnset((uint16_t)(ctx.GetRcVertexLength() + 1u));
    }
    // A primary surface whose base colour is 0 has no lobe and no path, but its first ray's sky all the same (own_sky:
    // PathTraceTexel's estimator at every surface). [OURS OP-007] 35. Traced in the frames without own_sky (PT_SKY_READ) too: its length is
    // the shine's distance (rt_pt_initial.hlsl specular_hit_distance), a guide of Ray Reconstruction.
    bool sky_only = primary && initial && !shiny && !any(from.albedo > 0.f);
    if (!sky_only && !ctx.ValidContinuationRayBrdfOverPdf()) {
#if defined(PT_NRD)
      // No ray left: NVIDIA's 0 [NV: RTXDI FullSample PSRUtils.hlsli:167-170, :296; NRD-Sample TraceOpaque.cs.hlsl:173].
      if (primary && initial && user_data.nrd_distance == PT_NRD_FAR) user_data.nrd_distance = 0.f;
#endif
      break;
    }
    if (shiny) {
      // A shiny primary's path carries all the light of its pixel, so its own draw is cut at 0.01 at most, as in RTXCR, whose paths
      // carry it all too (spec:rtxcr@9db7dd3:samples/pathtracer/shaders/PathtracingPass.rgs.hlsl:397-401, src/Ui/PathtracerUi.h:106);
      // NVIDIA's preset's, 0.05, would leave dark metal black. The throughput takes the draw once, below, when its segment is final. A cut
      // pixel's ray is still traced for own_sky, or it would tell next frame's paths that it stands in the dark.
      const float3 drawn = ctx.GetContinuationRayBrdfOverPdf();
#if defined(MUTANT_SHINE_PRESET_CUT)
      const float least = 0.05f;  // tests only: NVIDIA's preset's (UserInterface.cpp:386)
#else
      const float least = min(PT_MINIMUM_THROUGHPUT, 0.01f);
#endif
      sky_only = initial && dot(drawn, drawn) < least * least;
    } else if (!sky_only) {
      ctx.MultiplyPathThroughput(ctx.GetContinuationRayBrdfOverPdf());
      // Initial paths only (the context runs no roulette in a replay): NVIDIA's minimum throughput, then its roulette from
      // the second bounce, whose chance stays out of the target function.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/
      // RAB_PathTracer.hlsli:101-109, :469-486.
      const float3 throughput = ctx.GetPathThroughput();
      // The host's number is for the map that was asked for (SetPtQuality). Where the card made none (rt_env_bake.hlsl: the game's colours are
      // not known) the leaving rays bring the whole sky, so 0.01 at most, as in every frame without a map. [OURS OP-324]
      const float least = PT_SKY_PICKED ? PT_MINIMUM_THROUGHPUT : min(PT_MINIMUM_THROUGHPUT, 0.01f);
      if (initial && dot(throughput, throughput) < least * least) {
        if (!primary) break;
        sky_only = true;  // as a cut shiny one's
#if defined(RT_HIT_MATERIALS)
      // None while the mirrors' record runs: it is the pixel's picture (RAB_PathTracer.hlsli:64-67, :474).
      } else if (!(user_data.psr.enabled && user_data.psr.active) && ctx.ShouldRunRussianRoulette()) {
#else
      } else if (ctx.ShouldRunRussianRoulette()) {
#endif
        if (RTXDI_GetNextRandom(random.initialRandomSamplerState) > PT_ROULETTE_CONTINUE) break;
#if !defined(MUTANT_ROULETTE_NO_WEIGHT)
        ctx.MultiplyPathThroughput(1.f / PT_ROULETTE_CONTINUE);
#endif
        ctx.RecordRussianRouletteProbability(PT_ROULETTE_CONTINUE);
      }
    }
    const float3 leaving_normal = (dot(ray_sample.outDirection, from.normal) < 0.f) ? -from.normal : from.normal;
    RayDesc ray;
    ray.Origin = RayStart((dot(ray_sample.outDirection, PT_SIDE_NORMAL(from)) < 0.f) ? from.behind : from.origin, from.face, ray_sample.outDirection);
    ray.Direction = ray_sample.outDirection;
    ray.TMin = RayBegin(from.face, PATH_RAY_TMIN);
#if defined(MUTANT_MIRROR_PLAYER_RANGE)
    ray.TMax = PT_REACH;  // tests only: the mirrored ray too
#else
    // The player's Range is how far light travels, not how far a mirror shows: its ray goes as far as the hybrid's (rt_path.hlsli).
    // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/GlassPass.hlsl:119-122 (the mirrored ray's own end).
    ray.TMax = mirrored ? max(PT_REACH, 1.0e4f) : PT_REACH;
#endif
#if defined(PT_LAB_IDENTITY)
    if (initial) pt_drawn_rays[min((uint)ctx.GetBounceDepth(), 15u)] = ray.Direction;
#endif
    // A path surface's segment is the traced ray (its start lies 4 fp32 ulps off the surface: RTXPT's, LeavingOrigin).
    // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/
    // RAB_PathTracer.hlsli:488-494 (the ray recorded, then the reconnection's test, then the trace).
    // A sharp draw at the primary goes the same way: the library joins no such path at its first hit unless that hit glows,
    // and its ray starts at the path's own place either way,
    // and a smooth lobe made again toward it would miss its own peak. Its rule: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/
    // InitialSamplingPathTracerContext.hlsli AnalyzePathReconnectibilityBeforeTrace.
    const bool sharp = shiny && (mirrored || ray_sample.outPdf > ctx.GetPdfThreshold());
    if ((!primary || sharp) && !sky_only) {
      RayDesc segment = ray;
      segment.Origin = GlobalPlace(ray.Origin);
      ctx.SetContinuationRay(segment);
      if (!ctx.AnalyzePathReconnectibilityBeforeTrace()) break;
    }
    KnowSoldier(from.face);
    start_card = from.face.soldier - 1u;
#if defined(RT_HIT_MATERIALS)
    const bool asks_water = WaterIsSurface(primary, (g_Const.flags & PT_WATER_BENT) != 0u, mirrors_only);
    TRACE_SURFACE_OF(query, ray, asks_water ? (PATH_RAYS_UNTIL_ROUND_2 | WATER_AT_HITS) : PATH_RAYS_UNTIL_ROUND_2)
#else
    TRACE_SURFACE(query, ray)
#endif
    const bool hit = query.CommittedStatus() != COMMITTED_NOTHING;
#if defined(RT_HIT_MATERIALS)
    const bool met_water = asks_water && hit && RecordIsWater(query.CommittedInstanceID() + query.CommittedGeometryIndex());
#if defined(PT_POINT_VALUES)
    if (met_water) pt_water_depth = ctx.GetBounceDepth();
#endif
    cone = ScatteredCone(cone, mirrored ? 1e30f : ray_sample.outPdf, lobe_roughness, lobe_share);
    if (hit) ConeReaches(query.CommittedRayT(), cone);
#endif
    // Path-Traced Ambient's own sky (own_sky, read by the next frame's surfaces the screen shows): the first ray's, blocked
    // within FirstRange as PathTraceTexel's rays, whatever this path's rays go on to meet. A replay adds none.
    // It takes the straight way through water at every level, one more ray where the path stops at the sheet [OURS OP-695].
#if defined(RT_HIT_MATERIALS)
    if (PT_SKY_READ && primary && initial && PtClearOfFace(from, ray.Direction)
        && (!hit || query.CommittedRayT() > FirstRange() || (met_water && !SURFACE_OCCLUDED_FROM(ray.Origin, ray.Direction, ray.TMin, FirstRange())))) {
#else
    if (PT_SKY_READ && primary && initial && PtClearOfFace(from, ray.Direction) && (!hit || query.CommittedRayT() > FirstRange())) {  // a black surface comes here without its lobe's test
#endif
      float3 first_sky;
      EscapedSky(1.f, 0u, ray.Origin, ray.Direction, FirstRange(), ray.TMin, SkyCalibration(leaving_normal), leaving_normal, KeptShade(), first_sky);
#if defined(RT_HIT_MATERIALS)
      first_sky *= PathWaterLeft(true, PT_LEAVING_PLACE(from), ray.Direction, FirstRange());
      way_crossed_water = false;  // the path's own has not begun
#endif
      // It is a plain cosine mean: a shiny primary's draw is weighed back to that, a mirror's is none of its directions.
      if (shiny) first_sky *= mirrored ? 0.f : (PtMatteShare(from, dot(ray.Direction, from.normal)) / ray_sample.outPdf);
      user_data.sky_sum += first_sky;
    }
    if (primary && user_data.path_type != RTXDI_PTPathTraceInvocationType_TemporalInverse
        && user_data.path_type != RTXDI_PTPathTraceInvocationType_SpatialInverse) {
      user_data.first_distance = hit ? query.CommittedRayT() : SKY_HIT_DISTANCE;
      user_data.first_matte = ray_sample.properties.IsDiffuse();
    }
#if defined(PT_NRD)
    // A sharp draw's too, whose segment stays the traced ray [NV: RTXDI FullSample PSRUtils.hlsli:167-170, :220-223: the first ray that is no mirror's].
    if (primary && initial && sharp && !mirrored && hit && (user_data.nrd_distance == PT_NRD_FAR || user_data.nrd_distance == 0.f)) user_data.nrd_distance = query.CommittedRayT();
#endif
#if defined(PT_PSR_LIGHT)
    // Without the mirrors' planes (no memory for them) NRD sees the mirror itself: its own ray's.
    if (primary && initial && mirrored && !PT_PSR_ON && hit) user_data.nrd_distance = query.CommittedRayT();
#endif
    if (sky_only) break;
#if defined(PATH_REORDER)
    // The start's sorted builds (rt_pt_initial.hlsl): a hit, before anything of it is read [NV: RTXPT 303b408 PathTracerSample.hlsl:127-156, the
    // triangle and the material behind the sort; Falcor 759aad0 TracePassMinimalPayload.rt.slang:247-255]. A miss is lit in place (RTXPT's).
    // dev: of Falcor's four hints (PathTracer.slang:292-328) the one that differs here: every surface that goes on samples a light, none glows, and
    // the roulette is drawn before the ray (RTXDI's order).
    // A bool of its own: in a template dxc finds no MaybeReorderThread for an argument that is made of `ctx`.
    if (hit) {
      const bool ends = initial && ctx.GetBounceDepth() == ctx.GetMaxPathBounce();  // the exit behind the material
      PATH_SORT(ends)
    }
#endif
    SurfacePoint surface_point = (SurfacePoint)0;
    RAB_RayPayload payload = (RAB_RayPayload)0;
    if (hit) {
      // RTXPT's one point at the vertex, its face normal and error scale for the starts, as PathRadiance's (R-1974).
      surface_point = HitSurfacePoint(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(),
                                      query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), ray.Direction, HIT_CARD(query));
      payload.hit_distance = query.CommittedRayT();
    }
#if defined(PT_PSR_LIGHT)
    // [NV: PSRUtils.hlsli:220-223]; a miss brings the sky's light, so it is far here [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:662, a miss is INF],
    // where FullSample leaves 0.
#if defined(MUTANT_PSR_FROM_THE_MIRROR)
    if (primary && user_data.psr.enabled) user_data.psr.main_distance = hit ? payload.hit_distance : PT_NRD_FAR;  // tests only: the mirror's own ray
#else
    if (user_data.psr.enabled && user_data.psr.main_distance < 0.f) user_data.psr.main_distance = hit ? payload.hit_distance : PT_NRD_FAR;
#endif
#endif
    if (primary && !sharp) {
      // The primary's segment runs from the surface's one leaving place (RAB_GetSurfaceWorldPos: where its ray left, but through a shiny
      // leaf; the place the shift's Jacobian and joint start at too:
      // HybridShift.hlsli:80-111) to the hit's own point, made again from the triangle: the traced ray to its last bits, with that
      // direction's lobe density (a shiny primary's throughput is multiplied below). A drawn triangle's ray leaves RayStart's step off that place
      // (3 mm at 200 m), as NVIDIA's leaves its own offset off the G-buffer's.
      RayDesc segment = ray;
      segment.Origin = RAB_GetSurfaceWorldPos(from);
      if (hit) {
        // precise: the kernels with and without the shine's code (PT_MATTE) give the same bits. Not `origin` itself: that turns the
        // moves' last bits in one of the two (test\tw_rt_pt part shine).
        precise const float3 to_hit = surface_point.position - PT_LEAVING_PLACE(from);
        payload.hit_distance = length(to_hit);
#if defined(PT_NRD)
        // The denoiser's distance: the pixel's own first ray's, of the first path whose first ray met something (spec:rtxdi@fdbd9b3:Samples/
        // FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:167-170, :220-223); the reuse rewrites it only behind a mirror (:88-91;
        // TemporalResampling.hlsl:78); behind one (PT_LOBES) it stays far here.
#if defined(MUTANT_LAST_DISTANCE)
        if (initial) user_data.nrd_distance = payload.hit_distance;
#else
        if (initial && (user_data.nrd_distance == PT_NRD_FAR || user_data.nrd_distance == 0.f)) user_data.nrd_distance = payload.hit_distance;
#endif
#endif
        segment.Direction = to_hit / max(payload.hit_distance, 1e-6f);
        ray_sample.outDirection = segment.Direction;
        if (shiny) {
          PtWeigh(from, ray_sample);
        } else {
          ray_sample.outPdf = RAB_SurfaceEvaluateBrdfPdf(from, segment.Direction);
          ray_sample.brdfTimesNoL = PtClearOfFace(from, segment.Direction) ? PtLobeColour(from) * ray_sample.outPdf : 0.f;
        }
        ctx.SetBrdfRaySample(ray_sample);
        if (!(payload.hit_distance > 0.f) || !ctx.ValidContinuationRayBrdfOverPdf()) break;
      }
      ctx.SetContinuationRay(segment);
      if (!ctx.AnalyzePathReconnectibilityBeforeTrace()) break;
    }
    if (shiny) ctx.MultiplyPathThroughput(ctx.GetContinuationRayBrdfOverPdf());
#if defined(PT_BODY_POINTS)
    // The surface this ray left is the path's kept point: the light arrives there from the ray's way (the condition under which the
    // library keeps its odds: PT\InitialSamplingPathTracerContext.hlsli:95-97).
    if (ctx.GetRcVertexLength() == ctx.GetBounceDepth() - 1u) {
      pt_main_arriving = OctahedralEncode(ray.Direction);
#if defined(PT_POINT_VALUES)
      const MaterialSlot point_slot = PtSlotOf(from);
      pt_main_value = SlotValue(point_slot, from.view_direction, OctahedralDecode(pt_main_arriving));
      pt_main_chance = SlotDensity(point_slot, from.view_direction, OctahedralDecode(pt_main_arriving));
      pt_main_shine_drawn = ray_sample.properties.IsSpecular();
#else
      pt_main_share = RAB_SurfaceEvaluateBrdfPdf(from, OctahedralDecode(pt_main_arriving));
#endif
    }
#endif
    ctx.SetTraceResult(payload);
    if (!hit) {
      SER_CHECK(0u)
#if defined(MUTANT_PSR_SKY_RECORD)
      user_data.psr.recorded = user_data.psr.enabled && user_data.psr.active;  // tests only
#endif
      ctx.RecordPathRadianceMiss(random.initialRandomSamplerState);
#if defined(PATH_PROBE)
      if (ProbeFurnace()) {
        probe_left = probe_grazed ? 2u : 1u;  // the furnace's box left: ProbeTexel drops the ray (PathRadiance's)
        break;
      }
#endif
      // The primary's sky is a path's only where the frame's direct light does not bring it. A replay takes it for a draw too sharp to be
      // joined, whose path ends here (Falcor@759aad0:Source/Modules/ReSTIRPathTracing/PathTracer.slang:799-843); a draw that would be
      // joined can not come from such a path.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/
      // RAB_PathTracer.hlsli:425-439; UserInterface.cpp:360 (off there: its ReSTIR DI samples the sky).
      // The shine's sky comes with the paths wherever no direct light brings it, a mirror's always (:425-452).
      if (primary && !(PT_FIRST_SKY || mirrored || (shiny && !PT_DIRECT_SKY))) break;
      if (primary && !initial && (ctx.IsLastVertexRough() || ctx.GetMaxPathBounce() != ctx.GetBounceDepth())) break;
      // Every surface's matte sky from one place in the program, the first ray's (whole, by the ray itself) and a later one's.
      // The surface's pick may bring a later one's too, so the ray has its share of it, but for a mirror's draw, which no pick makes. By the
      // direction that the library's vertex gives back (RecordEnvironmentMapLightSample's sum, then its record), as a kept sky is asked.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:542-547,
      // RAB_MISCallbacks.hlsli:107-108; spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/InitialSamplingPathTracerContext.hlsli:270-271.
      precise const float3 vertex = GlobalPlace(EyePlace(RAB_GetSurfaceWorldPos(from) + RAB_DISTANT_LIGHT_DISTANCE * ray.Direction));
      const float3 direction = primary ? ray.Direction : PtSkyVertexDirection(vertex, from);
      // Grass near the start blocks the first ray's skies (EscapedSky's rule), both of a shiny surface.
      const bool open = !primary || !PT_AMBIENT_SKY || FirstSkyOpen(ray.Origin, PT_SKY_DIRECTION(ray.Direction), ray.TMax, ray.TMin);
      float3 sky = 0.f;
#if defined(RT_HIT_MATERIALS)
      if (PT_FROM_WATER(from)) {
        sky = PtSkyBehindWater(from, ray.Direction) * PtWaterLeft(from, ray.Direction, ray.TMax);
      } else if (!primary && mirrored) {
#if defined(MUTANT_SLOT_SKY_DOME)
        sky = PtDome(from.normal, direction);  // tests only
#else
        sky = PT_SHINE_SKY(PT_LEAVING_PLACE(from), ray.Direction, false) * PtWaterLeft(from, ray.Direction, ray.TMax);
#endif
      } else
#endif
      if (!shiny || PT_FIRST_SKY) {
        sky = PtSkyToward(from, direction);
      }
      if (shiny) {
        float3 matte_sky;
        PtSkies(from, ray.Direction, sky, matte_sky, sky);
        if (mirrored) {
#if defined(RT_HIT_MATERIALS)
          // A mirror's ray goes farther than the player's Range, and so does the water it may cross.
          sky = PT_SHINE_SKY(PT_LEAVING_PLACE(from), ray.Direction, primary) * PtWaterLeft(from, ray.Direction, ray.TMax);
#else
          if (PT_DIRECT_SKY) sky = PT_SHINE_SKY(PT_LEAVING_PLACE(from), ray.Direction, primary);
#endif
        } else {
          const PtShares shares = PtSharesOf(from, PtLobesOf(from), ray.Direction);
          const float3 both = shares.matte + shares.shine;
          sky = select(both > 0.f, (shares.matte * matte_sky + shares.shine * sky) / both, 0.f);
        }
#if defined(MUTANT_BRIDGE_PATHRADIANCE_SKY)
      } else if (primary) {
        if (MUTANT_LIVE) sky *= 1.001f;  // as EscapedSky's
#endif
      } else if (!primary) {
#if defined(MUTANT_WATER_LEAVING_PART) && defined(RT_HIT_MATERIALS)
        if (!mirrored || PT_FROM_WATER(from)) sky = PtLeavingPart(sky, direction, ray_sample.outPdf);  // tests only: the share of a ray that a pick stands beside
#else
        if (!mirrored) sky = PtLeavingPart(sky, direction, ray_sample.outPdf);
#endif
#if defined(PT_LAB_IDENTITY)
        if (initial) pt_drawn_chance = PtSkyChance(direction);
#endif
#if defined(MUTANT_SKY_MIPS)
        sky *= SkyLight(direction, KeptShade(), EnvMip(ctx.GetBounceDepth() - 1u)) / SkyLight(direction, KeptShade(), 0.f);  // tests only: the hybrid's MIPs
#endif
      }
      sky *= suffix_left;
#if (defined(PT_NRD) || (defined(PT_INITIAL_PASS) && !defined(PT_MATTE))) && !defined(MUTANT_GRASS_FAR)
      // Grass stopped the first ray (FirstSkyOpen), so the denoiser hears how far that grass is, as of the ambient light's rays
      // (rt_trace.cs_6_5.hlsl); until every ray meets grass (OP-267) [NV: NRD 8f54396 README.md:513 "`hitT` must approach `0` at contact
      // points", :516; DLSS-RR Integration Guide 310.9.16 3.4.9: "distance between the Specular Ray Origin and Hit Point", 65504 is the sky's].
#if defined(PT_NRD)
#define NRD_ASKS (!mirrored && (user_data.nrd_distance == PT_NRD_FAR || user_data.nrd_distance == 0.f))
#else
#define NRD_ASKS false
#endif
      if (primary && initial && !open && (NRD_ASKS || PT_SHINE_ON)) {
        RayDesc grass_ray = ray;
        grass_ray.TMax = min(ray.TMax, GRASS_AMBIENT_RANGE);
        TRACE_TESTED(grass_query, RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, grass_ray, scene_ray_flags, GRASS_STILL)
        if (grass_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
#if !defined(MUTANT_GRASS_FAR_SHINE)  // tests only: Ray Reconstruction hears the sky's
          user_data.first_distance = grass_query.CommittedRayT();
#endif
#if defined(PT_NRD)
          if (NRD_ASKS) user_data.nrd_distance = grass_query.CommittedRayT();
#endif
        }
      }
#undef NRD_ASKS
#endif
#if defined(PT_PICTURE_KEPT)
      if (open && lone && user_data.psr.enabled) user_data.psr.sky = ctx.GetPathThroughput() * sky;
#endif
      if (open && any(sky > 0.f)) {
#if defined(PT_BODY_POINTS)
        if (ctx.RecordEnvironmentMapLightSample(sky, from, random.initialRandomSamplerState)) {
          pt_named_arriving = pt_main_arriving;
#if defined(PT_POINT_VALUES)
          pt_named_value = pt_main_value;
          pt_named_shine_drawn = pt_main_shine_drawn;
          pt_named_crossed = pt_water_depth > ctx.GetSelectedRcVertexLength();
          if (ctx.GetSelectedRcVertexLength() == ctx.GetSelectedPathLength() - 1u) {
            pt_named_value = PtPointValue(from, OctahedralDecode(pt_main_arriving), PT_SKY_LIGHT, true);
          }
#else
          pt_named_share = pt_main_share;
#endif
#if PT_BODY_POINTS == 3
          pt_named_light = PT_SKY_LIGHT;
          pt_named_odds = PtOddsPast(1.f);
#endif
        }
#else
        ctx.RecordEnvironmentMapLightSample(sky, from, random.initialRandomSamplerState);
#endif
        // The library's own sky call leaves a replay's first ray out (its sample never has one: UserInterface.cpp:360), this one adds the
        // light a replayed path ends at (HybridShiftPathTracerContext.hlsli:183-196).
#if defined(MUTANT_SHINE_SKY_REPLAY_2)
        if (!initial) sky *= 2.f;  // tests only
#endif
        if (primary && !initial) ctx.RecordEmissiveLightSample(sky, from, random.initialRandomSamplerState);
      }
      break;
    }
    // The haze on this part: its own light with the path's weight so far, then all behind it dims [NV: dx12_forest_ray_tracing
    // raytrace_beauty_gi.rgen.hlsl:1191-1206]. Between the shift's own two points, as RAB_GetPTSampleTargetPdfForSurface asks it.
#if defined(RT_HIT_MATERIALS)
    // The water on it, between the same two points: behind the haze's light, or on a way up before it [NV: dxvk-remix a437ee8 integrator_indirect.slangh:388-393].
    const float3 way = surface_point.position - PT_LEAVING_PLACE(from);
    const float way_length = max(length(way), 1e-6f);
    // A part that ends at water has none on it: above there is air, below it the way up is free. But from a first sheet to a second one behind it, and the
    // campaign's fog of war.
    float3 water_left = 1.f;
    bool crossed = met_water;
    [branch] if (!met_water || PT_FROM_WATER(from)) {
      bool crossed_there;
      water_left = PtWaterCrossed(from, way / way_length, way_length, crossed_there);
      crossed = crossed || crossed_there;
    } else if (surface_point.face_normal.y > 0.f) {
#if !defined(MUTANT_WATER_IN_SIGHT)  // tests only
      water_left = WaterInSight(surface_point.position);  // of the sheet's light, as the rays without reuse (CrossSheet)
#endif
    }
    way_crossed_water = crossed || (!primary && way_crossed_water);
#endif
    if ((path_flags & PATH_REFLECT_FOG) != 0u) {
      const FogOnWay fog = FogBetween(PT_LEAVING_PLACE(from), surface_point.position, primary);
      if (initial) {
#if defined(RT_HIT_MATERIALS)
        const float3 own = ctx.GetPathThroughput() * suffix_left * fog.light * ((way.y > 0.f) ? water_left : 1.f);
#else
        const float3 own = ctx.GetPathThroughput() * suffix_left * fog.light;
#endif
#if defined(PT_MATTE)
        user_data.haze_matte += own;
#else
        if (primary) PtHazeShares(from, ray_sample.outDirection, mirrored, haze_matte_share, haze_shine_share);
        user_data.haze_matte += own * haze_matte_share;
        user_data.haze_shine += own * haze_shine_share;
#endif
      }
      // Up to the kept point the dimming is the pixel's own and never stored; past it, it belongs to the light the reservoir keeps. A
      // replay walks only parts before the kept point, and its context answers 0 for that point's length [NV: RTXDI-Library
      // Include\Rtxdi\PT\HybridShiftPathTracerContext.hlsli:240-258, :329-332, :415-418]: always the pixel's own.
      if (initial && ctx.GetRcVertexLength() < ctx.GetBounceDepth()) {
        suffix_left *= fog.left;
      } else {
        ctx.MultiplyPathThroughput(fog.left);
      }
    }
#if defined(RT_HIT_MATERIALS)
    if (initial && ctx.GetRcVertexLength() < ctx.GetBounceDepth()) {
      suffix_left *= water_left;
    } else {
      ctx.MultiplyPathThroughput(water_left);
    }
#endif
    // The hit is read behind the primary's own draw and the miss, so that only what the path still asks for is held over the read: NVIDIA's
    // order, the trace's result kept, the miss left, then the surface loaded and the record made. A mirror's first draw is sharp: nothing between ends it.
    // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:526-548, :382, :263.
    // A replay that walks its path's whole length looks for the sky that path ended at: a surface there gives it no light and is no place to
    // join from (PT\HybridShiftPathTracerContext.hlsli:122-179, :188-201, the length :245), for no surface here shines by itself but the
    // tests' furnace. A hit that glows of its own takes this rule away.
#if defined(CONTROL_LAST_HIT_READ)
    const bool unlit_replay = false;  // tests only: a replay reads its last hit too
#elif defined(MUTANT_LAST_HIT_JOINED)
    const bool unlit_replay = !initial;  // tests only: also the one that is joined from its last hit
#else
    const bool unlit_replay = !initial && ctx.GetMaxPathBounce() == ctx.GetSelectedPathLength()
#if defined(PATH_PROBE) && !defined(MUTANT_LAST_HIT_FURNACE)
                              && !ProbeFurnace()
#endif
        ;
#endif
#if defined(RT_HIT_MATERIALS) && !defined(MUTANT_WATER_LATE_BUDGET)
    // Water takes its bounce from the mirrors' budget where it is met, before the last hit is asked, or the ray that brings the last lit surface's sky would
    // end at the sheet and every bed be too dark [NV: RTXPT 303b408 PathTracerHandleHit.hlsli:79-96: a crossing is none of the matte bounces].
    if (met_water && initial && mirror_budget > 0u) {
      --mirror_budget;
      ctx.SetMaxPathBounce((uint16_t)(ctx.GetMaxPathBounce() + 1u));
      ctx.SetMaxRcVertexLengthIfUnset((uint16_t)(ctx.GetRcVertexLength() + 1u));
    }
#endif
    // Asked at each place anew: held over the material's read it changed the order of the first pass' code, which has no replay.
#define LAST_HIT ((initial || unlit_replay) && ctx.GetBounceDepth() == ctx.GetMaxPathBounce())
    float3 sharp_colour = 0.f;
#if defined(RT_HIT_MATERIALS)
    HitMaterial material = (HitMaterial)0;  // values before the branch: dxc carries the last ones round the loop (R-1952)
    MaterialSlot hit_slot = (MaterialSlot)0;
#endif
    // What a sharp first ray meets is seen: the screen's colour where the screen shows that face [OURS OP-003: until R-2386 reads the hit's
    // texture as NVIDIA does], else, as everywhere, a cell's.
#if defined(RT_HIT_MATERIALS)
    // Not at a last hit, which lights nothing, but for the mirror's record.
#if defined(MUTANT_LAST_HIT_NO_RECORD)
    [branch] if (!LAST_HIT) {  // tests only
#else
    [branch] if (!LAST_HIT || (user_data.psr.enabled && user_data.psr.active)) {
#endif
      [branch] if (met_water) {
        // Flat [NV: RTX Remix documentation\WaterSimulation.md, "the other passes see flat water"], as smooth as the water's guide.
        const MaterialNormals normals = {surface_point.face_normal, surface_point.face_normal};
        hit_slot = MakeSlot(SLOT_SOLID, false, 0.f, WaterFaceOf(query.CommittedInstanceID() + query.CommittedGeometryIndex()).f0, 0.0300061f, 1.f, 0.f, 0.f, normals, -ray.Direction);
      } else {
      material = PT_READ_HIT_MATERIAL(query, surface_point, ray.Direction, cone);
      BendHitNormal(material, -ray.Direction);
      hit_slot = SlotOf(material, PT_HIT_FLAGS(query), -ray.Direction);
      }
      shineless = (g_Const.flags & PT_NO_CAUSTICS) != 0u && matte_before && !hit_slot.plain && !met_water && hit_slot.roughness <= PT_CAUSTIC_ROUGHNESS;
      if (shineless) SlotWithoutShine(hit_slot);
    }
    sharp_colour = hit_slot.base;
#else
    if (sharp) sharp_colour = HitColour(surface_point.position, surface_point.face_normal);
#endif
#if defined(PT_BODY_POINTS)
    // The hit as a triangle of its body: a new path's kept point, and with last frame's tables what a mirror shows. A flat soldier's box is no body: it
    // turns with every ray and stands in no table of last frame's. Nor does a rope: the point stays a place in the world [NV: RTXDI, a path's points are places].
    uint4 hit_body = 0u;
#if PT_BODY_POINTS == 3
    [branch] if ((initial || (user_data.psr.enabled && user_data.psr.active)) && HIT_CARD(query) == NO_CARD && !IsRope(query.CommittedInstanceID() + query.CommittedGeometryIndex())) {
#else
    if (initial && HIT_CARD(query) == NO_CARD && !IsRope(query.CommittedInstanceID() + query.CommittedGeometryIndex())) {
#endif
      const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      const uint first_cluster = body_map.Load(BODY_MAP_FIRST_CLUSTER_RECORD);
      const uint w = PT_BODY_MOVES | (surface_point.turned ? PT_BODY_BACK : 0u);
      const uint barycentrics = BodyBarycentrics(query.CommittedTriangleBarycentrics());
      if (record >= first_cluster) {
        const uint number = BODY_CLUSTER | (record - first_cluster);
        if (PT_BODY_POINTS == 2 || BodyLast(number) != BODY_STILL) hit_body = uint4(number, query.CommittedPrimitiveIndex(), barycentrics, w);
#if PT_BODY_POINTS == 3
      } else if (query.CommittedGeometryIndex() < PT_BODY_GEOMETRIES) {
        hit_body = uint4(query.CommittedInstanceIndex(), records[record].y + query.CommittedPrimitiveIndex() - records[query.CommittedInstanceID()].y, barycentrics,
                         w | (query.CommittedGeometryIndex() << 8));
        // A geometry whose triangles lie before its instance's first has no number in the mesh (below 0, the top bits are the draw's):
        // the point stays a place in the world.
        if ((hit_body.y >> 28) != 0u) hit_body = 0u;
      }
#if defined(RT_HIT_MATERIALS)
      if (met_water) hit_body = 0u;  // nor is a sheet of water one
#endif
#else
      } else if (PT_BODY_POINTS == 2 || query.CommittedInstanceIndex() >= body_map.Load(BODY_MAP_FIRST_PLACED)) {
        // The triangle in the whole mesh: the instance's records follow each other, a geometry each.
        hit_body = uint4(query.CommittedInstanceIndex(), records[record].y + query.CommittedPrimitiveIndex() - records[query.CommittedInstanceID()].y, barycentrics, w);
      }
#endif
    }
#endif
    if (user_data.psr.enabled && user_data.psr.active) {
      // As soon as the hit is known, whether the path goes on or not: the record is the pixel's picture, not the path's.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:208-246, called while the hit is loaded
      // (RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:263).
      user_data.psr.length += payload.hit_distance;
#if defined(RT_HIT_MATERIALS)
      // A first surface's mirror stands about its shine's normal, a path's about its own (SlotDraw): that one has no `shine_normal`.
      const float3 turned_by = primary ? from.shine_normal : from.normal;
#else
      const float3 turned_by = from.shine_normal;
#endif
      user_data.psr.mirror = mul(user_data.psr.mirror, float3x3(float3(1.f, 0.f, 0.f) - 2.f * turned_by.x * turned_by,
                                                                float3(0.f, 1.f, 0.f) - 2.f * turned_by.y * turned_by,
                                                                float3(0.f, 0.f, 1.f) - 2.f * turned_by.z * turned_by));
#if defined(PT_BODY_POINTS) && PT_BODY_POINTS == 3
      // What the mirrors show moved by itself: its step in the world as they turn it.
      // src: PSRUtils.hlsli:229-240; the order of the product RTXPT's, as the matrix's own (PathTracerDenoisingLayersHandleHit.hlsli:78, :286-288).
      user_data.psr.moved = 0.f;
      [branch] if (hit_body.w != 0u) {
#if defined(MUTANT_PSR_STEP_UNTURNED)
        user_data.psr.moved = BodyStep(hit_body.xyz, (hit_body.w >> 8) & 0xFFu);  // tests only: as if no mirror turned it
#else
        user_data.psr.moved = mul(user_data.psr.mirror, BodyStep(hit_body.xyz, (hit_body.w >> 8) & 0xFFu));
#endif
      }
#endif
      // What a mirror shows is matte without the hits' materials: with them the hit's own shading normal, colour, roughness and F0, and no
      // Russian roulette while `active` (RAB_PathTracer.hlsli:64-67, :474).
      user_data.psr.roughness = 1.f;
      user_data.psr.specular_albedo = 0u;
#if defined(RT_HIT_MATERIALS)
#if defined(MUTANT_SLOT_RECORD_BARE)
      user_data.psr.normal = mul(user_data.psr.mirror, surface_point.face_normal);  // tests only: the record as if no material were read, the path as it is
      sharp_colour = HitColour(surface_point.position, surface_point.face_normal);
#else
      user_data.psr.normal = mul(user_data.psr.mirror, hit_slot.normal);
      if (slot_unified && !hit_slot.plain) {
#if !defined(MUTANT_SLOT_RECORD_WHOLE)
        // Without MaterialConvert's division, as a first surface's guide [NV: FullSample PT\PSRUtils.hlsli:243, the material's diffuseAlbedo].
        sharp_colour *= 1.f - min(max(hit_slot.f0.r, max(hit_slot.f0.g, hit_slot.f0.b)), MATERIAL_DIELECTRIC);
#endif
        user_data.psr.roughness = hit_slot.roughness;
#if defined(PT_PSR_LIGHT)
        const uint3 specular = uint3(saturate(hit_slot.f0) * float3(2047.f, 2047.f, 1023.f) + 0.5f);  // [NV: PSRUtils.hlsli:244]
#else
        const uint3 specular = uint3(saturate(RrSpecularAlbedo(hit_slot.f0, hit_slot.roughness, dot(hit_slot.normal, -ray.Direction))) * float3(2047.f, 2047.f, 1023.f) + 0.5f);
#endif
        user_data.psr.specular_albedo = specular.r | (specular.g << 11) | (specular.b << 22);
      }
#endif
#if defined(PT_PICTURE_KEPT)
      if (lone) {
#if !defined(MUTANT_SLOT_FIRST_MIRROR)  // tests only: the first mirror asked alone, so that the stone's own draw decides what stands
        lone = hit_slot.mirror && hit_slot.matte <= 1e-5f && !met_water;
        if (!lone)
#endif
        {
          PT_PICTURE_STORE = float4(user_data.psr.normal, user_data.psr.length);
        }
      }
#endif
#else
      user_data.psr.normal = mul(user_data.psr.mirror, surface_point.face_normal);
#endif
#if defined(MUTANT_PSR_OWN_COLOUR)
      const uint3 colour = uint3(saturate(from.albedo) * float3(2047.f, 2047.f, 1023.f) + 0.5f);  // tests only: the mirror's own
#else
      const uint3 colour = uint3(saturate(sharp_colour) * float3(2047.f, 2047.f, 1023.f) + 0.5f);
#endif
      user_data.psr.albedo = colour.r | (colour.g << 11) | (colour.b << 22);
      user_data.psr.recorded = true;
    }
    // The initial path's last ray brings only a sky: its context takes no light vertex past the last bounce
    // (InitialSamplingPathTracerContext.hlsli:203), and no next ray starts at its hit; nor at such a replay's (unlit_replay).
#if defined(MUTANT_LAST_HIT_LIT)
    if (LAST_HIT && !initial) ctx.RecordEmissiveLightSample(1.f, from, random.initialRandomSamplerState);  // tests only: shows that a test has such hits
#endif
    if (LAST_HIT) {
      SER_CHECK(2u)
      break;
    }
#undef LAST_HIT
    RAB_Surface surface = RAB_EmptySurface();
    surface.position = surface_point.position;
    surface.origin = LeavingOrigin(surface_point.position, surface_point.face_normal, surface_point.error_scale);
    surface.behind = LeavingOrigin(surface_point.position, -surface_point.face_normal, surface_point.error_scale);
#if defined(MUTANT_BRIDGE_START_1MM)
    // tests only (R-1947 section 6, C2): both starts max(1 mm, ten of NVIDIA's own offsets) further off the surface.
    const float stored_scale = asfloat((asuint(surface_point.error_scale) + 0xFFFFu) & 0xFFFF0000u);
    const float3 further = surface_point.face_normal * max(0.001f, 10.f * max(1.f / 1024.f, stored_scale) * (4.f / 8388608.f));
    surface.origin += further;
    surface.behind -= further;
#endif
#if defined(MUTANT_START_SCALE_10)
    // tests only: a start scale ten times too large, which a bound taken from the start's own function would follow.
    surface.origin = LeavingOrigin(surface_point.position, surface_point.face_normal, 10.f * surface_point.error_scale);
    surface.behind = LeavingOrigin(surface_point.position, -surface_point.face_normal, 10.f * surface_point.error_scale);
#endif
    // The triangle's own normal for both, as PathRadiance's hits (R-2365), but where the hit has a material: its shading normal, turned to the
    // ray, beside the triangle's [NV: RTXDI FullSample RtxdiApplicationBridge\PathTracer\RAB_PathTracer.hlsli:238-255].
#if defined(RT_HIT_MATERIALS)
    surface.normal = hit_slot.normal;
#else
    surface.normal = surface_point.face_normal;
#endif
    surface.face_normal = surface_point.face_normal;
    surface.view_direction = -ctx.GetContinuationRay().Direction;
    surface.face.soldier = HIT_CARD(query) + 1u;  // a flat soldier's hit: the rays that leave it pass over his card
#if defined(PATH_PROBE)
    if (ProbeFurnace()) {
      // K-U9-0's furnace (rt_pt_bridge_lab.hlsl sets probe_running): rt_path.hlsli PROBE_FURNACE's, every
      // surface albedo a emitting a x E (E = 1); no sky, sun, local lights or pass-through.
      surface.albedo = FurnaceAlbedo();
#if defined(RT_HIT_MATERIALS)
      surface.slot = SLOT_SOLID | PT_SLOT_PLAIN;
#endif
      ctx.RecordPathIntersection(surface);
      if (ctx.IsPathTerminated()) break;
      if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample(surface.albedo * suffix_left, from, random.initialRandomSamplerState);
      // The last furnace surface one below the module's maxBounceDepth (the initial context's: the unit rule's
      // mapping, which MUTANT_BRIDGE_DEPTH_M1 shortens): N = PATH_BOUNCES + 1 surfaces, PathRadiance's.
      // A replay ends at the surface its path did.
      if (ctx.GetBounceDepth() + (initial ? 1u : 0u) >= ctx.GetMaxPathBounce()) break;
      if (abs(dot(ray.Direction, surface.normal)) < PROBE_GRAZING) probe_grazed = true;
      ctx.IncreaseBounceDepth();
      continue;
    }
#endif
#if defined(RT_HIT_MATERIALS)
    // The slot's words: PtSlotOf makes it of them again.
    surface.transmittance = hit_slot.through;
    surface.albedo = hit_slot.base;
    surface.specular_f0 = hit_slot.f0;
    surface.roughness = hit_slot.roughness;
    surface.slot = PtSlotWord(hit_slot, material.opacity) | (shineless ? PT_SLOT_SHINELESS : 0u);
    [branch] if (met_water) {
      surface.slot = SLOT_SOLID | PT_SLOT_WATER;
      if (PT_FROM_WATER(from)) {
        // A second sheet behind the first is no second surface [NV: RTXPT 303b408 PathTracerHandleHit.hlsli:252-269, false hits]: the first one's words go on.
        surface.slot = from.slot | PT_SLOT_WATER_NEXT;
        surface.specular_f0 = from.specular_f0;
        surface.shine_plane = from.shine_plane;
        surface.transmittance = from.transmittance;
        surface.shine_normal = from.shine_normal;
        surface.albedo = from.albedo;
      } else {
        const Water water = WaterFaceOf(query.CommittedInstanceID() + query.CommittedGeometryIndex()).water;
        surface.shine_plane = water.loss;
        surface.transmittance = water.loss_way;
        // PtSkyBehindWater's words.
        surface.shine_normal = from.normal;
        surface.albedo = 0.f;
        if (!mirrored) {
          float3 matte = 1.f;
          float3 shine = 0.f;
          if (!primary) {
            SlotParts(PtSlotOf(from), from.view_direction, ray.Direction, matte, shine);
          } else if (shiny) {
            const PtShares shares = PtSharesOf(from, PtLobesOf(from), ray.Direction);
            matte = shares.matte;
            shine = shares.shine;
          }
          surface.albedo = select(matte + shine > 0.f, matte / (matte + shine), 0.f);
        }
#if defined(MUTANT_WATER_SKY_MATTE)
        surface.albedo = 1.f;  // tests only
#endif
        if (!primary || (PT_FIRST_SKY && !mirrored)) surface.slot |= PT_SLOT_WATER_MATTE;
        if (!primary || mirrored || (shiny && !PT_DIRECT_SKY)) surface.slot |= PT_SLOT_WATER_SHINE;
      }
    }
#else
    surface.transmittance = SurfaceTransmittance(COMMITTED_FLAGS(query));
    surface.albedo = sharp ? sharp_colour : HitAlbedo(surface.position, surface.normal);
#endif
#if defined(PT_BODY_POINTS)
    if (initial) surface.body = hit_body;
#if defined(PT_POINT_VALUES)
    if (initial && hit_body.w != 0u && matte_before) surface.body.w |= PT_BODY_AFTER_MATTE;
#endif
#endif
    ctx.RecordPathIntersection(surface);
    if (ctx.IsPathTerminated()) break;
    if (ctx.ShouldSampleNee()) {
      // The context's copy, its normal normalized once more: the surface a shift reads back for the same light.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:407.
      surface = ctx.GetIntersectionSurface();
#if defined(RT_HIT_MATERIALS)
      // A mirror that has no other lobe gives no light sample back [NV: RTXPT PathTracerNEE.hlsli:326-341; FullSample takes none at any surface of
      // roughness under 0.04, RAB_PathTracer.hlsli:298-303: polished stone would lose its sun and torches].
      if (met_water || (hit_slot.mirror && hit_slot.matte <= 1e-5f)) {
        SER_CHECK(1u)
        ctx.IncreaseBounceDepth();
        continue;
      }
#endif
#if defined(PT_PSR_LIGHT)
      pt_light_taken = 0.f;
#endif
      PtPickLight(ctx, surface, suffix_left,
#if PT_BODY_POINTS == 3
                  path_numbers,
#endif
                  random.initialRandomSamplerState, random.initialCoherentRandomSamplerState);
#if defined(PT_PSR_LIGHT)
      // The way to that light where the mirrors show this very surface, else the path's own way on from the one they show.
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:248-262, called once the light is taken
      // (RtxdiApplicationBridge/PathTracer/RAB_PathTracer.hlsli:412-416).
      if (user_data.psr.enabled && pt_light_taken.w > 0.f) {
        const bool shown = user_data.psr.main_distance == 0.f;
        user_data.psr.light_distance = shown ? pt_light_taken.w : user_data.psr.main_distance;
        user_data.psr.light = shown ? PtPsrLight(user_data.psr, pt_light_taken.xyz) : user_data.psr.main_light;
      }
#endif
    }
    SER_CHECK(1u)
    ctx.IncreaseBounceDepth();
  }
#if defined(PT_PSR_LIGHT)
  // A path walked again: its own way, until the joint says another (PtPsrJoined) [NV: PSRUtils.hlsli:276-289; RAB_PathTracer.hlsli:555].
  if (user_data.psr.enabled && !initial) {
    user_data.psr.light_distance = user_data.psr.main_distance;
    user_data.psr.light = user_data.psr.main_light;
  }
#endif
#if defined(PT_POINT_VALUES)
  if (!initial) pt_cone = cone;
#endif
}

// Whether the path's light is the sky its first ray met: no surface here shines by itself, but the tests' furnace.
bool PtEndsInSky(RTXDI_PTReservoir reservoir) {
#if defined(PATH_PROBE)
  if (ProbeFurnace()) return false;
#endif
  return reservoir.pathLength == 2u;
}

// Where the pixel's picture was last frame: a mirror's is what it shows (PtPictureStands, PtPictureOf), else the surface's own.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/TemporalResampling.hlsl:35-42, ComputeSmoothedDuplicationMap.hlsl:48.
float3 PtShownMotion(uint2 pixel, RAB_Surface surface) {
#if defined(RT_HIT_MATERIALS)
  float3 normal, place;
  if (PtPictureOf(pixel, surface, normal, place)) {  // seen through standing mirrors, as PtStorePsr's
    const float last_depth = ClipOf(place, previous_view_projection).w;
    return (last_depth > 0.f) ? PtPointMotion(place, place, last_depth, ClipOf(place, view_projection).w) : 0.f;
  }
#elif defined(MUTANT_PSR_SEARCH_BY_DRAW)
  if (PtPsrStands(pixel)) return pt_psr_motion[pixel].xyz;  // tests only: FullSample's, every record
#elif !defined(MUTANT_PSR_SEARCH_NEVER)
  if (PtPictureStands(pixel, surface)) return pt_psr_motion[pixel].xyz;
#endif
  return PtMotion(pixel, surface.position, surface.view_depth);
}

// A path's record into the planes, for the pixel whose surface is `surface`, and Ray Reconstruction's hit distance with it: the whole way
// from the surface the depth shows. `stands`: the pixel has this frame's record already, whose motion and depth stay. FullSample takes both
// from the initial pass alone, and so does this one wherever that pass left them [OURS OP-440: a later pass gives them where none did,
// for they share the texel of the stamp]. Without -D PT_BODY_POINTS=3 what moves by itself behind a mirror counts as standing still.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:193-206, :229-240, :284-327; the hit distance: DLSS-RR
// Integration Guide 3.4.9 (FullSample hands none over).
void PtStorePsr(uint2 pixel, RAB_Surface surface, PtPsr psr, bool stands) {
  // Solid mirrors with the sky behind them keep it: the reuse walks the same ones.
  if (all(pt_psr_motion[pixel].yw == float2(PT_PSR_SOLID_SKY, -PT_PSR_STAMP))) return;
  pt_psr_normal[pixel] = float4(psr.normal, psr.roughness);
  pt_psr_albedo[pixel] = psr.albedo;
  pt_psr_specular[pixel] = psr.specular_albedo;
#if defined(PT_PSR_LIGHT)
  // The distance by every path that is kept, for it sets how wide NRD blurs; the direction but where a path has none (what glows seen by mirrors
  // alone) and an earlier pass gave one; the way to the seen surface, NRD's depth, as the motion below [NV: PSRUtils.hlsli:318-346].
  nrd_hit_distance[pixel] = max(psr.light_distance, 0.f);
  if (!stands || psr.light_distance > 0.f) pt_psr_light[pixel] = psr.light;
  if (!stands) specular_hit_distance[pixel] = psr.length;
#else
  specular_hit_distance[pixel] = psr.length;
#endif
#if defined(MUTANT_PSR_STANDS_NEVER)
  stands = false;  // tests only
#endif
  if (stands) return;
  const float3 picture = surface.position - psr.length * surface.view_direction;
  const float view_depth = ClipOf(picture, view_projection).w;
#if defined(PT_BODY_POINTS) && PT_BODY_POINTS == 3
#if defined(MUTANT_PSR_STEP_EYE)
  const float3 last_picture = picture + psr.moved + trace_step.xyz;  // tests only: the eye's step counted again
#else
  const float3 last_picture = picture + psr.moved;
#endif
#else
  const float3 last_picture = picture;
#endif
  const float4 clip = ClipOf(last_picture, previous_view_projection);
#if !defined(RT_HIT_MATERIALS)
  pt_psr_depth[pixel] = view_depth;
#endif
  pt_psr_motion[pixel] = float4((clip.w > 0.f) ? PtPointMotion(picture, last_picture, clip.w, view_depth) : 0.f, PT_PSR_STAMP);
}

#else
#error "ReSTIR PT's bridge: the unified mode's builds only (-D UNIFIED_PT)"
#endif  // UNIFIED_PT

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_
