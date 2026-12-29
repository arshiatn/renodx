/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's path tracing and reflections (rt_d3d12.hpp Paths, bridge v8; ported from Tales of Arise's rt_path.hlsli
// and rt_cache.hlsli, in metres): the light a ray brings back from the scene the addon captured.
// - The light leaving a surface a ray meets: the frame's light where the camera sees that surface now (the prepared
//   light, the Light Bounce's: one texel per bounce_scale x bounce_scale render pixels; with Path-Traced Ambient and the
//   game's sun light, of no view, its base colour lit by them: SeenDiffuseLight), else last frame's scene colour
//   where last frame saw it (the DLAA input, reprojected; only without the prepared light), else the world radiance cache's
//   (cells of 25 cm near the camera, doubling with the distance past 20 m, one per face a surface turns to; filled from the
//   prepared light every frame), else, for a surface nobody saw,
//   the sun through a shadow ray and the game's own lighting learned from the screen (light in shade, light the sun adds:
//   a line fitted each frame through light / base colour against the sun's visibility x N.L) times its base colour
//   (the cache's, from the G-buffer guides), and the path goes on from it (path_bounces surfaces past the first).
// - Path tracing (Light Bounce): cosine-weighted paths from each bounce texel; the Light Bounce's resolve, denoiser and
//   apply follow as with its screen-space trace (its texels: the light arriving, the distance from the camera).
// - Reflections: GGX samples of each pixel's lobe (a mirror ray for smooth surfaces) with the same paths; their light and
//   the share of samples that met a surface, accumulated over frames by world position; specular occlusion: the share
//   of its rays open within reflection_range on the surfaces no ray draws: cosine-weighted ones round the pixel's normal
//   (LIGHTS_OCCLUSION_NORMAL), else the lobe's.
// World units: metres, y up.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_

// When the MUTANT_BRIDGE_PATHRADIANCE_* controls below and in rt_sky.hlsli fire (tests only). MUTANT_BRIDGE_PROBE_ONLY (R-1953 M1: the K job's
// ref2_mut builds, R3 (b)): only on the probe's own paths (probe_running: the bridge in rt_pt_bridge_lab.hlsl after
// its PathTraceTexel, ProbeTexel), never in a kernel without PATH_PROBE, so the radiance cache, the screen and light_kept
// stay u9_0's and only the bridge's own call can change its stream. probe_running is declared here for it (its home is the
// probe block below). Else (the bytes job's probe_mut builds, R3 (a)): always.
#if defined(MUTANT_BRIDGE_PROBE_ONLY) && defined(PATH_PROBE)
static bool probe_running = false;
#define MUTANT_LIVE probe_running
#elif defined(MUTANT_BRIDGE_PROBE_ONLY)
#define MUTANT_LIVE false
#else
#define MUTANT_LIVE true
#endif

// The Light Bounce's builds whose one ray also serves the shine of a pixel past the player's limit for reflection rays (PathTraceTexel, ReflectPixel
// `served`): one ray a texel, its hits with their own materials and light, nothing between the ray and the picture that is not the shine's too
// (samples shared with neighbours, NRD's own distances, the test rows).
#if defined(PATH_ROULETTE) && defined(PATH_ONE_SAMPLE) && defined(RT_HIT_MATERIALS) && !defined(SCREEN_ROUTE) && !defined(GI_RTXDI) && !defined(NRD_HIT_CLAMP) \
    && !defined(PATH_TEST_ROWS)
#define SHINE_FROM_BOUNCE
#if !defined(SMOKE_LIT)
#error SHINE_FROM_BOUNCE needs SMOKE_LIT: without it the haze comes after first_weight
#endif
#endif
// SHINE_DRAWN_LOBE (tests: a helper of its own, build.ps1 RENODX_TW_CONTROL_DEFINES): that ray's light goes to the one lobe that drew it, by the lobe's own
// weight over its chance, and the other lobe has none this frame. Without it both lobes are lit over their two densities mixed.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/BSDFs/BxDF.hlsli:853-916, her paths without a reservoir (SampleUI.h:163, :345: behind Ray
// Reconstruction); Rtxpt/Shaders/IntroSample/IndirectPathTracer.hlsl:57-87, :197-198, her hybrid; dxvk-remix a437ee8 integrate_nee.comp.slang:120-131.
#include "../material_id.hlsli"
#include "./rt_scene.hlsli"
#include "./rt_env.hlsli"
#include "./rt_lobe_normal.hlsli"
#include "./rt_lobe_material.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_sun_point.hlsli"
#include "./rt_checkerboard.hlsli"
#include "../rt_leg_fog.hlsli"
#include "./rt_water_facet.hlsli"

Texture2D<float3> light : register(t9);               // the prepared light (bounce texels; PATH_LIGHT_FINAL: the light buffer, render pixels)
Texture2D<float4> previous_color : register(t10);     // last frame's scene colour (render pixels)
Texture2D<float4> guide_normals : register(t12);      // world normals (x 0: none)
Texture2D<float4> guide_albedo : register(t13);       // diffuse albedo
Texture2D<float> guide_roughness : register(t14);
RWTexture2D<unorm float> traced_visibility : register(u0);  // this frame's ray-traced sun visibility
RWTexture2D<float4> bounce : register(u9);
RWBuffer<uint> cache_keys : register(u10);            // 0: empty
RWBuffer<float4> cache_radiance : register(u11);      // rgb, the frame it was last seen + 1 (0: never)
RWBuffer<uint> cache_sums : register(u12);            // this frame's r, g, b (CACHE_SCALE fixed point), count
RWBuffer<uint2> cache_albedo : register(u13);         // rgba8 base colour (a 255; 0: none, or carried over this frame), that frame + 1
RWBuffer<uint> light_fit : register(u14);             // count, x, x^2, y rgb, x y rgb, base colour rgb
#include "./rt_sky.hlsli"  // light_kept, u15, in its place among these: a kernel's list of resources keeps their order
RWTexture2D<float4> specular_accumulated : register(u16);
RWTexture2D<float4> specular_history : register(u17);
RWTexture2D<float2> specular_meta : register(u18);         // specular occlusion, frames
RWTexture2D<float2> specular_meta_history : register(u19);
RWTexture2D<float4> reflection : register(u20);            // out: reflected light, the share of samples that met a surface
RWTexture2D<unorm float> specular_occlusion : register(u21);
RWTexture2D<float> specular_open : register(u96);          // the same output where it is R16_FLOAT (a host with the environment): StoreOpen
RWTexture2D<float> specular_hit_distance : register(u31);  // out (PATH_RAW): Ray Reconstruction's guide, metres
RWTexture2D<float> nrd_hit_distance : register(u44);       // out (PATH_NRD, the Light Bounce's): NRD_HIT_CLAMP compressed, else metres
#if defined(NRD_HIT_CLAMP)
// out (PATH_NRD, the Light Bounce's; null without NRD's SH mode): the mean of the paths' first directions, in its IN_DIFF_SH1
// until the front packs it [NV: NRD README.md:347 "diffDirection += ray1", :375].
RWTexture2D<float4> nrd_direction : register(u119);
#endif
RWTexture2D<float4> nrd_reflection : register(u50);        // out (PATH_NRD, the reflections'): light x the share that met, metres
// PATH_REFLECT_ENVIRONMENT: the cube the game's reflection pass reads, this frame's copy, and the mean weight of a lobe's
// samples (rt_lobe_weight.py).
TextureCube<float4> environment : register(t19);  // a: how much of the bare sky (fog_sky) is seen past the clouds (SkyThroughFog)
TextureCubeArray<float3> fog_sky : register(t34);  // the cube the game's fog reads (Attila; null: none sent)
#if !defined(UNIFIED_PT)  // rt_pt_common.hlsli's there
Texture2D<unorm float4> specular_f0_guide : register(t35);  // dlaa_bridge.h Shared::specular_f0
#endif
// What the Light Bounce's ray of a pixel past the limit left for that pixel's shine (shine_kept), its light in `bounce`. x: its direction
// (OctahedralEncode); y, two halves: the factor that makes the light over the ray's density from what is stored, pi / cosine where it met a
// surface, -1 / density where it met nothing (the light is then the reflections' own sky); and the length of the shine's ray, 0 where the
// matte lobe drew it, 65504 into the sky. y 0: no such ray at this pixel.
// SHINE_DRAWN_LOBE's words: the shine's own light, whole, where its ray met a surface (three halves: x, then y's low one; `bounce` holds the matte lobe's
// alone), y's high half that ray's length, 0 where the matte lobe drew the ray, its top bit set for every pixel that sent one. Into the open the length is
// 65504, x the direction and y's low half the shine's chance: that light is the reflections' own sky. [OURS OP-681: 8 bytes, where NVIDIA's hybrid has a
// texture for each lobe: the game takes the bounce before the reflections run, and the reflections have a sky of their own.]
#if defined(REFLECT_WHOLE_FORM) || defined(SHINE_FROM_BOUNCE)
RWTexture2D<uint2> shine_sample : register(u194);
#endif
// LOBE_SHARES: both numbers of the table are read (LobeShares), where a surface's matte light and its shine share the light: the unified
// path tracer's builds with the shine's code, and the reference, which stands for either (rt_reference.hlsli).
#if defined(UNIFIED_PT) && !defined(PT_MATTE)
#define LOBE_SHARES
#endif
#if defined(LOBE_SHARES)
Texture2D<unorm float2> reflect_lobe_weight : register(t20);
#else
Texture2D<unorm float> reflect_lobe_weight : register(t20);
#endif
#if !defined(NRD_SAMPLER_ARMS)  // rt_nrd_sampler.hlsli's there
#endif
// ReSTIR GI (Ouyang et al. 2021, "ReSTIR GI: Path Resampling for Real-Time Path Tracing"): each bounce texel's paths
// become a reservoir of one surface their first rays met (its position, normal and the light leaving it toward the
// texel), merged with last frame's at the same surface (PathTraceTexel), then with neighbours' (ReuseTexel, which
// writes the bounce). Two sets, this frame's at PATH_REUSE_PARITY. As kajiya's ReSTIR GI (Embark Studios, MIT / Apache
// 2.0; compared, not copied): W clamped against fireflies, last frame's reservoir only on a surface facing the same way,
// and every third frame its sample re-checked (still in view, its light now): changed light shortens the history.
#include "./rt_reuse_bits.h"  // RT_RESERVOIR_COMPACT; reuse_tests' bits (RENODX_TW_REUSE_*, rt_d3d12.hpp)
// RT_RESERVOIR_COMPACT (G4): the position's bits, f16 sqrt(W) (W past f16's 65504 kept) | M; the light RGB9E5, its
// normal | the texel's (8 + 8 octahedral, SNORM). A non-finite light or W is stored empty (W 0, M 0), never as a bright
// or huge sample. rec_scan finds such values in a play of the 32-byte layout, where they reach the bounce. M: samples.w
// >> 16 (G4), data.y >> 16 (32-byte): M its low 10 bits, the age the top 6 (the mode's Basic twins write it: RESERVOIR_AGE;
// every other build stores M <= 20 x 16 + 16 = 336 (GI) or 20 + 1 (Own ReSTIR) with age 0, so its mask is exact there).
// Every load masks M (coord 12-11, Option B): the hybrid's first frame after the mode reads the mode's M, not M | age
// << 10. CONTROL_RESERVOIR_M_UNMASKED (tests): the load before the mask, the hybrid's byte proof (its headers == the
// parent's). ReflectReservoirTexel's early return writes only that texture.
#if RT_RESERVOIR_COMPACT
typedef uint4 ReservoirPoint;
typedef uint2 ReservoirData;
#else
typedef float4 ReservoirPoint;
typedef uint4 ReservoirData;
#endif
RWTexture2D<ReservoirPoint> reuse_samples[2] : register(u23);  // the surface's position, W (its unbiased contribution weight)
RWTexture2D<ReservoirData> reuse_data[2] : register(u25);      // its light (f16 r | g, b | M), its normal, the texel's (octahedral)
// This frame's surface of each bounce texel as PathTraceTexel found it (TexelSurface's), for ReuseTexel: its rays'
// origin (w: its depth; 0: the sky; THIS_SURFACE_ORIGIN) and its normal. Found again there for itself and five
// neighbours (StartPast's ray, the normal's and planarity's fetches each), they cost more than the reuse's own work
// (Nsight at 4K: 2.5 -> 1.5 ms). Every texel ReuseTexel reads holds this request's: its paths and its reuse dispatch the
// same bounce_width x bounce_height with the same constants (rt_d3d12.hpp), and no mode traces a part of them; one that
// would must write the texels it leaves out as the sky (w 0).
RWTexture2D<float4> surface_origin : register(u58);
RWTexture2D<float4> surface_normal : register(u59);
// F-T1K: the rays' origins kept a frame, two sets (this frame's at REUSE_SET, as the reservoirs; u86 is u58's texture,
// rt_d3d12.hpp SURFACE_ORIGINS), so the temporal shift reads the exact start its sample was made from (PathTraceTexel).
// THIS_SURFACE_ORIGIN is this frame's set. The temporal controls (CONTROL_TEMPORAL_U58: the one list of them) keep the
// origins at u58 alone, this frame's only, as before F-T1K.
#if defined(CONTROL_TEMPORAL_NO_SHIFT) || defined(CONTROL_TEMPORAL_OWN_OFFSET) || defined(CONTROL_TEMPORAL_REBUILT_START)
#define CONTROL_TEMPORAL_U58
#endif
#if defined(CONTROL_TEMPORAL_U58)
#define THIS_SURFACE_ORIGIN surface_origin
#else
RWTexture2D<float4> surface_origins[2] : register(u86);
#define THIS_SURFACE_ORIGIN surface_origins[REUSE_SET]
#endif
// Own ReSTIR (Reflection Reuse): the reflections' own reservoirs at half the render pixels (ReflectReservoirTexel), laid
// out as ReSTIR GI's; two sets, this frame's at PATH_REFLECT_PARITY.
RWTexture2D<ReservoirPoint> reflect_samples[2] : register(u36);
RWTexture2D<ReservoirData> reflect_data[2] : register(u38);
// Path-Traced Ambient's own sky (helpers 107 on): the sky a bounce texel's paths brought (rgb, w 1; 0: none), two sets, the
// paths' at PATH_SKY_PARITY, the other's the last paths' (PATH_SKY_HISTORY: valid at these texels).
RWTexture2D<float4> own_sky[2] : register(u54);

static const uint PATH_TRACING = 1u;          // the bounce texels' light path traced
static const uint PATH_REFLECTIONS = 2u;
static const uint PATH_SPECULAR_OCCLUSION = 4u;
static const uint PATH_HISTORY_VALID = 8u;    // last frame's colour and positions are last frame's
static const uint PATH_CACHE_VALID = 16u;     // the radiance cache has been filled
static const uint PATH_SPECULAR_HISTORY = 32u;
static const uint PATH_GUIDES = 64u;          // the G-buffer guides hold this frame's
static const uint PATH_SUN_TRACED = 128u;     // traced_visibility is this frame's
static const uint PATH_LIGHT = 256u;          // the prepared light is this frame's
static const uint PATH_RAW = 512u;            // Ray Reconstruction denoises the reflections: their hit distance for it
static const uint PATH_REUSE = 1024u;         // ReSTIR GI
static const uint PATH_REUSE_HISTORY = 2048u; // last frame's reservoirs are last frame's
static const uint PATH_REUSE_PARITY = 4096u;  // this frame's set: 1 (else 0)
#define REUSE_SET (((path_flags & PATH_REUSE_PARITY) != 0u) ? 1u : 0u)  // this frame's ReSTIR GI set
static const uint PATH_LOCAL_LIGHTS = 8192u;  // the local lights light the surfaces the screen never saw (b4, v11)
static const uint PATH_PERMUTE = 65536u;      // last frame's reservoir from a neighbour texel (Ray Reconstruction)
static const uint PATH_REFLECT_REUSE = 4194304u;  // the reflections resample ReSTIR GI's reservoirs (PATH_REUSE_PARITY: its set)
static const float REFLECT_REUSE_ALPHA = 0.09f;  // the lobes broad enough for the bounce's samples to land in
// The reservoir's weight in those lobes, the rays' 1 - it: RTXDI GI's final MIS at its kMISRoughness 0.3 (alpha 0.09), where
// the roughened BRDF is the true one, the initial sample's weight (1/2)^3 (RTXDI b67f61c FullSample GI/FinalShading.hlsl
// :30-42, :102-109).
static const float REFLECT_REUSE_SHARE = 0.875f;
static const uint PATH_REFLECT_OWN = 8388608u;          // Own ReSTIR: the reflections' own reservoirs
static const uint PATH_REFLECT_OWN_HISTORY = 16777216u; // last frame's are last frame's
static const uint PATH_REFLECT_PARITY = 33554432u;      // this frame's set: 1 (else 0)
static const uint PATH_LIGHT_FINAL = 67108864u;         // a reflections request's: `light` is the light buffer the game's pass reads
static const uint PATH_NRD = 268435456u;                // NVIDIA's REBLUR denoises this request's light (rt_nrd_front.hlsl)
static const uint PATH_SKY_APART = 134217728u;          // Own Sky Rays: Path-Traced AO's sky past the reservoirs
static const uint PATH_REFLECT_FOG = 16384u;            // the game's fog on every part of a path but the camera's own (FogBetween)
// A reflections request's: what this frame's reservoirs have in their light already, the smoke and the haze of the way that found it. Neither: the
// unified mode's; no haze: the Light Bounce had none (its PATH_TRACING and PATH_REUSE: another request's words).
static const uint PATH_REUSE_SMOKE = 1u;
static const uint PATH_REUSE_HAZE = 1024u;
static const uint PATH_REFLECT_STEADY = 32768u;         // Steadier Water Reflections (rt_reflect_filter.cs_6_5.hlsl)
// A reflections request's outputs are this frame's samples as they come: no history, no filter, no clamp after the pass
// (RT_REFLECTION_WHOLE under Ray Reconstruction, or with the environment under NRD). The Light Bounce's PATH_REUSE_HISTORY:
// another request's word.
static const uint PATH_REFLECT_WHOLE = 2048u;
// The whole form's code (PATH_REFLECT_WHOLE, PATH_REFLECT_ENVIRONMENT: NVIDIA's bounded cap, the environment in the rays,
// NRD's occlusion, the samples stored as they come) is only in the builds with REFLECT_WHOLE_FORM (build.ps1: each
// reflections stem's _whole twin), which rt_d3d12.hpp runs for such a request alone. Every other build compiles it out, so
// a host that asks neither runs the base's code: with it in, the pass's code grew (DXIL +424 lines) and cost that host
// +53 to +58 us at 4K on instruction-cache misses and spills alone (R-2322 Y13, d7hb M2).
#if defined(REFLECT_WHOLE_FORM)
static const bool REFLECT_WHOLE_BUILD = true;
#else
static const bool REFLECT_WHOLE_BUILD = false;
#endif
static const uint PATH_SKY_HISTORY = 131072u;  // own_sky's other set the last paths' (the trace's PATH_LIGHT_HISTORY: another request's word)
static const uint PATH_SKY_PARITY = 1048576u;  // the paths write own_sky's set 1, the other is read (else 0; the trace's PATH_TINT)
static const uint PATH_SUN_LIGHT = 2097152u;   // with PATH_KEEP_LIGHT: RT_PATH_SUN_LIGHT, SUN_LIGHT_TEXEL holds the game's sun light (the trace's PATH_TINT_GUIDES)
static const uint REFLECT_NEIGHBOURS = 4u;
static const float REFLECT_RADIUS = 12.f;  // half-resolution texels at roughness 1
static const float REFLECT_SHIFT = 1.f;    // a neighbour at most this x alpha x its sample's distance away
static const float REUSE_HISTORY = 20.f;      // last frame's samples at most this many times this frame's
static const float REUSE_W_CLAMP = 10.f;      // a sample's weight at most this many times one ray's (kajiya's RESTIR_RESERVOIR_W_CLAMP; the bounce's: W x cos / pi)
// X08 (fidelity restir_gi_sharc_fog.md G-1) CLOSED = KEEP: the bounce clamps stay (gl_ x08 11-28, 4K, R 8); not in the
// unified mode's Basic twins since R-1832 (no W clamp, RTXDI's form with its boiling filter: UNIFIED_BASIC_CLAMP).
// src: kajiya's RESTIR_RESERVOIR_W_CLAMP (REUSE_W_CLAMP's own line). Clamp off gives non-finite texels (235-289 a
// replicate) and +6267 % bounce luminance (0.479 -> 30.52).
// guard inert: Own ReSTIR's merge clamp (ReflectPixel) is NOT GATED: it cut nothing in the 4K job (reflection A/B
// +0.000000 +- 0.000049, A/A 0.007; harness only).
// Builds of their own (never in build.ps1; a lab stem swap): REUSE_W_CLAMP_OFF the clamp off (the history's
// ClampWeight, PathTraceTexel, and Own ReSTIR's merge ratio, ReflectPixel; the spatial one is off already,
// REUSE_TEST_SPATIAL_CLAMP's), REUSE_CLAMP_TRACE a one-frame trace of where it cuts: the bounce's w = 1 the history's
// clamp cut this texel's W, + 2 the spatial one would have (its distance from the camera's place; ReuseTexel),
// specular_meta's x = 1 where Own ReSTIR clamped a merge (0 else; its open share's place). The bounce's other parts and
// every other output as without it.
// W3 part 2's lab stems, the same way (each writes the bounce's w alone; one of these trace stems a build):
// REUSE_HISTORY_TRACE the bounce's w = 1 where SeenLastFrame accepted the texel's history (PATH_REUSE_HISTORY on), 0
// else (PathTraceTexel; ReuseTexel reads it into the bounce); NRD_HIT_TRACE the bounce's w = REBLUR's input hit
// distance (nrd_hit_distance, whichever pass wrote it; rt_nrd_finish.hlsl keeps the bounce's w, so the dumped bounce holds
// the value REBLUR read). NRD_HIT_CLAMP (the paths' builds that NRD's Light Bounce runs; R-2378, R-2808): PathTraceTexel's
// REBLUR_PATH_HIT compresses each ray's distance as REBLUR does (rt_bounce.cs_6_5.hlsl's the same), a miss 2; without it
// metres, a miss the range (the host says which to the front: rt_nrd_front.hlsl bounce_guides).
// REUSE_VALIDATION_PERIOD (Validate every n-th frame) takes a -D (-D REUSE_VALIDATION_PERIOD=1: every frame).
#if (defined(REUSE_CLAMP_TRACE) + defined(REUSE_HISTORY_TRACE) + defined(NRD_HIT_TRACE)) > 1
#error "REUSE_CLAMP_TRACE, REUSE_HISTORY_TRACE and NRD_HIT_TRACE each write the bounce's w: one a build"
#endif
#if !defined(REUSE_VALIDATION_PERIOD)
#define REUSE_VALIDATION_PERIOD 3u
#endif
// The suspects', G1's and Validate's bits (32-4096, 65536 up) are read only in their own builds (REUSE_TESTS: rt_path_tests, rt_reuse_tests; the
// host takes them while one is set). G1 Basic in every hybrid reuse build since R-1940 (REUSE_SUSPECTS below).
// Balanced ReSTIR Light (RT_PATH_REUSE_BALANCED):
// G1 Raytraced in the REUSE_BALANCED_RAYTRACED twins (rt_reuse*_balanced_raytraced: RT_PATH_REUSE_BALANCED_RAYTRACED),
// Validate's kept light read in the paths (the host sets it with the row); the other builds read none (0: the bits' code
// compiled out, the shipped code to the byte).
// UNIFIED_PT, here and below: "the mode" and "the mode's default" are these twins, which only the tests run since R-1865
// (rt_d3d12.hpp GiTwinTest); a player's unified mode is RTXDI's ReSTIR PT (rt_pt_*, rt_rtxdi_pt_bridge.hlsli).
// R-1812 (fbu3 S1, ATN + coord 12-11: NVIDIA's own default): the unified mode's GI twins correct their bias with RTXDI
// GI's Basic mode, its default for GI temporal, spatial and spatio-temporal (RTXDI-Library 3.2 Source\ReSTIRGI.cpp
// :38, :54, :71; RtxdiParameters.h :34, :36: 1 / M "very biased", Basic "MIS-like normalization but assume that every
// sample is visible"; Pairwise "not supported" for GI, ReSTIRGIParameters.h :39): W = the weights' sum x p_chosen /
// (target x the sum of p_k M_k), p_k the kept sample's target at technique k's receiver. A technique whose own sample
// fails the 0.1-10 Jacobian range is dropped (not merged, its M not counted: TemporalResampling.hlsli :151-154, :188;
// SpatialResampling.hlsli :106-109), and p_k has no Jacobian test (:190, :153): RTXDI's form (fqfx12b M4).
// ours: p_k is 0 where item 3's footprint cut, run backwards, says k could not deliver the sample. Temporal:
// PathTraceTexel's B6 form without its ray (GI\TemporalResampling.hlsli :182-210); spatial: ReuseTexel's G1 Basic
// (GI\SpatialResampling.hlsli :122-180). Under 1 / M the footprint cut was a bias: only the canonical technique
// delivers a sample inside r0 (weighted M_c / M_total: the contact / corner bounce darker), and the cut dropped the other
// technique (the light outside r0 higher, each cut restarting the history). So a footprint-cut sample merges with
// weight 0 and keeps its M (as RTXDI merges a neighbour whose target is 0: no drop, no restart), and Basic's sums count
// that M only where it could deliver. Raytraced (visibility rays) stays an arm (cost).
// The rest of RTXDI GI's default set is the mode's too (fqfx12b M1; REUSE_UNIFIED_OURS, an arm, keeps ours): the
// boiling filter at 0.2 (Source\ReSTIRGI.cpp :42-48; the host runs BoilTexel), history 8 and age 30 (:35-36; the
// temporal merge, RESERVOIR_AGE), the stored light kept, never relit (TemporalResampling.hlsli :172; the host's
// REUSE_TEST_VALIDATE_KEEP_LIGHT), and no W clamp (R-1832, below; GI\ has M caps only).
// Measured (rvfx12o / fqfx12 / fqfx12b, offline model tests\u3_offline.py, % of the bin's light inside r0): the cut's
// own handling is within 0.8 % (|z| <= 2.8 at 48 seeds; E1': Basic with the cut vs without it, J kept).
// ClampWeight on Basic's W
// (kajiya's, the form before R-1832): a sample only the canonical technique can deliver gets W up to (M_c + M_h) / M_c,
// ~21 one-ray weights at cap 20 (~9 at RTXDI's 8), the clamp allows 10: -2.6..-2.8 % at 100 m, -1.1 % at 300 m.
// RTXDI's J drop: the no-cut reference reads +3.0 % at the wall (100 m) with the backward J zero, -0.1 % without it.
// RTXDI FullSample's Jacobian rule in both merges (fqfx12c M4): a shift outside 0.1-10 dropped, a kept one's J clamped
// to 1/3-3 (Samples\FullSample\Shaders\LightingPasses\RtxdiApplicationBridge\RAB_SpatialHelpers.hlsli :37-47; the
// library lets the bridge clamp it, GI\SpatialResampling.hlsli :103-105). The non-Basic twins and the hybrid keep the
// range alone. Permutation sampling under Ray Reconstruction (PATH_PERMUTE, rt_d3d12.hpp) follows NVIDIA's DLSS-RR
// Integration Guide 310.9.16 section 3.5 ("Randomize the temporal reuse step"), not RTXDI GI's library default (off,
// Source\ReSTIRGI.cpp :34): the guide is written for the denoiser in use; without RR the mode has RTXDI's off. Its 2 x 2
// XOR form is [OURS] (at the history's load below).
// [OURS] kept, none of them in RTXDI GI's defaults (fqfx12c S3), each with its reason:
//  - the footprint cut: U3 item 3 (P26's ray-footprint criterion), this block;
//  - Validate's cuts and its invalidity cap: the history's sample re-traced every REUSE_VALIDATION_PERIOD frames, so
//    a moved occluder ends a history (kajiya's); RTXDI GI has no validation pass;
//  - one reprojected history texel, no fallback search (ReSTIRGI.cpp :33; GI\TemporalResampling.hlsli :69-133 tries 5
//    taps): under RR the texel is the permutation's partner, a search would pick around it; no A / B yet (Q-U3);
//  - normal 0.8 temporal / 0.9 spatial vs 0.6 (ReSTIRGI.cpp :37, :56) and 5 neighbours within 12 bounce texels vs 2
//    within 32 pixels (:53, :57): the hybrid's tests, kept so the mode's A / B against it isolates the estimator; no
//    A / B against RTXDI's yet (Q-U3);
//  - the spatial result is not fed back as the next frame's history (ReSTIRGI.cpp :207-213 feeds it): the temporal
//    store is the history and the spatial pass writes the bounce only (the hybrid's, one reservoir store a frame);
//    no A / B yet (Q-U3).
// R-1849 (ATN 12-11 16:09): the four's official forms as control defines, each measured against ours (K-U3 / NF
// picture, noise, NS cost; bars fx12_1211\STATE.md 'R-1849'); the official form becomes the default unless ours
// measures better beyond A / A. The mode's twins only (undefined in every other build, so its bytes stay); off, every
// twin's bytes are the parent's. [REF] each, its deviations named at its code:
//  1 UNIFIED_RTXDI_TEMPORAL_SEARCH: RTXDI GI's temporal search, 5 taps and the fallback (GI\TemporalResampling.hlsli
//    :57-133; Source\ReSTIRGI.cpp :33 enableFallbackSampling).
//  2 UNIFIED_RTXDI_THRESHOLDS: normal 0.6 temporal and spatial, 2 neighbours within 32 pixels (Source\ReSTIRGI.cpp :37,
//    :53, :56, :57; the depth threshold 0.1 is ours already, :31, :55).
//  3 UNIFIED_RTXDI_SPATIAL_FEEDBACK: the spatial result is the next frame's history (Source\ReSTIRGI.cpp :200-213,
//    TemporalAndSpatial: temporal 1 -> 0, spatial 0 -> 1, the next temporal reads 1): fixed roles, the temporal pass
//    (and the boiling filter) writes set 0, the spatial pass reads it and stores its result in set 1.
//  4 UNIFIED_RTXDI_PERMUTATION: RTXDI_ApplyPermutationSampling (Utils\ReservoirAddressing.hlsli :50-59), its number
//    JenkinsHash(frame) (Source\ReSTIRGI.cpp :151, :164).
#if !defined(UNIFIED_PT) || defined(REUSE_RTXDI)
#undef UNIFIED_RTXDI_TEMPORAL_SEARCH
#undef UNIFIED_RTXDI_THRESHOLDS
#undef UNIFIED_RTXDI_SPATIAL_FEEDBACK
#undef UNIFIED_RTXDI_PERMUTATION
#endif
#if (defined(UNIFIED_RTXDI_TEMPORAL_SEARCH) || defined(UNIFIED_RTXDI_PERMUTATION)) \
    && (defined(CONTROL_DUAL_MOTION_UNTESTED) || defined(CONTROL_HISTORY_NO_DEPTH))
#error "R-1849 arms 1 / 4 take the history's tests as RTXDI does: not with the untested-history controls"
#endif
#if defined(UNIFIED_RTXDI_SPATIAL_FEEDBACK)
// Arm 3's roles. A recording's load (RestoreResources) zeroes set 1, the arm's history: a loaded state starts without one.
#define RESERVOIR_OUT 0u
#define RESERVOIR_HISTORY 1u
#else
#define RESERVOIR_OUT set                // the temporal pass's output, the spatial pass's input
#define RESERVOIR_HISTORY (1u - set)     // last frame's output, the temporal pass's input
#endif
#if defined(UNIFIED_RTXDI_THRESHOLDS)
static const float HISTORY_NORMAL_MIN = 0.6f;
static const float NEIGHBOUR_NORMAL_MIN = 0.6f;
#else
#define HISTORY_NORMAL_MIN 0.8f
#define NEIGHBOUR_NORMAL_MIN 0.9f
#endif
#if defined(UNIFIED_RTXDI_TEMPORAL_SEARCH) || defined(UNIFIED_RTXDI_PERMUTATION)
#include "Rtxdi/RtxdiParameters.h"
#include "Rtxdi/Utils/Math.hlsli"
#include "Rtxdi/Utils/ReservoirAddressing.hlsli"
#endif
// Not in CONTROL_FOOTPRINT_OFF (the parent's twin bytes; but the host runs RTXDI GI's set, boiling filter and kept
// light, in every mode build: such a build reads the parent only with RENODX_TW_UNIFIED_OURS=1, the smoke's F1) nor
// in the colour-weight lab arms (UNIFIED_CW_V / _0: today's, 1 / M over the shares) nor in the temporal controls
// (CONTROL_TEMPORAL_U58: their reservoirs keep the parent's form, rvfx12o S4).
// MUTANT_FOOTPRINT_ONE_OVER_M: the form before R-1812 (cut = dropped, 1 / M), which must read darker inside r0
// (fx12_1211 tests\u3_offline.py's energy rows). CONTROL_BASIC_NO_FOOTPRINT (tests, fqfx12 S3): Basic kept, the cut's
// lines out (CONTROL_FOOTPRINT_OFF alone also falls back to 1 / M: two changes), the cut's own A / B under the mode's
// estimator. CONTROL_UNIFIED_GI_BASIC_DROP (tests): RTXDI GI's shift handling, the mode's default 0505450cd..d92aa069b
// (a neighbour or history whose own J leaves 0.1-10 dropped with its M, a kept J clamped to 1/3-3, p_k without J);
// with it, LAB_JACOBIAN_UNCLAMPED (tests, fqfx12d M2 item 4) keeps the 0.1-10 rule and takes the 1/3-3 clamp out.
// LAB_JACOBIAN_KEPT (R-1817's arm, its two changes) was removed: the default below has them (a -D of it is a no-op).
#if defined(CONTROL_BASIC_NO_FOOTPRINT)
#define CONTROL_FOOTPRINT_OFF
#endif
#if defined(UNIFIED_PT) && (!defined(CONTROL_FOOTPRINT_OFF) || defined(CONTROL_BASIC_NO_FOOTPRINT)) \
    && !defined(MUTANT_FOOTPRINT_ONE_OVER_M) && !defined(UNIFIED_CW_V) && !defined(UNIFIED_CW_0) \
    && !defined(CONTROL_TEMPORAL_U58)
#define UNIFIED_BIAS_BASIC
// RTXDI GI's maxReservoirAge (Source\ReSTIRGI.cpp :36; GI\TemporalResampling.hlsli :162-165: a history whose sample is
// older is dropped; GI\Reservoir.hlsli :79, :230: the age stored and taken with the sample). M and the age share M's
// 16 bits (M <= 1023: at most 20 x 16 + 16 = 336 in any arm, 8 x 16 + 16 in the default; age <= 63) in both layouts.
#define RESERVOIR_AGE
static const uint REUSE_MAX_AGE = 30u;
#endif
// RTXDI ReSTIR PT's shift handling in the mode's Basic merges (ATN 12-11 19:2x): every neighbour and history found is
// merged, its weight x its J, its M counted (PT\SpatialResampling.hlsli :199, :216-220; PT\TemporalResampling.hlsli
// :311-313), and p_k is the target at that receiver x the inverse shift's J (:261, :277, :284; :343-359), 0 where the
// shift is not invertible (PT\HybridShift.hlsli :144-232 ValidateInvertibilityCondition; ours: FootprintCut, the paper's /
// Falcor's test, cited at FootprintFails; RTXDI's Footprint constants a later measured arm, coord 12-11 20:0x) or its J
// is not finite (:105-108; ReuseJacobian's denominator 0 gives J 0 here, as RTXDI's unfloored division and isinf test,
// Utils\Math.hlsli :162-165), and 0 too where the reconnection is not visible (PT's EvaluateReconnection: the spatial
// forward and inverse shifts, SpatialResampling.hlsli :157-160, the temporal inverse one, TemporalResampling.hlsli :353;
// UNIFIED_PT_VISIBILITY; PT's temporal forward ray is optional and off by default, Source\ReSTIRPT.cpp :74-90: none).
// No 0.1-10 range and no 1/3-3 clamp (both RTXDI GI FullSample's, RAB_SpatialHelpers.hlsli :37-47). [OURS:
// `!(J > 0 && J < 1e30)` for PT's isinf / isnan: also takes a finite J of 1e30 or more to 0 (PT keeps it), no case met
// with the denominator unfloored.] CONTROL_UNIFIED_PT_NO_VIS (a measured arm): no visibility ray in the shifts, 122c3657d's
// default but for the denominator rule.
#if defined(UNIFIED_BIAS_BASIC) && !defined(CONTROL_UNIFIED_GI_BASIC_DROP)
#define UNIFIED_PT_SHIFT
#if !defined(CONTROL_UNIFIED_PT_NO_VIS)
#define UNIFIED_PT_VISIBILITY
#endif
#endif
// R-1832 (ATN 12-11: "RTXDI's way probably but you can measure kajiya clamp too"; fqfx12 M1 (c), nvidia_check_brief
// point 6): the mode's temporal W clamp under Basic, one define. 0 (the default): none, RTXDI GI Basic's own form (no W
// clamp; its guard is the boiling filter, Source\ReSTIRGI.cpp :42-48, on in the mode), with the product guard. 1 (a
// measured arm): the form before 12-11, ClampWeight on Basic's W. ours: kajiya's clamp (RESTIR_RESERVOIR_W_CLAMP; its own
// note, rtdgi_restir_settings.hlsl :4: "causes darkening in corners") sits on kajiya's 1 / M W, not on a
// Basic-normalised one; X08's KEEP was measured on 1 / M. 2 (fqfx12 S1, an arm): the clamp on the 1 / M part only,
// W = min(sum / (M_total p), limit) x M_total p_chosen / (target M_c + p_h M_h): kajiya's clamp on kajiya's quantity,
// Basic's factor on top (equal to 0 in the offline model; W stays bounded for Reflection Reuse, which reads it). Tests:
// -D UNIFIED_BASIC_CLAMP=1 / 2 in a control build's defines. The hybrid and the mode's controls keep ClampWeight (they
// are not Basic).
#if !defined(UNIFIED_BASIC_CLAMP)
#define UNIFIED_BASIC_CLAMP 0
#endif
#if UNIFIED_BASIC_CLAMP < 0 || UNIFIED_BASIC_CLAMP > 2
#error "UNIFIED_BASIC_CLAMP: 0 (none, the default), 1 (kajiya's ClampWeight) or 2 (its 1 / M part)"
#endif
#if defined(REUSE_TESTS)
#define REUSE_SUSPECTS reuse_tests
#elif defined(UNIFIED_PT_VISIBILITY) && defined(REUSE)
// ReSTIR PT's spatial shifts trace the reconnection both ways (PT\SpatialResampling.hlsli :157-160), in every Basic twin
// of the mode: the forward one as REUSE_TEST_NEIGHBOUR_VISIBILITY's ray, the inverse one (p_k) as RTXDI GI Raytraced's.
#define REUSE_SUSPECTS (REUSE_BIAS_BASIC | REUSE_BIAS_RAYTRACED | REUSE_TEST_NEIGHBOUR_VISIBILITY)
#elif defined(REUSE_BALANCED_RAYTRACED)
#define REUSE_SUSPECTS REUSE_BIAS_RAYTRACED
#elif defined(REUSE) && (!defined(UNIFIED_PT) || defined(UNIFIED_BIAS_BASIC))
// R-1940: the hybrid's spatial merge corrects its bias with RTXDI GI's default, Basic (RTXDI-Library b67f61cd
// Source\ReSTIRGI.cpp:54; RTXPT 1.9.0 Rtxpt\RTXDI\RtxdiApplicationSettings.cpp:107; no RTXDI FullSample or RTXPT preset
// changes it), not 1 / M ("very biased", Include\Rtxdi\RtxdiParameters.h:34): the gap to the route reference on valid
// starts -1.73 % -> -1.02 % (r1940_bisect). 1 / M stays the reference
// build's test (RENODX_TW_REUSE_BIAS=0) and the mode's non-Basic controls' (UNIFIED_PT without UNIFIED_BIAS_BASIC: the
// 0u below).
#define REUSE_SUSPECTS REUSE_BIAS_BASIC
#elif defined(REUSE) || defined(REFLECT_RESERVOIR)
#define REUSE_SUSPECTS 0u
#else
#define REUSE_SUSPECTS (reuse_tests & REUSE_TEST_VALIDATE_KEEP_LIGHT)
#endif
// gi_route_1208 (w8pt_1208, ATN Q50 (c)): new routes behind their own defines, today's route the default until each is
// proven (then the default, today's a CONTROL_* define): PATH_SHORT_RANGE=<m> (R-575 (b), a path's first vertex, with
// Validate's rule; 0.3 = the rows' SHORT_RANGE). Since 12-09 it and R-117 (b)'s tail ray are also a request's own choice in the
// test-rows builds (PATH_TEST_ROWS, build.ps1's *_rows twins, made on the first request that asks): Short Ray Light Fix
// (LIGHTS_SHORT_RANGE, at SHORT_RANGE) and Sky Light at Path End (LIGHTS_TAIL_SKY); every other build keeps hab's code
// there, so its DXIL stays hab's (nrdlook_1209's gate: the runtime test cost 5.8 %). R-103 (b)'s PATH_SKY_REVALIDATE was
// dropped (ATN 12-08). R-1815 (d_r1815_1216.md rev 2 (a)) ends PathRadiance's paths the official way and removed R-117
// (b)'s lab define PATH_TAIL_SKY with its arms LAB_TAIL_OPEN and MUTANT_TAIL_COIN. Lab arms and controls (tests only):
// CONTROL_PATH_TAIL_KEPT (hab's path end: every build's DXIL hab's), MUTANT_TAIL_X3 (R-1815's must-fail: hab's tail x 3,
// no segment), LAB_PATH_END_NO_SEGMENT (N0: the last surface's own sun and lights, no segment), MUTANT_SHORT_NO_DIRECT
// (C4: a continued short hit drops its own sun and lights), LAB_SHORT_NO_VALIDATE_RULE (JN / C8: R-575 (b) without
// Validate's rule).
// The fidelity fixes' controls (11-26 wave 3; -D in a build of its own: a lab stem swap, the WARP tests, or a whole control
// helper from build.ps1 with RENODX_TW_CONTROL_DEFINES, which it announces; one build A / B against the shipped one,
// never a player's): CONTROL_TARGET_PAST_RANGE (X02, ReuseTarget), CONTROL_HISTORY_NO_DEPTH
// (X05, HistoryDepthMatches' callers for a reservoir), CONTROL_TEMPORAL_NO_SHIFT (X04, PathTraceTexel), CONTROL_TEMPORAL_OWN_OFFSET
// (F-T1, PathTraceTexel), CONTROL_TEMPORAL_REBUILT_START (F-T1K, PathTraceTexel; these three, CONTROL_TEMPORAL_U58,
// move this frame's origins from u86-u87 to u58 in every stem that writes or reads them: a whole control helper only,
// never a single-stem lab swap, which would split the writer from its readers), CONTROL_F16_STORE_RAW (X11,
// StoredHalf; rt_trace.cs_6_5.hlsl's too and U6f's light volume's), CONTROL_NRD_CHOSEN_HIT (X23), CONTROL_N_DOT_V_CLAMP
// (X48, ViewFacingNormal),
// CONTROL_SURFACE_CUT_OUTS_CULLED (X10, rt_scene.hlsli TraceSurface and FirstSkyOpen),
// CONTROL_SURFACE_LEAVES_CULLED (rt_scene.hlsli LEAF_MICROMAPS: TRACE_SURFACE / SURFACE_OCCLUDED cull the leaves without their
// micromaps too), CONTROL_SUN_TURN_GRADIENT (X20, rt_trace.cs_6_5.hlsl: the sun spots' turn as gradient noise
// under RR too), CONTROL_TURNS_SWAPPED (R-2015, rt_trace.cs_6_5.hlsl and rt_lights_pixel.hlsli: the AO's and the
// torches' turns in the other form each way);
// CONTROL_LAMP_FLOOR_UNLIT (LAMP 1 MM RULE, ReuseTexel),
// CONTROL_REFLECT_REUSE_STORED_LIGHT (3a, ReflectPixel), CONTROL_REFLECT_REUSE_DISTANCE (ReflectPixel: the reservoir's
// distance joins the rays' nearest), CONTROL_PATH_ONE_UNSEEN_HELD / CONTROL_PATH_ONE_TEXEL_HELD
// (D-2, UNSEEN_IN_GROUP / TEXEL_READ_AGAIN; both: today's bytes); tests only, D-2's mutants that must change the
// picture: MUTANT_D2_SLOT (PathRadiance), MUTANT_D2_SLOT_UNSET (rt_path.cs_6_5.hlsl: all 64 threads share slot 0), MUTANT_D2_ORIGIN / MUTANT_D2_POSITION (PathTraceTexel);
// CONTROL_CACHE_FIRST_EMPTY (D-18: CacheFind's empty-slot exit, CacheClaim without its find,
// rt_cache_fill.cs_6_5.hlsl's find-then-claim; today's bytes); D-18's lab overrides (control builds only):
// CACHE_LIFETIME_FRAMES=<n> (CACHE_LIFETIME), CACHE_PROBES=<n> (the window), CACHE_FIND_UNROLLED (CacheFindKey's
// unrolled select, T4's trial);
// REUSE_W_CLAMP_OFF / REUSE_CLAMP_TRACE (X08, at REUSE_W_CLAMP). X01's and X06's are bits (rt_reuse_bits.h).
#if defined(UNIFIED_RTXDI_THRESHOLDS)
// R-1849 arm 2: RTXDI GI's 2 neighbours within 32 pixels (Source\ReSTIRGI.cpp :53, :57), our texels a bounce_scale's
// pixels. Ours kept: the random disk (RTXDI: its neighbour offset buffer, GI\SpatialResampling.hlsli :24-28, :59-65),
// a neighbour off the screen skipped (RTXDI clamps it in, :66), the depth test against this texel's depth (RTXDI's
// against the larger, Utils\Math.hlsli :27-31).
static const uint REUSE_NEIGHBOURS = 2u;
#define REUSE_RADIUS (32.f / (float)bounce_scale)
#if defined(REUSE_COMPATIBLE)
static const uint COMPATIBLE_CANDIDATES = 8u;
#endif
#elif defined(REUSE_NEAR)
// Near ReSTIR Reuse (only its rt_reuse_near build): three neighbours within half the reach (Lean Reuse's test with these
// scored better, its pass about half the cost).
static const uint REUSE_NEIGHBOURS = 3u;
static const float REUSE_RADIUS = 6.f;        // bounce texels
#elif defined(REUSE_COMPATIBLE)
// Matched ReSTIR Neighbours (PT DI step 5's G5, only its rt_reuse_compatible builds): three neighbours picked among
// COMPATIBLE_CANDIDATES within Near Reuse's reach by how well their surfaces match (ReuseTexel; 12 texels darkened the
// edges and boxes more than Near, E4 p5_g5c / p5_g5r6).
static const uint REUSE_NEIGHBOURS = 3u;
static const float REUSE_RADIUS = 6.f;        // bounce texels
static const uint COMPATIBLE_CANDIDATES = 8u;
#else
static const uint REUSE_NEIGHBOURS = 5u;
static const float REUSE_RADIUS = 12.f;       // bounce texels
#endif

// The helper's own radiance cache [OURS: NVIDIA's form is SHaRC (NV: SHARC docs\Integration.md:1-3), which the SHaRC Radiance
// Cache row runs for the Light Bounce and the reflections (rt_sharc_path.hlsli), Attila 64's default. This cache then still gives
// the hits off the screen their base colour (HitAlbedo), without that row their light too], and the learned lighting below
// (LIGHT_FIT_*) [OURS OP-004: it stands in for a hit surface's own material and light, which the addon does not pass for
// surfaces nobody saw].
static const uint CACHE_ENTRIES = 1u << 20;
#if !defined(CACHE_PROBES)
static const uint CACHE_PROBES = 8u;  // [OURS (existing): SHaRC's window is 16, HashGridTypes.h:14]
#endif
static const float CACHE_CELL = 0.25f;
static const float CACHE_LEVEL_DISTANCE = 10.f;
static const uint CACHE_LEVELS = 8u;
static const float CACHE_SCALE = 256.f;
static const float CACHE_MAX = 1024.f;
static const float CACHE_BLEND = 0.2f;
#if defined(CACHE_LIFETIME_FRAMES)
static const float CACHE_LIFETIME = CACHE_LIFETIME_FRAMES;
#else
static const float CACHE_LIFETIME = 1800.f;
#endif
// The cache's room: when it fills, the cells that neither the picture showed nor SHaRC's update paths asked for (rt_sharc_update.hlsli)
// the longest go first [NV: Binder, Fricke, Keller, Massively Parallel Path Space Filtering 2019 (arXiv 1902.05942) 3.4.3: evicted
// by last access time; SHARC docs\Integration.md:196: a shorter life where the table is too full]. Behind cache_owners' words
// stand the life in use (frames) and the cells by age: rt_cache_resolve counts one entry in 64, the next frame's rt_cache_fill
// makes the life of it. Without SHaRC only the picture (and the light the paths add) renews a cell.
// [OURS OP-398: the 40 %. At 40 % taken a window of 8 is full for 0.1 to 0.4 % of new cells, at 92 to 99 % for 65 to 94 %.]
static const uint CACHE_ROOM = CACHE_ENTRIES * 4u;  // bytes
static const uint CACHE_AGE_STEP = 16u;             // frames
static const uint CACHE_AGES = 113u;                // 113 x 16 frames: past CACHE_LIFETIME
static const uint CACHE_AGES_LEAST = 4u;            // the shortest life, 64 frames [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:48]
static const uint CACHE_COUNTED_MOST = CACHE_ENTRIES / 64u * 2u / 5u;
#if defined(CONTROL_CACHE_NO_RELEARN)
// R-963's control (lab only): no path leaves the cache out.
static const float CACHE_RELEARN = 0.f;
#else
static const float CACHE_RELEARN = 0.125f;  // the share of the paths that leaves the cache out (PathRadiance)
#endif
// The learned lighting's 32-bit sums (rt_cache_fill: one bounce texel in eight adds x, x^2 and a base colour of 0 to 1, and
// y, the light over the base colour, up to LIGHT_FIT_MAX_Y). x and the base colour: at most 1024 an add, 2^32 / 1024 = 4.2 M
// adds, 33.5 M bounce texels, just over an 8K screen at scale 1. y: at most 2048 an add, 16.8 M bounce texels all at the
// limit, so never at 4K, and at 8K scale 1 only past a mean y of 32 (21 in the brightest recording, the sea by day).
// Attila's day sun is 50 / 30 / 17 there: with y cut at 16 the sun learned from the screen came out 37 to 63 % too dark in one
// channel, the shade too bright.
static const float LIGHT_FIT_X = 1024.f;
static const float LIGHT_FIT_Y = 32.f;
static const float LIGHT_FIT_MAX_Y = 64.f;
static const float LIGHT_FIT_BLEND = 0.1f;
static const float UNSEEN_ALBEDO = 0.35f;
static const float SEEN_FACE = 0.25f;  // SeenNow: a hit's normal within 75 degrees of the pixel's
static const float ROUGH_LIMIT = 0.75f;  // rougher surfaces keep the game's reflection: only their occlusion is traced
static const float MAX_SPECULAR_FRAMES = 12.f;
static const float SKY_HIT_DISTANCE = 65504.f;  // NVIDIA's for the sky (FP16's most)

float3 Camera() {
  return sun[uint2(1, 0)].xyz;
}

#if defined(SHARC)
#include "./rt_sharc.hlsli"
#endif

uint CacheHash(uint4 value) {
  uint hash = value.x * 0x8DA6B343u ^ value.y * 0xD8163841u ^ value.z * 0xCB1AB31Fu ^ value.w * 0x165667B1u;
  hash ^= hash >> 15;
  hash *= 0x2C1B3C6Du;
  hash ^= hash >> 12;
  return hash;
}

// The radiance cache's cell size at a world position: CACHE_CELL out to twice CACHE_LEVEL_DISTANCE from the camera, doubling
// with each doubling of the distance past it.
float CacheCellSize(float3 world) {
  const float level = min(floor(log2(max(length(world - Camera()) / CACHE_LEVEL_DISTANCE, 1.f))), CACHE_LEVELS - 1.f);
  return CACHE_CELL * exp2(level);
}

// The face a surface turns to: its normal's dominant axis and sign.
uint CacheFace(float3 normal) {
  const float3 magnitude = abs(normal);
  const uint axis = (magnitude.x >= max(magnitude.y, magnitude.z)) ? 0u : ((magnitude.y >= magnitude.z) ? 1u : 2u);
  // The axis's component by selects: indexed by a variable (normal[axis]) the normal went to a local array, a stack store
  // and load in every cache lookup (DXIL alloca; NVIDIA's local memory).
  const float along = (axis == 0u) ? normal.x : ((axis == 1u) ? normal.y : normal.z);
  return axis * 2u + ((along < 0.f) ? 1u : 0u);
}

// The slot and key of the cell `place` (whole steps of its `size` from the map's origin), of the surfaces that turn to `face`.
// Cells are 0.5 to 2 m where Total War's camera looks: by place alone a step's face in shade, a wall's back, took the light of
// the sunlit top or front beside it wherever the screen didn't see them (ATN: Path Tracing too bright out of sight).
void CacheCellAt(int3 place, float size, uint face, out uint slot, out uint key) {
  // The size is a power of two: its low mantissa bits are free for the face.
  const uint4 value = uint4(asuint(place), asuint(size) | face);
  slot = CacheHash(value) & (CACHE_ENTRIES - 1u);
  key = CacheHash(value.yzwx + 0x9E3779B9u) | 1u;
}

// The slot and key of the cell a surface at `world` belongs to, at the size of this frame's distance.
void CacheCell(float3 world, float3 normal, out uint slot, out uint key) {
  const float size = CacheCellSize(world);
  CacheCellAt(int3(floor(GlobalPlace(world) / size)), size, CacheFace(normal), slot, key);
}

#if !defined(CONTROL_CACHE_FIRST_EMPTY)
// D-18 (plan_1117\designs\d18_pt_determinism.md 3.2): the entry of `key` in its window [slot, slot + CACHE_PROBES):
// the first match in probe order, read past empty slots, so a slot the resolve freed never hides a key behind it (a
// hidden key was claimed again: ~0.5 % of the cells lived twice in game states, their places by the exchanges' order).
// False: entry is the window's last slot (no caller reads it). [OFFICIAL: SHaRC 1.8.3 HashGridCommon.h:289-313, Find:
// `[loop]`, the first match, HASH_GRID_LIMIT_EMPTY_SLOTS 0 there, :97-98; SHaRC itself sets 2, SharcCommon.h:134-135, and
// ends at the fourth empty slot: not taken, a key can lie behind them.] CACHE_FIND_UNROLLED (T4's trial, not
// shipped): the window's keys loaded at once, downward so the lowest match wins [OURS: one memory latency on a miss
// for up to 8 live registers; ships only if T4 finds it faster with regs/t not above base].
bool CacheFindKey(uint slot, uint key, out uint entry) {
#if defined(CACHE_FIND_UNROLLED)
  uint match = CACHE_PROBES;
  [unroll]
  for (int probe = (int)CACHE_PROBES - 1; probe >= 0; --probe) {
    if (cache_keys[(slot + (uint)probe) & (CACHE_ENTRIES - 1u)] == key) match = (uint)probe;
  }
  entry = (slot + min(match, CACHE_PROBES - 1u)) & (CACHE_ENTRIES - 1u);
  return match < CACHE_PROBES;
#else
  entry = 0u;
  [loop]
  for (uint probe = 0u; probe < CACHE_PROBES; ++probe) {
    entry = (slot + probe) & (CACHE_ENTRIES - 1u);
    if (cache_keys[entry] == key) return true;
  }
  return false;
#endif
}
#endif

bool CacheFind(float3 world, float3 normal, out uint entry) {
  uint slot, key;
  CacheCell(world, normal, slot, key);
#if defined(CONTROL_CACHE_FIRST_EMPTY)
  entry = 0u;
  [loop]
  for (uint probe = 0u; probe < CACHE_PROBES; ++probe) {
    entry = (slot + probe) & (CACHE_ENTRIES - 1u);
    const uint found = cache_keys[entry];
    if (found == 0u) return false;
    if (found == key) return true;
  }
  return false;
#else
  return CacheFindKey(slot, key, entry);
#endif
}

// A cell's entry, found first [OURS: SHaRC's Insert, HashGridCommon.h:268-287, has no find first; the find makes the
// claim order-independent across dispatches: a kept key is found before any exchange], else claimed by today's
// in-order exchanges (0 -> key; within a dispatch slots only go from 0 to a key, so every claimer of a key meets the
// same first slot).
bool CacheClaim(float3 world, float3 normal, out uint entry) {
  uint slot, key;
  CacheCell(world, normal, slot, key);
#if !defined(CONTROL_CACHE_FIRST_EMPTY)
  if (CacheFindKey(slot, key, entry)) return true;
#endif
  entry = 0u;
  [loop]
  for (uint probe = 0u; probe < CACHE_PROBES; ++probe) {
    entry = (slot + probe) & (CACHE_ENTRIES - 1u);
    uint previous_key;
    InterlockedCompareExchange(cache_keys[entry], 0u, key, previous_key);
    if (previous_key == 0u || previous_key == key) return true;
  }
  return false;
}

bool CacheLookup(float3 world, float3 normal, out float3 radiance) {
  radiance = 0.f;
  uint entry;
  if (!CacheFind(world, normal, entry)) return false;
  const float4 kept = cache_radiance[entry];
  radiance = kept.rgb;
  return kept.w > 0.f;
}

// The fill adds its texels' lights by wave as this adds one (rt_cache_fill.cs_6_5.hlsl CacheAddInWave).
bool CacheAdd(float3 world, float3 normal, float3 light_there) {
  uint entry;
  if (!CacheClaim(world, normal, entry)) return false;
  const uint3 fixed_point = (uint3)(clamp(light_there, 0.f, CACHE_MAX) * CACHE_SCALE + 0.5f);
  InterlockedAdd(cache_sums[entry * 4u], fixed_point.r);
  InterlockedAdd(cache_sums[entry * 4u + 1u], fixed_point.g);
  InterlockedAdd(cache_sums[entry * 4u + 2u], fixed_point.b);
  InterlockedAdd(cache_sums[entry * 4u + 3u], 1u);
  return true;
}

bool CacheAlbedo(float3 world, float3 normal, out float3 albedo) {
  albedo = 0.f;
  uint entry;
  if (!CacheFind(world, normal, entry)) return false;
  const uint packed = cache_albedo[entry].x;
  albedo = float3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu) / 255.f;
  return (packed >> 24) != 0u;
}

// The pixel's normal: the G-buffer's (`guide`, read when the guides hold it) when it holds one, else from the positions.
float3 PixelNormalOf(uint2 pixel, float4 position, float3 guide, Neighbours neighbours) {
  if ((path_flags & PATH_GUIDES) != 0u && dot(guide, guide) > 0.5f) return normalize(guide);
  return SurfaceNormalOf(int2(pixel), position, neighbours);
}

// The G-buffer's normal at a pixel when the guides hold this frame's (else none).
float3 GuideNormal(uint2 pixel) {
  return ((path_flags & PATH_GUIDES) != 0u) ? guide_normals[pixel].xyz : 0.f;
}

// PixelNormalOf's with its loads where needed: the neighbours only without a guide normal.
float3 PixelNormal(uint2 pixel, float4 position) {
  if ((path_flags & PATH_GUIDES) != 0u) {
    const float3 guide = guide_normals[pixel].xyz;
    if (dot(guide, guide) > 0.5f) return normalize(guide);
  }
  return SurfaceNormal(int2(pixel), position);
}

// Whether the pixel shows cloth or a sail that light goes through, by the add-on's mark (material_id.hlsli GUIDE_SHEET): its paths leave
// from behind it as often as those that meet it on their way.
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/PathTracerHandleHit.hlsli:80-90 (one material for the seen surface and the later ones);
// dxvk-remix a437ee8 opaque_surface_material_interaction.slangh:1304-1318, :1408-1411.
// [OURS OP-256]: not leaves and grass, which there pass their share too. The game holds a leaf's normal near up on both its sides, so
// from below it takes the whole open sky already (1.5 to 1.9 x what RTXPT's split about the card's own plane gives); a share from under
// that normal would take about a fifth of it away, on both sides.
bool SeenSheet(uint2 pixel) {
#if defined(CONTROL_STRANDS_ARE_SHEETS)
  return NrdMaterialId(guide_normals[pixel].a) == 2.f;  // tests only: a recording from before the mark. Tackle and far trees count as sheets too, in the exact picture alike
#else
  return GuideHas(guide_normals[pixel].a, GUIDE_SHEET);
#endif
}

// The share of the sky and of the bounced light that the surface a pixel shows lets through (0: it is no sheet). Both or neither: only where the
// paths bring its sky, for the game's own ambient is the front's, whole (rt_rtxdi_pt_bridge.hlsli RAB_GetGBufferSurface has that rule too). None
// with the older reuse: its target, its rays' start and its sky know the front alone (ReuseTarget).
float SeenSheetShare(uint2 pixel) {
#if !defined(GI_RTXDI)
  if ((path_flags & PATH_REUSE) != 0u) return 0.f;
#endif
  const uint asked = PATH_GUIDES | PATH_AMBIENT;
  return ((path_flags & asked) == asked && SeenSheet(pixel)) ? THIN_TRANSMITTANCE : 0.f;
}

// Where rays leave from behind a sheet the camera sees at `position` (`row_y`, `row_w`: that frame's camera): BounceOrigin's step on the
// other side; with a drawn triangle its place itself, off which each ray takes its own step (RayStart). Not the start in front turned round: that one may stand past a shape hidden before the sheet (StartPast).
// src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/PathTracerHandleHit.hlsli:75, Surface/ShadingData.hlsli:133-136 (the start on the side the path
// goes to).
float3 StartBehind(float4 position, DrawnFace face, float3 normal, float4 row_y, float4 row_w) {
  if (any(face.normal != 0.f)) return position.xyz;
  return position.xyz - normal * (PlacesFromEye() ? QuarterPixel(position.xyz, row_y, row_w) : SurfaceOffset(position.w));
}

// The direction of a sheet's light for NRD: light from behind it as if it came from in front, each direction before any mean is made of them.
// [OURS OP-579: NRD resolves a surface's light about its one normal (NRD.hlsli:1049-1056) and has no word for light from behind; published
// alike: Epic's MegaLights turns the normal of transmitted light for its denoiser (Unreal Engine 5.8, change 38780529).]
float3 NrdSide(float3 normal, float3 direction, float through) {
  return (through > 0.f) ? direction - 2.f * min(dot(normal, direction), 0.f) * normal : direction;
}

// This frame's pixel of a world position where the camera sees that same surface (false: off screen or hidden), facing the
// same way as `normal` (0: any). Within 5 cm and 2% of the depth (0.95 m at 45 m) the face beside it is "the same surface"
// too: a wall's back or a step's face in shade took the light of the sunlit top the camera saw there.
bool SeenNow(float3 world, float3 normal, out uint2 pixel) {
  pixel = 0u;
  const float4 clip = ClipOf(world, view_projection);
  if (clip.w <= 0.f) return false;
  const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + PictureShift(clip.w);
  if (any(uv < 0.f) || any(uv >= 1.f)) return false;
  pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = positions[pixel];
  if (seen.w <= 0.f || distance(seen.xyz, world) >= 0.05f + 0.02f * seen.w) return false;
  return all(normal == 0.f) || dot(normal, PixelNormal(pixel, seen)) > SEEN_FACE;
}

// Last frame's pixel of a world position where last frame saw that same surface (false: not).
bool SeenLastFrame(float3 world, out uint2 pixel) {
  pixel = 0u;
  if ((path_flags & PATH_HISTORY_VALID) == 0u) return false;
  const float4 clip = ClipOf(world, previous_view_projection);
  if (clip.w <= 0.f) return false;
  const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + LastPictureShift(clip.w);
  if (any(uv < 0.f) || any(uv >= 1.f)) return false;
  pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = KeptPosition(pixel);
  return seen.w > 0.f && distance(seen.xyz, world) < 0.03f + 0.01f * seen.w;
}

// A surface's base colour: its cell's, else (never seen; a grey made reflections go pale toward the screen's sides, as
// screen-space ones do, ATN's debug36) past the screen's edge the edge's on the way there (banks and walls go on past it),
// else the screen's mean.
float3 HitAlbedo(float3 hit, float3 hit_normal) {
  float3 albedo;
  if (CacheAlbedo(hit, hit_normal, albedo)) return albedo;
  const float4 clip = ClipOf(hit, view_projection);
  if ((path_flags & PATH_GUIDES) != 0u && clip.w > 0.f) {
    const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + PictureShift(clip.w);
    const uint2 edge = min(uint2(saturate(uv) * float2(width, height)), uint2(width, height) - 1u);
    if (any(uv != saturate(uv)) && positions[edge].w > 0.f) return guide_albedo[edge].rgb;
  }
  const float4 mean = light_kept[3];
  return (mean.w > 0.f) ? mean.rgb : UNSEEN_ALBEDO;
}

// The host's light is a finished picture with the ambient or the paths' sky in it (R.U.S.E.: texel 3's w 2): a surface sends it back as it is
// [NV: KickstartRT docs/SDK_Integration_Guide.md:240-243, shaders/DirectLightingCache/Reflection_GI_rt.hlsli:133].
bool LightHoldsSky() { return sun[uint2(3, 0)].w > 1.5f; }

// Whether the light handed over for a place is known. Such a picture is last frame's and holds 0 where that did not show the place, as
// a tile NVIDIA's injection has not met, which stores nothing there [NV: KickstartRT Injection_rt.hlsli:106, :177-194].
bool LightKnown(float3 light_there) { return !LightHoldsSky() || any(light_there > 0.f); }

// Path-Traced Ambient with the game's sun light (RT_PATH_SUN_LIGHT, its texel written): the light a path's hit on the
// screen sends back is SeenDiffuseLight's, and the light learned from the screen stays as learned, the sun's the game's
// (rt_cache_resolve.cs_6_5.hlsl).
bool SunLightGiven() {
  return (path_flags & (PATH_KEEP_LIGHT | PATH_SUN_LIGHT)) == (PATH_KEEP_LIGHT | PATH_SUN_LIGHT) && sun[uint2(SUN_LIGHT_TEXEL, 0)].w != 0.f;
}

// HitLight's answer for a surface the screen shows is SeenDiffuseLight's (the game's sun light given, this frame's light
// not the final colour): its base colour lit by the hit's normal.
bool SeenLightRelit() {
  return SunLightGiven() && (path_flags & (PATH_LIGHT | PATH_LIGHT_FINAL)) == PATH_LIGHT;
}

// Last frame's scene colour at a render pixel as light: squared back where the upscaler was given its square root; at most
// 65504, as HitLight's other two reads.
float3 PreviousLight(uint2 pixel) {
  const float3 color = max(previous_color[pixel].rgb, 0.f);
  return min((previous_square_root != 0u) ? color * color : color, 65504.f);
}

// R-1974's start census v2 (tests only, d_r1974_1217.md 3.4; R-1963's census, coord_1217\r1963_result_1217.md gate 2 C,
// with RTXPT's point): a recorder + probe helper built with RENODX_TW_CONTROL_DEFINES=START_CENSUS, played with
// RENODX_TW_PATH_PROBE=<8 + (mode << 24)>,1 and RENODX_TW_NO_REUSE=1. ProbeTexel's paths count, at PathRadiance's unseen
// vertices, the rays of the mode (probe_mode's bits 24-26): 0 NC, every NEE shadow ray (NEE_OCCLUDED: SunLit's,
// LocalLight's, TorchLight's) on its light's face side (N.L, the pool normal's); 1 PC, each vertex's next ray
// (PathRadiance's scatter, TMin 0, the leaving side); 2 NI, the NEE rays again, for the self-hits' causes. Starts: F the
// cast one (LeavingOrigin at posW with HitSurfacePoint's scale along its face normal), Z posW itself; from the ray's own
// point o + t d along the pool normal: C eb612143b's (bfloat16 of max |o + t d|), Hab hab's path start (max |o + t d|
// unrounded), O R-933's (SurfaceOffset), Fr with F's scale, Bx with the chain scale (Remix's rule over every position of
// the ray: world o and o + t d, object o and o + t d through |M|; ray_utilities.h:68-81). Self: the nearest hit within
// NEE_CENSUS_REACH along the ray is the vertex's own triangle (Z: the self-hit detector's must-fire control). Past: the
// segment from the arm's own point (posW for F and W; else o + t d) to its start, or W's ten times O's offset, meets
// another triangle (W: that detector's control). mm: posW lies more than max(1 mm, 64 ulps of max(|p|, |o|, t)) from
// o + t d (the pool's vertices are not the hit's); mmX the same with the slot of primitive + 1 (the detector's must-fire
// mutant). ProbeTexel writes the counts in place of light, two a channel (low + 32 x high; a texel's first 31 rays):
// NC r R + 32 sZ, g sF + 32 sO, b pF + 32 pO, a pW + 32 sC; PC r R + 32 sZ, g sF + 32 sO, b pF + 32 pHab, a pW + 32 sHab;
// NI r R + 32 mm, g sC on identity + 32 sC on transformed instances, b sC where the extent is 2 |p| or more + 32 sFr,
// a sBx + 32 mmX.
// [OURS: a lab instrument, no SDK counts NEE or path starts; the 1 cm reach holds a self-intersection (ulps from the
// start) and leaves out the own triangle's legitimate re-hit of a ray just under its true horizon (the pool normal's
// error: met only metres out); W's ten times O's offset makes starts past a surface common enough for its control to
// fire; mm's tolerance holds fp32 rounding of one point and rejects another triangle (centimetres to metres off), and
// mmX shows it can.]
// Census v3 (d_r1974_1217.md 3.4b), modes 3 PL, 4 PS, 5 PX: PC's rays by PC's rules, every arm the straight segment from
// a base, P = posW or Q = o + t d, to a start, S_F, S_H (Hab's) or S_Fr, the ones PC's CensusStartsAt gives. To(A, B):
// the segment from A to B meets an alpha-passing triangle not the vertex's own (NeeCensusPast's rules; 0 when B = A);
// X(A, B): that nearest triangle. PL r R + 32 pWH, g pFP + 32 pHabP, b pFQ + 32 pHabQ, a pF + 32 pHab: pFP = To(P, S_F),
// pHabP = To(P, S_H), pFQ = To(Q, S_F), pHabQ = To(Q, S_H), pF and pHab PC's own, pWH from P along pHabP's one direction
// to max(10 x SurfaceOffset, pHabP's one length), so pHabP <= pWH by construction. PS r R + 32 nR2, g d1 + 32 d2,
// b d1_xf + 32 d2_xf, a d1_r2 + 32 d2_r2: d1 = pFP and not pHabP, d2 = pHabP and not pFP, xf: the vertex's transform is
// not the identity, r2: E >= 2 max |P| (E the error scale), nR2: r2 on every ray. PX r R + 32 pFrQ, g d1_far +
// 32 d1_far_r2, b d1_other + 32 d2_other, a d1_cop + 32 d2_cop: pFrQ = To(Q, S_Fr), X1 = X(P, S_F), X2 = X(P, S_H),
// far: t(X1) > |S_H - P|, other: the crossing's instance or transform is not the vertex's, cop: |the crossing's pool
// normal . the face normal| >= 0.9999, d1's classes read X1 and d2's X2.
// [OURS: a lab instrument; no SDK counts starts or crossings, so the base point is ours. P decides: RTXPT's one surface
// point, the base of its start rule (PathTracerSurfaceBridgeDonut.hlsli:303, ShadingData.hlsli:132-135; Remix's point
// from the vertices, ray_utilities.h:43-47), on the triangle to its own rounding, which E covers, where Q adds the
// incoming ray's rounding of |o| and t, the size of the 4-ulp offsets; with one base, a discordant pair means one start
// lies past a surface the other does not. Q is the second base, so the verdict does not hang on that choice. The segment
// ends at the start itself: PC's form (along the arm's normal for |start - base|) ends up to half an ulp a component off
// it (0.22 rad of tilt: 2.4 % of the reach in height, 21.6 % sideways). pF and pHab stay in PC's form, so PL is seen to
// count PC's rays with PC's starts. pWH is the segment form's must-fire control (R-1981's). r2 is NI's test, unrounded:
// one test in NI and v3. d1_far, not R-1981's d1_near: the stretch hab's start does not cover, the reach cause by name.
// d2's classes beside d1's: the excess is d1 - d2. cop's 0.9999 (0.81 degrees): the pool normal's 16 + 16 bits err by
// about 0.006 degrees, a crease meets at degrees.]
#if defined(START_CENSUS) && defined(PATH_PROBE)
#define START_CENSUS_ON
static const uint CENSUS_NC = 0u;
static const uint CENSUS_PC = 1u;
static const uint CENSUS_NI = 2u;
static const uint CENSUS_PL = 3u;
static const uint CENSUS_PS = 4u;
static const uint CENSUS_PX = 5u;
struct NeeCensusVertex {
  SurfacePoint surface;  // HitSurfacePoint's
  float3 ray_point;      // o + t d
  float3 origin;
  float ray_t;
  float3 normal;  // the surface's face normal
  uint record_index;
  float2 barycentrics;
  float3 object_origin;
  float3 object_direction;
  uint instance_id;
  uint geometry_index;
  uint primitive_index;
  float3x4 object_to_world;
};
static NeeCensusVertex nee_census_vertex;
static bool nee_census_on = false;
static uint4 nee_census = 0u;
static const float NEE_CENSUS_REACH = 0.01f;  // metres: a self-intersection lies within ulps of the start

uint CensusMode() {
  return (probe_mode >> 24) & 7u;
}

// The modes that count each vertex's scatter ray (PathCensusStart); NC and NI count its NEE rays (NeeCensusOccluded).
bool CensusScatters(uint mode) {
  return mode == CENSUS_PC || mode == CENSUS_PL || mode == CENSUS_PS || mode == CENSUS_PX;
}

float CensusMagnitude(float3 value) {
  return max(abs(value.x), max(abs(value.y), abs(value.z)));
}

bool NeeCensusOwn(uint instance_id, uint geometry_index, uint primitive_index, float3x4 object_to_world) {
  return instance_id == nee_census_vertex.instance_id && geometry_index == nee_census_vertex.geometry_index
         && primitive_index == nee_census_vertex.primitive_index && all(object_to_world[0] == nee_census_vertex.object_to_world[0])
         && all(object_to_world[1] == nee_census_vertex.object_to_world[1]) && all(object_to_world[2] == nee_census_vertex.object_to_world[2]);
}

// `weight` when the nearest alpha-passing hit from `start` along the ray, within NEE_CENSUS_REACH and `range`, is the
// vertex's own triangle.
uint NeeCensusSelf(float3 start, float3 direction, float range, uint instances, uint weight) {
  RayDesc ray;
  ray.Origin = start;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = min(range, NEE_CENSUS_REACH);
  TRACE_NEAREST(query, ray, instances)
  return (query.CommittedStatus() != COMMITTED_NOTHING
          && NeeCensusOwn(query.CommittedInstanceID(), query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), query.CommittedObjectToWorld3x4()))
             ? weight
             : 0u;
}

// `weight` when the segment from `from` along `side` to `reach` meets an alpha-passing triangle other than the vertex's
// own.
uint NeeCensusPast(float3 from, float3 side, float reach, uint instances, uint weight) {
  RayDesc ray;
  ray.Origin = from;
  ray.Direction = side;
  ray.TMin = 0.f;
  ray.TMax = reach;
  SCENE_QUERY(RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, scene_ray_flags, instances, ray);
  while (query.Proceed()) {
    if (!NeeCensusOwn(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), query.CandidateObjectToWorld3x4())
        && CANDIDATE_PASSES(query)) {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? weight : 0u;
}

// Census v3's X: the nearest alpha-passing triangle other than the vertex's own that the segment from `from` along the
// unit `side` to `reach` meets (each commit shortens the ray); `met` is To. A segment of no length (a start at its base)
// meets nothing. [OURS: NeeCensusPast's query again (PC's instances), here returning the crossing too, so that every v3
// arm, pHabP and pWH included, runs through one query; NeeCensusPast stays to the token for NC, PC and NI (3.4b).]
struct CensusCrossing {
  bool met;
  float t;
  uint instance_id;
  uint geometry_index;
  uint primitive_index;
  float3x4 object_to_world;
};

CensusCrossing CensusCrossingAlong(float3 from, float3 side, float reach) {
  CensusCrossing crossing = (CensusCrossing)0;
  if (reach <= 0.f) return crossing;
  RayDesc ray;
  ray.Origin = from;
  ray.Direction = side;
  ray.TMin = 0.f;
  ray.TMax = reach;
  SCENE_QUERY(RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, scene_ray_flags, NO_GRASS_SMOKE, ray);
  while (query.Proceed()) {
    if (!NeeCensusOwn(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(), query.CandidateObjectToWorld3x4())
        && CANDIDATE_PASSES(query)) {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    crossing.met = true;
    crossing.t = query.CommittedRayT();
    crossing.instance_id = query.CommittedInstanceID();
    crossing.geometry_index = query.CommittedGeometryIndex();
    crossing.primitive_index = query.CommittedPrimitiveIndex();
    crossing.object_to_world = query.CommittedObjectToWorld3x4();
  }
  return crossing;
}

// Census v3's To and X from the base `from` to the start `to`: the straight segment between them.
CensusCrossing CensusSegment(float3 from, float3 to) {
  const float reach = distance(to, from);
  return CensusCrossingAlong(from, (to - from) / reach, reach);
}

// The vertex's starts: F at posW along `face_side` (its face normal on the ray's side), the rest at o + t d along
// `normal_side` (the pool normal on that side).
struct CensusStarts {
  float3 f;
  float3 c;
  float3 hab;
  float3 o;
  float3 fr;
  float3 bx;
};

CensusStarts CensusStartsAt(float3 face_side, float3 normal_side) {
  const NeeCensusVertex vertex = nee_census_vertex;
  const float3 ray_point = vertex.ray_point;
  const float point_scale = CensusMagnitude(ray_point);
  const float3x3 linear_magnitude = abs((float3x3)vertex.object_to_world);
  const float3 object_point = vertex.object_origin + vertex.object_direction * vertex.ray_t;
  const float chain_scale = max(max(point_scale, CensusMagnitude(vertex.origin)),
                                max(CensusMagnitude(mul(linear_magnitude, abs(object_point))), CensusMagnitude(mul(linear_magnitude, abs(vertex.object_origin)))));
  CensusStarts starts;
  starts.f = LeavingOrigin(vertex.surface.position, face_side, vertex.surface.error_scale);
  starts.c = LeavingOrigin(ray_point, normal_side, point_scale);
  starts.hab = ray_point + normal_side * (max(1.f / 1024.f, point_scale) * (4.f / 8388608.f));
  starts.o = ray_point + normal_side * SurfaceOffset(distance(ray_point, Camera()));
  starts.fr = LeavingOrigin(ray_point, normal_side, vertex.surface.error_scale);
  starts.bx = LeavingOrigin(ray_point, normal_side, chain_scale);
  return starts;
}

bool NeeCensusOccluded(float3 origin, float3 direction, float range, uint instances) {
  const bool blocked = OCCLUDED_KIND_A(origin, direction, range, instances);
  const uint mode = CensusMode();
  if (nee_census_on && !CensusScatters(mode) && (nee_census.x & 31u) < 31u) {
    const NeeCensusVertex vertex = nee_census_vertex;
    const float side = (dot(direction, vertex.normal) >= 0.f) ? 1.f : -1.f;  // UnseenLight's pick (N.L)
    const float3 face_side = vertex.surface.face_normal * side;
    const float3 normal_side = vertex.normal * side;
    const CensusStarts starts = CensusStartsAt(face_side, normal_side);
    const float3 posw = vertex.surface.position;
    if (mode == CENSUS_NC) {
      nee_census += uint4(1u + NeeCensusSelf(posw, direction, range, instances, 32u),
                          NeeCensusSelf(starts.f, direction, range, instances, 1u) + NeeCensusSelf(starts.o, direction, range, instances, 32u),
                          NeeCensusPast(posw, face_side, distance(starts.f, posw), instances, 1u)
                              + NeeCensusPast(vertex.ray_point, normal_side, distance(starts.o, vertex.ray_point), instances, 32u),
                          NeeCensusPast(posw, face_side, 10.f * SurfaceOffset(distance(posw, Camera())), instances, 1u)
                              + NeeCensusSelf(starts.c, direction, range, instances, 32u));
    } else if (mode == CENSUS_NI) {
      const float tolerance = max(0.001f, max(max(CensusMagnitude(posw), CensusMagnitude(vertex.origin)), vertex.ray_t) * (64.f / 8388608.f));
      const float3 mutant = HitSurfacePoint(vertex.record_index, vertex.primitive_index + 1u, vertex.barycentrics, vertex.object_to_world, direction).position;
      const bool identity = all(vertex.object_to_world[0] == float4(1.f, 0.f, 0.f, 0.f)) && all(vertex.object_to_world[1] == float4(0.f, 1.f, 0.f, 0.f))
                            && all(vertex.object_to_world[2] == float4(0.f, 0.f, 1.f, 0.f));
      const uint c_self = NeeCensusSelf(starts.c, direction, range, instances, 1u);
      nee_census += uint4(1u + ((distance(posw, vertex.ray_point) > tolerance) ? 32u : 0u),
                          identity ? c_self : (c_self * 32u),
                          ((vertex.surface.error_scale >= 2.f * CensusMagnitude(posw)) ? c_self : 0u) + NeeCensusSelf(starts.fr, direction, range, instances, 32u),
                          NeeCensusSelf(starts.bx, direction, range, instances, 1u) + ((distance(mutant, vertex.ray_point) > tolerance) ? 32u : 0u));
    }
  }
  return blocked;
}
#define NEE_OCCLUDED(origin, direction, range, instances) NeeCensusOccluded(origin, direction, range, instances)
#define NEE_OCCLUDED_FROM(origin, direction, t_min, range, instances) NeeCensusOccluded(origin, direction, range, instances)  // the census asks hits alone: their rays begin at 0

// PC, PL, PS and PX at the scatter: `leaving_normal` the pool normal on the leaving side, `direction` the next ray's.
void PathCensusStart(float3 leaving_normal, float3 direction) {
  const uint mode = CensusMode();
  if (!nee_census_on || !CensusScatters(mode) || (nee_census.x & 31u) >= 31u) return;
  const NeeCensusVertex vertex = nee_census_vertex;
  const float3 face_side = vertex.surface.face_normal * ((dot(leaving_normal, vertex.normal) >= 0.f) ? 1.f : -1.f);
  const CensusStarts starts = CensusStartsAt(face_side, leaving_normal);
  const float3 posw = vertex.surface.position;
  if (mode == CENSUS_PC) {
    nee_census += uint4(1u + NeeCensusSelf(posw, direction, NEE_CENSUS_REACH, NO_GRASS_SMOKE, 32u),
                        NeeCensusSelf(starts.f, direction, NEE_CENSUS_REACH, NO_GRASS_SMOKE, 1u)
                            + NeeCensusSelf(starts.o, direction, NEE_CENSUS_REACH, NO_GRASS_SMOKE, 32u),
                        NeeCensusPast(posw, face_side, distance(starts.f, posw), NO_GRASS_SMOKE, 1u)
                            + NeeCensusPast(vertex.ray_point, leaving_normal, distance(starts.hab, vertex.ray_point), NO_GRASS_SMOKE, 32u),
                        NeeCensusPast(posw, face_side, 10.f * SurfaceOffset(distance(posw, Camera())), NO_GRASS_SMOKE, 1u)
                            + NeeCensusSelf(starts.hab, direction, NEE_CENSUS_REACH, NO_GRASS_SMOKE, 32u));
    return;
  }
  // Census v3: base P = posw, base Q = vertex.ray_point. Hab's chord from P has one direction value and one length, both
  // used by pHabP and pWH.
  const CensusCrossing f_from_p = CensusSegment(posw, starts.f);
  const float hab_reach = distance(starts.hab, posw);
  const float3 hab_direction = (starts.hab - posw) / hab_reach;
  const CensusCrossing hab_from_p = CensusCrossingAlong(posw, hab_direction, hab_reach);
  if (mode == CENSUS_PL) {
    const float wide_reach = (hab_reach > 0.f) ? max(10.f * SurfaceOffset(distance(posw, Camera())), hab_reach) : 0.f;
    const CensusCrossing wide_hab_from_p = CensusCrossingAlong(posw, hab_direction, wide_reach);
    const CensusCrossing f_from_q = CensusSegment(vertex.ray_point, starts.f);
    const CensusCrossing hab_from_q = CensusSegment(vertex.ray_point, starts.hab);
    nee_census += uint4(1u + 32u * uint(wide_hab_from_p.met), uint(f_from_p.met) + 32u * uint(hab_from_p.met),
                        uint(f_from_q.met) + 32u * uint(hab_from_q.met),
                        NeeCensusPast(posw, face_side, distance(starts.f, posw), NO_GRASS_SMOKE, 1u)
                            + NeeCensusPast(vertex.ray_point, leaving_normal, distance(starts.hab, vertex.ray_point), NO_GRASS_SMOKE, 32u));
    return;
  }
  const bool d1 = f_from_p.met && !hab_from_p.met;
  const bool d2 = hab_from_p.met && !f_from_p.met;
  const bool large_extent = vertex.surface.error_scale >= 2.f * CensusMagnitude(posw);
  if (mode == CENSUS_PS) {
    const bool transformed = !(all(vertex.object_to_world[0] == float4(1.f, 0.f, 0.f, 0.f)) && all(vertex.object_to_world[1] == float4(0.f, 1.f, 0.f, 0.f))
                               && all(vertex.object_to_world[2] == float4(0.f, 0.f, 1.f, 0.f)));
    nee_census += uint4(1u + 32u * uint(large_extent), uint(d1) + 32u * uint(d2), uint(d1 && transformed) + 32u * uint(d2 && transformed),
                        uint(d1 && large_extent) + 32u * uint(d2 && large_extent));
    return;
  }
  // PX. d1 and d2 never hold together: their classes read the one crossing that only its own arm meets, X1 for d1 and
  // X2 for d2.
  bool other = false;
  bool coplanar = false;
  if (d1 || d2) {
    CensusCrossing crossed = hab_from_p;
    if (d1) crossed = f_from_p;
    other = crossed.instance_id != vertex.instance_id || any(crossed.object_to_world[0] != vertex.object_to_world[0])
            || any(crossed.object_to_world[1] != vertex.object_to_world[1]) || any(crossed.object_to_world[2] != vertex.object_to_world[2]);
    const SurfacePoint crossed_point = HitSurfacePoint(crossed.instance_id + crossed.geometry_index, crossed.primitive_index, 0.f,  // any point of it: the normal alone
                                                       crossed.object_to_world, direction);
    coplanar = abs(dot(crossed_point.face_normal, vertex.surface.face_normal)) >= 0.9999f;
  }
  const bool d1_far = d1 && f_from_p.t > hab_reach;
  const CensusCrossing fr_from_q = CensusSegment(vertex.ray_point, starts.fr);
  nee_census += uint4(1u + 32u * uint(fr_from_q.met), uint(d1_far) + 32u * uint(d1_far && large_extent),
                      uint(d1 && other) + 32u * uint(d2 && other), uint(d1 && coplanar) + 32u * uint(d2 && coplanar));
}
#else
#define NEE_OCCLUDED(origin, direction, range, instances) OCCLUDED_KIND_A(origin, direction, range, instances)
#define NEE_OCCLUDED_FROM(origin, direction, t_min, range, instances) OCCLUDED_KIND_A_FROM(origin, direction, t_min, range, instances)
#endif

// A local light picked for a surface (LocalLight's and TorchLight's picks): its index, the light arriving from it (LightArriving: toward `direction`, from
// `light_distance` away) and its weight: PickLocalLight's resampling weight (its odds weight / total), PickTorchLight's RIS
// weight (the light's factor); 0: none picked. `uv`: the point of a real torch's sphere that the three are of, as a path's
// reservoir keeps it (RTXDI_SampledLightData); 0 for the others, whose light and direction are the centre's.
struct LightPick {
  uint index;
  uint uv;
  float3 arriving;
  float3 direction;
  float light_distance;
  float weight;
};

// Whether a ray from `surface` reaches a local light `light_distance` away toward `direction` (it ends at
// VisibilityReach; from a drawn place, where it begins `t_min` along, at PlaceReach). MUTANT_BRIDGE_PATHRADIANCE_REACH (U9-0's per-function
// control, tests only, unified builds): inverted.
bool LightReaches(float3 surface, float3 direction, float light_distance, float t_min = 0.f) {
  const bool reaches = !NEE_OCCLUDED_FROM(surface, direction, t_min,
                                          (t_min > 0.f) ? PlaceReach(light_distance, t_min) : VisibilityReach(light_distance, REUSE_RAY_OFFSET), NO_GRASS_SMOKE);
#if defined(MUTANT_BRIDGE_PATHRADIANCE_REACH) && defined(UNIFIED_PT)
  return MUTANT_LIVE ? !reaches : reaches;
#else
  return reaches;
#endif
}

// The share of a light sample that a surface gives back on the side it arrives from: a leaf or sheet gives back what it does not let
// through, as for the rays' own light, so that both see one material [NV: RTXPT PathTracer/BSDFs/BxDF.hlsli:845-846, :884, :895:
// (1 - diffTrans) in front and diffTrans behind, for a light sample as for a draw].
float FrontShare(float transmittance) {
#if defined(MUTANT_LEAF_WHOLE_FRONT)
  return 1.f;  // tests only
#else
  return 1.f - transmittance;
#endif
}

// The side of a surface that a light at `place` lies on: its normal there, and the `share` of the light's sample it gives back,
// FrontShare in front, `transmittance` behind [NV: RTXPT PathTracer/BSDFs/BxDF.hlsli:215-222, :845-846].
float3 LitSide(float3 surface, float3 normal, float transmittance, float3 place, out float share) {
  const bool behind = transmittance > 0.f && dot(normal, place - surface) < 0.f;
  share = behind ? transmittance : FrontShare(transmittance);
#if defined(MUTANT_LEAF_BACK_DARK)
  if (behind) share = 0.f;  // tests only
#endif
  return behind ? -normal : normal;
}

// Where a light sample's shadow ray toward `direction` leaves a surface: its `surface` point, or the one `behind` it for a light at the
// back of a leaf or sheet, which would block its own light else [NV: RTXPT PathTracer/PathTracerNEE.hlsli:173-189: the light's side, by
// the shading normal].
float3 LitFrom(float3 surface, float3 behind, float3 normal, float transmittance, float3 direction) {
#if defined(MUTANT_LEAF_TORCH_START)
  return surface;  // tests only
#else
  return (transmittance > 0.f && dot(normal, direction) < 0.f) ? behind : surface;
#endif
}

// One of the first 32 local lights picked for a surface the screen never saw by what it would give (LightArriving: its
// colour, its shader's falloff, its angle; reservoir sampling with one number `u`); `total` the weights' sum.
// MUTANT_BRIDGE_PATHRADIANCE_LOCAL_PICK (tests only, unified builds): the picked light x 1.001.
// [OURS until R-1942 8.1 G2 / U6f: the first 32 in importance order, the request's old light list size]
LightPick PickLocalLight(float3 surface, float3 normal, float u, out float total, float transmittance = 0.f) {
  total = 0.f;
  LightPick pick = (LightPick)0;
  [loop]
  for (uint index = 0u; index < min(light_count, 32u); ++index) {
    float3 direction;
    float light_distance;
    float share;
    const float3 side = LitSide(surface, normal, transmittance, lights[index].xyz, share);
    const float3 arriving = LightArriving(index, surface, side, direction, light_distance) * share;
    const float weight = Luminance(arriving);
    if (weight <= 0.f) continue;
    total += weight;
    const float odds = weight / total;
    if (u < odds) {
      pick.index = index;
      pick.arriving = arriving;
      pick.weight = weight;
      pick.direction = direction;
      pick.light_distance = light_distance;
      u /= odds;
    } else {
      u = saturate((u - odds) / max(1.f - odds, 1e-6f));
    }
  }
#if defined(MUTANT_BRIDGE_PATHRADIANCE_LOCAL_PICK) && defined(UNIFIED_PT)
  if (MUTANT_LIVE) pick.arriving *= 1.001f;
#endif
  return pick;
}

// The local lights' light on a surface the screen never saw: PickLocalLight's light weighted back by its odds, if a ray
// reaches it.
float3 LocalLight(float3 surface, float3 normal, float u, float transmittance, float3 behind) {
  float total;
  const LightPick pick = PickLocalLight(surface, normal, u, total, transmittance);
  if (pick.weight <= 0.f || !LightReaches(LitFrom(surface, behind, normal, transmittance, pick.direction), pick.direction, pick.light_distance)) return 0.f;
  return pick.arriving * (total / pick.weight) * TorchFogLeft(LightReal(pick.index), surface + pick.direction * pick.light_distance, surface);
}

// Whether a shadow ray `toward_sun` (a point of its disk) leaves a surface facing `normal`: from its `surface` point, or from
// `behind` it where that point is at its back (leaves, cloth and sails pass it through). MUTANT_BRIDGE_PATHRADIANCE_SUN_REACH (U9-0's
// per-function control, tests only, unified builds): inverted.
bool SunReaches(float3 surface, float3 behind, float3 normal, float3 toward_sun, float t_min = 0.f) {
  const bool reaches = !NEE_OCCLUDED_FROM((dot(normal, toward_sun) > 0.f) ? surface : behind, toward_sun, t_min, 1.0e4f, NO_GRASS_SMOKE);
#if defined(MUTANT_BRIDGE_PATHRADIANCE_SUN_REACH) && defined(UNIFIED_PT)
  return MUTANT_LIVE ? !reaches : reaches;
#else
  return reaches;
#endif
}

// The sun's light a surface sends back (its base colour lit) once the sun's light is known (light_kept[1]: the game's, else
// learned): by the screen's traced `visibility` there (0 to 1), else (below 0) where SunReaches (from its `surface`, or from
// `behind` it through leaves, cloth and sails at their `transmittance`) along one point of its disk, `disk`, which gives the
// angle too [NV: RTXPT Rtxpt\Shaders\IntroSample\IntroHitLighting.hlsli:98-111]. The screen's visibility is of all its points.
float3 SunLit(float3 surface, float3 behind, float3 normal, float3 albedo, float transmittance, float visibility, float2 disk) {
  const float4 centre = sun[uint2(0, 0)];
  const float3 toward_sun = (visibility >= 0.f) ? centre.xyz : SunLightPoint(centre.xyz, disk);
  const float n_dot_l = dot(normal, toward_sun);
  const float sun_share = (n_dot_l > 0.f) ? (n_dot_l * FrontShare(transmittance)) : (-n_dot_l * transmittance);
  if (centre.w == 0.f || sun_share <= 0.f || light_kept[1].w <= 0.f) return 0.f;
  if (visibility >= 0.f) return albedo * light_kept[1].rgb * (sun_share * visibility);
  if (!SunReaches(surface, behind, normal, toward_sun)) return 0.f;
  return albedo * light_kept[1].rgb * sun_share;
}

// A hit's point of the sun's disk for SunLit, on its light picks' lanes `light_seed`: the picks and the sun have own numbers.
float2 HitSunDisk(uint4 light_seed) {
  return float2(Random(light_seed + uint4(0u, 0u, 0u, HIT_SUN_KIND_SHIFT)), Random(light_seed + uint4(0u, 0u, 0u, HIT_SUN_KIND_SHIFT + 1u)));
}

// Torch Light in Path-Traced GI (a request's LIGHTS_IN_PATHS). The reflections are asked with it where they read SHaRC (a voxel holds
// the torches' later light, so the hit's own is made fresh beside it [NV: dxvk-remix integrator_indirect.slangh:938-951]) and with
// real torches, which have no end: every hit then picks from all of them [NV: RTXPT PathTracer\PathTracerNEE.hlsli:315-357, at every
// vertex of a path, a mirror's too]. Without RTXDI's cells the reflections never are.
#if (defined(REFLECT) || defined(REFLECT_RESERVOIR)) && !defined(SHARC) && !defined(PATH_REGIR)
#define TORCH_LIGHT_IN_PATHS false
#else
#define TORCH_LIGHT_IN_PATHS ((lights_in_bounce & LIGHTS_IN_PATHS) != 0u)
#endif

// LocalLights' picks a surface (less noise from fires and torches than one).
static const uint LOCAL_LIGHT_PICKS = 2u;

// The local lights' light on a surface: LOCAL_LIGHT_PICKS of them picked by `seed`, Random's lanes (a pick's dimension +
// its number), each weighted by its share.
float3 LocalLights(float3 surface, float3 normal, uint4 seed, float transmittance = 0.f, float3 behind = 0.f) {
  float3 sum = 0.f;
  [unroll]
  for (uint pick = 0u; pick < LOCAL_LIGHT_PICKS; ++pick) sum += LocalLight(surface, normal, Random(seed + uint4(0u, 0u, 0u, pick)), transmittance, behind);
  return (1.f / LOCAL_LIGHT_PICKS) * sum;
}

// RTXPT's firefly filter on the sky and the sun a path meets, in both of a pass's builds (build.ps1 DxcHits) [NV:
// PathTracer.hlsli:312-316 with and without PT_NEE_ENABLED], and on the torches NEE-AT picks. A torch of the light grid's is cut by
// TorchLightSent alone.
#if defined(PATH_NEEAT) && !defined(PATH_FIREFLY)
#define PATH_FIREFLY
#endif
#if defined(SHARC) || defined(PATH_FIREFLY) || defined(RT_HIT_MATERIALS)
#define PATH_CONE
// The ray cone of a path, RTXPT's.
struct PathCone {
  float width;      // metres, at the ray's start
  float angle;      // the whole cone's, radians
  float roughness;  // the sum over the surfaces it scattered at [NV: RXu:317-326, rt_sharc_path.hlsli]
  float travelled;  // metres from the camera, the way to the first surface with it [NV: RTXPT PathState.hlsli:95]
#if defined(PATH_FIREFLY)
  float firefly_k;  // the firefly filter's part of its threshold here (rt_neeat.hlsli NeeatPath)
#endif
};
static PathCone path_start;  // of the ray PathRadiance is asked for: its caller's (ScreenCone)

// The cone after a ray of `ray_length` metres [NV: RTXPT PathTracer.hlsli:212-216 UpdatePathTravelledLengthOnly].
void ConeReaches(float ray_length, inout PathCone cone) {
  cone.width += cone.angle * ray_length;
  cone.travelled += ray_length;
}

// Whether a light cache's cell of `cell` metres may answer the ray that ends there with `cone`: the ray is longer than the cell's diagonal,
// and its footprint by the roughnesses met is wider than the cell [NV: SHaRC 1.8.3 AGENTS.md:514-541; dxvk-remix a437ee8c
// sharc_integrator_utilities.slangh:251-262]; with sharc_cone_voxels over 0 the cone wider than that many cells instead [NV: RTXPT 303b408
// PathTracerSHaRC.hlsli:273-276, 3.5 by Rtxpt\Sharc\SharcIntegration.h:60]. So a mirror's ray never asks a cell.
bool CellAnswers(float ray_length, PathCone cone, float cell) {
#if defined(MUTANT_CELL_ANY_CONE)
  return true;  // tests only
#else
  float reach = cone.width / max(sharc_cone_voxels, 1e-6f);
  if (sharc_cone_voxels <= 0.f) {
    const float roughness = min(cone.roughness, 0.99f);
    const float alpha = roughness * roughness;
    reach = ray_length * sqrt(0.5f * alpha * alpha / (1.f - alpha * alpha));
  }
  return !(ray_length <= cell * 1.7320508f || reach <= cell);
#endif
}
#endif

#if defined(PATH_FIREFLY)
#if defined(PATH_NEEAT) && !defined(PATH_REGIR)
#error PATH_NEEAT needs PATH_REGIR: the whole list and RTXDI's random numbers
#endif
#include "./rt_neeat.hlsli"
// Builds apart, not a branch (rt_d3d12.hpp neeat_twins_): with both ways to pick in one build a day's paths, which pick no torch, took 9 to
// 10 % longer [NV: RTXPT compiles its light picking in or out, Sample.cpp:1313 PT_NEE_ENABLED].
// Where a surface stands in its path, for the filter and NEE-AT's pick there: PathRadiance and SHaRC's update keep it.
struct PathPlace {
  uint2 pixel;        // the render pixel the path belongs to: its votes and its tile's list
  float3 colour;      // what the surface the screen shows sends on of the path's light: in the votes' weight alone
  float3 throughput;  // the path's from that surface to this one
  PathCone cone;      // here
};
// A surface of no path (the radiance cache's fill, a kept sample looked at again, the probes): it picks from the list of all alone,
// its cone as wide as its way is long, and its votes fall outside the picture, where a write is none.
static const PathPlace NO_PATH = {uint2(0xFFFFu, 0xFFFFu), float3(1.f, 1.f, 1.f), float3(1.f, 1.f, 1.f), {1.f, 1.f, 0.f, 1.f, 1.f}};
static PathPlace path_place = NO_PATH;
#endif

#if defined(PATH_CONE)
// The cone after a scatter with `density` a unit of solid angle (a mirror's: 1e30) at a surface of `roughness` (its lobe's
// alpha is the square), by a lobe taken with the chance `lobe_share` [NV: RTXPT PathTracerHelpers.hlsli:181-184, PathTracerHandleHit.hlsli:116,
// :153].
PathCone ScatteredCone(PathCone cone, float density, float roughness, float lobe_share) {
  cone.angle = min(cone.angle + 0.6f * acos(max(-1.f, 1.f - 1.f / (6.2831853f * density))), 6.2831853f);
  cone.roughness += roughness;
#if defined(PATH_FIREFLY)
  cone.firefly_k = ComputeNewScatterFireflyFilterK((lpfloat)cone.firefly_k, density, lobe_share);
#endif
  return cone;
}

// A pixel's cone at the camera [NV: RTXPT PathTracerShared.h:138, PathTracer.hlsli:67, :78].
PathCone CameraCone() {
  PathCone cone = (PathCone)0;
  cone.angle = atan(2.f / (length(view_projection[1].xyz) * height));
#if defined(PATH_FIREFLY)
  cone.firefly_k = 1.f;
#endif
  return cone;
}

// The cone of a ray leaving a surface the camera sees `depth` metres away: a pixel's, after that scatter (`lobe_share`: ScatteredCone's).
PathCone ScreenCone(float depth, float density, float roughness, float lobe_share = 1.f) {
  PathCone cone = CameraCone();
  ConeReaches(depth, cone);
  return ScatteredCone(cone, density, roughness, lobe_share);
}
#endif

// Torch Light in Path-Traced GI's ReGIR (PT DI step 3, T2; the PATH_REGIR builds): the paths request built its cells
// (rt_regir_presample.hlsl, LIGHTS_REGIR).
#if defined(PATH_REGIR)
#include "./rt_rtxdi_bridge.hlsli"
#include "Rtxdi/Utils/SampledLightData.hlsli"
#include "./rt_light_point.hlsli"
#define TORCH_REGIR (TORCH_LIGHT_IN_PATHS && (lights_in_bounce & LIGHTS_REGIR) != 0u)
// A surface's picks from its cell, resampled.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RenderPasses/LightingPasses/LightingPasses.cpp:58-59 RTXDI's path
// tracer's secondary surfaces: ReGIR_RIS, numLocalLightSamples 2. Measured (B12C2, pdi3_): total +0.06 ms day
// [G-1125-123] (over the +0.05 budget) / +0.04 night [G-1125-126]; noise p75 x1.001 / x1.071 at 29 / 128 lights
// (row-off base x1.149 / x1.229); E4 128 paired -0.0105 +- 0.036, its mean ~1 % below the base.
static const uint TORCH_CANDIDATES = 2u;
#else
#define TORCH_REGIR false
#endif
// The lights TorchLight covers: the whole list's, else LocalLight's (b4's first 32).
// [OURS until R-1942 8.1 G2 / U6f: the first 32 in importance order, the request's old light list size]
#if defined(PATH_REGIR)
#define TORCH_LIGHT_COUNT (TORCH_REGIR ? listed_lights : min(light_count, 32u))
#else
#define TORCH_LIGHT_COUNT min(light_count, 32u)
#endif

// The local lights' light on a surface (`seed`: Random's lanes). With TORCH_REGIR all of them (not only the first 32):
// TORCH_CANDIDATES of its ReGIR cell's picks (RTXDI's; the uniform pick of all lights outside the onion) resampled by
// what each gives it (LightArriving, RTXDI's streaming RIS), the one kept weighted back by its RIS weight if a ray
// reaches it; its numbers RTXDI's sampler on the seed's kind + TORCH_KIND_SHIFT. Else LocalLights (the RTXDI-less builds:
// LocalLights itself, today's shaders to the byte; a function around it reordered dxc's SHaRC paths).
#if defined(PATH_REGIR)
// A point of a real torch's sphere for one sample, in the 16 bits a side that a path's reservoir keeps of it.
uint TorchPointWord(inout RTXDI_RandomSamplerState rng) {
  RTXDI_SampledLightData at = RTXDI_SampledLightData_CreateInvalidData();
  const float u = RTXDI_GetNextRandom(rng);
  RTXDI_SampledLightData_SetUVData(at, float2(u, RTXDI_GetNextRandom(rng)));
  return at.uvData;
}

// TorchLight's pick for a surface: TORCH_CANDIDATES of the ReGIR `cell`'s picks (its caller's sampler built it) resampled
// by what each gives it (LightArriving, RTXDI's streaming RIS) on `rng`; the pick's weight its RIS weight. A real torch gives it
// what the candidate's own point of its sphere does, drawn on `point_rng` [NV: RTXDI-Library DI\InitialSampling.hlsli:284 a uv
// a candidate; RTXPT PathTracer\PathTracerNEE.hlsli:118-122], and the pick is that point: one RTXDI keeps, in 16 bits a side.
// MUTANT_BRIDGE_PATHRADIANCE_TORCH_PICK (tests only, unified builds): the picked light x 1.001.
LightPick PickTorchLight(RTXDI_LocalLightSelectionContext cell, float3 surface, float3 normal, inout RTXDI_RandomSamplerState rng,
                         inout RTXDI_RandomSamplerState point_rng, float transmittance = 0.f) {
  RTXDI_DIReservoir kept = RTXDI_EmptyDIReservoir();
  LightPick pick = (LightPick)0;
  [loop]
  for (uint candidate = 0u; candidate < TORCH_CANDIDATES; ++candidate) {
    RAB_LightInfo light;
    uint index;
    float weight;
    RTXDI_SelectNextLocalLight(cell, RTXDI_GetNextRandom(rng), light, index, weight);
    // Set where LightArriving is not asked (weight 0: StreamSample keeps no light of target 0, so never read): left unset,
    // dxc carried the last one around PathRadiance's vertex loop and the driver gave rt_path_one_omm 128 registers, not
    // 96 (+18% on its pass, R-1952).
    float3 direction = 0.f;
    float light_distance = 0.f;
    float3 arriving = 0.f;
    RTXDI_SampledLightData at = RTXDI_SampledLightData_CreateInvalidData();
    if (weight > 0.f) {
      const ListedLight torch = ListedLightOf(index, false);
      float share;
      if ((torch.kind & TORCH_REAL) != 0u) {
        at.uvData = TorchPointWord(point_rng);
        float chance;
        const float3 light_point = LightPoint(surface, torch.place.xyz, light_size, RTXDI_SampledLightData_GetUVDataFloat2(at), true, chance);
        const float3 side = LitSide(surface, normal, transmittance, light_point, share);
        arriving = RealListedLightArriving(torch, surface, side, light_point, direction, light_distance);
      } else {
        const float3 side = LitSide(surface, normal, transmittance, torch.place.xyz, share);
        arriving = ListedLightArriving(index, surface, side, direction, light_distance);
      }
      arriving *= share;
    }
    if (RTXDI_StreamSample(kept, index, 0.f, RTXDI_GetNextRandom(rng), Luminance(arriving), weight / (float)TORCH_CANDIDATES)) {
      pick.index = index;
      pick.uv = at.uvData;
      pick.arriving = arriving;
      pick.direction = direction;
      pick.light_distance = light_distance;
    }
  }
  RTXDI_FinalizeResampling(kept, 1.f, 1.f);
  pick.weight = kept.weightSum;
#if defined(MUTANT_BRIDGE_PATHRADIANCE_TORCH_PICK) && defined(UNIFIED_PT)
  if (MUTANT_LIVE) pick.arriving *= 1.001f;
#endif
  return pick;
}

float3 TorchLight(float3 surface, float3 normal, uint4 seed, float transmittance = 0.f, float3 behind = 0.f) {
  if (TORCH_REGIR) {
    RTXDI_RandomSamplerState rng = RabSampler(seed + uint4(0u, 0u, 0u, TORCH_KIND_SHIFT));
    const RAB_Surface at = {surface, normal};
    const RTXDI_LocalLightSelectionContext cell =
        RTXDI_InitializeLocalLightSelectionContextReGIRRIS(rng, RegirLights(), RegirLightTiles(), regir, at);
    RTXDI_RandomSamplerState point_rng = RabSampler(seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT));
    const LightPick pick = PickTorchLight(cell, surface, normal, rng, point_rng, transmittance);
    if (pick.weight <= 0.f || !LightReaches(LitFrom(surface, behind, normal, transmittance, pick.direction), pick.direction, pick.light_distance)) return 0.f;
    return pick.arriving * pick.weight * TorchFogLeft((ListedLightOf(pick.index, false).kind & TORCH_REAL) != 0u, surface + pick.direction * pick.light_distance, surface);
  }
  return LocalLights(surface, normal, seed, transmittance, behind);
}
#else
#define TorchLight LocalLights
#endif

// The local lights' light on a path's hit (UnseenLight). In SHaRC's builds its ray aims at a point of the torch's sphere,
// whatever the denoiser: else the cache would change with it [NV: RTXPT
// Rtxpt\Shaders\PathTracer\Lighting\PolymorphicLight.hlsli:107, always]. [OURS: the light stays its shader's, the
// centre's, where RTXPT weighs the point aimed at: the game's torches are points with a falloff of their own, the sphere is ours
// and softens their shadow alone.] The update takes one torch a hit [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:56 NEEFullSamples].
// A real torch's pick is of such a point already, its light the point's, as RTXPT has it.
// A surface the screen shows keeps TorchLight's centre: the older reuse forms' Validate asks for that same light again. Else
// TorchLight, those builds' bytes.
#if defined(SHARC)
#include "./rt_light_point.hlsli"
float3 HitTorchLight(float3 surface, float3 normal, uint4 seed, float transmittance, float3 behind) {
#if SHARC_UPDATE
  const uint picks = 1u;
#else
  const uint picks = TORCH_REGIR ? 1u : LOCAL_LIGHT_PICKS;
#endif
  float3 sum = 0.f;
  [loop]
  for (uint index = 0u; index < picks; ++index) {
    const uint4 own_seed = seed + uint4(0u, 0u, 0u, index);
    LightPick pick;
    float weight;
    float3 place;
    bool real;
#if defined(PATH_REGIR)
    if (TORCH_REGIR) {
      RTXDI_RandomSamplerState rng = RabSampler(own_seed + uint4(0u, 0u, 0u, TORCH_KIND_SHIFT));
      const RAB_Surface at = {surface, normal};
      const RTXDI_LocalLightSelectionContext cell =
          RTXDI_InitializeLocalLightSelectionContextReGIRRIS(rng, RegirLights(), RegirLightTiles(), regir, at);
      RTXDI_RandomSamplerState point_rng = RabSampler(own_seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT));
      pick = PickTorchLight(cell, surface, normal, rng, point_rng, transmittance);
      weight = pick.weight;
      const ListedLight torch = ListedLightOf(pick.index, false);
      place = torch.place.xyz;
      real = (torch.kind & TORCH_REAL) != 0u;
    } else
#endif
    {
      float total;
      pick = PickLocalLight(surface, normal, Random(own_seed), total, transmittance);
      weight = total / max(pick.weight, 1e-30f);
      place = lights[pick.index].xyz;
      real = LightReal(pick.index);
    }
    if (pick.weight <= 0.f) continue;
    if (real) {
      if (LightReaches(LitFrom(surface, behind, normal, transmittance, pick.direction), pick.direction, pick.light_distance)) sum += pick.arriving * weight * TorchFogLeft(true, surface + pick.direction * pick.light_distance, surface);
      continue;
    }
    float chance;
    const float2 random = float2(Random(own_seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT)),
                                 Random(own_seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT + TORCH_KIND_SHIFT)));
    const float3 to_point = LightPoint(surface, place, light_size, random, false, chance) - surface;
    const float point_distance = length(to_point);
    if (LightReaches(LitFrom(surface, behind, normal, transmittance, to_point), to_point / point_distance, point_distance)) sum += pick.arriving * weight;
  }
  return sum / picks;
}
#else
#define HitTorchLight TorchLight
#endif

#if defined(PATH_NEEAT)
// The torches' light on a surface a path meets, by NVIDIA's NEE-AT in place of TorchLight, HitTorchLight and TorchLightSent: every
// torch of the list is a sphere, its light the point's the ray goes to (the game's own light is the centre's) [NV: RTXPT
// PathTracer\PathTracerNEE.hlsli:80-359, at every vertex]. Its firefly filter limits a sample, not RTX Remix's 1000. The surface's
// base colour `albedo` is not in the light it gives back: the votes and the filter alone take it from here.
struct HitTorches {
  float3 position;
  float3 normal;
  float transmittance;
  float3 LightAt(uint light, float2 random, out float3 light_point, out float point_chance) {
    light_point = 0.f;
    point_chance = 1.f;
    if (light >= listed_lights) return 0.f;
    const ListedLight torch = ListedLightOf(light, false);
    const bool real = (torch.kind & TORCH_REAL) != 0u;
    light_point = LightPoint(position, torch.place.xyz, light_size, random, real, point_chance);
    float3 direction;
    float light_distance;
    float share;
    const float3 side = LitSide(position, normal, transmittance, real ? light_point : torch.place.xyz, share);
    if (real) return RealListedLightArriving(torch, position, side, light_point, direction, light_distance) * share;
    return ListedLightArriving(light, position, side, direction, light_distance) * share;
  }
};
float3 NeeatTorchLight(float3 surface, float3 normal, float3 albedo, uint4 seed, float transmittance = 0.f, float3 behind = 0.f) {
  RTXDI_RandomSamplerState rng = RabSampler(seed + uint4(0u, 0u, 0u, TORCH_KIND_SHIFT));
  const HitTorches torches = {surface, normal, transmittance};
  const LightSampler light_sampler =
      NeeatSampler(path_place.pixel, LightSampler::IsScreenSpaceCoherentHeuristic(neeat_control, path_place.cone.width, path_place.cone.travelled));
  const NeeatPath path = {albedo, Average(path_place.colour * path_place.throughput), path_place.cone.firefly_k};
  float3 light = 0.f;
  [loop]
  for (uint ray = 0u; ray < NEEAT_RAYS; ++ray) {
    NeeatPick pick = NeeatPickLight(light_sampler, torches, rng);
    if (pick.light == NEEAT_INVALID_LIGHT_INDEX) continue;
    const float3 to_light = pick.light_point - surface;
    const float light_distance = length(to_light);
    if (!LightReaches(LitFrom(surface, behind, normal, transmittance, to_light), to_light / max(light_distance, 1e-6f), light_distance)) continue;
    pick.arriving *= TorchFogLeft((ListedLightOf(pick.light, false).kind & TORCH_REAL) != 0u, pick.light_point, surface);
    light += pick.arriving * NeeatWeight(light_sampler, pick, path, rng);
  }
  return light;
}
#endif

// Whether a surface the screen never saw takes the local lights' light (UnseenLight's TorchLight): not where a surface the
// screen shows sends none of theirs back (SeenDiffuseLight, with the game's sun light, without Torch Light in Path-Traced
// GI): a surface out of sight sent more than it did once seen, the torches' share (the paths' probe, 640 x 360 at ATN's
// rows: the unseen route x1.17 the seen route's light over the screen's surfaces, x1.77 where the lights gave 30% of it,
// x0.98 without them; ATN 2026-11-16: wall corners out of sight too bright until seen, the radiance cache keeping their
// light). MUTANT_BRIDGE_PATHRADIANCE_UNSEEN_LIGHTS (U9-0's per-function control, tests only, unified builds): inverted.
bool UnseenLocalLights() {
  const bool seen_without_lights = SeenLightRelit() && !TORCH_LIGHT_IN_PATHS;
  const bool taken = (path_flags & PATH_LOCAL_LIGHTS) != 0u && !seen_without_lights;
#if defined(MUTANT_BRIDGE_PATHRADIANCE_UNSEEN_LIGHTS) && defined(UNIFIED_PT)
  return MUTANT_LIVE ? !taken : taken;
#else
  return taken;
#endif
}

// The torch light a path's hit sends back, `light` with its base colour in it: a real torch's sample is cut to TORCH_SAMPLE_MOST
// there, before the path's throughput (the reservoirs of RTXDI's ReSTIR PT take it whole). [NV: the place RTXPT's,
// PathTracer\PathTracerNEE.hlsli:240-261, the number RTX Remix's (torch_falloff.hlsli): two NVIDIA forms joined; RTXPT's holds
// the hit's whole reflectance, a path's hit here has no shine.] A frame's torches are all real or none.
float3 TorchLightSent(float3 light) {
#if defined(PATH_REGIR)
  const uint kind = TORCH_REGIR ? ListedLightOf(0u, false).kind : LightKind(0u);
#else
  const uint kind = LightKind(0u);
#endif
  return ((kind & TORCH_REAL) != 0u) ? TorchSampleKept(light) : light;
}

// The sun's light a surface a path meets sends back, at its own point of the sun's disk or by the screen's `visibility` there (SunLit).
// RTXPT's firefly filter cuts it as each of a hit's light samples alone, the torches' beside it, at every hit [NV:
// PathTracerNEE.hlsli:249-260, its sun a sample of the sky's map], with the chance of a point light for the disk's: up to 3 degrees the
// filter's own formula makes less than 0.05 % of the difference. A sample there sees the sun or not: a visibility between the two is the
// mean of such samples, each cut at its whole light.
float3 HitSunLight(float3 surface, float3 behind, float3 normal, float3 albedo, float transmittance, float visibility, uint4 light_seed) {
  const float3 light = SunLit(surface, behind, normal, albedo, transmittance, visibility, HitSunDisk(light_seed));
#if defined(PATH_FIREFLY)
  return light * FireflyShare((visibility > 0.f) ? light / visibility : light,
                              ComputeNewScatterFireflyFilterK((lpfloat)path_place.cone.firefly_k, 1e30f, 1.f));
#else
  return light;
#endif
}

// The light a surface the screen never saw sends back (its base colour lit): the sun's (HitSunLight) and, where
// UnseenLocalLights, the local lights' (TorchLight by `light_seed`), from the front or through a leaf or sheet (LitSide).
float3 UnseenLight(float3 surface, float3 behind, float3 normal, float3 albedo, float transmittance, uint4 light_seed) {
  float3 emitted = HitSunLight(surface, behind, normal, albedo, transmittance, -1.f, light_seed);
#if defined(PATH_NEEAT)
  if (UnseenLocalLights()) emitted += albedo * NeeatTorchLight(surface, normal, albedo, light_seed, transmittance, behind);
#else
  if (UnseenLocalLights()) emitted += TorchLightSent(albedo * HitTorchLight(surface, normal, light_seed, transmittance, behind));
#endif
  return emitted;
}

// The game's ambient on a surface facing `normal`, in its place where Path-Traced Ambient took it away: OpenSky, of no view, as
// KeptShade, which stands in without the game's cube [NV: RTXGI-DDGI ProbeTraceRGS.hlsl:199, the indirect light at a ray's hit
// by the hit's own normal]. With NVIDIA's Sky Light that map's own light there (EnvPlane): one sky for the rays and for the places
// that send none.
float3 AmbientAt(float3 normal) {
  if (env_fit[0].form == ENV_FORM_NVIDIA) return max(EnvPlane(normal), 0.f);
  return (sun[uint2(3, 0)].w != 0.f) ? OpenSky(normal) : KeptShade();
}

// A history reservoir's own surface `held` (last frame's position at the pixel it was made for) at `world`'s depth in last
// frame's view, within 10 % (X05). src: RTXDI-Library GI/TemporalResampling.hlsli:107-110, RTXDI_IsValidNeighbor's depth
// test (Utils/Math.hlsli:22, :27-31: |a - b| <= threshold max(a, b), linear depths); 0.1 = ours, the spatial merge's.
// SeenLastFrame tests the reprojected pixel, not the reservoir texel's own one (nor, under PATH_PERMUTE, the texel
// taken): a reservoir made at another depth leaked across edges (fidelity restir_gi_sharc_fog.md B5).
bool HistoryDepthMatches(float4 held, float3 world) {
  const float expected = ClipOf(world, previous_view_projection).w;
  const float seen = ClipOf(held.xyz, previous_view_projection).w;
  return held.w > 0.f && abs(seen - expected) <= 0.1f * max(seen, expected);
}

// RTXDI's temporal tap offsets by index (GI\TemporalResampling.hlsli :25-29's pattern "0 4 3 / 6 x 7 / 2 5 1", the
// values of RTXDI_CalculateTemporalResamplingOffset at radius 1, :30-42).
static const int2 HISTORY_TAP_OFFSETS[8] = { int2(-1, -1), int2(1, 1), int2(-1, 1), int2(1, -1),
                                             int2(0, -1), int2(0, 1), int2(-1, 0), int2(1, 0) };

// Path-Traced Ambient's sky arriving at a surface the screen shows at `pixel` (`world`, facing `normal`): the last paths' own there
// (own_sky), else the open sky as the game's ambient (or the learned shade without the game's cube).
// Which texel: RTXDI's search [NV: RTXDI-Library GI/TemporalResampling.hlsli:57-133], for every surface, also one last frame's picture
// did not show there (SeenLastFrame is not asked: the places' own tests decide): the reprojected one, then four around it from a
// random start, the first that kept a sky and whose own surface (its middle pixel's, TexelSurface) is at this depth; none: this
// frame's `pixel`'s untested (its fallback, zero motion, :70, :76-80, :105-107). With a checkerboard twice as far, and from a pixel
// last frame did not trace to the traced one beside it (:59, :95, Utils/Checkerboard.hlsli:32-33).
float3 ScreenSky(uint2 pixel, float3 world, float3 normal) {
  if ((path_flags & (PATH_SKY_HISTORY | PATH_HISTORY_VALID)) == (PATH_SKY_HISTORY | PATH_HISTORY_VALID)) {
    const uint set = ((path_flags & PATH_SKY_PARITY) != 0u) ? 0u : 1u;
    // Behind last frame's camera: the untested place alone.
    const float4 clip = ClipOf(world, previous_view_projection);
    const float2 last_place = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + LastPictureShift(clip.w)) * float2(width, height);
    const int2 reprojected = (clip.w > 0.f) ? int2(floor(clamp(floor(last_place), -64.f, 65536.f) / (float)bounce_scale)) : int2(-64, -64);
    const int radius = (bounce_field == 0u) ? 1 : 2;
    const uint search_start = uint(Random(uint4(pixel, frame, DIM_KEPT_SKY_SEARCH)) * 8.f);
    float4 kept = 0.f;
    [loop]
    for (uint tap = 0u; tap < 6u && kept.w <= 0.f; ++tap) {
      const bool fallback = tap == 5u;
      int2 texel = fallback ? int2(pixel / bounce_scale) : reprojected + ((tap == 0u) ? int2(0, 0) : HISTORY_TAP_OFFSETS[(search_start + tap) & 7u] * radius);
      // The pixels this frame traces are the ones last frame did not.
      if (bounce_field != 0u && CheckerboardTraced(uint2(texel), bounce_field)) texel.x += (bounce_field == 1u) ? -1 : 1;
      if (any(texel < 0) || any(texel >= int2(bounce_width, bounce_height))) continue;
      if (fallback || HistoryDepthMatches(KeptPosition(min(uint2(texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)), world)) {
        kept = own_sky[set][texel];
      }
    }
    if (kept.w > 0.f) return kept.rgb;
  }
  return AmbientAt(normal);
}

// With Path-Traced Ambient and the game's sun light (SunLightGiven) the light a surface the screen shows at `pixel` sends
// back, of no view, as a surface's nobody saw: its base colour `albedo` lit by the sun (by the traced visibility at
// `pixel` where this frame's) and Path-Traced Ambient's own sky there (ScreenSky). The screen's light holds the game's
// sun and sky specular toward the camera (Attila's sun light shaders add them to the diffuse light), not toward a path's
// start: taken as the light a surface sends everywhere, the faces in shade came out 14 to 22% brighter seen from a view
// toward the sun than from beside it (harness HARNESS_PEDESTAL; ATN 2026-11-13). With Torch Light in Path-Traced GI
// (LIGHTS_IN_PATHS) the local lights' too, as an unseen surface's (TorchLight by `light_seed`), or (T1, the PATH_REGIR
// builds) rt_lights' torch light at `pixel` where its tile listed every light reaching it: no rays. Its rays leave the surface at `pixel`: a flat
// soldier's pass over his card, whichever hit or kept sample asked.
float3 SeenDiffuseLight(uint2 pixel, float3 world, float3 normal, float3 albedo, uint4 light_seed) {
  const float visibility = ((path_flags & PATH_SUN_TRACED) != 0u) ? traced_visibility[pixel] : -1.f;
  // R-933's start for its sun and torch rays, where the paths' unseen vertices start theirs at NVIDIA's (PathRadiance,
  // R-1963). [OURS, kept: it stands for the screen pixel's own light, whose traced sun visibility and torch light
  // (rt_trace, rt_lights) start at that pixel's RayOrigin, and rt_cache_fill passes the pixel's depth-buffer point
  // itself, so its start follows the primary's (R-1946 P1 / P2, ATN's)]
  const float3 surface = world + normal * SurfaceOffset(distance(world, Camera()));
  const uint card_before = start_card;
#if !defined(MUTANT_SEEN_LIGHT_OTHER_CARD)  // tests only: the hit's card stays
  DrawnFace shown = DrawnFaceAt(int2(pixel), positions[pixel]);
  KnowSoldier(shown);
  start_card = shown.soldier - 1u;
#endif
  float3 light_leaving = HitSunLight(surface, world, normal, albedo, 0.f, visibility, light_seed) + albedo * ScreenSky(pixel, world, normal);
  if (TORCH_LIGHT_IN_PATHS && (path_flags & PATH_LOCAL_LIGHTS) != 0u) {
#if defined(SEEN_TORCH_LIGHT)
    // The reference build's (rt_reference.hlsli RefSeenTorchLight): every light's exact sum, not T1 / T2's draw.
    light_leaving += albedo * SEEN_TORCH_LIGHT(surface, normal, light_seed);
#else
#if defined(PATH_NEEAT)
    light_leaving += albedo * NeeatTorchLight(surface, normal, albedo, light_seed);
#else
#if defined(PATH_REGIR)
    // ours: T1 (PT DI step 3, design 4): a screen hit takes rt_lights' torch light at its pixel (that tile's listed
    // lights' LightArriving times rt_lights' kept visibility bits, its own temporal reuse), no ray; probe seen / unseen
    // x1.07 at 29 / 128 lights (pd3r_ S5: gate not met, the base neither).
    const float4 traced = ((lights_in_bounce & LIGHTS_TORCH_IRRADIANCE) != 0u) ? torch_irradiance[pixel] : 0.f;
    const bool known = traced.a > 0.f;
    if (known) light_leaving += albedo * traced.rgb;
#else
    const bool known = false;
#endif
    if (!known) light_leaving += TorchLightSent(albedo * TorchLight(surface, normal, light_seed));
#endif
#endif
  }
  start_card = card_before;
  return light_leaving;
}

// A path hit's base colour: the screen's where it shows that face, else HitAlbedo's. SHaRC's update, its readers and the
// reference take the same one.
// [OURS OP-003, until R-2386: NVIDIA reads the hit's own texture; the ray scene's records hold vertices and flags, no texture. With
// RT_HIT_MATERIALS a surface that has a material takes it (ReadHitMaterial), this is the others'.]
float3 HitColour(float3 hit, float3 hit_normal) {
  uint2 pixel;
  if ((path_flags & PATH_GUIDES) != 0u && SeenNow(hit, hit_normal, pixel)) return guide_albedo[pixel].rgb;
  return HitAlbedo(hit, hit_normal);
}

// The share of light a surface a ray met passes through, by its record's flags (rt_scene.hlsli records[].z >> 16): leaves
// LEAF_TRANSMITTANCE, cloth and sails THIN_TRANSMITTANCE (green light under the trees), else 0.
// MUTANT_BRIDGE_PATHRADIANCE_TRANSMITTANCE: 1 - it (opaque surfaces pass all light).
float SurfaceTransmittance(uint record_flags) {
  const float transmittance = ((record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) ? LEAF_TRANSMITTANCE : (((record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : 0.f);
#if defined(MUTANT_BRIDGE_PATHRADIANCE_TRANSMITTANCE) && defined(UNIFIED_PT)
  return MUTANT_LIVE ? 1.f - transmittance : transmittance;
#else
  return transmittance;
#endif
}

// Tangent, bitangent and `normal`.
float3x3 Basis(float3 normal) {
  const float3 helper = (abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
  const float3 tangent = normalize(cross(helper, normal));
  return float3x3(tangent, cross(normal, tangent), normal);
}

#if defined(LOBE_SHARES)
// What a GGX lobe sends back with a Fresnel of 1 (x, LobeMeanWeight's), and the part of it that Schlick's (1 - v.h)^5 carries (y): the
// table's two numbers, the second as rt_lobe_weight.py stores it. At most 0.0008 off the integral (tw_lobe_weight). y never over x: 16-bit
// rounding lets it, and what is left for the matte light would fall under 0 at the rim.
// [NV: vk_gltf_renderer 2026.12 bsdf_tables.h.slang:85-94]
float2 LobeShares(float n_dot_v, float alpha) {
  alpha = max(alpha, 0.0016f);
  const float2 place = saturate(float2(sqrt(n_dot_v * (1.f + alpha) / (n_dot_v + alpha)), (sqrt(alpha) - 0.04f) / 0.96f)) * 63.f;
  const uint2 corner = min(uint2(place), 62u);
  const float2 part = place - float2(corner);
  const float2 read = lerp(lerp(reflect_lobe_weight[corner], reflect_lobe_weight[corner + uint2(1u, 0u)], part.x),
                           lerp(reflect_lobe_weight[corner + uint2(0u, 1u)], reflect_lobe_weight[corner + 1u], part.x), part.y);
  return float2(read.x, clamp(read.x * pow(max(1.f - n_dot_v, 0.f), 5.f) + read.y - 0.96f, 0.f, read.x));
}
#endif

#if defined(RT_HIT_MATERIALS)
#include "./rt_material_hits.hlsli"
#include "./rt_slot_light.hlsli"
// Every hit is lit by its own light, the screen's is no answer for it [NV: RTXPT 303b408 Shaders\IntroSample\IndirectPathTracer.hlsl:108-124].
// SCREEN_ROUTE (tests): it is, as without the materials.
#if !defined(SCREEN_ROUTE)
#define HITS_LIT_THERE
#endif
#endif
// A hit's shading normal (`material`: ReadHitMaterial's), for the lights' angles, their picks and the frame the next direction is drawn in; its
// face normal for the starts and the caches [NV: RTXPT PathTracerNEE.hlsli:173-188, PathTracerSHaRC.hlsli:223]; the kept hit's is that
// face normal too [Falcor 759aad0 ReSTIRPT.slang:259, Shift.slang:307]. Without materials the same one. A macro, so that those builds keep their bytes.
#if defined(RT_HIT_MATERIALS)
#define SHADING_NORMAL(face_normal) material.normals.shading
#else
#define SHADING_NORMAL(face_normal) face_normal
#endif

// The game's fog on the way of light from `hit` to `start` (PATH_REFLECT_FOG): what it leaves of the light beyond, by colour, and its own
// light. `seen`: the camera sees `start` and the game draws its fog up to there, so this is the rest of the whole way's [NV: dxvk-remix
// composite.comp.slang:660-690, :765-769: the engine's fog over the eye's way and the reflection's]. Else, on a later part of a path, the
// way alone: that light may be kept (cache, reservoir), and what is kept must not know the camera [NV: a part's medium is the part's own,
// dx12_forest_ray_tracing raytrace_beauty_gi.rgen.hlsl:1199; dxvk-remix resolve.slangh:375].
struct FogOnWay {
  float3 left;
  float3 light;
};
FogOnWay FogBetween(float3 start, float3 hit, bool seen) {
  FogOnWay fog = {(float3)1.f, (float3)0.f};
  if ((path_flags & PATH_REFLECT_FOG) == 0u) return fog;
  // Warhammer III's mark first: in its form texel 12's w is the dust's density (rt_battle_fog.hlsli).
  const float4 battle = sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  if (sun[uint2(LEG_FOG_TEXEL, 0)].w == 0.f && battle.w == BATTLE_FOG_MARK) {
    const float3 from = GlobalPlace(start);  // the curve reads heights: places from the map's origin
    const float4 way = BattleFogOnWay(sun[uint2(BATTLE_FOG_TEXEL, 0)], sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)], battle, seen ? GlobalPlace(Camera()) : from, from,
                                      GlobalPlace(hit), fog_sky, alpha_sampler);
    fog.left = way.www;
    fog.light = way.rgb;
    return fog;
  }
  if (!seen) return fog;  // Warhammer III's fog on later parts: with its port
  // The hits' light is the scene's before its fog: far hills in a river came out darker than the hills themselves.
  const float4 texels[5] = {sun[uint2(LEG_FOG_TEXEL, 0)], sun[uint2(LEG_FOG_TEXEL + 1u, 0)], sun[uint2(LEG_FOG_TEXEL + 2u, 0)],
                            sun[uint2(LEG_FOG_TEXEL + 3u, 0)], sun[uint2(LEG_FOG_TEXEL + 4u, 0)]};
  const LegFog leg = LegFogOf(texels);
  if (leg.set == 0.f) return fog;
  fog.left = LegFogLeft(leg, GlobalPlace(start), GlobalPlace(hit), distance(start, Camera()));
  fog.light = leg.source * (1.f - fog.left);
  return fog;
}
// The first part of a path, from a point the camera sees. Its share depends on the camera, so a reservoir keeps it only as part of the way that found
// its sample, and nobody lays it on again (PathTraceTexel, ReflectReservoirTexel).
float3 ThroughFog(float3 light_there, float3 start, float3 hit) {
  const FogOnWay fog = FogBetween(start, hit, true);
  return light_there * fog.left + fog.light;
}

// The screen's light a reflection's ray takes whole at a hit, `light_there`: what RTXPT's firefly filter leaves of it at this ray's part of
// the threshold, not where only mirrors sent it on (the cone's roughness 0). One cut on the sum of what a hit gives off, at the arriving ray's part,
// before the throughput [NV: RTXPT 303b408a PathTracerHandleHit.hlsli:299-352, PathTracerHelpers.hlsli:187-212; one cut a hit too: RTXDI fdbd9b3
// FullSample ShadeSecondarySurfaces.hlsl:130-135, RTXPT IntroSample\IntroPathTracer.hlsl:300-304] [OURS OP-645: the screen's finished light counts as
// what the hit gives off. The light samples in it, each cut by itself at RTXPT (PathTracerNEE.hlsli:249-260), nobody can tell apart any more].
// In every DLSS mode (the maintainer, 12-27, R-2780); not with CONTROL_REFLECT_NO_FIREFLY (tests). All it ever cuts is on the screen. The
// game's meter (a fixed 256 x 256 picture, nine taps a texel) sees a place of 24 x 24 pixels at 4K whole and may miss one under 8 x 8, so what is cut
// is small and very bright. At Ultra Performance a first ray's cut starts at 1.9 x the white point; a sunlit white wall loses over a tenth only in
// weathers whose white point ends at 8 or less (30 of 671). Without the game's environment in the rays nothing is cut: the split form, Reflection
// Reuse and Own ReSTIR, whose samples are read again whole.
#if !defined(CONTROL_REFLECT_NO_FIREFLY) && defined(REFLECT_WHOLE_FORM) && defined(PATH_FIREFLY)
float3 SeenLightKept(float3 light_there) {
  if ((path_flags & PATH_REFLECT_ENVIRONMENT) != 0u && path_place.cone.roughness > 0.f) return light_there * FireflyShare(light_there, path_place.cone.firefly_k);
  return light_there;
}
#else
#define SeenLightKept(light_there) (light_there)  // no function that gives its argument back: with it eight builds have other bytes
#endif

// The light leaving a surface a ray met (false: nobody knows it): the screen's now where it shows that face, else (without
// this frame's light) last frame's, else the radiance cache's at the face `hit_normal` turns to (SHaRC's instead in
// PathRadiance with SHaRC Radiance Cache), unless `cached` is false.
// `hit_key`: the place as it is kept, from the map's origin (a round trip through the eye changes its last bits).
bool HitLight(float3 hit, float3 hit_key, float3 hit_normal, out float3 light_there, bool cached = true) {
  light_there = 0.f;
#if !defined(HITS_LIT_THERE)
  uint2 pixel;
  if ((path_flags & PATH_LIGHT) != 0u && SeenNow(hit, hit_normal, pixel)
      && LightKnown(light[min(pixel / max(bounce_scale, 1u), uint2(bounce_width, bounce_height) - 1u)])) {
    if ((path_flags & PATH_LIGHT_FINAL) != 0u) {
      light_there = SeenLightKept(clamp(light[pixel], 0.f, 65504.f));  // an infinite pixel too [NV: RTXPT RTReflections.hlsl:110, min(65504)]
      return true;
    }
    const float3 screen_light = clamp(light[min(pixel / max(bounce_scale, 1u), uint2(bounce_width, bounce_height) - 1u)], 0.f, 65504.f);
    if ((path_flags & PATH_KEEP_LIGHT) == 0u || LightHoldsSky()) {
      light_there = SeenLightKept(screen_light);
      return true;
    }
    const float3 albedo = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : HitAlbedo(hit, hit_normal);
    if (SunLightGiven()) {
      // The lights picked by the hit's own position (no frame): Validate's look at a reservoir's surface picks what its
      // path did (REUSE_TEST_SEEN_LIGHTS_FRAME, tests: keyed by the frame too). NVIDIA's adaptive light sampling: by the frame
      // always, its lists are new each frame [NV: RTXPT PathTracer\PathTracerNEE.hlsli, the sample's index in every seed].
#if defined(PATH_NEEAT)
      const bool by_frame = true;
#else
      const bool by_frame = (reuse_tests & REUSE_TEST_SEEN_LIGHTS_FRAME) != 0u;
#endif
      light_there = SeenDiffuseLight(pixel, hit, hit_normal, albedo, uint4(asuint(hit_key.xy), asuint(hit_key.z) ^ (by_frame ? frame * 2654435769u : 0u), DIM_SEEN_LIGHTS));
    } else {
      // Path-Traced Ambient took the game's ambient away from the screen's light: the surface's base colour x that ambient
      // in its place (walls a path met brought back almost nothing: ATN's debug29, dark).
      light_there = SeenLightKept(screen_light + albedo * AmbientAt(hit_normal));
    }
    return true;
  }
  // Last frame's colour is the DLAA input: in Attila the tone mapper's output, in other units than this frame's light. Only
  // for games that pass none.
  if ((path_flags & (PATH_LIGHT | PATH_LIGHT_FINAL)) == 0u && SeenLastFrame(hit, pixel)) {
    light_there = PreviousLight(pixel);
    return true;
  }
#endif
#if defined(SHARC)
  return false;
#else
  return cached && (path_flags & PATH_CACHE_VALID) != 0u && CacheLookup(hit, hit_normal, light_there);
#endif
}

// D-2 (plan_1117\designs\d2_path_one_omm_spills.md): the compute builds of one ray a texel (rt_path_one,
// rt_path_one_omm, rt_path_sharc_one), not the SER library's (rt_path_ser_one: ray generation shaders have no group
// memory; its bytes stay). rt_path_one_omm ran at 96 registers a thread and spilled ~1 GB of local memory a frame at
// 4K (nsl_ 11-30 Nsight), its live state across every ray the path's cold values: the first unseen surface's record
// (UNSEEN_IN_GROUP) and the texel's surface (TEXEL_READ_AGAIN, PathTraceTexel). [OFFICIAL: NVIDIA, "Best Practices
// for Using NVIDIA RTX Ray Tracing (Updated)", Inline ray tracing: values set before a query and used after it "may
// consume additional registers"; RTXPT PathTracerSHaRC.hlsli:41-52 / PathState.hlsli:126-127, state out of the live
// set into a per-thread slot "touched only where it is actually used"]. Same bits; CONTROL_PATH_ONE_UNSEEN_HELD /
// CONTROL_PATH_ONE_TEXEL_HELD: today's.
#if defined(PATH_ONE_SAMPLE) && !defined(PATH_REORDER)
#define PATH_ONE_COMPUTE
#endif
#if defined(REFLECT_ONE_SAMPLE) || (defined(PATH_ONE_COMPUTE) && !defined(CONTROL_PATH_ONE_UNSEEN_HELD))
#define UNSEEN_IN_GROUP
#endif
#if (defined(PATH_ONE_COMPUTE) && !defined(CONTROL_PATH_ONE_TEXEL_HELD)) || defined(GI_RTXDI)
#define TEXEL_READ_AGAIN
#endif

// ReSTIR GI in RTXDI's own form (R-2377, rt_gi_bridge.hlsli; the host's default, the other picks of the ReSTIR rows run the
// fused reuse here): with GI_RTXDI the paths of one ray a texel only store their sample, a path that met nothing one of the
// sky this far along its ray, facing back [REF RTXPT PathTracer.hlsli:260-261, Config.h:91 kMaxSceneDistance].
static const float GI_SKY_DISTANCE = 50000.f;
#if defined(GI_RTXDI)
#if !defined(PATH_ONE_SAMPLE) || defined(REUSE) || defined(UNIFIED_PT)
#error "GI_RTXDI: the paths of one ray a texel alone"
#endif
#if !defined(SMOKE_LIT)
#error "GI_RTXDI: the kept light has its way's haze through SMOKE_LIT, nobody lays it on later"
#endif
static float3 first_position;  // the first surface PathRadiance met: its exact point (HitSurfacePoint), not start + t x direction
#endif

#if defined(UNSEEN_IN_GROUP)
// A path's first surface the screen never saw, for its radiance cache add when the path ends (PathRadiance). The
// reflections of one sample a pixel keep it in group memory, not in registers across every bounce (Nsight GPU Trace at 4K:
// 29 -> 36% occupancy), and since D-2 the paths' compute builds of one ray a texel too (at 128 registers they gained
// nothing, gpu2_'s c3; at 96 they spill); the general build keeps registers. A thread's slot is its place in the group
// (`group_slot`, rt_path.cs_6_5.hlsl's main), never its pixel's: a checkerboard's group covers 16 x 8 pixels, and pixels
// 8 apart would share one. Its own slot, no barrier. [OURS OP-348: +3 KB
// a group (64 x 48 B) beside the driver's ~5 KB; NVIDIA's caution that group memory "can also set limits to the
// occupancy" stands, D-2's Nsight gate D2-N decides.]
struct UnseenSurface {
  float3 position;
  float3 normal;
  float3 throughput;
  float3 radiance_before;
};
groupshared UnseenSurface unseen_surfaces[64];
static uint group_slot;  // SV_GroupIndex: every entry of a build with UNSEEN_IN_GROUP sets it first
#endif

#if defined(PATH_PROBE)
// RENODX_TW_PATH_PROBE (tests only: the helper built with RENODX_TW_PATH_PROBE_BUILD, its paths' build rt_path_probe):
// ProbeTexel's modes (probe_mode's low byte; its rays a texel the next byte; the furnace's albedo the third). The light leaving each bounce texel's own
// surface, met by a ray from 5 cm before it, by the route a path's hit on a surface the screen shows takes (HitLight), or
// by the route of one nobody saw (UnseenLight, the path going on) and that route's parts; the texel's arriving light as
// the paths take it, and a reference path tracer: every surface by the unseen route, no screen, no cache.
static const uint PROBE_SEEN = 1u;
static const uint PROBE_UNSEEN = 2u;
static const uint PROBE_EMITTED = 3u;   // the unseen route's part: the surface's own sun and local lights
static const uint PROBE_SKY = 4u;       // the sky its path goes on to
static const uint PROBE_SURFACES = 5u;  // surfaces past it the screen or the cache knew
static const uint PROBE_DEEPER = 6u;    // surfaces past it nobody knew: their own light (and hab's tail where kept)
static const uint PROBE_UNSEEN_NO_CACHE = 7u;
static const uint PROBE_ESTIMATOR = 8u;
static const uint PROBE_ESTIMATOR_NO_CACHE = 9u;
static const uint PROBE_REFERENCE = 10u;
static const uint PROBE_SEEN_SUN = 11u;  // SeenDiffuseLight's parts at the texel's pixel: the sun's
static const uint PROBE_SEEN_SKY = 12u;  // its base colour x ScreenSky
static const uint PROBE_ALBEDO_SEEN = 13u;    // the guide's base colour at the texel's pixel
static const uint PROBE_ALBEDO_UNSEEN = 14u;  // HitAlbedo's at its surface
static const uint PROBE_UNSEEN_SUN = 15u;     // UnseenLight's parts at its surface: the sun's (its shadow ray)
static const uint PROBE_UNSEEN_LOCAL = 16u;   // the local lights'
// The local lights at the texel's surface x its base colour: TorchLight's (the paths' estimator), and every light it
// covers (the first 32, all with TORCH_REGIR) with a shadow ray of its own, summed (pbrt's sum over all lights: for point
// lights the exact direct light).
static const uint PROBE_LIGHTS_PICKED = 17u;
static const uint PROBE_LIGHTS_ALL = 18u;
// K1's helper streams (u0a1b_ 12-01, unified_pt.md A00.5 "each stream's N"; ours): rt_reference.hlsli's furnace in
// PathRadiance from the texel's surface along cosine rays: every surface albedo a, emitting a x E (E = 1); no screen,
// cache, sky, sun, local lights, transmission or contact shade. PROBE_FURNACE at path_bounces (N = path_bounces + 1
// vertices), PROBE_FURNACE_REFERENCE at PROBE_REFERENCE_BOUNCES (N = 7). In a closed box every path is exactly
// L_N = E a (1 - a^N) / (1 - a). a = probe_mode's bits 16-23 / 200 (0: 0.5); both kinds stay the highest but the
// mode's 21 (below): a hybrid probe build runs 21 as ProbeTexel's furnace (>= 19), so a K job checks the mode entered.
static const uint PROBE_FURNACE = 19u;
static const uint PROBE_FURNACE_REFERENCE = 20u;
#if defined(UNIFIED_PT)
// K-U3's mode furnace (fx12b_1211, its probe twin rt_path_probe_unified only; ku3b 12-11: k1h judged ProbeTexel's own
// rays, not the mode): the same furnace (PROBE_FURNACE's paths, N = path_bounces + 1) run by PathTraceTexel itself, its
// rays into the mode's reservoirs, so the bounce the K stream reads is the mode's GI (with RT_PATH_REUSE: its temporal
// and spatial reuse, ReuseTexel writing it; ProbeTexel leaves it). Not in the closed form, so the stream turns them off
// (both kernels read the bit, not a suspect: the mode stays on): Validate (RENODX_TW_REUSE_NO_VALIDATE: HitLight relights from
// the screen or the cache, not the furnace).
static const uint PROBE_FURNACE_MODE = 21u;
#endif
static const uint PROBE_REFERENCE_BOUNCES = 6u;
// A furnace path that met nothing left the closed box (u0f_ 12-01, ours: u0a1b_'s k0 smoke lost one path in ~2e7, each
// a whole tail of the closed form, never at its first ray): left out of the texel's mean, counted in its blue (ProbeTexel;
// the reference's accumulate keeps rgb, its w is the luminance). PROBE_GRAZING: a hit of the path before the miss came
// within 0.6 degrees of its surface (the test of where they leave).
static const float PROBE_GRAZING = 0.01f;
static uint probe_left = 0u;       // the furnace path: 0 stayed in the box, 1 left it, 2 left it after a grazing hit
static bool probe_grazed = false;  // a furnace hit of the path's within PROBE_GRAZING of its surface
#if defined(PT_TEST_FURNACE)
static bool probe_running = true;  // the module's own passes in the furnace (test\tw_rt_pt, part shine)
#elif !defined(MUTANT_BRIDGE_PROBE_ONLY)
static bool probe_running = false;
#endif
static bool probe_seen = false;  // the first surface's light came by the screen's route
static float3 probe_emitted = 0.f;
static float3 probe_sky = 0.f;
static float3 probe_surfaces = 0.f;
static float3 probe_deeper = 0.f;
uint ProbeKind() {
  return probe_running ? (probe_mode & 0xFFu) : 0u;
}
bool ProbeFurnace() {
  return ProbeKind() >= PROBE_FURNACE;
}
// The furnace's albedo a: probe_mode's bits 16-23 / 200 (0: 0.5).
float FurnaceAlbedo() {
  const uint albedo_code = (probe_mode >> 16) & 0xFFu;
  return ((albedo_code == 0u) ? 100.f : (float)albedo_code) / 200.f;
}
// A surface the path meets at `vertex` may take the screen's (or the cache's) light.
bool ProbeScreen(uint vertex) {
  const uint kind = ProbeKind();
  if (kind == PROBE_REFERENCE || ProbeFurnace()) return false;
  return vertex > 0u || kind == 0u || kind == PROBE_SEEN || kind >= PROBE_ESTIMATOR;
}
#define PROBE_SCREEN(vertex) ProbeScreen(vertex)
#define PROBE_CACHE() (ProbeKind() != PROBE_UNSEEN_NO_CACHE && ProbeKind() != PROBE_ESTIMATOR_NO_CACHE)
#define PROBE_ADDS() (!probe_running)
#define PATH_BOUNCES ((ProbeKind() == PROBE_REFERENCE || ProbeKind() == PROBE_FURNACE_REFERENCE) ? PROBE_REFERENCE_BOUNCES : path_bounces)
#else
#define PROBE_SCREEN(vertex) true
#define PROBE_CACHE() true
#define PROBE_ADDS() true
#define PATH_BOUNCES path_bounces
#endif

// R-117 (b)'s tail (TAIL_SKY_ASKED): a request's Sky Light at Path End in the test-rows builds, every request with
// MUTANT_TAIL_X3; R-575 (b)'s short first rays (SHORT_RANGE_ASKED): every request at PATH_SHORT_RANGE's metres in its lab
// builds, a request's Short Ray Light Fix at 0.3 m in the test-rows builds.
#if defined(PATH_TAIL_SKY) || defined(LAB_TAIL_OPEN) || defined(MUTANT_TAIL_COIN)
#error "R-1815 removed this lab define: use CONTROL_PATH_TAIL_KEPT (hab's path end) or MUTANT_TAIL_X3"
#endif
#if defined(MUTANT_TAIL_X3) || defined(PATH_TEST_ROWS)
float FirstRange();  // below (R-117 (b)'s tail ray); the other builds keep hab's function order, so their DXIL stays hab's
#define TAIL_OPEN_TIMES * tail_open
#if defined(PATH_TEST_ROWS) && !defined(MUTANT_TAIL_X3)
#define TAIL_SKY_ASKED ((lights_in_bounce & LIGHTS_TAIL_SKY) != 0u)
#else
#define TAIL_SKY_ASKED true
#endif
#else
#define TAIL_OPEN_TIMES
#endif
// R-1815 (d_r1815_1216.md rev 2 (a)): a path's last surface that nothing answers (no screen, own cache or SHaRC) adds its
// own sun and lights, then one more ray: a miss brings the sky, a hit a known answer, else nothing (PATH_SEGMENT:
// PATH_VERTICES = PATH_BOUNCES + 1). src: RTXPT 1.9.0 PathTracerHandleHit.hlsli:361-376 (SHaRC asked at the stopping hit,
// past its voxel diagonal), :396-414 (then clean truncation), PathTracer.hlsli:36-41; SHaRC 1.8.3 Integration.md:143.
// dev: the segment's sky at MIS weight 1 (our sky has no NEE, escaping rays only). ours (existing): the segment's hit also
// takes HitLight's routes, as every hit does: the screen's light (no length gate until R-938) and the own cache's (from a
// cell's size away, SHaRC's rule); the screen holds a seen surface's whole light at no ray, and a surface past
// bounce_range reads as sky as at every vertex. The controls keep hab's loop bound (the same tokens).
#if defined(CONTROL_PATH_TAIL_KEPT) || defined(MUTANT_TAIL_X3) || defined(LAB_PATH_END_NO_SEGMENT)
#define PATH_VERTICES PATH_BOUNCES
#define RELEARN_VERTEX_AND
#else
#define PATH_SEGMENT
#define PATH_VERTICES (PATH_BOUNCES + 1u)
// ours: CACHE_RELEARN has no SDK counterpart; a relearned segment hit would end with nothing and train its cell dark,
// RTXPT's reason for not depositing the stopping vertex (PathTracerSHaRC.hlsli:186-189). So the segment never relearns.
#define RELEARN_VERTEX_AND vertex <= PATH_BOUNCES &&
#endif
#if defined(PATH_SHORT_RANGE) || defined(PATH_TEST_ROWS)
#define SHORT_GO_ON(value) value,
#if defined(PATH_SHORT_RANGE)
#define SHORT_RANGE_ASKED true
static const float SHORT_RANGE = PATH_SHORT_RANGE;
#else
#define SHORT_RANGE_ASKED ((lights_in_bounce & LIGHTS_SHORT_RANGE) != 0u)
static const float SHORT_RANGE = 0.3f;  // metres
#endif
#else
#define SHORT_GO_ON(value)
#endif
#if defined(SHORT_RANGE_ASKED) || defined(MUTANT_SHORT_NO_DIRECT)
#define SCREEN_ROUTE_AND screen_route &&
#else
#define SCREEN_ROUTE_AND
#endif
#if !defined(PATH_SEGMENT)
// The path-end controls' (tests only) tail at the last vertex, past its own sun and lights, without the test rows' traced
// open share (PATH_TEST_ROWS' Sky Light at Path End ray): MUTANT_TAIL_X3's x 3, CONTROL_PATH_TAIL_KEPT's hab open shade
// (x 1), LAB_PATH_END_NO_SEGMENT's none. PathRadiance's MUTANT_TAIL_X3 and RTXDI ReSTIR PT's bridge read it. The tail
// (base colour x shade x PATH_TAIL_SHARE) is written at PathRadiance's three control ends and in the bridge's RAB_PathTrace.
#if defined(MUTANT_TAIL_X3)
static const float PATH_TAIL_SHARE = 3.f;
#elif defined(CONTROL_PATH_TAIL_KEPT)
static const float PATH_TAIL_SHARE = 1.f;
#else
static const float PATH_TAIL_SHARE = 0.f;
#endif
#endif
// Whether a path's surface at `vertex` (nobody saw it) is the one its radiance cache add keeps (AddUnseenLight): the first,
// but under LAB_PATH_END_NO_SEGMENT not the cut last vertex (RTXPT's training skips the stopping vertex,
// PathTracerSHaRC.hlsli:186-189) unless a request's Sky Light at Path End ends the path there.
#if defined(LAB_PATH_END_NO_SEGMENT) && defined(TAIL_SKY_ASKED)
#define UNSEEN_KEPT(vertex) ((vertex) < PATH_BOUNCES || TAIL_SKY_ASKED)
#elif defined(LAB_PATH_END_NO_SEGMENT)
#define UNSEEN_KEPT(vertex) ((vertex) < PATH_BOUNCES)
#else
#define UNSEEN_KEPT(vertex) true
#endif

// The per-vertex rules PathRadiance and RTXDI ReSTIR PT's bridge share (rt_rtxdi_pt_bridge.hlsli RAB_PathTrace calls them
// between its context's Record* steps; U9-0's factoring, step-2 ruling C2 / R3): the sky at a miss (EscapedSky,
// FirstSkyOpen), a hit's known light (KnownLight), a surface's pass-through (SurfaceTransmittance) and the radiance cache's
// add (AddUnseenLight); UnseenLight's pieces above (SunReaches, LightReaches; its picks are
// its own, the bridge has RTXDI's: PtPickLight). Each has a MUTANT_BRIDGE_PATHRADIANCE_* control (tests only, unified builds: the
// twin's and the bridge's kernels compile it, no hybrid one; one build each, b_u3d_1215 5.1 M6-U9-0): x 1.001 on its light, a
// predicate inverted.

// The sky a path's ray brings in `sky` when it met nothing within its `range` (false: none). Past the first surface
// (`vertex` > 0) the sky (the game's ambient by `direction`, SkyLight of the learned `shade`) x the path's `throughput`,
// calibrated at the surface the ray left (`leaving_normal`), as the first ray's at its start and the screen's open sky
// (OpenSky): uncalibrated, Kept Cube's sky left the off-screen hits' light 2.2% dark on box faces (reference suite step 2,
// contact_sky). From the bounce texel's surface (`vertex` 0, where the camera's pixel has the game's own ambient) only with
// Path-Traced Ambient (FirstSkyOpen: the paths' the occluded sky then; `first_t_min` where that ray began), by `first_calibration` (SkyCalibration's
// there).
// RTXPT's firefly filter cuts it before the throughput, at the cone the ray left with (path_place.cone) [NV: PathTracer.hlsli:312-316].
// MUTANT_BRIDGE_PATHRADIANCE_SKY: x 1.001.
bool EscapedSky(float3 throughput, uint vertex, float3 origin, float3 direction, float range, float first_t_min, float3 first_calibration,
                float3 leaving_normal, float3 shade, out float3 sky) {
  sky = 0.f;
#if defined(SKY_MIP_0)
  const float mip = 0.f;
#else
  // Every surface the path left sent it on diffusely but a reflection's first [NV: RTXPT PathTracer.hlsli:276-277].
  float mip = EnvMip(vertex + (((path_flags & PATH_REFLECTIONS) != 0u) ? 0u : 1u));
#if defined(PATH_ROULETTE) && !defined(GI_RTXDI)
  // The Rays step's one ray, and the one from its hit: RTXPT's own MIP for them [NV: RTXPT IntroSample\RTGI.hlsl:76, :149, :156,
  // SampleUI.h:368].
  if ((lights_in_bounce & LIGHTS_ONE_RAY) != 0u && env_fit[0].form == ENV_FORM_NVIDIA) {
    mip = 5.f;
  }
#endif
#endif
  if (vertex > 0u) {
    sky = throughput * SkyLight(direction, shade, mip) * SkyCalibration(leaving_normal);
  } else if (FirstSkyOpen(origin, direction, range, first_t_min)) {
    sky = SkyLight(direction, shade, mip) * first_calibration;
  } else {
    return false;
  }
#if defined(PATH_FIREFLY)
  sky *= FireflyShare(SkyLight(direction, shade, mip) * ((vertex > 0u) ? SkyCalibration(leaving_normal) : first_calibration), path_place.cone.firefly_k);
#endif
#if defined(MUTANT_BRIDGE_PATHRADIANCE_SKY) && defined(UNIFIED_PT)
  if (MUTANT_LIVE) sky *= 1.001f;
#endif
  return true;
}

// The answers KnownLight gives a path's hit.
static const uint KNOWN_NONE = 0u;
static const uint KNOWN_SCREEN = 1u;  // HitLight's: the screen's (now or last frame's) or the own radiance cache's
// The light leaving a surface a path's ray met `ray_t` from its start, where somebody knows it (`light_there`): HitLight's
// where `screen_allowed` (the caller's screen rule: PROBE_SCREEN, R-575's short first rays), its own radiance cache only
// from a cell's size away (as SHaRC's: the cell may be the ray's own start's) and not on a path that `relearn`s
// (CACHE_RELEARN). MUTANT_BRIDGE_PATHRADIANCE_KNOWN: x 1.001. SHaRC's builds read their cache in rt_sharc_path.hlsli.
uint KnownLight(float3 position, float3 normal, float ray_t, bool screen_allowed, bool relearn, out float3 light_there) {
  light_there = 0.f;
  uint known = KNOWN_NONE;
  if (screen_allowed && HitLight(position, GlobalPlace(position), normal, light_there, PROBE_CACHE() && !relearn && ray_t >= CacheCellSize(position))) {
    known = KNOWN_SCREEN;
  }
#if defined(MUTANT_BRIDGE_PATHRADIANCE_KNOWN) && defined(UNIFIED_PT)
  if (MUTANT_LIVE) light_there *= 1.001f;
#endif
  return known;
}

// Whether a thin surface's hit is lit by itself where the screen shows it too (rt_reference.hlsli's paths ask the same). A leaf's only where
// the screen's light is relit (SeenLightRelit): the game's own light on leaves holds what comes through them. Cloth and sails always once
// the sun is known: no game's sun light comes through them, and while paths run no straight ray of the sun does (rt_scene.hpp
// coloured_shadows) [NV: RTXPT 303b408 IntroSample\IndirectPathTracer.hlsl:106-175, no hit takes the screen's light].
bool ThinHitRelit(uint record_flags) {
  return SurfaceTransmittance(record_flags) > 0.f
         && (SeenLightRelit() || ((record_flags & RECORD_THIN) != 0u && (path_flags & PATH_LIGHT_FINAL) == 0u && light_kept[1].w > 0.f));
}

// Whether a path of the Light Bounce lights a leaf, cloth or sail it met by that surface's own lights and goes on from it, also where the
// screen shows it or the own cache holds it. Both know the light of the side they saw, whole (SeenDiffuseLight), not what comes through
// from the other side nor what the front loses by it [NV: RTXPT 303b408 PathTracer\BSDFs\BxDF.hlsli:845-846, :884, :895, both sides' shares
// at every hit; no hit takes the screen's light: IntroSample\IndirectPathTracer.hlsl:106-175; RTX Remix a437ee8 integrator.slangh:215-276].
// Not where the older reuse runs: its Validate reads HitLight again and puts that in the sample's place (`relit`, rt_sharc_path.hlsli).
// CONTROL_THIN_SEEN (tests): the screen's and the cache's answer, as before. MUTANT_CLOTH_AS_LEAVES (tests): cloth by the rule of leaves.
// MUTANT_LEAVES_AS_CLOTH (tests): leaves by the rule of cloth.
bool ThinHitLitThere(uint record_flags) {
#if defined(CONTROL_THIN_SEEN)
  return false;
#elif defined(MUTANT_CLOTH_AS_LEAVES)
  return SeenLightRelit() && ThinHitRelit(record_flags);
#elif defined(MUTANT_LEAVES_AS_CLOTH)
  return SurfaceTransmittance(record_flags) > 0.f;
#elif defined(GI_RTXDI)
  return ThinHitRelit(record_flags);
#else
  return (path_flags & PATH_REUSE) == 0u && ThinHitRelit(record_flags);
#endif
}

// The radiance cache's add: a path's first surface lit by its own lights (`unseen`: the screen never saw it, or ThinHitLitThere: a thin
// one too [NV: RTXPT 303b408 PathTracerSHaRC.hlsli:384, every hit of a training path but the one it stops at, :187-189]; at `position`
// facing `normal`, met with `throughput`) learns the light the path found past it (`radiance` now less `radiance_before` it), once the sun's light is
// known (`sun_known` > 0: the game's, or learned), not in the probe's frames. MUTANT_BRIDGE_PATHRADIANCE_CACHE_ADD: x 1.001.
void AddUnseenLight(bool unseen, float sun_known, float3 position, float3 normal, float3 throughput, float3 radiance, float3 radiance_before) {
  if (PROBE_ADDS() && unseen && sun_known > 0.f && all(throughput > 1.0000807e-3f)) {
#if defined(MUTANT_BRIDGE_PATHRADIANCE_CACHE_ADD) && defined(UNIFIED_PT)
    CacheAdd(position, normal, (radiance - radiance_before) / throughput * (MUTANT_LIVE ? 1.001f : 1.f));
#else
    CacheAdd(position, normal, (radiance - radiance_before) / throughput);
#endif
  }
}

#if defined(NRD_SAMPLER_ARMS)
// A path vertex's next direction pair, the extra segment's and the tail's alike (rt_nrd_sampler.hlsli): at the first hit of
// a Light Bounce path (PathTraceTexel's ids, below 16) under REBLUR, the second draw of R-1931's Light Bounce site (design
// 5.2, 5.5.2, 5.5.3: pbrt's next Get2D, RSsz's second pair); elsewhere today's white pair.
static float2 PathDirectionPair(uint2 seed, uint path, uint vertex) {
  const uint dimension = DIM_PATH_DIRECTION + path * 32u + vertex * 2u;
  return NrdLanePoint(NRD_SITE_BOUNCE, 1u, vertex == 0u && path < 16u && (path_flags & PATH_NRD) != 0u, seed, uint2(bounce_width, bounce_height), path,
                      max(path_samples, 1u), dimension, float2(Random(uint4(seed, frame, dimension)), Random(uint4(seed, frame, dimension + 1u))));
}
#endif

#if defined(PATH_ROULETTE)
// RTXPT's realtime Russian roulette after a path vertex's scatter (R-1950's; the Light Bounce's paths in RTXDI's ReSTIR GI
// form and those without reuse, PathTraceTexel's `roulette_runs`; the fused reuse, the unified mode and the reflections'
// paths have none). True: the path ends at its next ray; else `boost` =
// 1 / (1 - p) for the kept path. The chance p = saturate(saturate(0.85 - sqrt(luminance(throughput)))^2 + max(0, vertex / L -
// 0.4)) [NV: RTXPT 1.9.0 Rtxpt/Shaders/PathTracer/PathTracer.hlsli:184-209, Utils/Utils.hlsli:51-53]; `vertex` RTXPT's number
// (PathState.hlsli:124: 0 the camera, 1 the surface the screen shows, this loop's vertex v is v + 2). L, RTXPT's limit of all
// bounces, by the preset with our count of diffuse ones, its 1 / 2 / 3 our Bounces 0 / 1 / 2 (3 and 4 as 2: the last vertex / L stays
// under 0.4, so L does not act) [NV: Rtxpt/SampleUI.cpp:55-76:
// Performance 10, Balanced 14, Quality 24]. dev: the boost stays fp32 (RTXPT packs it fp16); a white number of its own
// (RTXPT draws it from its path's sequence).
bool RouletteEnds(float3 throughput, uint vertex, uint2 seed, uint path, out float boost) {
  const float limit = (path_bounces == 0u) ? 10.f : ((path_bounces == 1u) ? 14.f : 24.f);
  const float kept = saturate(0.85f - sqrt(Luminance(throughput)));
  const float chance = saturate(kept * kept + max(0.f, (float)vertex / limit - 0.4f));
  boost = 1.f / (1.f - chance);
  return Random(uint4(seed, frame, DIM_PATH_ROULETTE + path * 32u + vertex)) < chance;
}

// The throughput a path leaves the screen's surface with, in the chance alone (the composite multiplies the light by that
// colour). ReSTIR GI: 1, its BRDF waits for the final shading [NV: PathTracerHandleHit.hlsli:47-66]. Without reuse the
// surface's colour, its scatter's BRDF x cosine / density (:70), and the roulette runs after that surface too (:490).
#if defined(GI_RTXDI)
static const bool roulette_runs = true;
static const float3 roulette_colour = 1.f;
#else
static bool roulette_runs;
static float3 roulette_colour;
#endif
#endif

// Where a hit is lit by its own material, the own cache answers only a ray wide enough for its cell (CellAnswers), and a hit it may not
// answer teaches it nothing [NV: RTXPT's reading paths never do, PathTracerSHaRC.hlsli:260-299]. The other builds keep their bytes.
#if defined(HITS_LIT_THERE)
#define NARROW_OR narrow ||
#if defined(MUTANT_CELL_TAUGHT)  // tests only
#define WIDE_AND
#else
#define WIDE_AND !narrow &&
#endif
#else
#define NARROW_OR
#define WIDE_AND
#endif

// The light arriving along a ray (`first_distance`: how far its first surface is, 1e30: none; `first_normal` its normal;
// `sky_calibration`: SkyCalibration's, for the sky it meets first; `path`: its path id, rt_scene.hlsli DIM_*; `may_relearn`:
// CACHE_RELEARN of its hits leave the cache out; `short_go_on`: with SHORT_RANGE_ASKED a first surface nearer than
// SHORT_RANGE skips the screen's light, the Light Bounce's paths and the probe's camera rays that stand for them).
#if defined(NRD_HIT_CLAMP)
// R-2378 N29: REBLUR's hit distance is the first ray's own, to `nrd_reach` (NRD_RAY_REACH, NVIDIA's INF; 0: not NRD's),
// also past the Bounce Range, whose light stays the range's: a surface past it is a miss to everything but `nrd_first_hit`.
static float nrd_reach = 0.f;
static float nrd_first_hit = 1e30f;
#endif
// PATH_SORT's: a hit past the last lit one, or of a path the roulette ended, is the path's last. It gives what is known there or
// nothing; where SHaRC knows it without its own light (not SHARC_WHOLE_LIGHT) its sun and torch rays still run.
#if defined(PATH_ROULETTE)
#define PATH_ENDS_HERE (vertex > PATH_BOUNCES || roulette_ended)
#else
#define PATH_ENDS_HERE (vertex > PATH_BOUNCES)
#endif
#if defined(SHARC)
#include "./rt_sharc_path.hlsli"
#else
float3 PathRadiance(float3 origin, float3 direction, float range, float first_t_min, float3 sky_calibration, uint2 seed, uint path, bool may_relearn,
                    SHORT_GO_ON(bool short_go_on) out float first_distance, out float3 first_normal) {
  first_distance = 1e30f;
  first_normal = 0.f;
  const uint card_before = start_card;  // the first ray leaves the caller's surface; each hit's rays their own
  float3 radiance = 0.f;
  float3 throughput = 1.f;
  const float4 shade = float4(KeptShade(), light_kept[1].w);  // w: the sun's light known
  float3 leaving_normal = 0.f;  // past the first vertex: the surface the ray left (its sky's SkyCalibration)
#if defined(PATH_CONE)
  PathCone cone = path_start;
#endif
  bool unseen = false;
#if defined(UNSEEN_IN_GROUP)
  const uint unseen_slot = group_slot;
#else
  float3 unseen_position = 0.f;
  float3 unseen_normal = 0.f;
  float3 unseen_throughput = 1.f;
  float3 radiance_before = 0.f;
#endif
#if defined(PATH_ROULETTE)
  // The roulette runs after each vertex before the deepest lit one (which stops by the cap), the screen's surface (RTXPT's
  // vertex 1) without reuse alone: a path that feeds ReSTIR GI leaves it with a throughput of 1 and a chance of 0
  // [NV: RTXPT PathTracerHandleHit.hlsli:47-66]. An ended path still traces its next ray and takes that ray's answers (the
  // sky, the screen's, the own cache's or SHaRC's light); a kept path's boost comes after them, before that vertex's sun and
  // lights [NV: PathTracerHandleHit.hlsli:361-376, :409-418, :487-493].
  float roulette_boost = 1.f;
  bool roulette_ended = false;
#if !defined(GI_RTXDI)
  if (roulette_runs) roulette_ended = RouletteEnds(roulette_colour, 1u, seed, path, roulette_boost);
#endif
#endif
  [loop]
  for (uint vertex = 0u; vertex <= PATH_VERTICES; ++vertex) {
    SER_BEGIN
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = (vertex == 0u) ? first_t_min : 0.f;
#if defined(NRD_HIT_CLAMP)
    ray.TMax = (vertex == 0u) ? max(range, nrd_reach) : bounce_range;
    TRACE_SURFACE(query, ray)
    const bool met = query.CommittedStatus() != COMMITTED_NOTHING;
    if (vertex == 0u) nrd_first_hit = met ? query.CommittedRayT() : 1e30f;
    const bool hit = met && (vertex != 0u || query.CommittedRayT() <= range);
#else
    ray.TMax = (vertex == 0u) ? range : bounce_range;
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() != COMMITTED_NOTHING;
#endif
    if (!hit) {
      SER_CHECK(0u)
#if defined(PATH_PROBE)
      if (ProbeFurnace()) {
        probe_left = probe_grazed ? 2u : 1u;
        break;
      }
#endif
#if defined(PATH_FIREFLY)
      path_place.cone = cone;
#endif
      float3 sky_there;
      if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, shade.rgb, sky_there)) {
        radiance += sky_there;
#if defined(PATH_PROBE)
        if (vertex > 0u) probe_sky += sky_there;
#endif
      }
      break;
    }
    PATH_SORT(PATH_ENDS_HERE)
    if (vertex == 0u) first_distance = query.CommittedRayT();
#if defined(PATH_CONE)
    ConeReaches(query.CommittedRayT(), cone);
#endif
#if defined(PATH_FIREFLY)
    path_place.cone = cone;
    path_place.throughput = throughput;
#endif
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    // RTXPT's one point at the vertex (R-1974): posW from the triangle's vertices for everything here, its error scale and
    // face normal for every start below (rt_scene.hlsli HitSurfacePoint, LeavingOrigin). `normal`, for the sides and the caches, is
    // that face normal too (R-2365; RTXPT's faceNCorrected, PathTracerNEE.hlsli:180), not the pool's rounded one; without the hits'
    // materials the shading's and the stored hit's as well ([OURS OP-003: no vertex normals there]).
    const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                       query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query));
    start_card = HIT_CARD(query);
    const float3 position = surface_point.position;
    const float3 normal = surface_point.face_normal;
#if defined(GI_RTXDI)
    if (vertex == 0u) first_position = position;
#endif
    // The haze on this part, as on every one after the first [NV: dx12_forest_ray_tracing raytrace_beauty_gi.rgen.hlsl:1191-1206]: its
    // own light with the weight so far, then all behind it dims. The first part's is the caller's.
    if (vertex > 0u) {
      const FogOnWay fog = FogBetween(origin, position, false);
      radiance += throughput * fog.light;
      throughput *= fog.left;
#if defined(PATH_NEEAT)
      path_place.throughput = throughput;  // the votes' weight has the haze in it
#endif
    }
    // CACHE_RELEARN of the paths leave the radiance cache out and go on: a cell nobody sees took its first frame's paths and
    // kept them until it was dropped, as only a path that found no light there adds to it. The light from out of sight never
    // followed a change, the count of bounces among them (ATN: Bounces showed nothing). Not the reflections': a mirror's one
    // ray a frame, no history, no filter, showed each re-rolled hit as a warm dot jumping about a paused picture (ATN: water).
    const bool relearn = may_relearn && RELEARN_VERTEX_AND Random(uint4(seed, frame, DIM_PATH_RELEARN + path * 32u + vertex * 2u)) < CACHE_RELEARN;
    // The Light Bounce's paths (`may_relearn`): a first surface the screen answers keeps its normal too. Without it ReSTIR GI
    // moved such a sample with a Jacobian of 1, as if it were the sky (PT DI step 2's reference suite, G0). The reflections' keep
    // none (their Validate asks the screen alone of them), but on a flat soldier.
    if (vertex == 0u && KeepsHitNormal(may_relearn)) first_normal = normal;
    // KnownLight: the screen's or the own cache's (from a cell's size away) light.
    // R-575 (b) (gi_route_1208.md 3.2): a first surface nearer than SHORT_RANGE skips the screen's light, which lacks
    // that face's own bounce (at a concave junction mostly the receiver's), and takes the unseen route: its own sun and
    // lights, the path going on. src: NVIDIA SHaRC docs Integration.md:143 (no cached answer for a segment shorter than
    // its voxel), RTXPT PathTracerSHaRC.hlsli:272-276, Mueller et al. 2021 (NRC) sec. 3.4, Fig. 12; ours: the screen
    // route under that rule, the threshold 0.3 m (where reference round 2 put part of the gap).
#if defined(SHORT_RANGE_ASKED)
    const bool screen_route = !(SHORT_RANGE_ASKED && short_go_on && vertex == 0u && query.CommittedRayT() < SHORT_RANGE);
#elif defined(MUTANT_SHORT_NO_DIRECT)
    const bool screen_route = true;
#endif
    // Not the extra segment's hit: known light is all it takes.
    const bool lit_there = may_relearn && vertex <= PATH_BOUNCES && ThinHitLitThere(records[record_index].z >> 16);
#if defined(MUTANT_CELL_OF_START) && defined(HITS_LIT_THERE)
    const bool narrow = !CellAnswers(query.CommittedRayT(), cone, CacheCellSize(origin));  // tests only
#elif defined(HITS_LIT_THERE)
    const bool narrow = !CellAnswers(query.CommittedRayT(), cone, CacheCellSize(position));
#endif
    float3 light_there;
    const uint known = KnownLight(position, normal, query.CommittedRayT(), !lit_there && SCREEN_ROUTE_AND PROBE_SCREEN(vertex), NARROW_OR relearn, light_there);
    if (known == KNOWN_SCREEN) {
      radiance += throughput * light_there;
#if defined(PATH_PROBE)
      if (vertex == 0u) {
        probe_seen = true;
      } else {
        probe_surfaces += throughput * light_there;
      }
#endif
      break;
    }
    if (vertex == 0u) first_normal = normal;
#if defined(PATH_SEGMENT)
    // The extra segment's hit: SHaRC's answer above (RTXPT's), the screen's or the own cache's (ours, existing: HitLight's
    // routes at every hit), else nothing (no NEE, no emission, no next ray).
    if (vertex > PATH_BOUNCES) {
      SER_CHECK(2u)
      break;
    }
#endif
#if defined(PATH_ROULETTE)
    // The boost is in the unseen record's throughput too, so the own cache's deposit below stays this surface's light: an
    // ended path records nothing here.
    if (roulette_ended) {
      SER_CHECK(2u)
      break;
    }
    throughput *= roulette_boost;
    roulette_boost = 1.f;
#if defined(PATH_NEEAT)
    path_place.throughput = throughput;
#endif
#endif
#if defined(RT_HIT_MATERIALS)
    const HitMaterial material = READ_HIT_MATERIAL(query, surface_point, direction, cone);
    const MaterialSlot slot = SlotOf(material, records[record_index].z >> 16, -direction);
#else
    const float3 albedo = lit_there ? HitColour(position, normal) : HitAlbedo(position, normal);
#endif
#if defined(PATH_PROBE)
    if (ProbeFurnace()) {
      const float furnace_albedo = FurnaceAlbedo();
      radiance += throughput * furnace_albedo;
      if (vertex == PATH_BOUNCES) break;
      throughput *= furnace_albedo;
      if (abs(dot(direction, normal)) < PROBE_GRAZING) {
        probe_grazed = true;
      }
      origin = LeavingOrigin(position, surface_point.face_normal, surface_point.error_scale);
      direction = CosineDirection(normal, Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                  Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
      continue;
    }
#endif
#if !defined(RT_HIT_MATERIALS)
    // Leaves, cloth and sails pass their share of light through (the sun's from behind; the path goes on through them
    // as often).
    const float transmittance = SurfaceTransmittance(records[record_index].z >> 16);
#endif
    // The vertex's NEE rays (UnseenLight's sun and torch shadow rays, TMin 0) start at NVIDIA's start on the light's face
    // side: along the face normal, and along its negative toward a light behind a leaf or a sheet (SunLit and LitFrom pick by
    // N.L with the shading normal). src: RTXPT 1.9.0 PathTracer/PathTracerNEE.hlsli:173-188
    // ComputeVisibilityRay: ComputeRayOrigin(posW, faceNCorrected x sign(N.L), PosErrorScale()), TMin 0, the next ray's
    // start (LeavingOrigin, rt_scene.hlsli). [OURS: the lights' falloff, angle and ReGIR cell are taken at the start, not
    // at posW (PathTracerNEE.hlsli:120, :135): 4 fp32 ulps of the error scale from posW, the size of its own rounding, so
    // the same surface point to fp32 precision.] R-1963: replaces R-933's start (SurfaceOffset along the normal).
#if defined(START_CENSUS_ON)
    const NeeCensusVertex census_vertex = {surface_point, origin + direction * query.CommittedRayT(), origin, query.CommittedRayT(), normal,
                                           record_index, query.CommittedTriangleBarycentrics(), query.CommittedObjectRayOrigin(),
                                           query.CommittedObjectRayDirection(), query.CommittedInstanceID(), query.CommittedGeometryIndex(),
                                           query.CommittedPrimitiveIndex(), query.CommittedObjectToWorld3x4()};
    nee_census_vertex = census_vertex;
    nee_census_on = probe_running && HIT_CARD(query) == NO_CARD;  // a flat soldier has no triangle of his own
#endif
    const float3 emitted = UnseenLight(LeavingOrigin(position, surface_point.face_normal, surface_point.error_scale),
                                       LeavingOrigin(position, -surface_point.face_normal, surface_point.error_scale),
#if defined(RT_HIT_MATERIALS)
                                       slot, -direction,
#else
                                       SHADING_NORMAL(normal), albedo, transmittance,
#endif
                                       uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u))
#if defined(MUTANT_SHORT_NO_DIRECT)
                           * (screen_route ? 1.f : 0.f)
#endif
        ;
#if defined(START_CENSUS_ON)
    if (!CensusScatters(CensusMode())) nee_census_on = false;
#endif
#if defined(RT_HIT_MATERIALS)
    // The next ray by the hit's slot, its last bounce's too: `kept` is what the path keeps of the light from there.
#if defined(NRD_SAMPLER_ARMS)
    const float2 next_pair = PathDirectionPair(seed, path, vertex);
#else
    const float2 next_pair = float2(Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                    Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
#endif
    float3 next_direction;
    float next_density;
    float side_share;
    bool mirrored;
    const float3 kept = SlotDraw(slot, -direction, float3(Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)), next_pair), next_direction,
                                 next_density, side_share, mirrored);
    const bool to_back = dot(next_direction, slot.normal) < 0.f;
    const float3 next_origin =
        LeavingOrigin(position, SlotBehind(slot.kind, slot.normal, slot.face, next_direction) ? -surface_point.face_normal : surface_point.face_normal,
                      surface_point.error_scale);
#endif
    // R-117 (b) (gi_route_1208.md 3.1, ATN Q50), Sky Light at Path End: the tail's open share. At the last vertex the path
    // adds its surface's base colour x KeptShade, the light of an open surface in shade (ATN's debug29 unseen-surface
    // model); inside a closed space the truth is ~0 (closed harness boxes x9.46 at 1 bounce). V: the ray the loop traces
    // next (its origin, leaf / cloth pass and direction draws: the extra segment's) finds no surface within FirstRange,
    // PT Ambient's open-sky reach (a deviation from the next ray's bounce_range: the tail stands for its open shade).
    // ours: no NVIDIA tracer has a tail model (RTXPT PathTracerHandleHit.hlsli:395-414 truncates cleanly); V is the
    // paths' own visibility, SURFACE_OCCLUDED. Asked, it takes the extra segment's place (R-1815, below).
#if defined(TAIL_SKY_ASKED)
    float tail_open = 1.f;
#if defined(RT_HIT_MATERIALS)
    const float3 albedo = kept;  // the tail's light is the next ray's
#endif
    if (vertex == PATH_BOUNCES && TAIL_SKY_ASKED) {
#if defined(MUTANT_TAIL_X3)
      tail_open = PATH_TAIL_SHARE;
#elif defined(RT_HIT_MATERIALS)
      if (SURFACE_OCCLUDED(next_origin, next_direction, FirstRange())) tail_open = 0.f;
#else
      const bool tail_through = transmittance > 0.f && Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)) < transmittance;
#if defined(NRD_SAMPLER_ARMS)
      const float2 tail_pair = PathDirectionPair(seed, path, vertex);
      const float3 tail_direction = CosineDirection(tail_through ? -SHADING_NORMAL(normal) : SHADING_NORMAL(normal), tail_pair.x, tail_pair.y);
#else
      const float3 tail_direction = CosineDirection(tail_through ? -SHADING_NORMAL(normal) : SHADING_NORMAL(normal),
                                                    Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                                    Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
#endif
      if (SURFACE_OCCLUDED(LeavingOrigin(position, tail_through ? -surface_point.face_normal : surface_point.face_normal, surface_point.error_scale),
                           tail_direction, FirstRange())) {
        tail_open = 0.f;
      }
#endif
    }
#endif
#if defined(PATH_PROBE)
    if (vertex == 0u) {
      probe_emitted += throughput * emitted;
    } else {
      probe_deeper += throughput * emitted;
    }
#if defined(CONTROL_PATH_TAIL_KEPT)
    if (vertex == PATH_BOUNCES) probe_deeper += throughput * albedo * shade.rgb TAIL_OPEN_TIMES;
#elif defined(TAIL_SKY_ASKED)
    if (vertex == PATH_BOUNCES && TAIL_SKY_ASKED) probe_deeper += throughput * albedo * shade.rgb * tail_open;
#endif
#endif
    // N0 (LAB_PATH_END_NO_SEGMENT) takes branch (b)'s cache rule (UNSEEN_KEPT).
    if (WIDE_AND !unseen && UNSEEN_KEPT(vertex)) {
      unseen = true;
#if defined(UNSEEN_IN_GROUP)
      const UnseenSurface first_unseen = {position, normal, throughput, radiance};
      unseen_surfaces[unseen_slot] = first_unseen;
#else
      unseen_position = position;
      unseen_normal = normal;
      unseen_throughput = throughput;
      radiance_before = radiance;
#endif
    }
#if defined(CONTROL_PATH_TAIL_KEPT)
    if (vertex == PATH_BOUNCES) {
      radiance += throughput * (emitted + albedo * shade.rgb TAIL_OPEN_TIMES);
      break;
    }
#else
#if defined(TAIL_SKY_ASKED)
    // hab's tail (MUTANT_TAIL_X3's x 3, Sky Light at Path End's x V) in the extra segment's place, never beside it: the
    // tail stands for the sky that segment brings (opus X5).
    if (vertex == PATH_BOUNCES && TAIL_SKY_ASKED) {
      radiance += throughput * (emitted + albedo * shade.rgb * tail_open);
      break;
    }
#endif
#if defined(LAB_PATH_END_NO_SEGMENT)
    if (vertex == PATH_BOUNCES) {
      radiance += throughput * emitted;
      break;
    }
#endif
#endif
    // The last vertex (PATH_SEGMENT) goes on as every other: its draws below aim the extra segment.
    radiance += throughput * emitted;
#if defined(RT_HIT_MATERIALS)
    if (!any(kept > 0.f)) break;
#if defined(MUTANT_SLOT_ALBEDO_LEFT)
    throughput *= slot.base;  // tests only
#endif
    throughput *= kept;
    leaving_normal = to_back ? -slot.normal : slot.normal;
    origin = next_origin;
    direction = next_direction;
    cone = ScatteredCone(cone, next_density, 1.f, side_share);
#else
    throughput *= albedo;
    const bool through = transmittance > 0.f && Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)) < transmittance;
    leaving_normal = through ? -SHADING_NORMAL(normal) : SHADING_NORMAL(normal);
    origin = LeavingOrigin(position, through ? -surface_point.face_normal : surface_point.face_normal, surface_point.error_scale);
#if defined(NRD_SAMPLER_ARMS)
    const float2 next_pair = PathDirectionPair(seed, path, vertex);
    direction = CosineDirection(leaving_normal, next_pair.x, next_pair.y);
#else
    direction = CosineDirection(leaving_normal, Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
#endif
#if defined(PATH_CONE)
    const float scatter_share = through ? transmittance : (1.f - transmittance);
    cone = ScatteredCone(cone, max(dot(leaving_normal, direction), 0.f) / 3.14159265f * scatter_share, 1.f, scatter_share);
#endif
#endif
#if defined(PATH_ROULETTE)
    if (roulette_runs && vertex < PATH_BOUNCES) roulette_ended = RouletteEnds(roulette_colour * throughput, vertex + 2u, seed, path, roulette_boost);
#endif
#if defined(START_CENSUS_ON)
    PathCensusStart(leaving_normal, direction);
    nee_census_on = false;
#endif
    SER_CHECK(1u)
  }
  // The first unseen surface's light feeds the cache (AddUnseenLight; the group slot read only where it adds).
#if defined(UNSEEN_IN_GROUP)
  if (PROBE_ADDS() && unseen && shade.w > 0.f) {
    // MUTANT_D2_SLOT (tests only, D-2's D2-C: must change the picture): the next thread's slot, in the one-ray-a-texel
    // builds only (P1's; the reflections' group array predates D-2).
#if defined(MUTANT_D2_SLOT) && defined(PATH_ONE_COMPUTE)
    const UnseenSurface unseen_surface = unseen_surfaces[(unseen_slot + 1u) & 63u];
#else
    const UnseenSurface unseen_surface = unseen_surfaces[unseen_slot];
#endif
    AddUnseenLight(unseen, shade.w, unseen_surface.position, unseen_surface.normal, unseen_surface.throughput, radiance, unseen_surface.radiance_before);
  }
#else
  AddUnseenLight(unseen, shade.w, unseen_position, unseen_normal, unseen_throughput, radiance, radiance_before);
#endif
  SER_MARK(radiance)
  start_card = card_before;
  return radiance;
}
#endif

struct Reservoir {
  float3 hit;     // from the map's origin, here as in memory: EyePlace where a way or a distance is taken from it
  float3 hit_normal;
  float3 light;   // leaving the surface toward the texel
  float weight;   // the resampling weights' sum while merging; W once finished
  float count;    // M: the samples it stands for
#if defined(RESERVOIR_AGE)
  uint age;       // the frames its sample has been kept (the temporal merge's; RTXDI GI's reservoir age)
#endif
};

// A bounce texel's first rays' reach: Path-Traced Ambient's sky blocked as Ray-Traced AO's (within its reach, grass within
// GRASS_AMBIENT_RANGE): past it the sky (ATN 2026-10-30: the Light Bounce's 50 m made it far darker than RT AO's 6 m); the
// light bounced within it stays.
float FirstRange() {
  return ((path_flags & PATH_AMBIENT) != 0u) ? min(bounce_range, sky_range) : bounce_range;
}

// The target function at a receiver: the sample's light (luminance) by the cosine toward it (the integrand without 1/pi),
// for a sample made at this receiver (its own, its history: the merges' and Finish's). 0 for a surface sample past this
// receiver's FirstRange (X02): its own rays end there (their sky, Own Sky Rays' mean or the sky sample, owns those
// directions), so such a sample lies outside its domain, and a neighbour's or the history's counted it twice (bright at
// the range's edge). ours: the target's support = the receiver's sampling domain (fidelity restir_gi_sharc_fog.md B2).
// Every merge inherits it: the history's, the spatial one's (the moved target below), G1's and G2's targets there. Not
// the reflections': their lobes' targets are LobeDensity's, to 1e4 m. CONTROL_TARGET_PAST_RANGE: today's (no test). `face`: the receiver's drawn
// triangle; a sample under a solid's gives it nothing (UnderFace).
float ReuseTarget(float3 receiver, float3 receiver_normal, DrawnFace face, Reservoir reservoir) {
  if (UnderFace(face, EyePlace(reservoir.hit) - receiver)) return 0.f;
#if !defined(CONTROL_TARGET_PAST_RANGE)
  if (any(reservoir.hit_normal != 0.f) && distance(EyePlace(reservoir.hit), receiver) > FirstRange()) return 0.f;
#endif
  return Luminance(reservoir.light) * max(dot(receiver_normal, normalize(EyePlace(reservoir.hit) - receiver)), 0.f);
}

// The same target for a sample made from another start (`sample_origin`: a neighbour's rays' start). REUSE_TEST_SKY_DIRECTION
// (G0): a sky sample (no surface, at its first ray's reach) first moves to the same direction from this receiver (a point seen
// at another angle from here), kept in `reservoir`.
float ReuseTarget(float3 receiver, float3 receiver_normal, DrawnFace face, float3 sample_origin, inout Reservoir reservoir) {
  if ((REUSE_SUSPECTS & REUSE_TEST_SKY_DIRECTION) != 0u && all(reservoir.hit_normal == 0.f)
      && distance(EyePlace(reservoir.hit), sample_origin) >= 0.999f * FirstRange()) {
    reservoir.hit = GlobalPlace(receiver + (EyePlace(reservoir.hit) - sample_origin));
  }
  return ReuseTarget(receiver, receiver_normal, face, reservoir);
}

// Takes `other`'s sample with probability `weight` over the sum so far (true: taken); M adds up.
bool Merge(inout Reservoir reservoir, Reservoir other, float weight, float random) {
  reservoir.weight += weight;
  reservoir.count += other.count;
  if (weight > 0.f && random * reservoir.weight < weight) {
    reservoir.hit = other.hit;
    reservoir.hit_normal = other.hit_normal;
    reservoir.light = other.light;
    return true;
  }
  return false;
}

// G2, pairwise MIS (Bitterli 2022, thesis 9.1, Eq. 9.10 and Alg. 8; RTXDI's RTXDI_StreamNeighborWithPairwiseMIS read as
// the formula's reference, not copied): `neighbour` merged with the balance heuristic between its technique and the
// canonical one (the receiver's own reservoir), each counted M_i x `neighbours` (the neighbours streamed) and M_c
// (`canonical_count`). The targets, in the receiver's domain: `targets` x = p_i(y_i), the neighbour's sample at its own
// receiver; y = p_c(T(y_i)) |J|, at this one (0 where the shift is cut); z = p_i(T^-1(y_c)) |J^-1|, the canonical sample
// at the neighbour (0 likewise); w = p_c(y_c). Both shifts' Jacobians that ShiftCut keeps, a cut one's target 0
// (y and z alike, so the two techniques' weights stay a partition of unity). Adds the canonical sample's share against
// this neighbour (1 - its weight) to `canonical_share`; PairwiseFinish then merges the canonical sample and takes W. The
// one form of the ReSTIR streams' pairwise MIS (ReuseTexel; unified U3 / U5a call it). True: `neighbour`'s sample taken.
bool PairwiseMerge(inout Reservoir reservoir, inout float canonical_share, Reservoir neighbour, float4 targets, float neighbours,
                   float canonical_count, float random) {
  const float neighbour_count = neighbour.count * neighbours;
  const float neighbour_sum = neighbour_count * targets.x + canonical_count * targets.y;
  const float canonical_sum = neighbour_count * targets.z + canonical_count * targets.w;
  canonical_share += (canonical_sum > 0.f) ? canonical_count * targets.w / canonical_sum : 1.f;
  const float weight = (neighbour_sum > 0.f) ? targets.y * neighbour.weight * neighbour_count * targets.x / neighbour_sum : 0.f;
  return Merge(reservoir, neighbour, weight, random);
}

// G2's last step after PairwiseMerge's (RTXDI's StreamCanonicalWithPairwiseStep and FinalizeResampling): the canonical
// sample merged with W x p_c(y_c) (`canonical_target`) x its share (1 with no neighbour streamed), then W = the sum over
// (the kept sample's target at this receiver x the techniques streamed).
// REUSE_PAIRWISE_DEFENSIVE (X07, a lab arm, never build.ps1's; G8): the defensive form instead, G22 Eq. 38 as rpgc_
// corrected it (designs restir_pg_recheck.md "Defensive sum"; Bitterli 2022 thesis 9.1's defensive pairwise MIS):
// with M = streamed + 1 techniques, a neighbour's weight its pairwise one / M, the canonical sample's (1 + its shares)
// / M. Both forms' weights sum to 1; the defensive point is that the canonical's share stays >= 1 / M (Eq. 37's can go
// to 0). Here: ReuseTexel's canonical_share starts at 1 and W divides by streamed + 1. Today's (G22 Eq. 37, RTXDI's) is
// the control.
void PairwiseFinish(inout Reservoir combined, Reservoir canonical, float canonical_target, float canonical_share, uint streamed,
                    float random, float3 receiver, float3 receiver_normal, DrawnFace face) {
  Merge(combined, canonical, canonical_target * canonical.weight * ((streamed > 0u) ? canonical_share : 1.f), random);
  const float target = ReuseTarget(receiver, receiver_normal, face, combined);
#if defined(REUSE_PAIRWISE_DEFENSIVE)
  combined.weight = (target > 0.f) ? combined.weight / (target * (float)(streamed + 1u)) : 0.f;
#else
  combined.weight = (target > 0.f) ? combined.weight / (target * (float)max(streamed, 1u)) : 0.f;
#endif
}

// A shift the spatial merges drop: its Jacobian outside 0.1-10 with `cut`, else outside the finite positive ones (G2's
// two shifts; ReuseTexel's plain merge writes the same rule inline, where a call reorders the Lean build's DXIL).
bool ShiftCut(float jacobian, bool cut) {
  return !(jacobian > 0.1f && jacobian < 10.f) && (cut || !(jacobian > 0.f && jacobian < 1e30f));
}

#if defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF)
// The unified mode's ray-footprint criterion (U3 item 3, CD16): a reconnection from `receiver` to `sample`'s surface is
// cut (its shift's Jacobian 0, so every caller's cut rule drops it) when the reconnection is too near for the receiver's
// own camera footprint. One accept set in both directions (fbu3 M1): a shift is cut when the test fails at EITHER end,
// the receiver it shifts to or the one the sample was made at, at every site: the temporal shift (PathTraceTexel) and
// B6's history target, the spatial one and its inverses (ReuseTexel: the pairwise canonical at the neighbour, G1's
// walk), so accept(A -> B) = accept(B -> A) and every bias-correction denominator counts a technique exactly where its
// forward merge would. Falcor's set is the same by another road: its base path's reconnection vertex passed the test
// at its own pixel when it was made (ReSTIRPT.slang :268-275, :450; PathTracer.slang :631) and the shift tests the
// destination (Shift.slang :344, :373-375). ours: we reconnect at the first hit always and never tested the sample at
// its own receiver, so both ends are tested here; the source end's footprint takes this frame's camera (Falcor takes
// last frame's for a temporal source, HybridShiftTraceRays.slang :70; ours keeps no previous camera position).
// src: [P26 §4 Eq. 4a, 5]; Falcor
// Source\Modules\ReSTIRPathTracing\ReSTIRPT.slang :224-233 (computePrimaryRayFootprint = |x0 - x1|^2 / |cos / 4 pi| as
// shipped; getDiffusePseudoPdf = 1 / (2 pi)) and :450 (min(footprint, inverse G / pseudo pdf) >= the primary footprint
// x threshold), Shift.slang :333-347 (the same test in the shift); threshold 0.02 / 100 (ReSTIRPT.slang :142,
// ReSTIRPathTracing.cpp :144: P26 Eq. 5's c / 100). deviation (CD16): the pseudo pdf on both ends, never the sampling
// pdf (at x1 that becomes PG's p_mix and a shift would need the neighbour's guide, restir_pg.md A6). ours: sigma 0 (Eq.
// 5's hard threshold, not Falcor's drawn soft one, nearFieldDistanceSigma 0.2: a draw must be the same in every shift
// direction and ours keeps no seed); the inverse term kept at diffuse hits as Falcor does (P26's footnote 6 skips it):
// the min() only makes reconnection rarer, in both directions alike. A sky sample (no surface) is no reconnection: never
// cut. ours: the primary footprint takes the pixel's shading normal (Falcor faceN, ReSTIRPT.slang :257).
// [OURS vs RTXDI ReSTIR PT (the mode's PT form, coord 12-11 20:0x): its Footprint mode cuts at primary x g^2, g drawn
// Gauss(0.02, sigma 0.2 x 0.02) per sample (PT\PathReconnectibility.hlsli :44-54, Source\ReSTIRPT.cpp :56-57), a mean
// ~4.2e-4 against Falcor's 2e-4 here, with the receiver's BRDF pdf (cos / pi) forward and the sample's rcWiPdf inverse
// in place of the pseudo pdf, the destination end only: a cut radius ~sqrt 2 larger (a look item). Its seed is the
// sample's replay seed, which ours does not keep. RTXDI's constants: a later measured arm.]
// deviation (fbu3 S1): P26 uses the criterion to choose WHERE the hybrid shift reconnects (a later vertex or a random
// replay takes the near ones, P26 :158, :316, :404) under GRIS MIS; ours reconnects at the first hit only, so it is a
// hard cut with no fallback: inside r0 = 0.02 x the camera distance x sqrt(max(cos_hit, cos_receiver) / cos_view)
// (~0.85 m at 30 m, 60 degrees off the normal; ~2.8 m at 100 m) only the canonical technique delivers a sample. Under
// the default twins' 1 / M that was a bias (R-1812: the contact / corner bounce darker, the light outside r0 higher by
// the dropped technique, E = int f (1 + q m_h), and each cut restarted the history): the mode corrects it with RTXDI
// GI's Basic (UNIFIED_BIAS_BASIC, at REUSE_SUSPECTS): the cut's own handling is then expectation-neutral; ClampWeight
// on Basic's W took -2.6..-2.8 % of the light inside r0 at 100 m (-1.1 % at 300 m), so the mode has none (R-1832's
// arm 0, RTXDI's form with its boiling filter; named at UNIFIED_BIAS_BASIC). Noise: inside r0 only the canonical's
// ray a frame delivers, as rare ~10-20 x spikes (per-texel cv 3-6 x the no-cut Basic's, rvfx12o S1, offline; under
// the filter's 41 x its group's mean).
// CONTROL_FOOTPRINT_OFF: none (the parent's A / B, 1 / M too); CONTROL_BASIC_NO_FOOTPRINT: none under Basic (the cut's
// own A / B); CONTROL_FOOTPRINT_ONE_SIDED (a control that must FAIL b_u3 :474's
// accept(A -> B) = accept(B -> A) check, and on a Balanced row read BIAS): the receiver's end alone (the form before
// fbu3 M1).
bool FootprintFails(float3 receiver, float3 receiver_normal, Reservoir sample) {
  if (all(sample.hit_normal == 0.f)) return false;
  const float3 to_hit = EyePlace(sample.hit) - receiver;
  const float squared = dot(to_hit, to_hit);
  const float3 direction = to_hit * rsqrt(squared);
  const float3 view = receiver - Camera();
  const float primary = dot(view, view) / abs(0.0795774715f * dot(normalize(view), receiver_normal));  // 1 / (4 pi)
  const float footprint = squared / (0.159154943f * abs(dot(sample.hit_normal, direction)));          // 1 / (2 pi)
  const float inverse = squared / (0.159154943f * abs(dot(receiver_normal, direction)));
  return !(min(footprint, inverse) >= primary * 0.0002f);
}

// A shift of `sample` between the receivers `to` and `from` (either order: the same answer) is cut.
bool FootprintCut(float3 to, float3 to_normal, float3 from, float3 from_normal, Reservoir sample) {
#if defined(CONTROL_FOOTPRINT_ONE_SIDED)
  return FootprintFails(to, to_normal, sample);
#else
  return FootprintFails(to, to_normal, sample) || FootprintFails(from, from_normal, sample);
#endif
}
#endif

// W = the weights' sum over M times `target` (the sample kept's at the receiver; 0: nothing to show).
void Finish(inout Reservoir reservoir, float target) {
  reservoir.weight = (reservoir.count > 0.f && target > 0.f) ? reservoir.weight / (reservoir.count * target) : 0.f;
}

// REUSE_W_CLAMP in this receiver's units (W x cos / pi): a cosine ray's own W is pi / cos, so W <= 10 alone cut every
// sample past 72 degrees and darkened the shade beside boxes and walls (the reference harness: ATN's boxes -3.0 %).
void ClampWeight(inout Reservoir reservoir, float3 origin, float3 normal) {
  reservoir.weight = min(reservoir.weight, REUSE_W_CLAMP * 3.14159265f / max(dot(normal, normalize(EyePlace(reservoir.hit) - origin)), 1e-3f));
}

#if RT_RESERVOIR_COMPACT
// G4's 16-bit octahedral normal: 8 + 8 SNORM (q - 128) / 127, the axes exact; codes 1-255 a component, so 0 is never a
// normal's: none. rt_scene.hlsli's OCTAHEDRAL_FOLD / _UNFOLD, this quantizer.
uint PackNormal16(float3 normal) {
  if (!(dot(normal, normal) > 0.f)) return 0u;
  OCTAHEDRAL_FOLD(normal, folded)
  const uint2 quantized = uint2(round(clamp(folded, -1.f, 1.f) * 127.f) + 128.f);
  return quantized.x | (quantized.y << 8);
}
float3 UnpackNormal16(uint packed) {
  if (packed == 0u) return 0.f;
  const float2 folded = (float2(packed & 255u, (packed >> 8) & 255u) - 128.f) / 127.f;
  OCTAHEDRAL_UNFOLD(folded, normal)
  return normalize(normal);
}
// G4's sqrt(W) half, to nearest (its square keeps W up to 4.29e9).
uint PackWeight(float weight) {
  return f32tof16(NearestHalf(float4(sqrt(min(weight, 4.29e9f)), 0.f, 0.f, 0.f)).x);
}
// G4's light: RGB9E5 (DXGI_FORMAT_R9G9B9E5_SHAREDEXP's layout, its rounding), 0 to 65408.
uint PackRgb9e5(float3 light) {
  light = clamp(light, 0.f, 65408.f);
  const float largest = max(light.r, max(light.g, light.b));
  int exponent = max(-16, (int)floor(log2(max(largest, 1e-30f)))) + 16;
  float scale = exp2((float)(exponent - 24));
  if ((uint)round(largest / scale) == 512u) {
    scale *= 2.f;
    ++exponent;
  }
  const uint3 mantissa = min((uint3)round(light / scale), 511u);
  return mantissa.r | (mantissa.g << 9) | (mantissa.b << 18) | ((uint)exponent << 27);
}
#endif

// The texel's own normal its reservoir was made for (0: none).
float3 LoadReceiverNormal(RWTexture2D<ReservoirData> data, uint2 texel) {
#if RT_RESERVOIR_COMPACT
  return UnpackNormal16(data[texel].y >> 16);
#else
  const uint packed = data[texel].w;
  return (packed != 0u) ? OctahedralDecode(packed) : 0.f;
#endif
}

Reservoir LoadReservoir(RWTexture2D<ReservoirPoint> samples, RWTexture2D<ReservoirData> data, uint2 texel) {
#if RT_RESERVOIR_COMPACT
  const uint4 sample_point = samples[texel];
  const uint2 packed = data[texel];
  Reservoir reservoir;
  reservoir.hit = asfloat(sample_point.xyz);
  reservoir.weight = f16tof32(sample_point.w) * f16tof32(sample_point.w);
#if defined(RESERVOIR_AGE) || !defined(CONTROL_RESERVOIR_M_UNMASKED)
  reservoir.count = (float)((sample_point.w >> 16) & 1023u);
#else
  reservoir.count = (float)(sample_point.w >> 16);
#endif
#if defined(RESERVOIR_AGE)
  reservoir.age = sample_point.w >> 26;
#endif
  reservoir.light = float3(packed.x & 511u, (packed.x >> 9) & 511u, (packed.x >> 18) & 511u)  // RGB9E5
                    * exp2((float)(packed.x >> 27) - 24.f);
  reservoir.hit_normal = UnpackNormal16(packed.y & 0xFFFFu);
  return reservoir;
#else
  const float4 sample_point = samples[texel];
  const uint4 packed = data[texel];
  Reservoir reservoir;
  reservoir.hit = sample_point.xyz;
  reservoir.weight = sample_point.w;
  reservoir.light = float3(f16tof32(packed.x), f16tof32(packed.x >> 16), f16tof32(packed.y));
#if defined(RESERVOIR_AGE) || !defined(CONTROL_RESERVOIR_M_UNMASKED)
  reservoir.count = (float)((packed.y >> 16) & 1023u);
#else
  reservoir.count = (float)(packed.y >> 16);
#endif
#if defined(RESERVOIR_AGE)
  reservoir.age = packed.y >> 26;
#endif
  reservoir.hit_normal = (packed.z != 0u) ? OctahedralDecode(packed.z) : 0.f;
  return reservoir;
#endif
}

// The normals packed never 0, the loads' "none": OctahedralEncode gives 0 for +z itself (ReSTIR GI took a hit facing +z
// for a sky sample and dropped a receiver's history facing +z each frame); 1 is +z with x 1 / 32767.
void StoreReservoir(RWTexture2D<ReservoirPoint> samples, RWTexture2D<ReservoirData> data, uint2 texel, Reservoir reservoir,
                    float3 receiver_normal) {
#if defined(RESERVOIR_AGE)
  reservoir.count = (float)(min((uint)reservoir.count, 1023u) | (min(reservoir.age, 63u) << 10));  // M | age << 10
#endif
#if RT_RESERVOIR_COMPACT
  // A non-finite light or W: stored empty (the layout's comment).
  const bool finite = all(isfinite(reservoir.light)) && isfinite(reservoir.weight);
  const uint weight_count = PackWeight(reservoir.weight) | (min((uint)reservoir.count, 65535u) << 16);
  samples[texel] = uint4(asuint(reservoir.hit), finite ? weight_count : 0u);
  data[texel] = uint2(PackRgb9e5(reservoir.light), PackNormal16(reservoir.hit_normal) | (PackNormal16(receiver_normal) << 16));
#else
  samples[texel] = float4(reservoir.hit, reservoir.weight);
  const uint3 light = f32tof16(NearestHalf(float4(reservoir.light, 0.f)).rgb);
  data[texel] = uint4(light.r | (light.g << 16), light.b | (min((uint)reservoir.count, 65535u) << 16),
                      (dot(reservoir.hit_normal, reservoir.hit_normal) > 0.f) ? max(OctahedralEncode(reservoir.hit_normal), 1u) : 0u,
                      (dot(receiver_normal, receiver_normal) > 0.f) ? max(OctahedralEncode(receiver_normal), 1u) : 0u);
#endif
}

// Validation of last frame's reservoir from `origin` (`face`: the pixel's drawn triangle): its light now (where the screen or the cache knows it; not with
// TORCH_REGIR) takes the stored light's place, and a change shortens the history (bright changes dimmed until they
// settle). The change (0: none, 1: all of the history goes). `bounce`: the Light Bounce's, not the reflections'. With SMOKE_LIT the
// stored light came through the fog and the smoke, so does the light now; without it (the unified mode) both are clear.
// A sample out of view now keeps its history (X01): the final ray (ReuseTexel's, ReflectPixel's) shades it 0. src: Lin et
// al. 2022, "Generalized Resampled Importance Sampling" (GRIS), as fidelity restir_gi_sharc_fog.md B1 derives it: dropping
// a technique by its own sample's visibility biases, E = int f (1 + q m_h), q = P(occluded), m_h ~ 20 / 21. The drop stays
// as the control: REUSE_TEST_VALIDATE_DROP's bit selects it (RENODX_TW_REUSE_VALIDATE_DROP, rt_d3d12.hpp).
#if defined(SMOKE_LIT)
// Whether the smoke's light is read without RTX Remix's random move (rt_smoke_lit.hlsli SmokeShares): Validate's test would take it for a change.
static bool smoke_still = false;
// What the smoke on a ray's way lets through, its own light toward the ray's start added to `smoke_light`; no flames: the reservoirs' rough
// reflections show none (ReflectPixel), the Light Bounce neither. The ray a thousandth longer than its hit [NV: RTX Remix a437ee8
// integrator_indirect.slangh:260, resolve.slangh:916], the viewer the camera unfolded behind its start (Remix's virtualCamera).
float SmokeOnWay(float3 origin, float3 direction, float range, inout float3 smoke_light) {
  if ((smoke_store & SMOKE_STORE_BOXES) == 0u) return 1.f;
  return SmokeAlong(origin, direction, range * 1.001f, origin - direction * distance(origin, Camera()), smoke_light);
}
// `light_there` as it reaches `origin` through that smoke.
float3 ThroughSmoke(float3 light_there, float3 origin, float3 direction, float range) {
  float3 smoke_light = 0.f;
  const float smoke = SmokeOnWay(origin, direction, range, smoke_light);
  return light_there * smoke + smoke_light;
}
#endif
#if defined(SMOKE_FLAMES)
static const float SMOKE_SKY_WAY = 1.0e4f;  // the smoke before the open sky: past the paths' reach too
#if !defined(SMOKE_LIT)
// What the smoke on a sample's way lets through, for the surface that shows it: ReSTIR PT's reservoirs hold no smoke [NV: RTXDI FullSample
// GI/FinalShading.hlsl:84-93, RAB_VisibilityTest.hlsli:79-142]. `range`: to the sample, the sky's SMOKE_SKY_WAY.
float SmokeLeft(float3 origin, float3 direction, float range, float flames = 0.f) {
  if ((smoke_store & SMOKE_STORE_BOXES) == 0u) return 1.f;
  return SmokeAlong(origin, direction, range * 1.001f, origin - direction * distance(origin, Camera()), 0.f, 0.f, flames);
}
#endif
#endif
float Validate(inout Reservoir previous, float3 origin, DrawnFace face, bool bounce) {
  const float3 hit = EyePlace(previous.hit);
  const float3 to_hit = hit - origin;
  const float hit_distance = length(to_hit);
  if (hit_distance <= 9.999733e-4f
      || ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_DROP) != 0u && SampleHidden(origin, face, hit, previous.hit_normal, to_hit / hit_distance, VisibilityReach(hit_distance, SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET))) {
    previous.count = 0.f;
    return 0.f;
  }
  // A bounce sample without a normal is the Light Bounce's sky sample (Own Sky Rays off; a path's surface sample keeps its
  // normal): it keeps its light. HitLight would take a surface the screen shows beside its reach point for it (no sun), or
  // where none, OpenSky(normalize(0)): NaN, a W-clamp firefly.
  if (bounce && all(previous.hit_normal == 0.f)) return 0.f;
  // R-575 (b)'s rule: a bounce sample nearer than SHORT_RANGE came by the unseen route, which HitLight does not take,
  // so it keeps its stored light, count and weight, as the sky sample does and as TORCH_REGIR keeps its light. src:
  // RTXDI-Library GI/TemporalResampling.hlsli:172, GI/Reservoir.hlsli:229 (the stored radiance kept, never re-read);
  // ours: the distance test. Its risk: a light change at such a hit ages out by REUSE_HISTORY only.
#if defined(SHORT_RANGE_ASKED) && !defined(LAB_SHORT_NO_VALIDATE_RULE)
  if (SHORT_RANGE_ASKED && bounce && any(previous.hit_normal != 0.f) && hit_distance < SHORT_RANGE) return 0.f;
#endif
#if defined(HITS_LIT_THERE)
  // The stored light was lit with the hit's own texture: the cache's cell has the mean of many, and a dark texel would pass for a light that
  // went out. The stored one stays [NV: RTXDI GI\Reservoir.hlsli:229].
  return 0.f;
#endif
  // The cache's answer at the face of its stored normal, from a cell's size away at least (a reflection sample the screen
  // answered stored none, but on a flat soldier: no face to look up).
  float3 light_now;
  const bool cached = (REUSE_SUSPECTS & REUSE_TEST_VALIDATE_NO_CACHE) == 0u && dot(previous.hit_normal, previous.hit_normal) > 0.f
                      && hit_distance >= CacheCellSize(hit);
  // Such a sample under Path-Traced Ambient's sun light (the reflections', `bounce` false; the screen's answer lit by
  // the normal, SeenDiffuseLight: without one no sun, and Attila's open sky NaN): the screen's normal where it shows it now.
  float3 hit_normal = previous.hit_normal;
  uint2 seen_pixel;
  if (!bounce && all(hit_normal == 0.f) && SeenLightRelit() && SeenNow(hit, hit_normal, seen_pixel)) {
    hit_normal = PixelNormal(seen_pixel, positions[seen_pixel]);
  }
#if defined(PATH_FIREFLY)
  path_place = NO_PATH;
#endif
  if (!HitLight(hit, previous.hit, hit_normal, light_now, cached)) return 0.f;
#if defined(SMOKE_LIT)
  smoke_still = true;
  light_now = ThroughSmoke(ThroughFog(light_now, origin, hit), origin, to_hit / hit_distance, hit_distance);
  smoke_still = false;
#endif
  const float3 change = abs(previous.light - light_now) / max(previous.light + light_now, 1e-3f);
  const float ratio = Luminance(previous.light) / max(Luminance(light_now), 1e-8f);
  if ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_NO_CUTS) == 0u) {
    previous.count *= clamp(ratio, 0.03f, 1.f);
    previous.weight *= clamp(ratio * 10.f, 0.01f, 1.f);
  }
  // Both lab bits mean nothing with TORCH_REGIR (the stored light kept below): RESCALE scales W by a fresh T2 draw's
  // ratio (its noise, not a change of the light), KEEP_CHROMA's light is dropped (pd3c_ NIT 6).
  if ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_RESCALE) != 0u) previous.weight *= ratio;
  if ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_KEEP_CHROMA) != 0u) light_now = previous.light / max(ratio, 1e-8f);
  // With TORCH_REGIR the light now is a fresh T2 draw, not the one the sample's weight came from: it keeps its stored light
  // (else the history darkens by T2's zero draws: E4 at 128 lights). src: RTXDI-Library GI/TemporalResampling.hlsli:172
  // and GI/Reservoir.hlsli:229 (RTXDI's GI temporal reuse weighs and keeps the stored radiance, never a re-read). ours:
  // the cuts above and `change` still read the fresh draw (whether they should: pd3c_ S3's REUSE_TEST_VALIDATE_NO_CUTS
  // run, an ATN choice with B12C2).
  if ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_KEEP_LIGHT) == 0u && !TORCH_REGIR) previous.light = light_now;
  if ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_NO_INVALIDITY) != 0u) return 0.f;
  return smoothstep(0.1f, 0.5f, length(change) / 1.7320508f);
}

// A neighbour's sample moved to this receiver: the Jacobian of its surface's solid angles from here over from there (the
// sky's samples, no surface, as far as the sky: the same solid angle from either). The cosines saturated (X06): the hit's
// normal faces the ray that made it (rt_scene.hlsli HitSurfacePoint), so a receiver behind its surface (a thin two-sided card)
// gets 0, cut, not the front's light.
// src: RTXDI-Library Utils/Math.hlsli:144-151 (RTXDI_CalculatePartialJacobian's
// saturate), :153-166 (RTXDI_CalculateJacobian). Today's abs() is the control: REUSE_TEST_JACOBIAN_ABS's bit
// selects it (RENODX_TW_REUSE_JACOBIAN_ABS, rt_d3d12.hpp).
float ReuseJacobian(Reservoir other, float3 other_origin, float3 origin) {
  if (all(other.hit_normal == 0.f)) return 1.f;
  const float3 to_other = other_origin - EyePlace(other.hit);
  const float3 to_here = origin - EyePlace(other.hit);
  if ((REUSE_SUSPECTS & REUSE_TEST_JACOBIAN_ABS) != 0u) {
    return abs(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other)
           / max(abs(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here), 1e-8f);
  }
#if defined(UNIFIED_PT_SHIFT)
  // ReSTIR PT's (RTXDI_CalculateJacobian, Utils\Math.hlsli :153-168; PT\HybridShift.hlsli :100-108): unfloored, a zero
  // denominator (a source cosine of 0) J 0, not a finite ~1e8 d^2 merged at full weight (fqfx12k MUST 1).
  const float denominator = saturate(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here);
  return (denominator > 0.f) ? saturate(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other) / denominator : 0.f;
#else
  // [OURS: the 9.998409e-9 floor (RTXDI divides unfloored and maps inf to 0, Utils\Math.hlsli :162-165): the hybrid's and
  // the mode's controls' bytes; a zero source cosine gives a large finite J their 0.1-10 rule cuts.]
  return saturate(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other)
         / max(saturate(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here), 9.998409e-9f);
#endif
}

#if defined(REFLECT_WHOLE_FORM) || defined(SHINE_FROM_BOUNCE)
// Whether `pixel` sends no reflection ray of its own this frame: none from `reflection_limit` on, by chance over the 0.1 below it.
// [NV, the method: Quake II RTX's pt_fake_roughness_threshold, one smoothstep over 0.1] [OURS OP-660: by chance where she mixes, so that
// a pixel's shine comes one way alone; and below the limit, where hers lies over it: the limits are the largest roughness with a ray.]
bool PastShineLimit(uint2 pixel, float linear_roughness) {
  return reflection_limit > 0.f
         && Random(uint4(pixel, frame, DIM_SHINE_LIMIT)) < smoothstep(reflection_limit - 0.1f, reflection_limit, linear_roughness);
}

// How often the shine draws the one ray of a pixel past the limit, the matte lobe the rest: the two lobes' parts of the light, by their
// luminances, no least value [NV: RTXPT BxDF.hlsli:773-789].
float ShineChance(float3 f0, float n_dot_v, float3 albedo) {
#if defined(SHINE_E0)
  return 0.f;  // tests only: the matte lobe's ray alone serves both
#else
  const float shine = Luminance(MaterialShineFresnel(f0, n_dot_v));
  const float both = shine + Luminance(albedo);
  return (both < 1e-7f) ? 0.f : (shine / both);
#endif
}
#if defined(SHINE_CHANCE_WHOLE)
// Tests only: RTX Remix's chance, by the lobes' whole light at this angle and roughness. A lobe has no ray where its part is at most .01 (the shine's Fresnel
// too), else a part of .05 at least [NV: dxvk-remix a437ee8 opaque_surface_material_interaction.slangh:1286-1362, surface_material_helper.slangh:104-131,
// rtx_options.cpp:298-299 behind Ray Reconstruction]. Without F0 no shine, as everywhere here (OP-641).
float ShineChanceWhole(float3 f0, float alpha, float n_dot_v, float3 albedo) {
  const float3 whole_shine = RrSpecularAlbedo(f0, sqrt(alpha), n_dot_v);
  float2 parts = float2(Luminance(albedo * (1.f - whole_shine)), Luminance(whole_shine));
  const float2 asked = float2(parts.x, max(parts.y, Luminance(MaterialShineFresnel(f0, n_dot_v))));
  parts = max(parts, 0.05f) * float2(asked.x > 0.01f, asked.y > 0.01f);
  return (parts.x + parts.y > 0.f) ? (parts.y / (parts.x + parts.y)) : 0.f;
}
#endif
#endif

// A pixel's GGX lobe: its frame (Basis: rows), the view in it, the cap of visible normals its directions are drawn from (GgxVisibleNormal)
// and that cap's share of the whole one.
struct ShineLobe {
  float3x3 basis;
  float3 view;
  float cap_k;
  float cap_share;
};

#if defined(SHINE_FROM_BOUNCE)
// The shine of a pixel whose Light Bounce ray serves it too.
struct BounceShine {
  ShineLobe lobe;
  float3 view;
  float3 plane;  // the surface's own normal, 0 where it is not known
  float3 f0;
  float alpha;
  float chance;  // ShineChance
  bool asked;    // false: this pixel's shine comes another way
  bool drew;     // the shine draws the ray
#if defined(SHINE_DRAWN_LOBE)
  float3 origin;  // where its ray leaves from: the reflections' own ray's start (ReflectPixel)
#endif
};
BounceShine BounceShineOf(uint2 pixel, float4 position, float sheet_share);
float GgxReflectionDensity(float n_dot_v, float n_dot_h, float alpha);
#if defined(SHINE_DRAWN_LOBE)
float GgxSampleWeight(float n_dot_v, float n_dot_l, float alpha);
#endif
float3 GgxDirection(float3x3 basis, float3 view, float3 view_local, float alpha, float2 random, float cap_k);
#endif

// The surface a bounce texel shows: its render pixel, world position (w: depth; 0: the sky), normal, rays' origin (with a drawn `face`: its place, a ray
// takes RayStart from it). A flat soldier's rays pass over his card from here on (start_card).
float4 TexelSurface(uint2 id, out float3 normal, out float3 origin, out DrawnFace face) {
  const uint2 pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  // The two loads every texel needs at once; the neighbours' eight only where neither the guide nor the draw gave a normal or BounceOrigin asks
  // `planar` (places from the map's origin).
  const float4 position = positions[pixel];
  const float3 guide = GuideNormal(pixel);
  normal = 0.f;
  origin = position.xyz;
  face = NO_DRAWN_FACE;
  if (position.w <= 0.f) return position;
  normal = (dot(guide, guide) > 0.5f) ? normalize(guide) : SurfaceNormal(int2(pixel), position);
  const float4 start_place = StartPlace(position);
  face = DrawnFaceAt(int2(pixel), start_place);
  if (any(face.normal != 0.f)) {
    // One sheet seen from behind holds its front's normal: turned before any face rule [NV: RTXPT PathTracerSurfaceBridgeDonut.hlsli:360-366; RTX Remix
    // surface_interaction.slangh:494-497]. A plant keeps the game's.
    if (!face.plant) normal = NrdNormal(normal, face.normal, Camera() - position.xyz);
    origin = PastHidden(start_place);
  } else {
    const bool planar = !PlacesFromEye() && PlanarOf(position, normal, LoadNeighbours(int2(pixel)));  // together: one wait
    origin = StartPast(BounceOrigin(start_place, normal, planar, view_projection[1], view_projection[3]), start_place);
  }
  KnowSoldier(face);
  start_card = face.soldier - 1u;
  return position;
}

// Path tracing: a bounce texel's arriving light (the Light Bounce's trace output); with ReSTIR GI its paths' reservoir,
// merged with last frame's at the same surface (ReuseTexel writes the bounce).
#if defined(UNIFIED_RTXDI_TEMPORAL_SEARCH) || defined(UNIFIED_RTXDI_PERMUTATION)
// R-1849 arms 1 and 4: a history tap's permutation under PATH_PERMUTE (signed: RTXDI's can leave the screen).
int2 PermutedHistoryTexel(int2 texel) {
  if ((path_flags & PATH_PERMUTE) == 0u) return texel;
#if defined(UNIFIED_RTXDI_PERMUTATION)
  RTXDI_ApplyPermutationSampling(texel, RTXDI_JenkinsHash(frame));
  return texel;
#else
  // ours, the default's form (PathTraceTexel's history load)
  uint permute = frame;
  if ((reuse_tests & REUSE_UNIFIED_PERMUTE_HASH) != 0u) permute = Pcg4d(uint4(uint2(texel) >> 1, frame, DIM_GI_PERMUTE)).y >> 30u;
  if ((reuse_tests & REUSE_UNIFIED_PERMUTE_CONSTANT) != 0u) permute = 3u;
  return texel ^ int2(permute & 1u, (permute >> 1) & 1u);
#endif
}
#endif

void PathTraceTexel(uint2 id) {
  // Every second pixel: the threads lie as the reservoirs, half as wide [NV: ReservoirAddressing.hlsli:24-32]; the raw light and its hit
  // distance stay there, at (x >> 1, y), as NRD's checkerboard wants them [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:403-416].
  const uint2 packed_id = id;
  id = CheckerboardPixel(id, bounce_field);
  if (id.x >= bounce_width || id.y >= bounce_height) return;
#if defined(PATH_PROBE) && defined(UNIFIED_PT)
  probe_running = (probe_mode & 0xFFu) == PROBE_FURNACE_MODE;  // the mode furnace: its paths are the furnace's
#endif
  float3 normal;
  float3 origin;
  DrawnFace face;
  float4 position = TexelSurface(id, normal, origin, face);
  const bool reuse = (path_flags & PATH_REUSE) != 0u;
  const uint2 shown_pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float sheet_share = SeenSheetShare(shown_pixel);
  if (reuse) {
#if defined(GI_RTXDI)
    THIS_SURFACE_ORIGIN[id] = float4(origin, (position.w > 0.f) ? 1.f + sheet_share : 0.f);  // rt_gi_bridge.hlsli GiWithBack
#else
    THIS_SURFACE_ORIGIN[id] = float4(origin, position.w);
#endif
    surface_normal[id] = float4(normal, 0.f);
  }
  const uint set = REUSE_SET;
  // With the game's sun light the sky its rays bring is kept for the light this surface sends back as the next frame's
  // paths meet it (ScreenSky).
  const bool sky_kept = (path_flags & (PATH_AMBIENT | PATH_SUN_LIGHT)) == (PATH_AMBIENT | PATH_SUN_LIGHT);
  const uint sky_set = ((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u;
  Reservoir reservoir = (Reservoir)0;
  // With a checkerboard the untraced pixels keep no sky (ScreenSky asks the traced ones): each traced one writes for its pair in the row,
  // and at an odd width, where the last column's pair is outside, the one to its left for that column.
  if (sky_kept && bounce_field != 0u) {
    own_sky[sky_set][uint2(id.x ^ 1u, id.y)] = 0.f;
    if ((id.x & 1u) != 0u && id.x + 2u == bounce_width) own_sky[sky_set][uint2(id.x + 1u, id.y)] = 0.f;
  }
  if (position.w <= 0.f) {
    bounce[packed_id] = 0.f;
    if (reuse) StoreReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], id, reservoir, 0.f);
    if (sky_kept) own_sky[sky_set][id] = 0.f;
#if defined(SHINE_FROM_BOUNCE)
    if (shine_kept != 0u) shine_sample[id] = 0u;
#endif
    return;
  }
#if defined(CONTROL_SUBSAMPLE)
  // U0r's Q2 arm (unified_pt.md A5.3; a control build's define, never a player's): paths at 3 of 4 texels a frame, a
  // white-noise coin per texel and frame, the traced texels' light x 4 / 3 (the sky they keep too), the others none.
  // src: RTXPT 1.9.0 Rtxpt\Shaders\Misc\SubSampling.h:14-23 (the traced pixels' throughput scaled by the rate's inverse,
  // the others left with no radiance), :44 (rate 3 of 2 x 2), :55-60 (SubSampling_IsPixelSelected: STOCHASTIC_COMPACTED's
  // white-noise coin); the scale as RTXPT applies it: PathTracerSample.hlsli:79-80 (the path's throughput); RTXPT turns
  // sub-sampling off with ReSTIR DI or GI: SampleUI.h:165. deviation: no compaction (a skipped thread returns here); the
  // bounce reaches RR through the game's lighting, so the holes are multiplied by its albedo (A5.3's note). Without reuse
  // only (arm R0, as RTXPT pairs it): with PATH_REUSE every texel traces, as without the define. A skipped texel keeps its
  // guide (w) as a traced one and its kept-sky mark (own_sky w 1, light 0: w 0 would send the next frame's ScreenSky on
  // to its next place, a bias). Not REBLUR-correct: its NRD hit distance is a miss (FirstRange), a traced texel's its
  // rays' mean. Three more deviations, so a "not worth it" Q2 verdict covers this arm only (R-1799 S1 / S2):
  // (a) the white-noise pattern alone: RTXPT's default is Sobol per 8 x 8 block, exactly 3 of 4 a block
  // (SampleUI.h:232-233); (b) RTXPT sub-samples at 1 spp only (SubSampling.h:28), this arm skips a texel's whole
  // path_samples; (c) the kept sky's holes travel: next frame every ScreenSky reader in the same build (the paths' screen
  // hits, the reflections' HitLight, rt_cache_fill) reads 0 at 1 texel in 4 and 4 / 3 elsewhere: unbiased, but noise
  // RTXPT's arm has not, so Q2's noise and RR numbers for the reflections and the cache are not the bounce's alone.
  const float subsample_scale = reuse ? 1.f : 4.f / 3.f;
  if (!reuse && Random(uint4(id, frame, DIM_SUBSAMPLE)) >= 0.75f) {
#if defined(NRD_HIT_TRACE)
    bounce[id] = float4(0.f, 0.f, 0.f, FirstRange());
#else
    bounce[id] = float4(0.f, 0.f, 0.f, distance(position.xyz, Camera()));
#endif
#if defined(NRD_HIT_CLAMP)
    if ((path_flags & PATH_NRD) != 0u) nrd_hit_distance[id] = 2.f;
#else
    if ((path_flags & PATH_NRD) != 0u) nrd_hit_distance[id] = FirstRange();
#endif
    if (sky_kept) own_sky[sky_set][id] = float4(0.f, 0.f, 0.f, 1.f);  // kept, no light (w 0: ScreenSky goes to the next place)
    return;
  }
#else
  const float subsample_scale = 1.f;
#endif
#if defined(PATH_ONE_SAMPLE)
  // Its build for a request of one ray a texel (rt_path_one): the loop's sums and the reservoir are not kept across the
  // path (then 128 registers a thread at 4K, 29% occupancy; 96 and ~1 GB of spills a frame by 11-30: D-2's
  // UNSEEN_IN_GROUP and TEXEL_READ_AGAIN).
  const uint samples = 1u;
#else
  const uint samples = max(path_samples, 1u);
#endif
  const float first_range = FirstRange();
#if defined(PATH_ROULETTE) && !defined(GI_RTXDI)
  // None for the Rays step's one ray [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl has none]; Path Tracing at 0 Bounces has it after the
  // screen's surface [NV: PathTracerHandleHit.hlsli:490].
  roulette_runs = !reuse && (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;
  roulette_colour = ((path_flags & PATH_GUIDES) != 0u)
                        ? guide_albedo[min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].rgb
                        : UNSEEN_ALBEDO;
#endif
  // Path-Traced Ambient: the sky's samples too (ATN's debug29-30: without them its ambient was the ground's bounce alone,
  // darker and warmer over the reservoirs' 1-2 s).
  // Own Sky Rays: a reservoir shows one sample, whatever the rays, and a neighbour sees a sky sample (a point at the AO
  // range) at another angle, noise even where nothing blocks the sky. So the sky stays out: stratified rays as Ray-Traced
  // AO's, their plain mean (kept in the bounce for ReuseTexel to add).
#if defined(PATH_NEEAT)
  path_place.pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
#if defined(PATH_ROULETTE) && !defined(GI_RTXDI)
  if (!reuse) path_place.colour = roulette_colour;  // ReSTIR GI: 1 (PATH_ROULETTE's note)
#endif
#endif
  const bool sky_apart = (path_flags & PATH_SKY_APART) != 0u;
  const bool sky_samples = (path_flags & PATH_AMBIENT) != 0u && !sky_apart;
  // The Own Sky Rays' directions. Under Ray Reconstruction (LIGHTS_RECONSTRUCTED), under NRD and AMD FSR Ray Regeneration
  // (PATH_NRD, the RR -> NRD route too): white noise, each ray its own two numbers, new each frame (the paths' non-apart draws,
  // DIM_FIRST_DIRECTION) [NV: DLSS-RR Integration Guide 310.9.16 3.5 p21, "DLSS RR assumes independent samples";
  // NRD-Sample Shared.hlsli:42 USE_BLUE_NOISE_FOR_RADIANCE 0: its radiance white]; R-1819 T4-pre
  // (D:\RenoDX_runs\r1819_1211\t4pre\20261212_064614: PICK Wr, its residual and bias the gradient's within the A / A
  // floors; ATN 12-12 Q1) [AMD: FSR Ray Regeneration's guide, denoising.md 5.1.3, recommends white noise and good hash
  // functions]. Else (the built-in denoiser): the stratified set, radial bands with a
  // white jitter and golden-angle steps, turned by interleaved gradient noise [OURS: O1 (the built-in denoiser), (a) no
  // official form for our own AO history; REF: Jimenez 2014]. SKY_TURN_GRADIENT (tests, T4's control): the stratified set
  // everywhere.
  const float turn = InterleavedGradientNoise(float2(id));
  const float band_jitter = Random(uint4(id, frame, DIM_BAND_JITTER));
  float3 sky = 0.f;
#if defined(SMOKE_LIT)
  float3 sky_shown = 0.f;  // the same through the smoke: what this texel shows (`sky` is the open one: a later path that ends here has its own smoke)
#endif
  float3 arriving = 0.f;
  float hit_sum = 0.f;
  // PG0 A5 (b_u3_1205 4.1; restir_pg.md 3, 5 M5): the first rays' guiding weight w on their light, hit distance and
  // candidate weight (the one ray's reuse below reads it too), the one site PG1b (and vMF S2, pt_di_rtxdi.md R2.2 g)
  // sets, a ray's own then. Here, not a ray's variable: a value carried out of the loop (ray_*) kept DXC from folding
  // it in the one-ray builds (their phi order moved, 12-11 H gate). A literal 1 in every build today:
  // x * 1 is exact in IEEE and DXC folds it (every hybrid header byte-equal: the W gate's list). Never p-hat / source
  // density (Luminance x cos / (cos / pi) is not bit-equal to pi x Luminance). MUTANT_FIRST_WEIGHT_LOADED (tests only,
  // M-W and K-U3's value mutant, fbu3 S3): w = 2 from the constants (2 while frame < 2^31, not foldable), so the hybrid
  // .cso list must differ AND the bounce, kept sky, hit distance and W double: a K region must FAIL on it.
#if defined(MUTANT_FIRST_WEIGHT_LOADED)
  const float first_weight = 2.f - (float)(frame >> 31);
#elif defined(SHINE_FROM_BOUNCE)
  float first_weight = 1.f;  // exactly 1 where no shine is asked
  bool shine_asked = false;
#else
  const float first_weight = 1.f;
#endif
#if defined(TEXEL_READ_AGAIN)
  // D-2 P2: the one ray's values the reuse merges after the path (samples is 1: copies, no new live state).
  float3 ray_direction;
  float ray_distance;
  float3 ray_normal;
  float3 ray_light;
#endif
  // NRD_HIT_CLAMP (the paths' builds that NRD's Light Bounce runs, build.ps1 rt_path_nrd and its kin): REBLUR's hit
  // distance, each ray's own compressed, a miss (1e30) 2, then their mean [NV: NRD 8f54396 README.md:333-373], by the
  // scale at the texel's surface (TexelSurface's centre pixel, the bounce front's) after the ray, so nothing new is live
  // across its trace; with TEXEL_READ_AGAIN (one ray, D-2) after the path, from the re-read surface. Under Path-Traced AO
  // too the distance is the ray's own, though its light past the AO range is the sky's (ATN 10-30). Without it (Ray
  // Reconstruction's, AMD's, the unified mode's and the built-in denoisers' builds): metres, a miss first_range.
#if defined(NRD_HIT_CLAMP)
  float3 direction_sum = 0.f;
#define REBLUR_PATH_HIT(distance) ReblurCompressed(nrd_first_hit, ReblurRequestHitNormalization(position.xyz, view_projection[3]))
  nrd_reach = ((path_flags & PATH_NRD) != 0u) ? NRD_RAY_REACH : 0.f;
#else
#define REBLUR_PATH_HIT(distance) min(distance, first_range)
#endif
#if defined(SKY_TURN_GRADIENT)
#define SKY_STRATIFIED sky_apart
#else
  const bool sky_white = (lights_in_bounce & LIGHTS_RECONSTRUCTED) != 0u || (path_flags & PATH_NRD) != 0u;
  const bool sky_stratified = sky_apart && !sky_white;
#define SKY_STRATIFIED sky_stratified
#endif
#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)
#define FIRST_RAY_SENT (first_weight > 0.f || any(shine_weight > 0.f))
#else
#define FIRST_RAY_SENT (first_weight > 0.f)
#endif
  [loop]
  for (uint path = 0u; path < samples; ++path) {
    // The side of a sheet this ray leaves on, by a number of its own; its sky and its start are that side's.
    // src: spec:rtxpt@303b408:Rtxpt/Shaders/PathTracer/BSDFs/BxDF.hlsli:884-898 (the lobe by the third number, the direction by the first two),
    // PathTracerHandleHit.hlsli:75.
    bool through = sheet_share > 0.f && Random(uint4(id, frame, DIM_SEEN_SHEET + path)) < sheet_share;
#if defined(SHINE_FROM_BOUNCE)
    // One ray for a pixel's matte light and its shine: either lobe draws it, by the same two numbers, and both are lit by it over the two
    // densities mixed. src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/BrdfRayTracing.hlsl:72-137, GI/FinalShading.hlsl:100-124.
    const BounceShine shine = BounceShineOf(id, position, sheet_share);
    shine_asked = shine.asked;
    float3 shine_direction = 0.f;
    if (shine.drew) {
      shine_direction = GgxDirection(shine.lobe.basis, shine.view, shine.lobe.view, shine.alpha,
                                     float2(Random(uint4(id, frame, DIM_FIRST_DIRECTION)), Random(uint4(id, frame, DIM_FIRST_DIRECTION + 1u))), shine.lobe.cap_k);
      through = dot(normal, shine_direction) < 0.f;  // it leaves on the side it points to: a cloth's `normal` may look away from the eye
    }
#endif
    const float3 leaving_normal = through ? -normal : normal;
#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)
    const float3 ray_origin = shine.drew ? shine.origin : (through ? StartBehind(position, face, normal, view_projection[1], view_projection[3]) : origin);
#else
    const float3 ray_origin = through ? StartBehind(position, face, normal, view_projection[1], view_projection[3]) : origin;
#endif
    const float3 sky_calibration = SkyCalibration(leaving_normal);
#if defined(NRD_SAMPLER_ARMS)
    // R-1931's Light Bounce site (rt_nrd_sampler.hlsli): under REBLUR its arm's pair, else today's.
    const float2 first_pair = NrdLanePoint(NRD_SITE_BOUNCE, 0u, (path_flags & PATH_NRD) != 0u, id, uint2(bounce_width, bounce_height), path, samples,
                                           DIM_FIRST_DIRECTION + path * 2u,
                                           float2(SKY_STRATIFIED ? ((float)path + band_jitter) / (float)samples
                                                                 : Random(uint4(id, frame, DIM_FIRST_DIRECTION + path * 2u)),
                                                  SKY_STRATIFIED ? frac(turn + (float)path * 0.618034f)
                                                                 : Random(uint4(id, frame, DIM_FIRST_DIRECTION + path * 2u + 1u))));
    float3 direction = CosineDirection(leaving_normal, first_pair.x, first_pair.y);
#else
    float3 direction = CosineDirection(leaving_normal,
                                       SKY_STRATIFIED ? ((float)path + band_jitter) / (float)samples
                                                      : Random(uint4(id, frame, DIM_FIRST_DIRECTION + path * 2u)),
                                       SKY_STRATIFIED ? frac(turn + (float)path * 0.618034f)
                                                      : Random(uint4(id, frame, DIM_FIRST_DIRECTION + path * 2u + 1u)));
#endif
    float first_distance;
    float3 first_normal;
#if defined(PATH_CONE)
    // Roughness 1, a diffuse lobe's width [NV: SHARC AGENTS.md:541 "roughness or lobe width"]: RTX Remix's later diffuse bounces
    // have it too, its first ray takes the surface's own (sharc_integrator_utilities.slangh:373, integrator_indirect.slangh:1509).
    const float side_share = through ? sheet_share : 1.f - sheet_share;  // in the density, and the lobe's own [NV: RTXPT PathTracerHandleHit.hlsli:116, :153]
    path_start = ScreenCone(position.w, side_share * dot(leaving_normal, direction) / 3.14159265f, 1.f, side_share);
#endif
#if defined(SHINE_FROM_BOUNCE)
#if defined(SHINE_DRAWN_LOBE)
    float3 shine_weight = 0.f;  // the drawn shine's f x cosine / its own density, over its chance
#else
    float shine_factor = 0.f;  // pi over the cosine: with it the stored light, which has first_weight, is the light over the density
#endif
    if (shine.asked) {
      if (shine.drew) direction = shine_direction;
      const float matte = SideCosine(normal, direction, sheet_share);
      const float3 light_local = mul(shine.lobe.basis, direction);
#if defined(SHINE_DRAWN_LOBE)
      const float drawn_chance = shine.drew ? shine.chance : (1.f - shine.chance);
      const float3 facet = normalize(shine.lobe.view + light_local);
      // A draw under the lobe's horizon or the surface's plane brings nothing and is not drawn again; its chance stays in the divide [NV: BxDF.hlsli:340-356].
      if (shine.drew && light_local.z > 0.f && dot(shine.plane, direction) >= 0.f) {
        shine_weight = (GgxSampleWeight(shine.lobe.view.z, light_local.z, shine.alpha) * shine.lobe.cap_share / drawn_chance)
                       * MaterialShineFresnel(shine.f0, dot(shine.lobe.view, facet)) * MaterialShineBounces(shine.alpha, shine.lobe.view.z, shine.f0);
      }
      first_weight = (!shine.drew && matte > 0.f) ? (1.f / drawn_chance) : 0.f;
      // The path goes on with the drawn lobe's weight alone [NV: BxDF.hlsli:883, :909 -> PathTracerHandleHit.hlsli:487-493, PathTracerNEE.hlsli:250-267].
      roulette_colour = shine.drew ? shine_weight : (guide_albedo[id].rgb / drawn_chance);
      // The two densities mixed stay for the cone and the firefly filter alone [NV: BxDF.hlsli:885-888, :911-913; PathTracerHandleHit.hlsli:110-116, :147-157].
      const float density = (1.f - shine.chance) * matte / 3.14159265f
                            + ((light_local.z > 0.f) ? (shine.chance * GgxReflectionDensity(shine.lobe.view.z, saturate(facet.z), shine.alpha) / shine.lobe.cap_share) : 0.f);
#else
      // Where the shine's draw is worth anything: over its horizon and the surface's plane, and where the matte light is not 0. One test
      // for the draw and for the density, or the matte light there is dark. [OURS OP-664: `matte` in it, for two normals; NVIDIA has one.]
      const bool shows = light_local.z > 0.f && dot(shine.plane, direction) >= 0.f && matte > 0.f;
      float density = (1.f - shine.chance) * matte / 3.14159265f;
      if (shows) {
        density += shine.chance * GgxReflectionDensity(shine.lobe.view.z, saturate(normalize(shine.lobe.view + light_local).z), shine.alpha) / shine.lobe.cap_share;
      }
      // Else no ray and no light for either lobe [NV: BrdfRayTracing.hlsl:133-137].
      first_weight = (matte > 0.f && (!shine.drew || shows)) ? (matte / 3.14159265f / density) : 0.f;
      shine_factor = (first_weight > 0.f) ? min(3.14159265f / matte, 65504.f) : 3.14159265f;
      // The way the drawn direction goes on, for the roulette and the lights' picks: both lobes over the mixed density [NV: RTXPT
      // PathTracerHandleHit.hlsli:487-493, PathTracerNEE.hlsli:250-267; :110-116, :147-157 the cone and the firefly filter's part].
      roulette_colour = (guide_albedo[id].rgb * (matte / 3.14159265f) + MaterialShine(shine.lobe.view, light_local, shine.alpha, shine.f0)) / max(density, 1e-30f);
#endif
#if defined(PATH_NEEAT)
      path_place.colour = roulette_colour;
#endif
      path_start = ScreenCone(position.w, density, shine.drew ? sqrt(shine.alpha) : 1.f, shine.drew ? shine.chance : ((1.f - shine.chance) * side_share));
    }
#endif
    const float3 start = RayStart(ray_origin, face, direction);
    float3 sample_light = 0.f;
#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)
    // The shine has asked its plane in its weight. Turned for a cloth's other side by the matte light's normal, the triangle would swallow its flat draws.
    if (!shine.drew && UnderFace(FaceToward(face, normal, direction, sheet_share), direction)) {
#else
    if (UnderFace(FaceToward(face, normal, direction, sheet_share), direction)) {
      // Under a solid's triangle: no ray, no light, hit distance 0; the sample counts and its random numbers are drawn all the same [NV: NRD-Sample_1222
      // TraceOpaque.cs.hlsl:173 before :188]. Its kept point lies as far along the ray as a miss's, facing back [NV: RTXDI FullSample LightingPasses/
      // BrdfRayTracing.hlsl:134-138 its ray ends at 0 and meets nothing, :260-261]. Nearer, the reuse throws it out at every other pixel for the angle it is
      // seen under there (RTXDI_CalculateJacobian), its count with it, and the light that is left comes out too bright (test/tw_rt_gi part 35).
#endif
      first_distance = 0.f;
      first_normal = -direction;
#if defined(GI_RTXDI)
      ray_light = 0.f;
      first_position = origin + direction * GI_SKY_DISTANCE;
#endif
#if defined(NRD_HIT_CLAMP)
      nrd_first_hit = 0.f;
#endif
    } else {
      const float begin = RayBegin(face, PATH_RAY_TMIN);
#if defined(GI_RTXDI)
      // RTXDI's form stores the sky's light by its direction alone, each receiver's calibration comes in there (rt_gi_bridge.hlsli
      // GiLightAt); own_sky's share below is this texel's.
      ray_light = PathRadiance(start, direction, first_range, begin, 1.f, id, path, true, SHORT_GO_ON(true) first_distance, first_normal);
      sample_light = (first_distance >= 1e29f) ? ray_light * sky_calibration : ray_light;
#elif defined(SHINE_FROM_BOUNCE)
      first_distance = 0.f;
      first_normal = 0.f;
      [branch]
      if (FIRST_RAY_SENT) sample_light = PathRadiance(start, direction, first_range, begin, sky_calibration, id, path, true, SHORT_GO_ON(true) first_distance, first_normal);
#else
      sample_light = PathRadiance(start, direction, first_range, begin, sky_calibration, id, path, true, SHORT_GO_ON(true) first_distance, first_normal);
#endif
    }
#if defined(SMOKE_LIT)
    // The smoke on the path's first way, asked after its hit is known [NV: RTX Remix a437ee8 integrator_indirect.slangh:247-275; the first way
    // alone, path_state.slangh:572]. None on a ray that met nothing where the paths bring no sky: the game's own ambient stands undimmed there,
    // and none on a direction under the drawn triangle, which had no ray (its distance is 0).
    const bool open_way = first_distance >= 1e29f;
    float3 smoke_light = 0.f;
    float smoke = 1.f;
#if defined(GI_RTXDI) && !defined(PATH_REORDER)
    float3 smoke_start = THIS_SURFACE_ORIGIN[id].xyz;  // read back, not held across the path (D-2)
    if (dot(surface_normal[id].xyz, direction) < 0.f && SeenSheetShare(shown_pixel) > 0.f) {
      smoke_start = StartBehind(positions[shown_pixel], DrawnFaceAt(int2(shown_pixel), positions[shown_pixel]), surface_normal[id].xyz, view_projection[1], view_projection[3]);
    }
#else
    const float3 smoke_start = ray_origin;  // held past a reorder: no read back of an own write there [hlsl-specs 0027, "Memory coherence and visibility"]
#endif
    if (open_way ? ((path_flags & PATH_AMBIENT) != 0u) : (first_distance > 0.f)) {
      // On an open way the smoke past the paths' reach too: Remix's ray has no end there (integrator_indirect.slangh:260).
      float way = open_way ? 1.0e4f : first_distance;
      // Grass that kept the sky out (FirstSkyOpen) ends the way for the smoke too, as every hit does [NV: the same line of hers], until every
      // ray meets grass (OP-267). Such a way brought no light, so only those that brought none ask how far the grass is. With ReSTIR GI the last
      // ray meets that grass again (rt_gi_bridge.hlsli GiSampleVisible): of the light of smoke before it only the own path's share shows,
      // 1 / 8 [OURS OP-267: Remix's sample stands at the hit].
      if (open_way && (smoke_store & SMOKE_STORE_BOXES) != 0u && all(sample_light == 0.f)) {
        RayDesc grass_ray;
        const DrawnFace grass_face = DrawnFaceAt(int2(shown_pixel), positions[shown_pixel]);  // read again, not held across the path (D-2)
        grass_ray.Origin = RayStart(smoke_start, grass_face, direction);
        grass_ray.Direction = direction;
        grass_ray.TMin = RayBegin(grass_face, PATH_RAY_TMIN);  // as FirstSkyOpen's
        grass_ray.TMax = min(first_range, GRASS_AMBIENT_RANGE);
        TRACE_TESTED(grass_query, RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, grass_ray, scene_ray_flags, GRASS_STILL)
        if (grass_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) way = grass_query.CommittedRayT();
      }
      smoke = SmokeOnWay(smoke_start, direction, way, smoke_light);
    }
    // All that this way does to the light goes into the path's light, and so into the sample ReSTIR GI passes on: the haze over the hit, the smoke's
    // shade, its own light [NV: RTX Remix integrator_indirect.slangh:412-419, :1240-1241; resolve.slangh:374-376]. Whoever shows the sample asks only
    // whether its way is open [NV: restir_gi_final_shading.comp.slang:223-232, :279-285]. The haze's own light with it, which that bounce ray has not
    // [NV: dx12_forest 86e32b7 raytrace_beauty_gi.rgen.hlsl:1191-1206, a path's later parts too; before a particle in view hers has it:
    // composite.comp.slang:597-598, :946; OURS OP-562: that the two are joined]. Each card's light has the haze up to itself already (SmokeLit) [NV:
    // resolve.slangh:1220, :1277], a sky's light the game's fog where NVIDIA's map brings it (SkyThroughFog; the game's own ambient has none).
    const float3 shown_light = (open_way ? sample_light : ThroughFog(sample_light, smoke_start, smoke_start + direction * first_distance)) * smoke + smoke_light;
#if defined(GI_RTXDI)
    // A sky sample waits for its receiver's calibration (rt_gi_bridge.hlsli GiLightAt), which is the sky's behind the smoke but not the
    // smoke's own light's: that one is divided by this texel's, at most three times the light [OURS OP-566: no NVIDIA program scales
    // its sky by the receiver (OP-004); only the 3 is RTXPT's, her limit on a borrowed sample's Jacobian: RtxdiApplicationBridge.hlsli:794].
    ray_light = open_way ? ray_light * smoke + smoke_light / max(sky_calibration, 1.f / 3.f) : shown_light;
#endif
#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)
    // The matte light's three sums only where its lobe drew: 0 x a light without end is no number, and the store's end would make 65504 of it.
    if (first_weight > 0.f)
#endif
    if (open_way) sky_shown += shown_light * first_weight;
#define SHOWN_LIGHT shown_light
#else
#define SHOWN_LIGHT sample_light  // no local for it: it moved the other builds' phi order
#endif
    // What this texel shows without ReSTIR GI.
#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)
    if (first_weight > 0.f)
#endif
#if defined(SMOKE_LIT)
    arriving += shown_light * first_weight;
#elif defined(TEXEL_READ_AGAIN)
    arriving += sample_light * first_weight;  // its haze below, from the surface read again
#else
    arriving += ((first_distance < 1e29f) ? ThroughFog(sample_light, start, start + direction * first_distance) : sample_light) * first_weight;
#endif
#if !defined(TEXEL_READ_AGAIN)
    hit_sum += REBLUR_PATH_HIT(first_distance) * first_weight;
#if defined(NRD_HIT_CLAMP)
    direction_sum += NrdSide(normal, direction, sheet_share) * first_weight;
#endif
#endif
#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)
    if (first_weight > 0.f)
#endif
    if (first_distance >= 1e29f) sky += sample_light * first_weight;
#if defined(SHINE_FROM_BOUNCE)
    // Written once, behind the path (`direction` lives across it for the smoke): a reordered thread need not see an earlier write of its own.
    if (shine_kept != 0u) {
#if defined(SHINE_DRAWN_LOBE)
      uint2 words = uint2(0u, shine_asked ? 0x80000000u : 0u);
      if (any(shine_weight > 0.f)) {
        // Into the open the direction and the chance alone: G2 / G1, the Fresnel and the many bounces are then worked out from the reflections' guides. Of what
        // changes a guide between the two requests only water does, and water is never served. The firefly filter's density there has the matte lobe's cosine
        // alone, no cloth's share: a reflections request never has PATH_AMBIENT (SeenSheetShare), and its limit lies 1 to 4 % higher on cloth under the open sky.
        if (open_way) {
          words = uint2(OctahedralEncode(direction), 0x80000000u | (f32tof16(SKY_HIT_DISTANCE) << 16) | f32tof16(NearestHalf(shine.chance.xxxx).x));
        } else {
          const float3 light = shown_light * shine_weight;
          // To the nearest half, never infinite; a surface's length stays under the open's mark.
          const uint4 parts = f32tof16(NearestHalf(float4(all(isfinite(light)) ? min(light, 65504.f) : 0.f, min(first_distance, 65472.f))));
          words = uint2(parts.r | (parts.g << 16), parts.b | (parts.a << 16) | 0x80000000u);
        }
      }
      shine_sample[id] = words;
#else
      const uint2 halves = f32tof16(NearestHalf(float4((first_distance >= 1e29f) ? max(-first_weight * shine_factor, -65504.f) : shine_factor,
                                                       shine.drew ? min(first_distance, 65504.f) : 0.f, 0.f, 0.f)).xy);
      shine_sample[id] = shine_asked ? uint2(OctahedralEncode(direction), halves.x | (halves.y << 16)) : 0u;
#endif
    }
#endif
#if defined(TEXEL_READ_AGAIN)
    ray_direction = direction;
    ray_distance = first_distance;
    ray_normal = first_normal;
#if !defined(GI_RTXDI)
    ray_light = SHOWN_LIGHT;
#endif
#else
    // Cosine-weighted rays: the target over their density is pi times the light's luminance.
    Reservoir candidate;
    candidate.hit = GlobalPlace(start + direction * min(first_distance, first_range));
    candidate.hit_normal = first_normal;
    candidate.light = SHOWN_LIGHT;
    candidate.count = 1.f;
    candidate.weight = 0.f;
    Merge(reservoir, candidate, (first_distance < 1e29f || sky_samples) ? 3.14159265f * Luminance(SHOWN_LIGHT) * first_weight : 0.f,
          Random(uint4(id, frame, DIM_FIRST_MERGE + path * 2u)));
#endif
  }
#undef SKY_STRATIFIED
#undef FIRST_RAY_SENT
#undef SHOWN_LIGHT
#if defined(TEXEL_READ_AGAIN)
  // D-2 P2: the texel's surface read again after its path, not held across its rays: `positions` is this dispatch's
  // SRV (the same texel, the same bits). The whole texel, not .xyz into the held vector: that kept the first load's
  // four lanes live across the path (D2-H, dxil_live.py peak 94); .w is not read after the path.
  // MUTANT_D2_POSITION (tests only, D2-C: must change the picture where the !reuse branch runs): one pixel over.
#if defined(MUTANT_D2_POSITION)
  position = positions[min(min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u) + uint2(1, 0),
                           uint2(width, height) - 1u)];
#else
  position = positions[min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)];
#endif
#if !defined(SMOKE_LIT)
  // The one path's haze on its first part, as in the loop; nothing new is held across its rays.
  if (ray_distance < 1e29f) arriving = ThroughFog(arriving, position.xyz, position.xyz + ray_direction * ray_distance);
#endif
  hit_sum = REBLUR_PATH_HIT(ray_distance) * first_weight;
#if defined(NRD_HIT_CLAMP)
  direction_sum = ray_direction * first_weight;
  if (SeenSheetShare(shown_pixel) > 0.f) {
    float3 front = PixelNormal(shown_pixel, position);
    const DrawnFace seen = DrawnFaceAt(int2(shown_pixel), position);
    if (any(seen.normal != 0.f)) front = NrdNormal(front, seen.normal, Camera() - position.xyz);  // as TexelSurface's: a sheet seen from behind holds its front's
    direction_sum = NrdSide(front, direction_sum, SeenSheetShare(shown_pixel));
  }
#endif
#endif
#undef REBLUR_PATH_HIT
#if defined(SHINE_FROM_BOUNCE)
  // Never infinite, as the light below: the next frame multiplies it by a hit's colour (SeenDiffuseLight).
  if (sky_kept) own_sky[sky_set][id] = float4(min(sky / samples * subsample_scale, 65504.f), 1.f);
#else
  if (sky_kept) own_sky[sky_set][id] = float4(sky / samples * subsample_scale, 1.f);
#endif
  // REBLUR's hit distance: this texel's own rays' mean, with ReSTIR GI too (X23), not the reservoir's chosen sample's (a
  // pick by the target, which src: NRD README.md:523 says "cannot be simply passed"). CONTROL_NRD_CHOSEN_HIT: today's (the
  // reuse writes the chosen sample's, ReuseTexel).
#if defined(CONTROL_NRD_CHOSEN_HIT)
  if (!reuse && (path_flags & PATH_NRD) != 0u) nrd_hit_distance[packed_id] = hit_sum / samples;
#else
  if ((path_flags & PATH_NRD) != 0u) nrd_hit_distance[packed_id] = hit_sum / samples;
#endif
#if defined(NRD_HIT_CLAMP)
  if ((path_flags & PATH_NRD) != 0u) nrd_direction[id] = float4(direction_sum / samples, 0.f);
#endif
  if (!reuse) {
#if defined(NRD_HIT_TRACE)
    bounce[packed_id] = float4(arriving / samples * subsample_scale, hit_sum / samples);
#elif defined(SHINE_FROM_BOUNCE)
    // Where the shine reads it back: never infinite (first_weight has no upper end, and black x infinity is no number), and to the nearest half
    // (at the peak of a narrow lobe the stored light is a small part of the ray's). [OURS OP-665: the light is stored without its albedo.]
    bounce[packed_id] = float4(shine_asked ? StoredHalf(float4(min(arriving, 65504.f), 0.f)).rgb : arriving, distance(position.xyz, Camera()));
#else
    bounce[packed_id] = float4(arriving / samples * subsample_scale, distance(position.xyz, Camera()));
#endif
    return;
  }
#if defined(GI_RTXDI)
  // RTXDI ReSTIR GI's initial sample (rt_gi_bridge.hlsli GiInitialReservoir), W one over its cosine density [REF RTXPT's
  // u_SecondarySurfacePositionNormal and u_SecondarySurfaceRadiance], in the set the passes leave free: the other takes the
  // temporal pass's result for the reflections. The origin and the normal read back as below, but held in the SER build
  // (PATH_REORDER): past a reorder a thread sees its own earlier write only with [reordercoherent] and a REORDER_SCOPE
  // barrier [OFFICIAL: hlsl-specs 0027, "Memory coherence and visibility"].
#if !defined(PATH_REORDER)
  origin = THIS_SURFACE_ORIGIN[id].xyz;
  normal = surface_normal[id].xyz;
#endif
  const bool escaped = ray_distance >= 1e29f;
  const float cosine = SideCosine(normal, ray_direction, SeenSheetShare(shown_pixel));  // the density x pi: a sheet's has its side's share
  reservoir.hit = GlobalPlace(escaped ? origin + ray_direction * GI_SKY_DISTANCE : first_position);
  reservoir.hit_normal = escaped ? -ray_direction : ray_normal;
  reservoir.light = ray_light;
  reservoir.count = 1.f;
  reservoir.weight = (cosine > 0.f) ? 3.14159265f / cosine : 0.f;
  StoreReservoir(reuse_samples[RESERVOIR_HISTORY], reuse_data[RESERVOIR_HISTORY], id, reservoir, 0.f);
#else
#if defined(TEXEL_READ_AGAIN)
  // D-2 P2: the rays' origin and the normal as this thread wrote them before the path (THIS_SURFACE_ORIGIN, u86 / u87
  // or the controls' u58, and surface_normal, u59: all R32G32B32A32_FLOAT, the same bits). A thread's own UAV write
  // read back needs no barrier where no thread is reordered (PATH_REORDER: above) [OFFICIAL: D3D11.3 Functional Spec
  // 7.14.4: the first cache level is per thread group; only another group's writes need globallycoherent]; the path's
  // sample merges here, after them (the reservoir is read only in this branch; Merge is pure, Random a hash).
  // MUTANT_D2_ORIGIN (tests only, D2-C: must change the picture): the origin one ulp off.
  origin = THIS_SURFACE_ORIGIN[id].xyz;
#if defined(MUTANT_D2_ORIGIN)
  origin.x = asfloat(asuint(origin.x) + 1u);
#endif
  normal = surface_normal[id].xyz;
  face = DrawnFaceAt(int2(min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)), position);
  face.soldier = start_card + 1u;  // TexelSurface asked for him
  // The loop's merge, written once more for the one ray [OURS: a shared function reordered the general builds'
  // DXIL (D2-H: 48 headers), so the loop keeps today's text].
  Reservoir candidate;
  candidate.hit = GlobalPlace(RayStart(origin, face, ray_direction) + ray_direction * min(ray_distance, first_range));
  candidate.hit_normal = ray_normal;
  candidate.light = ray_light;
  candidate.count = 1.f;
  candidate.weight = 0.f;
  Merge(reservoir, candidate, (ray_distance < 1e29f || sky_samples) ? 3.14159265f * Luminance(ray_light) * first_weight : 0.f,
        Random(uint4(id, frame, DIM_FIRST_MERGE)));
#endif
  uint2 previous_pixel;
#if defined(UNIFIED_PT) && !defined(CONTROL_TEMPORAL_U58)
  // B6's arm (U3 item 9, below Finish): the two techniques' counts, the history's receiver (its kept start and normal)
  // and which one's sample was kept.
  const float current_count = reservoir.count;
  float history_count = 0.f;
  float3 history_start = 0.f;
  float3 history_normal = 0.f;
  DrawnFace history_face = NO_DRAWN_FACE;
  bool history_taken = false;
#endif
#if defined(UNIFIED_PT)
#if defined(UNIFIED_RTXDI_TEMPORAL_SEARCH)
  // R-1849 arm 1: RTXDI's search runs wherever there is a history (its taps' own tests decide; SeenLastFrame's
  // world-distance test is ours).
  bool history_seen = (path_flags & (PATH_REUSE_HISTORY | PATH_HISTORY_VALID)) == (PATH_REUSE_HISTORY | PATH_HISTORY_VALID);
#else
  bool history_seen = (path_flags & PATH_REUSE_HISTORY) != 0u && SeenLastFrame(position.xyz, previous_pixel);
#endif
  // The unified mode's camera-only dual motion vectors (U3 item 6, an arm: REUSE_UNIFIED_DUAL_MOTION; the mode keeps
  // today's reject until Q-U3 picks): where last frame showed a nearer surface (an occluder) at this one's place, the
  // second guess takes the history from as far beside that place as the occluder has moved on the screen since (its
  // last position, which a camera-only model holds still, seen by both cameras). The guess then passes the same normal
  // and depth tests as the first (a unit that moved fails them: today's reject). src: Zeng et al. 2021, "Temporally
  // Reliable Motion Vectors for Real-time Ray Tracing", via Falcor ComputeReuseMotionVector.cs.slang :69-95 (off by
  // default there: ReSTIRPathTracing.h :96); [P26 §6.4]. deviation (CD12): camera only (no motion texture: the game's
  // motion exists only at the upscale request, F5); Falcor's off-screen branch (:77-80, the motion vector reversed) not
  // carried (an off-screen first guess keeps today's reject). The occluder is nearer by 10 %: Falcor's own rule
  // (ResamplingCommon.slang :237-243), also HistoryDepthMatches' margin (fbu3 N3).
  // CONTROL_DUAL_MOTION_UNTESTED (a mutant that must read worse on disocclusion recovery): the guess without the tests.
  bool second_guess = false;
  if (!history_seen && (path_flags & (PATH_REUSE_HISTORY | PATH_HISTORY_VALID)) == (PATH_REUSE_HISTORY | PATH_HISTORY_VALID)
      && (reuse_tests & REUSE_UNIFIED_DUAL_MOTION) != 0u) {
    const float4 clip = ClipOf(position.xyz, previous_view_projection);
    const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
    if (clip.w > 0.f && all(uv >= 0.f) && all(uv < 1.f)) {
      const uint2 first = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
      const float4 occluder = KeptPosition(first);
      const float occluder_depth = ClipOf(occluder.xyz, previous_view_projection).w;
      const float4 occluder_now = ClipOf(occluder.xyz, view_projection);
      if (occluder.w > 0.f && occluder_depth < 0.9f * clip.w && occluder_now.w > 0.f) {
        const float2 occluder_pixel = (occluder_now.xy / occluder_now.w * float2(0.5f, -0.5f) + 0.5f) * float2(width, height);
        const float2 here = float2(min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)) + 0.5f;
        const int2 guess = int2(floor(here + (float2(first) + 0.5f - occluder_pixel)));
        if (all(guess >= 0) && all(guess < int2(width, height))) {
          previous_pixel = uint2(guess);
          history_seen = true;
          second_guess = true;
        }
      }
    }
  }
  if (history_seen) {
#else
  if ((path_flags & PATH_REUSE_HISTORY) != 0u && SeenLastFrame(position.xyz, previous_pixel)) {
#endif
#if defined(REUSE_HISTORY_TRACE)
    surface_normal[id].w = 1.f;
#endif
#if defined(UNIFIED_RTXDI_TEMPORAL_SEARCH) || defined(UNIFIED_RTXDI_PERMUTATION)
    // R-1849 arm 1 (UNIFIED_RTXDI_TEMPORAL_SEARCH): RTXDI GI's search (GI\TemporalResampling.hlsli :57-133): the
    // reprojected texel, 4 taps at radius 1 around it from a random start in the offset pattern (:69, :82-85), then the
    // fallback at this texel (zero motion, :76-80); the first tap taken that has a surface (:99-102), passes the normal
    // and depth tests (RTXDI_IsValidNeighbor, :104-113; not the fallback) and holds a reservoir (M > 0, :121-130); the
    // permutation on the first tap under PATH_PERMUTE (:88-90; ours or arm 4's form) and always on the fallback (RTXDI's
    // form, :88-93: "to prevent visible repeating patterns in disocclusions"). Arm 4 alone (UNIFIED_RTXDI_PERMUTATION): the first tap
    // only. Ours kept: RTXDI's pixel is our bounce texel (the reservoirs' grid), the reprojection by the camera alone (no
    // motion texture, F5), no material test (no material ids; RAB_AreMaterialsSimilar), the depth test's expected depth
    // from this frame's position seen by last frame's camera (HistoryDepthMatches, RTXDI's form). A permuted tap off the
    // screen finds no surface (RAB_GetGBufferSurface's), so the next tap.
#if defined(UNIFIED_RTXDI_TEMPORAL_SEARCH)
    const float4 reprojection = ClipOf(position.xyz, previous_view_projection);
    const int2 reprojected = (reprojection.w > 0.f)
        ? int2(clamp(floor((reprojection.xy / reprojection.w * float2(0.5f, -0.5f) + 0.5f) * float2(width, height) / (float)bounce_scale), -4.f, 65536.f))
        : int2(-4, -4);  // behind last frame's camera: the fallback alone
    const uint search_start = uint(Random(uint4(id, frame, DIM_GI_TEMPORAL_SEARCH)) * 8.f);
    const uint taps = 6u;
#else
    const int2 reprojected = int2(previous_pixel / bounce_scale);
    const uint taps = 1u;
#endif
    uint2 previous_texel = uint2(clamp(reprojected, 0, int2(bounce_width, bounce_height) - 1));
    bool found = false;
    [loop]
    for (uint tap = 0u; tap < taps && !found; ++tap) {
      const bool fallback = taps > 1u && tap == taps - 1u;
#if defined(UNIFIED_RTXDI_TEMPORAL_SEARCH)
      int2 texel = fallback ? int2(id) : reprojected + ((tap == 0u) ? int2(0, 0) : HISTORY_TAP_OFFSETS[(search_start + tap) & 7u]);
#else
      int2 texel = reprojected;
#endif
      if (fallback) {
        RTXDI_ApplyPermutationSampling(texel, RTXDI_JenkinsHash(frame));  // RTXDI's fallback: always, its form (:88-93)
      } else if (tap == 0u) {
        texel = PermutedHistoryTexel(texel);
      }
      if (any(texel < 0) || any(texel >= int2(bounce_width, bounce_height))) continue;
      const float4 there = KeptPosition(min(uint2(texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u));
      if (there.w <= 0.f) continue;
      if (!fallback && (dot(LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], uint2(texel)), normal) < HISTORY_NORMAL_MIN
                        || !HistoryDepthMatches(there, position.xyz))) {
        continue;
      }
      if (LoadReservoir(reuse_samples[RESERVOIR_HISTORY], reuse_data[RESERVOIR_HISTORY], uint2(texel)).count <= 0.f) continue;
      previous_texel = uint2(texel);
      found = true;
    }
    // None found: the reprojected texel's, M 0 (the default's form when its tests fail).
    Reservoir previous = LoadReservoir(reuse_samples[RESERVOIR_HISTORY], reuse_data[RESERVOIR_HISTORY], previous_texel);
    if (!found) previous.count = 0.f;
    const float4 held = KeptPosition(min(previous_texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u));
#else
    uint2 previous_texel = previous_pixel / bounce_scale;
    // Under Ray Reconstruction a neighbour's in its 2 x 2 texels, a different one each frame (permutation sampling: it
    // takes neighbouring texels' samples as independent; DLSS-RR Integration Guide 310.9.16 section 3.5). [OURS] its form:
    // a 2 x 2 XOR by the frame's two low bits (no hop every 4th frame), not RTXDI's 4-pixel blocks at a per-frame offset
    // (Utils\ReservoirAddressing.hlsli :50-59); the hybrid's since before the mode, kept so the mode's A / B against it
    // isolates the estimator; RTXDI's formula is a candidate arm for Q-U3 item 5.
#if defined(UNIFIED_PT)
    // The unified mode's arms (U3 item 5; measured, the screen-wide XOR stays its default until Q-U3 and [RR-4K]
    // pick): REUSE_UNIFIED_PERMUTE_HASH the XOR from a hash of the 2 x 2 block taken and the frame (DIM_GI_PERMUTE), so
    // neighbouring blocks hop differently in one frame and the map stays a permutation (one XOR a block);
    // REUSE_UNIFIED_PERMUTE_CONSTANT its control, one XOR for every texel and frame (3: the diagonal), which must not
    // beat the screen-wide form on [RR-4K]'s 2-16 px autocorrelation (else that yardstick cannot judge the arm). [OURS]:
    // the hash is not RTXDI's per-frame offset either (Utils\ReservoirAddressing.hlsli :50-59, one number a frame;
    // addendum (b) S11). The hash's top two bits (fbu3 S2): Pcg4d's lane y bits 0-1 do not mix the frame well (a block's four
    // hops 12.6-39 % over frames, measured; bits 30-31: 22.9-27.5 %, tests\u3_offline.py), as Random drops the low 8.
    uint permute = frame;
    if ((reuse_tests & REUSE_UNIFIED_PERMUTE_HASH) != 0u) permute = Pcg4d(uint4(previous_texel >> 1, frame, DIM_GI_PERMUTE)).y >> 30u;
    if ((reuse_tests & REUSE_UNIFIED_PERMUTE_CONSTANT) != 0u) permute = 3u;
    if ((path_flags & PATH_PERMUTE) != 0u) previous_texel ^= uint2(permute & 1u, (permute >> 1) & 1u);
#else
    if ((path_flags & PATH_PERMUTE) != 0u) previous_texel ^= uint2(frame & 1u, (frame >> 1) & 1u);
#endif
    previous_texel = min(previous_texel, uint2(bounce_width, bounce_height) - 1u);
    Reservoir previous = LoadReservoir(reuse_samples[RESERVOIR_HISTORY], reuse_data[RESERVOIR_HISTORY], previous_texel);
    // Last frame's reservoir was made for a surface facing about the same way and at its depth (its texel's centre pixel;
    // CONTROL_HISTORY_NO_DEPTH: the normal alone, today's), else a new history starts.
#if defined(UNIFIED_PT) && defined(CONTROL_DUAL_MOTION_UNTESTED)
    if (!second_guess && dot(LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], previous_texel), normal) < HISTORY_NORMAL_MIN) previous.count = 0.f;
#else
    if (dot(LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], previous_texel), normal) < HISTORY_NORMAL_MIN) previous.count = 0.f;
#endif
    const float4 held = KeptPosition(min(previous_texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u));
#if defined(UNIFIED_PT) && defined(CONTROL_DUAL_MOTION_UNTESTED)
    if (!second_guess && !HistoryDepthMatches(held, position.xyz)) previous.count = 0.f;
#elif !defined(CONTROL_HISTORY_NO_DEPTH)
    if (!HistoryDepthMatches(held, position.xyz)) previous.count = 0.f;
#endif
#endif  // R-1849 arms 1 / 4
    // The temporal shift (X04, F-T1, F-T1K): the history's sample was made from last frame's rays' start at the texel
    // taken (under PATH_PERMUTE a 2 x 2 neighbour), so it moves here as the spatial merge's does: by the reconnection
    // Jacobian and its 0.1-10 cut. That start is the one kept (surface_origins' other set, written by that texel's paths last
    // frame). The stored light never changes; in a held frame J, an fp32 rcp and mul, may land 1 ulp off 1 and reaches W alone,
    // bounded.
    // src: RTXDI-Library GI/TemporalResampling.hlsli:98 (the temporal surface: the permuted pixel's previous G-buffer,
    // kept, not rebuilt) and :151-156 (RTXDI_CalculateJacobian from it, weightSum x J); RTXDI FullSample
    // RAB_SpatialHelpers.hlsli:37-47 (RAB_ValidateGISampleWithJacobian: 0.1-10, then J clamped to 1/3-3: the mode's
    // Basic twins take both, below; the hybrid and the non-Basic twins the range alone); Ouyang et al. 2021 Eq. 11
    // (the radiance stored at
    // the sample's point, the target at the receiver). ours: the rays' start in place of RTXDI's surface position.
    // ours: no kept start (w 0: a set not written since it was made, or set 1 after a recording's state was loaded:
    // only set 0, u58's texture, is recorded, and RestoreResources zeroes set 1) takes this frame's start, J 1 and no
    // move, in place of RTXDI's drop when the previous surface is missing (:100-103): the history passed the normal and
    // depth tests, so it is kept as the shift before F-T1 kept it. In game every hop with PATH_REUSE_HISTORY reads a set
    // its paths wrote last frame (rt_d3d12.hpp), so only the sky's texels (w 0, already dropped by the normal test) take
    // it.
    // CONTROL_TEMPORAL_NO_SHIFT: no shift (no Jacobian, cut or move); CONTROL_TEMPORAL_OWN_OFFSET (F-T1): the shift before
    // F-T1 (this texel's offset on the neighbour's position, no move); CONTROL_TEMPORAL_REBUILT_START (F-T1K): F-T1 at
    // 5cc5f1bd4, the start rebuilt by TexelSurface's rule from last frame's position and the stored normal (D5: PlanarOf
    // flips on the 16-bit normal, and at an own-texel hop the move compounds; StartPast's ray meets this frame's scene).
#if defined(CONTROL_TEMPORAL_NO_SHIFT)
    const float jacobian = 1.f;
#elif defined(CONTROL_TEMPORAL_OWN_OFFSET)
    const float jacobian = ReuseJacobian(previous, held.xyz + (origin - position.xyz), origin);
    if (ShiftCut(jacobian, (REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) == 0u)) previous.count = 0.f;
#else
#if defined(CONTROL_TEMPORAL_REBUILT_START)
    float3 held_origin = held.xyz;
    if (previous.count > 0.f && held.w > 0.f) {
      const float3 held_normal = LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], previous_texel);
      const uint2 held_pixel = min(previous_texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
      const float4 held_place = StartPlace(held);
      held_origin = StartPast(RayOrigin(held_place, held_normal, PlanarOf(held, held_normal, KeptNeighbours(int2(held_pixel)))), held_place);
    }
#else
    const float4 kept_start = MovedPlace(surface_origins[1u - set][previous_texel], history_step);
    const float3 held_origin = (kept_start.w > 0.f) ? kept_start.xyz : origin;
#endif
    float jacobian = ReuseJacobian(previous, held_origin, origin);
#if defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF) && !defined(UNIFIED_BIAS_BASIC)
    if (FootprintCut(origin, normal, held_origin, LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], previous_texel), previous)) jacobian = 0.f;
#endif
#if defined(UNIFIED_PT_SHIFT)
    // ReSTIR PT (UNIFIED_PT_SHIFT): a J of 0 or not finite merges with W 0 and its M (not validated, as a cut one).
    if (!(jacobian > 0.f && jacobian < 1e30f)) {
      previous.weight = 0.f;
      jacobian = 0.f;  // a non-finite J would make the merge's 0 a NaN
    }
#else
    if (ShiftCut(jacobian, (REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) == 0u)) previous.count = 0.f;
#if defined(UNIFIED_BIAS_BASIC)
    // RTXDI FullSample's clamp of a kept shift's J to 1/3-3 (RAB_SpatialHelpers.hlsli :45; RTXPT's bridge
    // RtxdiApplicationBridge.hlsli :786-797 the same); a non-positive or NaN J stays 0.
#if defined(LAB_JACOBIAN_UNCLAMPED)
    jacobian = (jacobian > 0.f) ? jacobian : 0.f;
#else
    jacobian = (jacobian > 0.f) ? clamp(jacobian, 1.f / 3.f, 3.f) : 0.f;
#endif
#endif
#endif
#if defined(UNIFIED_BIAS_BASIC) && !defined(CONTROL_FOOTPRINT_OFF)
    // R-1812: a footprint-cut history merges with W 0 (nothing of it kept, so not validated) and keeps its M (no drop,
    // no restart); Basic below counts that M only for a kept sample the history could deliver. Not validated, its M
    // keeps the whole cap where a kept history's is cut by Validate's invalidity (second order, fqfx12 N3). (The cut's
    // own line above, the mutant's / colour arms' form, stays as it was: their bytes.)
    if (previous.count > 0.f && FootprintCut(origin, normal, held_origin, LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], previous_texel), previous)) {
      previous.weight = 0.f;
    }
#endif
    // REUSE_TEST_SKY_DIRECTION's move once, before Validate, which reads the light at the sample's place.
    ReuseTarget(origin, normal, face, held_origin, previous);
#endif
    float invalidity = 0.f;
    if (previous.count > 0.f && previous.weight > 0.f && frame % REUSE_VALIDATION_PERIOD == 0u && (reuse_tests & REUSE_TEST_NO_VALIDATE) == 0u) {
      invalidity = Validate(previous, origin, face, true);
    }
    // REUSE_TEST_HISTORY_PLAIN (G0): the cap without the rays.
#if defined(UNIFIED_PT)
    // The non-Basic twins (the mode's controls): RTXDI GI's defaults arm (U3 item 10, REUSE_UNIFIED_RTXDI_DEFAULTS): its
    // maxHistoryLength 8 in place of ours (in the Basic twins 8 is the default, below). The
    // select takes the folded logs (log2(8) = 3), not a log2 of the selected cap: the GPU's log2 of 20 is not the compiler's,
    // and the arm off must keep the parent's cap bit for bit (the smoke's F1 row found it, 12-11).
#if defined(UNIFIED_BIAS_BASIC)
    // The mode's default since fqfx12b M1: RTXDI GI's maxHistoryLength 8 (Source\ReSTIRGI.cpp :35; x samples, as ours);
    // REUSE_UNIFIED_OURS (an arm): ours, 20.
    const float history_log = ((reuse_tests & REUSE_UNIFIED_OURS) != 0u) ? log2(REUSE_HISTORY) : 3.f;
#else
    const float history_log = ((reuse_tests & REUSE_UNIFIED_RTXDI_DEFAULTS) != 0u) ? 3.f : log2(REUSE_HISTORY);
#endif
    previous.count = min(previous.count, exp2(history_log * (1.f - invalidity)) * (((REUSE_SUSPECTS & REUSE_TEST_HISTORY_PLAIN) != 0u) ? 1u : samples));
#else
    previous.count = min(previous.count, exp2(log2(REUSE_HISTORY) * (1.f - invalidity)) * (((REUSE_SUSPECTS & REUSE_TEST_HISTORY_PLAIN) != 0u) ? 1u : samples));
#endif
#if defined(RESERVOIR_AGE)
    // RTXDI GI's age (GI\TemporalResampling.hlsli :161-165): the kept sample a frame older, a history past
    // REUSE_MAX_AGE dropped (REUSE_UNIFIED_OURS: kept, ours).
    ++previous.age;
    if (previous.age > REUSE_MAX_AGE && (reuse_tests & REUSE_UNIFIED_OURS) == 0u) previous.count = 0.f;
#endif
    // The hybrid's (and the mode's controls'): deviation from G22 Eq. 36 (Talbot over {canonical, history}): 1 / M,
    // because our target has no visibility and the history comes from a surface facing the same way at the reprojected
    // point, so Talbot's weights reduce to 1 / M; the bias left is the visibility domain, RTXDI's Raytraced temporal's
    // (unified_pt.md:1771-1784, fa2 B6). No Talbot code. The mode takes RTXDI GI's Basic below (R-1812).
#if defined(UNIFIED_PT) && !defined(CONTROL_TEMPORAL_U58)
    // B6's history: every one found (M > 0), W 0 too (a dark or all-sky history), as RTXDI takes the correction whenever
    // the temporal reservoir was found, whatever its weight sum (GI\TemporalResampling.hlsli :188-203; fbu3 S5).
    if (previous.count > 0.f) {
      history_count = previous.count;
      history_start = held_origin;
      history_normal = LoadReceiverNormal(reuse_data[RESERVOIR_HISTORY], previous_texel);
      history_face = FaceBefore(int2(min(uint2(previous_texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)));
      if (all(held_origin == origin)) history_face = face;  // no kept start: this pixel's own, with its soldier
    }
    // The assignment split by the #endif: the hybrid's text stays the one Merge call it was, and DIM_HISTORY_MERGE keeps
    // one site (h0i's count; rvu3o NIT 7).
    history_taken =
#endif
    Merge(reservoir, previous, ReuseTarget(origin, normal, face, previous) * previous.weight * previous.count * jacobian,
          Random(uint4(id, frame, DIM_HISTORY_MERGE)));
#if defined(RESERVOIR_AGE)
    if (history_taken) reservoir.age = previous.age;  // a fresh sample's 0 ((Reservoir)0 above; Merge leaves the age)
#endif
  }
#if defined(UNIFIED_PT) && !defined(CONTROL_TEMPORAL_U58)
  // The unified mode's B6 arm (U3 item 9; REUSE_UNIFIED_B6, RENODX_TW_UNIFIED_B6; the mode's default is Basic since
  // R-1812, below): RTXDI GI's Raytraced temporal bias correction, W = the weights' sum x
  // p_chosen / (target x (target M_current + p_history M_history)), p_history the kept sample's target at the history's
  // receiver (its light moved there as the shift moves it), 0 where that receiver does not see it. src: RTXDI-Library
  // Include\Rtxdi\GI\TemporalResampling.hlsli :181-209 (RAB_GetTemporalConservativeVisibility at :195 under
  // RTXDI_BIAS_CORRECTION_RAY_TRACED). deviation: the history's receiver is F-T1K's kept rays' start (surface_origins'
  // other set, the temporal shift's own start, as its comment says) in place of RTXDI's temporal surface. [OURS: the ray
  // in this frame's scene (RTXDI's RAB_GetTemporalConservativeVisibility asks last frame's; its path reuse asks this
  // frame's, PT\HybridShift.hlsli:275, PT\TemporalResampling.hlsli:244): no previous TLAS is bound here (B6p waits DIa: not
  // built); a mover's last-frame blocker is missed, this frame's taken.]
  // RTXDI GI's defaults arm (item 10) takes the same form with its Basic mode: no ray. R-1812 (UNIFIED_BIAS_BASIC, the
  // mode's default since 12-11): Basic for every history found, B6 adds the ray (RTXDI's own default for GI temporal,
  // Source\ReSTIRGI.cpp :38; the Basic form TemporalResampling.hlsli :182-210 and its comment at RtxdiParameters.h
  // :34, :36: 1 / M "very biased", Basic "MIS-like normalization but assume that every sample is visible").
#if defined(UNIFIED_BIAS_BASIC)
  if (history_count > 0.f) {
#else
  if ((reuse_tests & (REUSE_UNIFIED_B6 | REUSE_UNIFIED_RTXDI_DEFAULTS)) != 0u && history_count > 0.f) {
#endif
    const float target = ReuseTarget(origin, normal, face, reservoir);
    Reservoir there = reservoir;
    float history_target = ReuseTarget(history_start, history_normal, history_face, origin, there);
    // 0 where the history could not have delivered the sample: item 3's footprint run backwards (fbu3 M1, rvu3o S3;
    // ours: RTXDI GI's temporalP, TemporalResampling.hlsli :183-200, has none; ReSTIR PT's inverse shift has it as its
    // invertibility test). The Jacobian's 0.1-10 rule backwards in the B6 / defaults arms on a non-Basic twin; the
    // default (UNIFIED_PT_SHIFT) takes ReSTIR PT's temporalP x the inverse shift's J (PT\TemporalResampling.hlsli
    // :343-359); CONTROL_UNIFIED_GI_BASIC_DROP RTXDI GI's: no Jacobian here (fqfx12b M4).
#if !defined(UNIFIED_BIAS_BASIC)
    if (ShiftCut(ReuseJacobian(reservoir, origin, history_start), (REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) == 0u)) history_target = 0.f;
#elif defined(UNIFIED_PT_SHIFT)
    const float inverse_jacobian = ReuseJacobian(reservoir, origin, history_start);
    history_target *= (inverse_jacobian > 0.f && inverse_jacobian < 1e30f) ? inverse_jacobian : 0.f;
#endif
#if !defined(CONTROL_FOOTPRINT_OFF)
    if (FootprintCut(history_start, history_normal, origin, normal, reservoir)) history_target = 0.f;
#endif
    const float3 to_hit = EyePlace(there.hit) - history_start;
    if (history_target > 0.f) KnowSoldier(history_face);  // the man who stood there, as he stands in this frame's scene
#if defined(UNIFIED_PT_VISIBILITY)
    // ReSTIR PT's temporal inverse shift traces it always (PT\TemporalResampling.hlsli :353, checkVisibility true); its
    // forward shift none (enableVisibilityBeforeCombine off, Source\ReSTIRPT.cpp :74-90). [OURS, as B6 above: this
    // frame's scene.]
    if (history_target > 0.f && SampleHidden(history_start, history_face, EyePlace(there.hit), there.hit_normal, normalize(to_hit), VisibilityReach(length(to_hit), SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET)) {
#else
    if ((reuse_tests & REUSE_UNIFIED_B6) != 0u && history_target > 0.f && SampleHidden(history_start, history_face, EyePlace(there.hit), there.hit_normal, normalize(to_hit), VisibilityReach(length(to_hit), SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET)) {
#endif
      history_target = 0.f;
    }
    const float targets = target * current_count + history_target * history_count;
#if defined(UNIFIED_BIAS_BASIC)
    // The product tested, not its factors (rvfx12o S5, fqfx12 S6): RTXDI's RTXDI_FinalizeGIResampling, GI\Reservoir.hlsli
    // :242 (denominator == 0: 0; ours > 0, which also takes a NaN to 0). Basic's denominator is ~p^2 M: two tiny factors
    // can flush their product to 0.
    const float denominator = target * targets;
#if UNIFIED_BASIC_CLAMP == 2
    // R-1832 arm 2: ClampWeight on the 1 / M part (Finish's W over both techniques' M), Basic's factor after it.
    const float total = current_count + history_count;
    reservoir.weight = (denominator > 0.f) ? reservoir.weight / (total * target) : 0.f;
    ClampWeight(reservoir, origin, normal);
    reservoir.weight = (denominator > 0.f) ? reservoir.weight * total * (history_taken ? history_target : target) / targets : 0.f;
#else
    reservoir.weight = (denominator > 0.f) ? reservoir.weight * (history_taken ? history_target : target) / denominator : 0.f;
#endif
#else
    reservoir.weight = (target > 0.f && targets > 0.f) ? reservoir.weight * (history_taken ? history_target : target) / (target * targets) : 0.f;
#endif
  } else {
    Finish(reservoir, ReuseTarget(origin, normal, face, reservoir));
  }
#else
  Finish(reservoir, ReuseTarget(origin, normal, face, reservoir));
#endif
#if defined(REUSE_CLAMP_TRACE)
  Reservoir history_clamped = reservoir;
  ClampWeight(history_clamped, origin, normal);
  surface_normal[id].w = (history_clamped.weight < reservoir.weight) ? 1.f : 0.f;  // ReuseTexel reads it into the bounce
#endif
#if defined(UNIFIED_BIAS_BASIC) && UNIFIED_BASIC_CLAMP == 0
  // R-1832 arm 0: no W clamp (RTXDI GI Basic's form). [OURS] (fqfx12b M2, fqfx12c S1): a non-finite W stored empty
  // (W 0, M 0, age 0), the compact layout's rule (StoreReservoir; the 32-byte one stores W raw) and RTXDI's empty
  // reservoir (GI\BoilingFilter.hlsli :29-30): ClampWeight's min took a NaN or inf W to its limit, the product guard
  // tests the denominator only, a NaN W shades black and joins the next frame's sum, and a W-0 history that kept its M
  // would take Basic's share for ~20 frames.
  if (!(reservoir.weight >= 0.f && reservoir.weight < 1e30f)) {
    reservoir.weight = 0.f;
    reservoir.count = 0.f;
    reservoir.age = 0u;
  }
#elif defined(UNIFIED_BIAS_BASIC) && UNIFIED_BASIC_CLAMP == 2
  if (history_count == 0.f) ClampWeight(reservoir, origin, normal);  // with a history the Basic block clamped its 1 / M part
#elif !defined(REUSE_W_CLAMP_OFF)
  if ((REUSE_SUSPECTS & REUSE_TEST_NO_HISTORY_CLAMP) == 0u) ClampWeight(reservoir, origin, normal);
#endif
  StoreReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], id, reservoir, normal);
#if defined(SMOKE_LIT)
  if (sky_apart) bounce[id] = float4(sky_shown / samples, 0.f);
#else
  if (sky_apart) bounce[id] = float4(sky / samples, 0.f);
#endif
#endif  // GI_RTXDI
}

#if defined(PATH_PROBE)
// RENODX_TW_PATH_PROBE (its build alone; after PathTraceTexel, whose paths keep the cache and own_sky as without it): the
// mode's light at each bounce texel into the bounce (rgb; w the share of rays that met the texel's own surface, 5 cm
// away, and with PROBE_SEEN took the screen's route there: 1 where the mode means what it says). No cache adds.
// The furnace's paths that left the box: out of rgb's mean, blue then less by 1/64 each (2/64 after a grazing hit).
void ProbeTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
#if defined(UNIFIED_PT)
  if ((probe_mode & 0xFFu) == PROBE_FURNACE_MODE) return;  // PathTraceTexel's (and the reuse's) bounce stands
#endif
  float3 normal;
  float3 origin;
  DrawnFace face;
  const float4 position = TexelSurface(id, normal, origin, face);
  if (position.w <= 0.f) {
    bounce[id] = 0.f;
    return;
  }
#if defined(PATH_FIREFLY)
  path_place = NO_PATH;
#endif
#if defined(RT_HIT_MATERIALS)
  path_start = CameraCone();
#elif defined(PATH_FIREFLY)
  path_start = NO_PATH.cone;
#endif
  const uint kind = probe_mode & 0xFFu;
  // At most 94 rays: their path ids (33 + ray) x 32 stay inside Random's 4096 indices a kind.
  const uint rays = clamp((probe_mode >> 8) & 0xFFu, 1u, 94u);
  const uint2 pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float3 base = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO;
  if (kind >= PROBE_SEEN_SUN && kind < PROBE_FURNACE) {
    const float visibility = ((path_flags & PATH_SUN_TRACED) != 0u) ? traced_visibility[pixel] : -1.f;
    const float3 surface = position.xyz + normal * SurfaceOffset(distance(position.xyz, Camera()));
    float3 value = base;
    if (kind == PROBE_SEEN_SUN) value = HitSunLight(surface, position.xyz, normal, base, 0.f, visibility, uint4(id, frame, DIM_PROBE_LIGHTS));
    if (kind == PROBE_SEEN_SKY) value = base * ScreenSky(pixel, position.xyz, normal);
    if (kind == PROBE_ALBEDO_UNSEEN) value = HitAlbedo(position.xyz, normal);
    if (kind == PROBE_UNSEEN_SUN) value = HitSunLight(surface, position.xyz, normal, base, 0.f, -1.f, uint4(id, frame, DIM_PROBE_LIGHTS));
    if (kind == PROBE_UNSEEN_LOCAL) {
      value = 0.f;
      [loop]
      for (uint ray = 0u; ray < rays && (path_flags & PATH_LOCAL_LIGHTS) != 0u; ++ray) {
        const uint4 ray_seed = uint4(id, frame, DIM_PROBE_LIGHTS + ray * 2u);
        value += UnseenLight(surface, position.xyz, normal, base, 0.f, ray_seed) - HitSunLight(surface, position.xyz, normal, base, 0.f, -1.f, ray_seed);
      }
      value /= rays;
    }
    if (kind == PROBE_LIGHTS_PICKED) {
      value = 0.f;
      [loop]
      for (uint ray = 0u; ray < rays; ++ray) {
        const uint4 ray_seed = uint4(id, frame, DIM_PROBE_LIGHTS + ray * 2u);
#if defined(PATH_NEEAT)
        value += base * NeeatTorchLight(surface, normal, base, ray_seed);
#else
        value += base * TorchLight(surface, normal, ray_seed);
#endif
      }
      value /= rays;
    }
    if (kind == PROBE_LIGHTS_ALL) {  // every torch from its centre, a real one too
      value = 0.f;
      [loop]
      for (uint index = 0u; index < TORCH_LIGHT_COUNT; ++index) {
        float3 direction;
        float light_distance;
#if defined(PATH_REGIR)
        const float3 arriving = TORCH_REGIR ? ListedLightArriving(index, surface, normal, direction, light_distance)
                                            : LightArriving(index, surface, normal, direction, light_distance);
        const bool real = TORCH_REGIR ? (ListedLightOf(index, false).kind & TORCH_REAL) != 0u : LightReal(index);
#else
        const float3 arriving = LightArriving(index, surface, normal, direction, light_distance);
        const bool real = LightReal(index);
#endif
        if (Luminance(arriving) <= 0.f || !LightReaches(surface, direction, light_distance)) continue;
        value += base * arriving * TorchFogLeft(real, surface + direction * light_distance, surface);
      }
    }
    bounce[id] = float4(value, 1.f);
    return;
  }
  probe_running = true;
  const bool camera_rays = kind >= PROBE_ESTIMATOR;
  const float3 sky_calibration = SkyCalibration(normal);
  const float first_range = FirstRange();
  float3 sum = 0.f;
  float valid = 0.f;
  float left_marks = 0.f;
  [loop]
  for (uint ray = 0u; ray < rays; ++ray) {
    probe_seen = false;
    probe_emitted = 0.f;
    probe_sky = 0.f;
    probe_surfaces = 0.f;
    probe_deeper = 0.f;
    probe_left = 0u;
    probe_grazed = false;
    float first_distance;
    float3 first_normal;
    if (camera_rays) {
      const float3 direction = CosineDirection(normal, Random(uint4(id, frame, DIM_PROBE_DIRECTION + ray * 2u)), Random(uint4(id, frame, DIM_PROBE_DIRECTION + ray * 2u + 1u)));
      if (UnderFace(face, direction)) {  // no light from there, as PathTraceTexel's
        valid += 1.f;
        continue;
      }
      const float3 arriving = PathRadiance(RayStart(origin, face, direction), direction, first_range, RayBegin(face, PATH_RAY_TMIN), sky_calibration, id, 33u + ray, true,
                                           SHORT_GO_ON(true) first_distance, first_normal);
      if (probe_left != 0u) {
        left_marks += (float)probe_left;
        continue;
      }
      sum += arriving;
      valid += 1.f;
      continue;
    }
    const float3 light_leaving = PathRadiance(position.xyz + normal * 0.05f, -normal, 0.1f, 0.f, 1.f, id, 33u + ray, true, SHORT_GO_ON(false) first_distance, first_normal);
    const bool met = first_distance > 0.03f && first_distance < 0.07f;
    if (!met || (kind == PROBE_SEEN && !probe_seen) || (kind != PROBE_SEEN && probe_seen)) continue;
    valid += 1.f;
    float3 value = light_leaving;
    if (kind == PROBE_EMITTED) value = probe_emitted;
    if (kind == PROBE_SKY) value = probe_sky;
    if (kind == PROBE_SURFACES) value = probe_surfaces;
    if (kind == PROBE_DEEPER) value = probe_deeper;
    sum += value;
  }
  probe_running = false;
#if defined(START_CENSUS_ON)
  bounce[id] = float4(nee_census);
#else
  bounce[id] = float4(sum / max(valid, 1.f) - float3(0.f, 0.f, left_marks / 64.f), valid / rays);
#endif
}
#endif

#if defined(REUSE_BOIL)
// The boiling filter (its rt_reuse_boil build only; the hybrid's default since R-1819 C39, RENODX_TW_REUSE_BOIL_OFF: off):
// NVIDIA's RTXDI-Library 3.2 boiling filter
// (NVIDIA RTX SDKs License; build.ps1 compiles its header from the copy in build\downloads\rtxdi: not part of this file; the
// helper's notices, credits.hpp, carry NVIDIA's sentence) on this frame's reservoirs between the paths and ReuseTexel, in
// place: a texel whose light x W stands far above its 8 x 8 group's mean (RTXDI's GI weight) is emptied, so neither its
// neighbours, its own bounce, next frame's history nor Reflection Reuse see it. Every wave size (rt_pt_boiling.hlsli).
// REUSE_TEST_BOIL_PLANT (tests): the middle texel's W x 100 first. BOIL_PLANT_WHOLE (the reference build's
// rt_reuse_boil_plant and, for the unified mode's twin, rt_reuse_boil_unified_plant; the host takes it for
// REUSE_TEST_BOIL_PLANT): x 100 left an empty reservoir empty (the T39 scenes' bounce is mostly the sky's, their
// reservoirs W 0 / M 0: R-1819), so it plants a whole one instead: the middle texel's surface
// gets a sample straight off it (light 1, M 1) at 10000 x its group's mean weight, and every other empty surface texel of
// its 8 x 8 group enters the filter's mean at weight 1 (its input only, never stored), so the filter must drop the plant
// when at least 42 of the group's 64 texels are surfaces or hold a non-zero weight (k >= 41 others: P (k - 40) > 41 S).
// BOIL_PLANT_EMPTY (its forced-empty control, rt_reuse_boil_plant_empty; the host's for
// RENODX_TW_REUSE_BOIL_PLANT_EMPTY): the same plant and filter inputs, the plant dropped always by the filter's own
// write, so a plant run byte-equal to it says the filter dropped the plant on every frame (W1-D, 12-14). BOIL_PLANT_KEEP
// (the must-keep arm, rt_reuse_boil_plant_keep*; RENODX_TW_REUSE_BOIL_PLANT_KEEP): the plant at 40 x its group's mean
// instead, which RTXDI's math keeps at any group (40 (k + 1) > 41 (k + 40) never holds), so the filter must keep it and
// its forced-empty run must differ (R-1819 M2, 12-15) [OURS: test inputs, the plants and their control; RTXDI has
// none].
// The unified mode's twin (UNIFIED_PT: rt_reuse_boil_unified; U3 item 11, unified_pt.md A00.9.7, A9.6) runs at every
// legal wave size, no skip: src: RTXDI-Library Utils\BoilingFilter.hlsli :18-21, :37-59 (its two stages and threshold,
// read as the reference, not copied). deviation: each wave's sums go to the slot of its own first lane's thread (64
// slots, one a thread: each thread writes its own, the first lane its wave's sums, the others 0), and thread 0 adds the
// 64 in order, because HLSL promises no lane <-> thread layout (R-1796 S1: RTXDI's slot = thread / lanes assumes waves
// of consecutive threads; a driver packing waves by rows or quads would share slots and leave others unwritten) and
// every legal wave (4 to 128 lanes, DirectX-Specs HLSL_SM_6_6_WaveSize.md :50-54) must run it. The sums are RTXDI's at
// any layout: at 32 lanes w0 + w1 with zeros between (adding 0 is exact), so the same drops. Its plants take the same
// filter inputs (filter_weight) and their control ORs `planted` after the twin's second barrier.
// CONTROL_BOIL_TWIN (tests, a control build): the hybrid's rt_reuse_boil built with the twin's code, for item 11 (a)'s
// 5090 row (the twin bit-equal to RTXDI's filter at 32 lanes, mode off on both sides).
#if defined(UNIFIED_PT) || defined(CONTROL_BOIL_TWIN)
#define BOIL_TWIN 1
static const uint BOIL_SLOTS = 64u;  // a slot a thread of the 8 x 8 group
groupshared float boil_weights[BOIL_SLOTS];
groupshared uint boil_counts[BOIL_SLOTS];
groupshared float boil_mean;
#else
#include "./rt_pt_boiling.hlsli"
#endif
#if defined(BOIL_PLANT_WHOLE)
groupshared float boil_plant_weights[64];  // the plant group's filter inputs, a slot a thread (the middle texel's 0)
#endif
static const float BOIL_STRENGTH = 0.2f;  // RTXDI's (0, 1]: a texel above (10 / 0.2 - 9 =) 41 x its group's mean

void BoilTexel(uint2 id, uint2 local) {
  const uint set = REUSE_SET;
  const bool inside = id.x < bounce_width && id.y < bounce_height;
  Reservoir reservoir = (Reservoir)0;
  if (inside) reservoir = LoadReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], id);
#if defined(BOIL_PLANT_WHOLE)
  float filter_weight = Luminance(reservoir.light) * reservoir.weight;
  const uint2 plant_texel = uint2(bounce_width, bounce_height) / 2u;
  bool planted = false;
  // The whole group takes this branch or none (the test bit and the group are uniform): its barrier is legal.
  if ((reuse_tests & REUSE_TEST_BOIL_PLANT) != 0u && all(id / 8u == plant_texel / 8u)) {
    const bool surface = inside && THIS_SURFACE_ORIGIN[id].w > 0.f;
    planted = surface && all(id == plant_texel);
    if (surface && !planted && !(filter_weight > 0.f)) filter_weight = 1.f;
    boil_plant_weights[local.x + local.y * 8u] = planted ? 0.f : filter_weight;
    GroupMemoryBarrierWithGroupSync();
    if (planted) {
      float others = 0.f;
      uint counted = 0u;
      [loop]
      for (uint slot = 0u; slot < 64u; ++slot) {
        others += boil_plant_weights[slot];
        counted += (boil_plant_weights[slot] > 0.f) ? 1u : 0u;
      }
      const float3 normal = surface_normal[id].xyz;
      const float3 origin = THIS_SURFACE_ORIGIN[id].xyz;
      reservoir.hit = GlobalPlace(origin + normal * min(0.5f, 0.5f * FirstRange()));
      reservoir.hit_normal = -normal;
      reservoir.light = 1.f;
#if defined(BOIL_PLANT_KEEP)
      const float plant_scale = 40.f;
#else
      const float plant_scale = 10000.f;
#endif
      reservoir.weight = plant_scale * ((counted > 0u) ? others / (float)counted : 1.f);
      reservoir.count = 1.f;
      StoreReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], id, reservoir, normal);
      filter_weight = Luminance(reservoir.light) * reservoir.weight;
    }
  }
#else
  if ((reuse_tests & REUSE_TEST_BOIL_PLANT) != 0u && all(id == uint2(bounce_width, bounce_height) / 2u)) {
#if defined(CONTROL_BOIL_PLANT_STRONG)
    // tests: far above the 41 x threshold in most groups (x 100 can stay under it). Not in every one: the planted texel is
    // in its own group's mean, so it drops only if P (n - 41) > 41 S (n the group's non-zero texels, S the others' sum):
    // with n <= 41 (sky, the image's edge, dead texels) no factor drops it, here or in RTXDI's filter. A row reading the
    // drop asserts the middle texel's W 0, M 0 on both sides, else it is void (R-1796 S3).
    reservoir.weight *= 10000.f;
#else
    reservoir.weight *= 100.f;
#endif
#if RT_RESERVOIR_COMPACT
    reuse_samples[RESERVOIR_OUT][id] = uint4(asuint(reservoir.hit), PackWeight(reservoir.weight) | (reuse_samples[RESERVOIR_OUT][id].w & 0xFFFF0000u));
#else
    reuse_samples[RESERVOIR_OUT][id] = float4(reservoir.hit, reservoir.weight);
#endif
  }
#endif
#if defined(BOIL_TWIN)
  // The group's mean non-zero weight: each wave's sum and count in its first lane's slot (every other slot 0), then
  // thread 0 adds the 64.
#if defined(BOIL_PLANT_WHOLE)
  const float boil_weight = filter_weight;
#else
  const float boil_weight = Luminance(reservoir.light) * reservoir.weight;
#endif
  const uint group_index = local.x + local.y * 8u;
  const float wave_weight = WaveActiveSum(boil_weight);
  const uint wave_count = WaveActiveCountBits(boil_weight > 0.f);
  const bool first_lane = WaveIsFirstLane();
  boil_weights[group_index] = first_lane ? wave_weight : 0.f;
  boil_counts[group_index] = first_lane ? wave_count : 0u;
  GroupMemoryBarrierWithGroupSync();
  if (group_index == 0u) {
    float group_weight = 0.f;
    uint group_count = 0u;
    [loop]
    for (uint slot = 0u; slot < BOIL_SLOTS; ++slot) {
      group_weight += boil_weights[slot];
      group_count += boil_counts[slot];
    }
    boil_mean = (group_count > 0u) ? group_weight / (float)group_count : 0.f;
  }
  GroupMemoryBarrierWithGroupSync();
#if defined(BOIL_PLANT_EMPTY)
  const bool drop = (boil_weight > boil_mean * (10.f / BOIL_STRENGTH - 9.f)) || planted;
#else
  const bool drop = boil_weight > boil_mean * (10.f / BOIL_STRENGTH - 9.f);
#endif
#elif defined(BOIL_PLANT_EMPTY)
  // The filter's call stays the left operand: every lane must run its barriers and wave sums (`planted || ...` would
  // skip them on the plant's lane).
  const bool drop = RTXDI_BoilingFilterInternal(local, BOIL_STRENGTH, filter_weight) || planted;
#elif defined(BOIL_PLANT_WHOLE)
  const bool drop = RTXDI_BoilingFilterInternal(local, BOIL_STRENGTH, filter_weight);
#else
  const bool drop = RTXDI_BoilingFilterInternal(local, BOIL_STRENGTH, Luminance(reservoir.light) * reservoir.weight);
#endif
  if (!inside || !drop || (reuse_tests & REUSE_TEST_BOIL) == 0u) return;
  // Emptied as W 0, M 0 (its age too); the sample's hit, light and hit normal stay [OURS: RTXDI's GI empties the whole
  // reservoir (GI\BoilingFilter.hlsli:29-30, GI\Reservoir.hlsli:172-180), but its validity is M != 0 (:245-248) and
  // every reader here gates on M or W before the payload counts (the history search, Merge's weight, ReuseTexel's
  // neighbours, Reflection Reuse's W), so the payload is never read; boilplant_1213's A3 measured it inert in the
  // bounce]. The receiver normal stays: the texel's surface (RTXDI's G-buffer), not its reservoir.
#if RT_RESERVOIR_COMPACT
  reuse_samples[RESERVOIR_OUT][id] = uint4(asuint(reservoir.hit), 0u);  // W 0, M 0
#else
  reuse_samples[RESERVOIR_OUT][id] = float4(reservoir.hit, 0.f);
  reuse_data[RESERVOIR_OUT][id] = reuse_data[RESERVOIR_OUT][id] & uint4(~0u, 0xFFFFu, ~0u, ~0u);  // M 0
#endif
}
#endif

#if defined(REUSE_RTXDI) || defined(REUSE_RTXDI_PACK)
// The RTXDI GI contest (the reference build's rt_reuse_rtxdi and rt_reuse_rtxdi_pack builds; RENODX_TW_REUSE_RTXDI, tests):
// NVIDIA's RTXDI-Library 3.2 spatial resampling (NVIDIA RTX SDKs License; build.ps1 compiles its headers from the copy in
// build\downloads\rtxdi: not part of this file; the helper's notices, credits.hpp, carry NVIDIA's sentence) in ReuseTexel's
// place on the same reservoirs: RtxdiPackTexel writes this frame's in its format (u73) and its neighbour offsets (u74),
// ReuseTexel then calls RTXDI_GISpatialResampling with our surfaces, target, Jacobian cut and visibility, its bias correction from
// RENODX_TW_REUSE_BIAS (0 off, 1 Basic, 2 Raytraced), and shades its pick as ours.
#include "Rtxdi/GI/ReSTIRGIParameters.h"
RWStructuredBuffer<RTXDI_PackedGIReservoir> rtxdi_gi_reservoirs : register(u73);
RWBuffer<float2> rtxdi_neighbour_offsets : register(u74);
#define RTXDI_GI_RESERVOIR_BUFFER rtxdi_gi_reservoirs
#define RTXDI_NEIGHBOR_OFFSETS_BUFFER rtxdi_neighbour_offsets
static const uint RTXDI_NEIGHBOUR_OFFSETS = 1024u;  // u74's offsets (a power of two: RTXDI masks its index)

// RTXDI's application bridge: a bounce texel's rays' start, normal and depth (PathTraceTexel's THIS_SURFACE_ORIGIN / u59).
struct RAB_Surface {
  float3 origin;
  float3 normal;
  DrawnFace face;
  float depth;
};
struct RAB_Material {
  uint unused;
};
RAB_Surface RAB_GetGBufferSurface(int2 texel, bool previous) {
  RAB_Surface surface;
  const float4 origin = THIS_SURFACE_ORIGIN[uint2(texel)];
  surface.origin = origin.xyz;
  surface.normal = surface_normal[uint2(texel)].xyz;
  const uint2 pixel = min(uint2(texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  surface.face = DrawnFaceAt(int2(pixel), positions[pixel]);
  surface.depth = origin.w;
  return surface;
}
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return surface.normal; }
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) { return GlobalPlace(surface.origin); }  // the reservoirs' frame
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) { return surface.depth; }
RAB_Material RAB_GetMaterial(RAB_Surface surface) { return (RAB_Material)0; }
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) { return true; }
int2 RAB_ClampSamplePositionIntoView(int2 texel, bool previous) { return clamp(texel, 0, int2(bounce_width, bounce_height) - 1); }
float RAB_GetGISampleTargetPdfForSurface(float3 position, float3 radiance, RAB_Surface surface) {
  if (UnderFace(surface.face, EyePlace(position) - surface.origin)) return 0.f;
  return Luminance(radiance) * max(dot(surface.normal, normalize(EyePlace(position) - surface.origin)), 0.f);
}
bool RAB_ValidateGISampleWithJacobian(inout float jacobian) {
  return ((REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) != 0u) ? jacobian > 0.f : (jacobian > 0.1f && jacobian < 10.f);
}
bool RtxdiVisible(RAB_Surface surface, float3 position, float3 sample_normal) {
  const float3 to_sample = EyePlace(position) - surface.origin;
  KnowSoldier(surface.face);
  return !SampleHidden(surface.origin, surface.face, EyePlace(position), sample_normal, normalize(to_sample), VisibilityReach(length(to_sample), SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET);
}
#include "Rtxdi/Utils/RandomSamplerState.hlsli"
#define RAB_GetConservativeVisibility(surface, place) RtxdiVisible(surface, place, curReservoir.normal)  // with the sample's normal, which its call leaves out
#include "Rtxdi/GI/SpatialResampling.hlsli"
#undef RAB_GetConservativeVisibility

// The reservoirs' layout in u73 (RTXDI's 16 x 16 blocks; the host sizes the buffer the same).
RTXDI_ReservoirBufferParameters RtxdiReservoirs() {
  RTXDI_ReservoirBufferParameters reservoirs = (RTXDI_ReservoirBufferParameters)0;
  reservoirs.reservoirBlockRowPitch = (bounce_width + RTXDI_RESERVOIR_BLOCK_SIZE - 1u) / RTXDI_RESERVOIR_BLOCK_SIZE * RTXDI_RESERVOIR_BLOCK_SIZE * RTXDI_RESERVOIR_BLOCK_SIZE;
  reservoirs.reservoirArrayPitch = reservoirs.reservoirBlockRowPitch * ((bounce_height + RTXDI_RESERVOIR_BLOCK_SIZE - 1u) / RTXDI_RESERVOIR_BLOCK_SIZE);
  return reservoirs;
}

// A texel's reservoir in RTXDI's format (its normal a unit vector: the sky's, no surface, faces the texel's rays' start);
// the first texels write the neighbour offsets too, our own disk
// (SpotOf's R2 points, area-uniform: RTXDI walks them from a random start, consecutive ones spread).
void RtxdiPackTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  const uint index = id.y * bounce_width + id.x;
  if (index < RTXDI_NEIGHBOUR_OFFSETS) {
    const float2 spot = SpotOf(index, 0.f) + 0.5f;
    rtxdi_neighbour_offsets[index] = sqrt(spot.x) * float2(cos(6.2831853f * spot.y), sin(6.2831853f * spot.y));
  }
  const uint set = REUSE_SET;
  const Reservoir ours = LoadReservoir(reuse_samples[set], reuse_data[set], id);
  RTXDI_GIReservoir packed = RTXDI_EmptyGIReservoir();
  const float3 facing = THIS_SURFACE_ORIGIN[id].xyz - EyePlace(ours.hit);
  if (ours.count > 0.f && dot(facing, facing) > 0.f) {
    packed.position = ours.hit;
    packed.normal = any(ours.hit_normal != 0.f) ? ours.hit_normal : normalize(facing);
    packed.radiance = ours.light;
    packed.weightSum = ours.weight;
    packed.M = (uint)ours.count;
  }
  RTXDI_StoreGIReservoir(packed, RtxdiReservoirs(), id, 0u);
}
#endif

#if defined(REUSE_COMPATIBLE)
// Matched ReSTIR Neighbours (G5, junkins2026's compatibility-guided neighbours): NVIDIA's RTXDI-Library 3.2 score
// RTXDI_PTNeighborCompatibilityScore (NVIDIA RTX SDKs License; build.ps1 compiles its header from the copy in
// build\downloads\rtxdi: not part of this file; the helper's notices, credits.hpp, carry NVIDIA's sentence) in our own
// selection (ReuseTexel: its pass's 32 candidates within 50 pixels are fixed in its header). The header's selection pass
// is compiled though never called: our surface read is its RAB_GetNeighborSelectionSurface, and its buffer a name no
// entry point uses (dxc drops it).
RWByteAddressBuffer rtxdi_neighbour_selection_unused;
#define RTXDI_SPATIAL_NEIGHBOR_SELECTION_BUFFER rtxdi_neighbour_selection_unused
// A bounce texel's surface as PathTraceTexel found it (THIS_SURFACE_ORIGIN / u59): its normal, rays' origin and depth
// (false: the sky).
bool RAB_GetNeighborSelectionSurface(int2 texel, out float3 normal, out float3 position, out float depth) {
  const float4 surface = THIS_SURFACE_ORIGIN[uint2(texel)];
  normal = surface_normal[uint2(texel)].xyz;
  position = surface.xyz;
  depth = surface.w;
  return depth > 0.f;
}
#include "Rtxdi/PT/SpatialNeighborSelection.hlsli"
#endif

// ReuseTexel's neighbour `neighbour` of texel `id`: a texel within REUSE_RADIUS (it may fall off the texels or on `id`);
// in the REUSE_COMPATIBLE builds the one Matched ReSTIR Neighbours picked (ReuseTexel's compatible_picks).
// The unified mode's paired arm (U3 item 4, G3; REUSE_UNIFIED_PAIRED: RENODX_TW_UNIFIED_PAIRED, the host's only while its
// patterns are made): Falcor's paired neighbours instead, so texel b is the i-th neighbour of a exactly when a is b's
// (texels and their deltas moved together by one transform a frame; [P26 §3.2]). src: Falcor
// Source\Modules\ReSTIRPathTracing\PairedNeighborTransform.slang :37-91 (the transform: offset (15 + 14 bits of one number
// a frame) mod the image, then mod the tile, flip x, flip y, transpose; the delta transposed, then flipped) and :97-99
// (dx = (v & 0xFF) - 128, dy = (v >> 8) - 128), the shipped PairedReusePattern tiles (BSD-3; credits.hpp): default and
// Lean neighborCount5-stdev5.3, Near neighborCount3-stdev2.7. deviation: the tiles packed one after another, each at its
// own size's stride (rt_d3d12.hpp PAIRING's layout; Falcor reads 256 x 256 x index + y x size + x, :102-105), so this read
// does not copy Falcor's index; the frame's number from Pcg4d's lane .y of (0, 0, frame, DIM_PAIR_FRAME), Falcor's from
// a sampler seeded by the frame alone (SpatialResampling.cs.slang :129-130), and its x offset from bits 2-14, not 0-14
// (fbu3 S2: bits 0-1 of that lane skew over frames, bit 0 = 0.374; the offset mod a tile of <= 254 needs 8 bits); a
// partner past the image's edge is dropped (the caller's bounds test), as Falcor's (SpatialResampling.cs.slang :143,
// :149-150; its applyDeltaPeriodic, :116-120, has no caller).
// The tiles are wider than their labels (measured on the PNGs, fbu3 N1: per-axis sigma 7.45 / 3.65, labels x sqrt(2)),
// so against [P26 §3.2]'s per-frame transform (:287-293) and its matched sigma 6.4 / 3.2 (:694-698) they are ~16 % wide;
// still Falcor's nearest shipped sets (A6.2, CD13), and "+paired" changes the kernel's reach too, so Q-U3 reads the
// pattern, not P26's halved shifts. ours: no precomputed shifts (Falcor's paired pass reads the neighbour's shift as its
// inverse, :155-176): our inverse shift traces nothing (ReuseTarget, ReuseJacobian), so each texel computes both
// directions itself. Every texel still reuses every frame (the transform moves the pattern, not the coverage).
#if defined(REUSE_COMPATIBLE)
static uint3 compatible_picks;  // the texels picked, x | y << 16 (~0: none, off the texels)
#elif defined(UNIFIED_PT)
RWBuffer<uint> pairing : register(u88);
static const uint PAIRING_TILES = 8u;  // rt_d3d12.hpp's: words 0-7 the tiles' starts (uint16s after the 16 words), 8-15 sizes
#endif
int2 ReuseNeighbourTexel(uint2 id, uint neighbour) {
#if defined(REUSE_COMPATIBLE)
  const uint pick = (neighbour == 0u) ? compatible_picks.x : ((neighbour == 1u) ? compatible_picks.y : compatible_picks.z);
  return (pick == ~0u) ? int2(-1, -1) : int2(pick & 0xFFFFu, pick >> 16);
#else
#if defined(UNIFIED_PT)
  if ((reuse_tests & REUSE_UNIFIED_PAIRED) != 0u) {
    const uint transform = Pcg4d(uint4(0u, 0u, frame, DIM_PAIR_FRAME)).y;
#if defined(REUSE_NEAR)
    const uint tile = 5u + neighbour;
#else
    const uint tile = neighbour;
#endif
    const uint size = pairing[PAIRING_TILES + tile];
    uint2 at = (id + uint2(((transform >> 2u) & 0x1FFFu) % bounce_width, ((transform >> 15) & 0x3FFFu) % bounce_height)) % size;
    if ((transform & (1u << 29)) != 0u) at.x = size - 1u - at.x;
    if ((transform & (1u << 30)) != 0u) at.y = size - 1u - at.y;
    if ((transform & (1u << 31)) != 0u) at = at.yx;
    const uint index = pairing[tile] + at.y * size + at.x;
    const uint packed = (pairing[2u * PAIRING_TILES + (index >> 1)] >> ((index & 1u) * 16u)) & 0xFFFFu;
    int2 delta = int2(packed & 0xFFu, packed >> 8) - 128;
    if ((transform & (1u << 31)) != 0u) delta = delta.yx;
    if ((transform & (1u << 29)) != 0u) delta.x = -delta.x;
    if ((transform & (1u << 30)) != 0u) delta.y = -delta.y;
    return int2(id) + delta;
  }
#endif
  const float angle = 6.2831853f * Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + neighbour * 2u));
  const float radius = REUSE_RADIUS * sqrt(Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + neighbour * 2u + 1u)));
  return int2(id) + int2(round(float2(cos(angle), sin(angle)) * radius));
#endif
}

// Colour weights (the unified mode's lab arms, U3 item 7; UNIFIED_CW_V the arm, UNIFIED_CW_0 its control, each a build of
// its own with -D UNIFIED_PT): the bounce shaded with every candidate's resampling weight, not the chosen sample's alone;
// the reservoir still picks and keeps its one sample. src: [P26 §6.3] (Lin et al. 2026, testbin\scratch\rpg2_\
// p26_layout.txt :617-635); Falcor SpatialResampling.cs.slang USE_DECOUPLED_SHADING :136-137, :233. A candidate's share:
// its weight (the merge's: target x W x M x Jacobian) / M_total x its integrand over its target (light cos / pi over
// Luminance(light) cos), with its own visibility ray (CW-V): P26's F(y_i) carries the reconnection's visibility and our
// target has none, so without the rays (CW_0, the control that must read BIAS) light leaks through occluders.
// deviation: no NaN / Inf scrub (Falcor :239): our weights are finite where the merges keep them.
#if defined(UNIFIED_PT) && (defined(UNIFIED_CW_V) || defined(UNIFIED_CW_0))
float3 ColourShare(float3 origin, DrawnFace face, Reservoir candidate, float weight) {
  if (!(weight > 0.f)) return 0.f;
#if defined(UNIFIED_CW_V)
  const float3 to_hit = EyePlace(candidate.hit) - origin;
  const float hit_distance = length(to_hit);
  if (!(hit_distance > 1e-3f) || UnderFace(face, to_hit)
      || SampleHidden(origin, face, EyePlace(candidate.hit), candidate.hit_normal, to_hit / hit_distance, VisibilityReach(hit_distance, SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET)) {
    return 0.f;
  }
#endif
  return weight * candidate.light / (3.14159265f * Luminance(candidate.light));
}
#endif

#if defined(TORCHES_IN_BOUNCE)
#include "./rt_light_point.hlsli"
#endif
// ReSTIR GI's spatial reuse: a texel's reservoir merged with neighbours' on the same surface (their samples' density
// moved to this texel: the Jacobian of their surfaces' solid angles); the chosen surface's light, if in view, is the
// bounce.
void ReuseTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  const uint2 pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float4 position = positions[pixel];
  if (position.w <= 0.f) {
    bounce[id] = 0.f;
#if defined(UNIFIED_RTXDI_SPATIAL_FEEDBACK)
    StoreReservoir(reuse_samples[RESERVOIR_HISTORY], reuse_data[RESERVOIR_HISTORY], id, (Reservoir)0, 0.f);  // RTXDI's empty one
#endif
#if defined(TORCHES_IN_BOUNCE)
    if ((lights_in_bounce & LIGHTS_MODE) == LIGHTS_RATIO_MODE) light_ratio[((lights_in_bounce & LIGHTS_RATIO_SET) != 0u) ? 1u : 0u][id] = 0.f;
#endif
    return;
  }
  const float3 normal = surface_normal[id].xyz;
  const float3 origin = THIS_SURFACE_ORIGIN[id].xyz;
  DrawnFace face = DrawnFaceAt(int2(pixel), position);
  KnowSoldier(face);
  start_card = face.soldier - 1u;
#if defined(REUSE_LEAN)
  // The neighbours' start places by this texel's own (StartPlace): they show the same surface at the same distance.
#if defined(GROUND_START_TRACED)
  const float3 ground_shift = StartPlace(position).xyz - position.xyz;
#define NEIGHBOUR_START(place) ((place) + ground_shift)
#else
#define NEIGHBOUR_START(place) (place)  // no shift of 0 to add: the compiler would keep the sum
#endif
#endif
#if defined(UNIFIED_PT)
  // The bounce's camera distance before the neighbours (the same value): one float across their loop, not the position's
  // three (with the footprint cut's live values the loop spilled on the 5090: lmu3_1211).
  const float camera_distance = distance(position.xyz, Camera());
#endif
#if defined(REUSE_RTXDI)
  RTXDI_RuntimeParameters runtime = (RTXDI_RuntimeParameters)0;
  runtime.neighborOffsetMask = RTXDI_NEIGHBOUR_OFFSETS - 1u;
  runtime.frameIndex = frame;
  RTXDI_GISpatialResamplingParameters spatial = (RTXDI_GISpatialResamplingParameters)0;
  spatial.depthThreshold = 0.1f;  // ours: 10 % of the depth
  spatial.normalThreshold = 0.9f;
  spatial.numSamples = ((reuse_tests & REUSE_TEST_NO_SPATIAL) != 0u) ? 0u : REUSE_NEIGHBOURS;
  spatial.samplingRadius = REUSE_RADIUS;
  spatial.biasCorrectionMode = ((reuse_tests & REUSE_BIAS_RAYTRACED) != 0u) ? RTXDI_BIAS_CORRECTION_RAY_TRACED
                               : (((reuse_tests & REUSE_BIAS_BASIC) != 0u) ? RTXDI_BIAS_CORRECTION_BASIC : RTXDI_BIAS_CORRECTION_OFF);
  RTXDI_RandomSamplerState rng = RTXDI_CreateRandomSamplerFromDirectSeed(Pcg4d(uint4(id, frame, DIM_RTXDI_GI_SPATIAL)).y, 0u);
  const RTXDI_GIReservoir resampled = RTXDI_GISpatialResampling(id, RAB_GetGBufferSurface(int2(id), false), 0u,
                                                                RTXDI_LoadGIReservoir(RtxdiReservoirs(), id, 0u), rng, runtime,
                                                                RtxdiReservoirs(), spatial);
  Reservoir combined;
  combined.hit = resampled.position;
  combined.hit_normal = resampled.normal;
  combined.light = resampled.radiance;
  combined.weight = resampled.weightSum;
  combined.count = (float)resampled.M;
#if defined(REUSE_CLAMP_TRACE)
  const float clamp_marks = surface_normal[id].w;  // RTXDI's resampling has no spatial clamp of ours
#endif
#else
  const uint set = REUSE_SET;
  const Reservoir own = LoadReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], id);
  // G2 (pairwise MIS): the texel's own reservoir merged last, its share known once every neighbour was streamed.
  const bool pairwise = (REUSE_SUSPECTS & REUSE_BIAS_PAIRWISE) != 0u;
  Reservoir combined = (Reservoir)0;
#if defined(UNIFIED_PT) && (defined(UNIFIED_CW_V) || defined(UNIFIED_CW_0))
  // Colour weights (ColourShare) with the plain merge and Finish only: G1's and G2's weights are not these, and the spatial
  // clamp test (its W clamp has no colour share) keeps the base too, so CW-V / CW-0 against the base differ by the colour
  // weights and their visibility alone (CW-V: a ray a candidate; CW-0: none; the base: one ray to the chosen).
  const bool colour_weights = !pairwise && (REUSE_SUSPECTS & (REUSE_BIAS_BASIC | REUSE_BIAS_RAYTRACED | REUSE_TEST_SPATIAL_CLAMP)) == 0u;
  float3 colour_sum = 0.f;
  if (!pairwise) {
    const float own_weight = ReuseTarget(origin, normal, face, own) * own.weight * own.count;
    Merge(combined, own, own_weight, Random(uint4(id, frame, DIM_REUSE_OWN)));
    if (colour_weights) colour_sum += ColourShare(origin, face, own, own_weight);
  }
#else
  if (!pairwise) Merge(combined, own, ReuseTarget(origin, normal, face, own) * own.weight * own.count, Random(uint4(id, frame, DIM_REUSE_OWN)));
#endif
  const uint neighbours = ((reuse_tests & REUSE_TEST_NO_SPATIAL) != 0u) ? 0u : REUSE_NEIGHBOURS;
  const bool jacobian_cut = (REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) == 0u;
  uint merged = 0u;   // the neighbours merged (bits), for the bias correction's second walk
  uint chosen = ~0u;  // the one whose sample was kept (~0: the texel's own)
#if defined(UNIFIED_RTXDI_SPATIAL_FEEDBACK) && defined(RESERVOIR_AGE)
  uint chosen_age = own.age;  // arm 3: the stored result's age is its sample's (RTXDI_CombineGIReservoirs)
#endif
#if defined(REUSE_PAIRWISE_DEFENSIVE)
  float canonical_share = 1.f;  // X07's defensive arm: its own share first (PairwiseFinish)
#else
  float canonical_share = 0.f;  // G2: the own sample's shares against the neighbours streamed
#endif
  uint streamed = 0u;           // G2: the neighbours streamed
  const float own_target = pairwise ? ReuseTarget(origin, normal, face, own) : 0.f;  // G2: p_c(y_c)
#if defined(REUSE_COMPATIBLE)
  // G5: COMPATIBLE_CANDIDATES texels within the reach, each scored by RTXDI's compatibility (normals alike, near in the
  // world for the depth), REUSE_NEIGHBOURS weighted reservoirs over them (each takes a candidate with its score over the
  // scores so far), stopping once as many scored 0.5 or more (as RTXDI's selection); a texel picked twice merges once.
  // Their numbers in DIM_REUSE_NEIGHBOUR's from 64 (the candidates' angle, radius) and 128 (the reservoirs').
  compatible_picks = ~0u;
  float score_sum = 0.f;
  uint good = 0u;
  [loop]
  for (uint candidate = 0u; candidate < COMPATIBLE_CANDIDATES && good < REUSE_NEIGHBOURS && neighbours != 0u; ++candidate) {
    const float angle = 6.2831853f * Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + 64u + candidate * 2u));
    const float radius = REUSE_RADIUS * sqrt(Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + 64u + candidate * 2u + 1u)));
    const int2 texel = int2(id) + int2(round(float2(cos(angle), sin(angle)) * radius));
    if (any(texel < 0) || texel.x >= (int)bounce_width || texel.y >= (int)bounce_height || all(texel == int2(id))) continue;
    float3 candidate_normal;
    float3 candidate_origin;
    float candidate_depth;
    if (!RAB_GetNeighborSelectionSurface(texel, candidate_normal, candidate_origin, candidate_depth)) continue;
    // The merge's own surface test first: every pick can then be merged, and "good" counts usable neighbours.
    if (abs(candidate_depth - position.w) > 0.1f * position.w || dot(candidate_normal, normal) < NEIGHBOUR_NORMAL_MIN) continue;
    const float score = RTXDI_PTNeighborCompatibilityScore(normal, origin, position.w, candidate_normal, candidate_origin);
    if (!(score > 0.f)) continue;
    if (score >= 0.5f) ++good;
    score_sum += score;
    const float3 taken = float3(Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + 128u + candidate * 3u)),
                                Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + 128u + candidate * 3u + 1u)),
                                Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + 128u + candidate * 3u + 2u)));
    compatible_picks = select(taken * score_sum < score, uint(texel.x) | (uint(texel.y) << 16), compatible_picks);
  }
  if (compatible_picks.y == compatible_picks.x) compatible_picks.y = ~0u;
  if (compatible_picks.z == compatible_picks.x || compatible_picks.z == compatible_picks.y) compatible_picks.z = ~0u;
#endif
  [loop]
  for (uint neighbour = 0u; neighbour < neighbours; ++neighbour) {
    const int2 texel = ReuseNeighbourTexel(id, neighbour);
    if (any(texel < 0) || texel.x >= (int)bounce_width || texel.y >= (int)bounce_height || all(texel == int2(id))) continue;
#if defined(REUSE_LEAN)
    // Lean Reuse (only its rt_reuse_lean build): the neighbour's surface from its position and the normal its reservoir was
    // made for (one fetch besides the reservoir's, not the normal's and planarity's five), its rays' origin that position.
    const float4 other_position = positions[min(uint2(texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)];
    if (other_position.w <= 0.f || abs(other_position.w - position.w) > 0.1f * position.w
        || dot(LoadReceiverNormal(reuse_data[RESERVOIR_OUT], uint2(texel)), normal) < NEIGHBOUR_NORMAL_MIN) {
      continue;
    }
    const float3 other_origin = NEIGHBOUR_START(other_position.xyz);
#else
    const float4 other_surface = THIS_SURFACE_ORIGIN[uint2(texel)];
    if (other_surface.w <= 0.f || abs(other_surface.w - position.w) > 0.1f * position.w || dot(surface_normal[uint2(texel)].xyz, normal) < NEIGHBOUR_NORMAL_MIN) continue;
    const float3 other_origin = other_surface.xyz;
#endif
    Reservoir other = LoadReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], uint2(texel));
    if (other.count <= 0.f) continue;
    float jacobian = ReuseJacobian(other, other_origin, origin);
#if defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF) && defined(REUSE_LEAN)
    const bool footprint_cut = FootprintCut(origin, normal, other_origin, LoadReceiverNormal(reuse_data[RESERVOIR_OUT], uint2(texel)), other);
#elif defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF)
    const bool footprint_cut = FootprintCut(origin, normal, other_origin, surface_normal[uint2(texel)].xyz, other);
#endif
#if defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF) && !defined(UNIFIED_BIAS_BASIC)
    if (footprint_cut) jacobian = 0.f;
#endif
    // G2 streams a neighbour whose shift is cut too: its sample adds nothing, but the own sample's share counts it.
#if defined(UNIFIED_PT_SHIFT)
    // ReSTIR PT: every neighbour merged with its M, its weight x J; a J of 0 or not finite merges with weight 0.
    if (!(jacobian > 0.f && jacobian < 1e30f)) jacobian = 0.f;
#else
    if (!pairwise && !(jacobian > 0.1f && jacobian < 10.f) && (jacobian_cut || !(jacobian > 0.f && jacobian < 1e30f))) continue;
#if defined(UNIFIED_BIAS_BASIC)
    // RTXDI FullSample's clamp of a kept shift's J to 1/3-3 (RAB_SpatialHelpers.hlsli :45; RTXPT's bridge
    // RtxdiApplicationBridge.hlsli :786-797 the same); a non-positive or NaN J stays 0.
#if defined(LAB_JACOBIAN_UNCLAMPED)
    jacobian = (jacobian > 0.f) ? jacobian : 0.f;
#else
    jacobian = (jacobian > 0.f) ? clamp(jacobian, 1.f / 3.f, 3.f) : 0.f;
#endif
#endif
#endif
#if defined(UNIFIED_BIAS_BASIC) && !defined(CONTROL_FOOTPRINT_OFF)
    // R-1812: a footprint-cut neighbour merges with weight 0 and keeps its M (RTXDI merges a neighbour whose target is 0
    // alike, GI\SpatialResampling.hlsli :101-117): G1's walk below counts it only for a kept sample it could deliver.
    if (footprint_cut) jacobian = 0.f;
#endif
    // The random number first: the order the merge's arguments had before, so the compiled shader stays the same.
    const float random = Random(uint4(id, frame, DIM_REUSE_MERGE + neighbour));
    float4 pair_targets = 0.f;
    if (pairwise) {
#if defined(REUSE_LEAN)
      const float3 other_normal = LoadReceiverNormal(reuse_data[RESERVOIR_OUT], uint2(texel));
#else
      const float3 other_normal = surface_normal[uint2(texel)].xyz;
#endif
      const uint2 other_pixel = min(uint2(texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
      const DrawnFace other_face = DrawnFaceAt(int2(other_pixel), positions[other_pixel]);
      // p_i(y_i) before the move; the own sample moved to that receiver (as the merge moves a sample here), 0 where cut.
      pair_targets.x = ReuseTarget(other_origin, other_normal, other_face, other);
      Reservoir own_there = own;
      float own_jacobian = ReuseJacobian(own, origin, other_origin);
#if defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF)
      // No twin compiles this today (pairwise needs REUSE_TESTS, which has no UNIFIED_PT stem, fbu3 S4): kept right for one.
      if (FootprintCut(other_origin, other_normal, origin, normal, own)) own_jacobian = 0.f;
#endif
      if (!ShiftCut(own_jacobian, jacobian_cut)) {
        pair_targets.z = ReuseTarget(other_origin, other_normal, other_face, origin, own_there) * own_jacobian;
      }
      pair_targets.w = own_target;
    }
    float target = ReuseTarget(origin, normal, face, other_origin, other);
    if ((REUSE_SUSPECTS & REUSE_TEST_NEIGHBOUR_VISIBILITY) != 0u && target > 0.f) {
      const float3 to_other = EyePlace(other.hit) - origin;
      if (SampleHidden(origin, face, EyePlace(other.hit), other.hit_normal, normalize(to_other), VisibilityReach(length(to_other), SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET)) target = 0.f;
    }
    merged |= 1u << neighbour;
    if (pairwise) {
      if (!ShiftCut(jacobian, jacobian_cut)) pair_targets.y = target * jacobian;
      ++streamed;
      PairwiseMerge(combined, canonical_share, other, pair_targets, (float)neighbours, own.count, random);
    } else if (Merge(combined, other, target * other.weight * other.count * jacobian, random)) {
      chosen = neighbour;
#if defined(UNIFIED_RTXDI_SPATIAL_FEEDBACK) && defined(RESERVOIR_AGE)
      chosen_age = other.age;
#endif
    }
#if defined(UNIFIED_PT) && (defined(UNIFIED_CW_V) || defined(UNIFIED_CW_0))
    if (colour_weights) colour_sum += ColourShare(origin, face, other, target * other.weight * other.count * jacobian);
#endif
  }
  const float target = pairwise ? 0.f : ReuseTarget(origin, normal, face, combined);
  if (pairwise) {
    PairwiseFinish(combined, own, own_target, canonical_share, streamed, Random(uint4(id, frame, DIM_REUSE_OWN + 1u)),
                   origin, normal, face);
  } else if ((REUSE_SUSPECTS & (REUSE_BIAS_BASIC | REUSE_BIAS_RAYTRACED)) == 0u || !(target > 0.f)) {
    Finish(combined, target);
  } else {
    // G1 (RTXDI's GI bias correction, our Jacobian rule): W = the weights' sum x p_chosen / (target x the sum of M_k p_k),
    // p_k the chosen sample's target at each merged texel (moved there as the merge moved it here), 0 where that texel
    // could not have made it: our 0.1-10 Jacobian cut from here to there (not in the mode's Basic: RTXDI's form, below),
    // and with Raytraced where it does not see it.
    float chosen_target = target;
    float targets = target * own.count;
    [loop]
    for (uint neighbour = 0u; neighbour < neighbours; ++neighbour) {
      if ((merged & (1u << neighbour)) == 0u) continue;
      const uint2 texel = uint2(ReuseNeighbourTexel(id, neighbour));
      const uint2 other_pixel = min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
      DrawnFace other_face = DrawnFaceAt(int2(other_pixel), positions[other_pixel]);
#if defined(REUSE_LEAN)
      const float3 other_origin = NEIGHBOUR_START(positions[other_pixel].xyz);
      const float3 other_normal = LoadReceiverNormal(reuse_data[RESERVOIR_OUT], texel);
#else
      const float3 other_origin = THIS_SURFACE_ORIGIN[texel].xyz;
      const float3 other_normal = surface_normal[texel].xyz;
#endif
      Reservoir there = combined;
      float target_there = ReuseTarget(other_origin, other_normal, other_face, origin, there);
#if defined(UNIFIED_BIAS_BASIC) && !defined(UNIFIED_PT_SHIFT)
      // CONTROL_UNIFIED_GI_BASIC_DROP: RTXDI GI's p_k, the target alone (SpatialResampling.hlsli :153), 0 by the footprint.
#if !defined(CONTROL_FOOTPRINT_OFF)
      if (FootprintCut(other_origin, other_normal, origin, normal, combined)) target_there = 0.f;
#endif
#else
      float jacobian = ReuseJacobian(combined, origin, other_origin);
#if defined(UNIFIED_PT) && !defined(CONTROL_FOOTPRINT_OFF)
      if (FootprintCut(other_origin, other_normal, origin, normal, combined)) jacobian = 0.f;
#endif
#if defined(UNIFIED_PT_SHIFT)
      // ReSTIR PT's Ps: the target there x the inverse shift's J (PT\SpatialResampling.hlsli :261, :277, :284).
      target_there *= (jacobian > 0.f && jacobian < 1e30f) ? jacobian : 0.f;
#else
      // [OURS: RTXDI's Basic second walk has no Jacobian term (RTXDI-Library GI/TemporalResampling.hlsli:190,
      // SpatialResampling.hlsli:153); the cut is unmeasured alone (R-1940's Basic arm, +0.71 pp, ran with it); R-1847 /
      // R-1812 J-kept arm decides.] (the hybrid's default Basic since R-1940, and the mode's non-Basic twins)
      if (jacobian_cut && !(jacobian > 0.1f && jacobian < 10.f)) target_there = 0.f;
#endif
#endif
      if ((REUSE_SUSPECTS & REUSE_BIAS_RAYTRACED) != 0u && target_there > 0.f) {
        const float3 to_hit = EyePlace(there.hit) - other_origin;
#if defined(MUTANT_NEIGHBOUR_RAY_OWN_CARD)
        other_face.soldier = face.soldier;  // tests only
#endif
        KnowSoldier(other_face);
        if (SampleHidden(other_origin, other_face, EyePlace(there.hit), there.hit_normal, normalize(to_hit), VisibilityReach(length(to_hit), SHADE_RAY_OFFSET * UnitsPerMetre()), REUSE_RAY_OFFSET)) target_there = 0.f;
      }
      if (chosen == neighbour) chosen_target = target_there;
      targets += target_there * LoadReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], texel).count;
    }
#if defined(UNIFIED_BIAS_BASIC)
    // The product tested (RTXDI GI\Reservoir.hlsli :242, as the temporal one's): no clamp follows here.
    combined.weight = (target * targets > 0.f) ? combined.weight * chosen_target / (target * targets) : 0.f;
#else
    combined.weight = (targets > 0.f) ? combined.weight * chosen_target / (target * targets) : 0.f;
#endif
  }
#if defined(REUSE_CLAMP_TRACE)
  Reservoir spatial_clamped = combined;
  ClampWeight(spatial_clamped, origin, normal);
  const float clamp_marks = surface_normal[id].w + ((spatial_clamped.weight < combined.weight) ? 2.f : 0.f);
#endif
  if ((REUSE_SUSPECTS & REUSE_TEST_SPATIAL_CLAMP) != 0u) ClampWeight(combined, origin, normal);
#if defined(UNIFIED_RTXDI_SPATIAL_FEEDBACK)
  // R-1849 arm 3: the result (W, the merged M, its light already moved to this receiver) is the next frame's history,
  // for this texel's receiver normal (RTXDI_StoreGIReservoir in the spatial pass, Source\ReSTIRGI.cpp :207-213).
#if defined(RESERVOIR_AGE)
  combined.age = chosen_age;
#endif
  StoreReservoir(reuse_samples[RESERVOIR_HISTORY], reuse_data[RESERVOIR_HISTORY], id, combined, normal);
#endif
#endif
  // The chosen surface in view of this one (no light through walls); the integrand over its density.
  const float3 to_hit = EyePlace(combined.hit) - origin;
  const float hit_distance = length(to_hit);
#if defined(TORCHES_IN_BOUNCE)
  // Torch and Fire Light in the Light Bounce (helper111; 2: the local lights' light alone, a measurement) and Torch and
  // Fire Shadows from the Light Bounce (3), only in this build (rt_reuse_lights: every other is helper110's to the byte):
  // one of the first BOUNCE_LIGHTS local lights a texel each frame, picked by the light it would give unshadowed, apart
  // from the reservoir (in it the sun's bounce outweighed the torches: their samples seldom chosen). Each candidate is a
  // point of its light's sphere (light_size: the helper sets it under Ray Reconstruction and for real torches), and the
  // light, the pick and the shadow ray are all of that point [NV: RTXDI-Library DI\InitialSampling.hlsli:272-284, a point and a
  // number a candidate; RTXPT PathTracer\PathTracerNEE.hlsli:118-122] (the game's light stays its shader's, the
  // centre's, as HitTorchLight's); the ray stops short of its lamp.
  const uint lights_mode = lights_in_bounce & LIGHTS_MODE;
  float3 arriving = ((path_flags & PATH_SKY_APART) != 0u && (reuse_tests & REUSE_TEST_NO_SKY) == 0u && lights_mode != 2u) ? bounce[id].rgb : 0.f;
  if (lights_mode != 2u && combined.weight > 0.f && hit_distance > 1e-3f && !UnderFace(face, to_hit)
      && !SampleHidden(origin, face, EyePlace(combined.hit), combined.hit_normal, to_hit / hit_distance, VisibilityReach(hit_distance, SHADE_RAY_OFFSET * UnitsPerMetre()), SHADE_RAY_OFFSET)) {
    // The haze and the smoke of its way are in it (PathTraceTexel).
    arriving += combined.light * (max(dot(normal, to_hit / hit_distance), 0.f) / 3.14159265f) * combined.weight;
  }
  float total = 0.f;  // the lights' unshadowed light here (luminance)
  bool lit = false;
  if (lights_mode != 0u && (path_flags & PATH_LOCAL_LIGHTS) != 0u) {
    float3 picked_light = 0.f;
    float3 toward_lamp = 0.f;
    float3 lamp_point = 0.f;
    float lamp_distance = 0.f;
    uint picked = 0u;
    [loop]
    for (uint index = 0u; index < min(light_count, BOUNCE_LIGHTS); ++index) {
      const uint4 lanes = uint4(id, frame, DIM_REUSE_LIGHT + index * 3u);
      // The game's light is the same for every point of its sphere: its point is made for the picked one alone, below.
      float3 light_point = lights[index].xyz;
      if (LightReal(index)) {
        float chance;
        light_point = LightPoint(origin, light_point, light_size, float2(Random(lanes), Random(lanes + uint4(0u, 0u, 0u, 1u))), true, chance);
      }
      float3 direction;
      float light_distance;
      const float3 here = LightArriving(index, origin, normal, light_point, direction, light_distance);
      const float weight = Luminance(here);
      if (!(weight > 0.f) || UnderFace(face, direction)) continue;
      total += weight;
      if (Random(lanes + uint4(0u, 0u, 0u, 2u)) * total < weight) {
        picked_light = here;
        toward_lamp = direction;
        lamp_distance = light_distance;
        lamp_point = light_point;
        picked = index;
      }
    }
    if (total > 0.f) {
      if (!LightReal(picked)) {
        const uint4 lanes = uint4(id, frame, DIM_REUSE_LIGHT + picked * 3u);
        float chance;
        lamp_point = LightPoint(origin, lights[picked].xyz, light_size, float2(Random(lanes), Random(lanes + uint4(0u, 0u, 0u, 1u))), false, chance);
        const float3 to_point = lamp_point - origin;
        lamp_distance = length(to_point);
        toward_lamp = to_point / max(lamp_distance, 1e-6f);
      }
      const bool lamp_under = UnderFace(face, toward_lamp);
      const float3 lamp_start = RayStart(origin, face, toward_lamp);
      if (any(face.normal != 0.f)) {  // aimed again from where the ray leaves
        toward_lamp = lamp_point - lamp_start;
        lamp_distance = length(toward_lamp);
        toward_lamp /= max(lamp_distance, 1e-6f);
      }
      // A lamp point within LIGHT_RAY_FLOOR of the origin (or a NaN distance) gets no ray and is lit, the rule of
      // rt_lights' reach test (rt_lights.cs_6_5.hlsl:85) and DiVisible (rt_di_surface.hlsli); CONTROL_LAMP_FLOOR_UNLIT:
      // unlit there, as before (LAMP 1 MM RULE).
#if defined(CONTROL_LAMP_FLOOR_UNLIT)
      lit = !lamp_under && lamp_distance > LIGHT_CENTRE_FLOOR && LightReaches(lamp_start, toward_lamp, lamp_distance, RayBegin(face, SHADE_RAY_OFFSET));
#else
      lit = !lamp_under && (!(lamp_distance > LIGHT_RAY_FLOOR) || LightReaches(lamp_start, toward_lamp, lamp_distance, RayBegin(face, SHADE_RAY_OFFSET)));
#endif
      // Its light over its odds (its luminance over the sum), and what the fog leaves of it; the ratio corrects the game's own
      // shadows, which know no fog.
      if (lit && lights_mode != LIGHTS_RATIO_MODE) {
        arriving += picked_light * (total / Luminance(picked_light) * TorchFogLeft(LightReal(picked), origin + toward_lamp * lamp_distance, origin));
      }
    }
  }
  if (lights_mode == LIGHTS_RATIO_MODE) {
    // The shadow ratio's sums (the lights' light here, shadowed by the picked one's ray, and unshadowed) kept over frames at
    // the surface last frame's texel showed; while the camera moves only a few (each frame's read of the nearest texel
    // smears the history: at Half a moving view trailed by 2.3 times the still one's error, the scorer's torch feature).
    const uint written = ((lights_in_bounce & LIGHTS_RATIO_SET) != 0u) ? 1u : 0u;
    float4 kept = 0.f;
    uint2 previous_pixel;
    if ((lights_in_bounce & LIGHTS_RATIO_VALID) != 0u && SeenLastFrame(position.xyz, previous_pixel)) {
      // That texel's own surface, its middle pixel's (TexelSurface): SeenLastFrame asked the reprojected pixel, which may lie across an edge.
      const uint2 previous_texel = min(previous_pixel / bounce_scale, uint2(bounce_width, bounce_height) - 1u);
      if (HistoryDepthMatches(KeptPosition(min(previous_texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)), position.xyz)) {
        kept = light_ratio[1u - written][previous_texel];
      }
    }
    const float most_frames = ((lights_in_bounce & LIGHTS_RATIO_FOLLOW) != 0u) ? RATIO_FRAMES_MOVING / (float)min(bounce_scale, 2u) : RATIO_FRAMES;
    const float frames = min(kept.z + 1.f, most_frames);
    light_ratio[written][id] = StoredHalf(float4(lerp(kept.xy, float2(lit ? total : 0.f, total), 1.f / frames), frames, position.w));
  }
#else
  float3 arriving = ((path_flags & PATH_SKY_APART) != 0u && (reuse_tests & REUSE_TEST_NO_SKY) == 0u) ? bounce[id].rgb : 0.f;
#if defined(UNIFIED_PT) && (defined(UNIFIED_CW_V) || defined(UNIFIED_CW_0)) && !defined(REUSE_RTXDI)
  if (colour_weights) {
    if (combined.count > 0.f) arriving += colour_sum / combined.count;
  } else
#endif
  if (combined.weight > 0.f && hit_distance > 1e-3f && !UnderFace(face, to_hit)
      && !SampleHidden(origin, face, EyePlace(combined.hit), combined.hit_normal, to_hit / hit_distance, VisibilityReach(hit_distance, SHADE_RAY_OFFSET * UnitsPerMetre()), SHADE_RAY_OFFSET)) {
#if defined(UNIFIED_PT)
    // The unified mode's reservoirs hold the light clear: this way's haze. A sky's sample (no normal) has the game's fog in it already.
    arriving += (any(combined.hit_normal != 0.f) ? ThroughFog(combined.light, origin, origin + to_hit) : combined.light)
                * (max(dot(normal, to_hit / hit_distance), 0.f) / 3.14159265f) * combined.weight;
#else
    // The light as its way brought it, haze and smoke in it: nothing is laid on again [NV: RTX Remix restir_gi_final_shading.comp.slang:279-285].
    arriving += combined.light * (max(dot(normal, to_hit / hit_distance), 0.f) / 3.14159265f) * combined.weight;
#endif
  }
#endif
#if defined(REUSE_CLAMP_TRACE)
  bounce[id] = float4(arriving, clamp_marks);
#elif defined(REUSE_HISTORY_TRACE)
  bounce[id] = float4(arriving, surface_normal[id].w);
#elif defined(UNIFIED_PT) && defined(LAB_BOUNCE_STORE_NEAREST)
  // Tests only (the mode's reference builds, fx12p R3 option A): the bounce's typed RGBA16F store rounds toward zero (D3D11
  // FS 3.2.2; StoredHalf's note), ~half an f16 ULP under a furnace's closed form; this store rounds to the nearest half,
  // so a K run reads the estimator, not the store. Every arm of a run takes it or none does.
  bounce[id] = StoredHalf(float4(arriving, camera_distance));
#elif defined(UNIFIED_PT)
  bounce[id] = float4(arriving, camera_distance);
#else
  bounce[id] = float4(arriving, distance(position.xyz, Camera()));
#endif
#if defined(CONTROL_NRD_CHOSEN_HIT)
#if defined(NRD_HIT_CLAMP)
  if ((path_flags & PATH_NRD) != 0u) {
    nrd_hit_distance[id] = ReblurCompressed((combined.weight > 0.f) ? hit_distance : 1e30f, ReblurRequestHitNormalization(position.xyz, view_projection[3]));
  }
#else
  if ((path_flags & PATH_NRD) != 0u) nrd_hit_distance[id] = (combined.weight > 0.f) ? hit_distance : bounce_range;
#endif
#endif
#if defined(NRD_HIT_TRACE)
  bounce[id].w = nrd_hit_distance[id];
#endif
}

#if defined(SMOKE_LIT)
// The same for something that covers `density` of what lies behind it, `light_there` weighed by it already.
float3 ThroughFogOver(float3 light_there, float density, float3 origin, float3 place) {
  const FogOnWay fog = FogBetween(origin, place, true);
  return light_there * fog.left + fog.light * density;
}
#include "./rt_smoke_lit.hlsli"
#endif

// A GGX microfacet normal seen from `view` (in the basis of the surface normal: z up) for roughness `alpha` (visible
// normals, Dupuy and Benyoub 2023's spherical caps), the cap's bottom at -cap_k x its top's height: 1 the whole cap, Eto and
// Tokuyoshi 2023's k (their Eq. 5) the bounded one, NVIDIA's default [NV: RTXPT Rtxpt\Shaders\PathTracer\BSDFs\BxDF.hlsli:37-43,
// Microfacet.hlsli:185-207 sampleGGX_BVNDF], which leaves out only normals whose reflections fall below the horizon.
float3 GgxVisibleNormal(float3 view, float alpha, float u, float v, float cap_k) {
  const float3 stretched = normalize(float3(alpha * view.xy, view.z));
  const float angle = 6.2831853f * u;
  const float bottom = cap_k * stretched.z;
  const float z = (1.f - v) * (1.f + bottom) - bottom;
  const float sin_theta = sqrt(saturate(1.f - z * z));
  const float3 cap = float3(sin_theta * cos(angle), sin_theta * sin(angle), z) + stretched;
  return normalize(float3(alpha * cap.xy, max(cap.z, 0.f)));
}

// Smith's height-correlated masking-shadowing over the view's masking (the weight of a visible-normal sample).
float GgxSampleWeight(float n_dot_v, float n_dot_l, float alpha) {
  const float alpha2 = alpha * alpha;
  const float lambda_v = n_dot_l * sqrt(alpha2 + (1.f - alpha2) * n_dot_v * n_dot_v);
  const float lambda_l = n_dot_v * sqrt(alpha2 + (1.f - alpha2) * n_dot_l * n_dot_l);
  const float g2 = 2.f * n_dot_l * n_dot_v / max(lambda_v + lambda_l, 1e-6f);
  const float g1 = 2.f * n_dot_v / max(n_dot_v + sqrt(alpha2 + (1.f - alpha2) * n_dot_v * n_dot_v), 1e-6f);
  return g2 / max(g1, 1e-6f);
}

// The mean of GgxSampleWeight over a lobe's draws, 0 below the horizon: the lobe's integral, whatever its sampler
// (rt_lobe_weight.py: 64 x 64, its corners on texel centres; at most 0.032 % off the integral, tw_lobe_weight). Four
// loads, not s0: it wraps, and a sampler's 8-bit fractions differ between GPUs. [NV: NRD-Sample TraceOpaque.cs.hlsl:792-794
// divides by the lobe's mean before the denoiser] [OURS OP-101: the integral's table, not NVIDIA's fit (NRD.hlsli:535-562), which
// is multiplied back there and not here.]
#if !defined(LOBE_SHARES)
float LobeMeanWeight(float n_dot_v, float alpha) {
  const float2 place = saturate(float2(sqrt(n_dot_v * (1.f + alpha) / (n_dot_v + alpha)), (sqrt(alpha) - 0.04f) / 0.96f)) * 63.f;
  const uint2 corner = min(uint2(place), 62u);
  const float2 part = place - float2(corner);
  return lerp(lerp(reflect_lobe_weight[corner], reflect_lobe_weight[corner + uint2(1u, 0u)], part.x),
              lerp(reflect_lobe_weight[corner + uint2(0u, 1u)], reflect_lobe_weight[corner + 1u], part.x), part.y);
}
#else
float LobeMeanWeight(float n_dot_v, float alpha) { return LobeShares(n_dot_v, alpha).x; }
#endif

// What a ray that meets nothing brings: the game's environment along it, read as its own pass reads it (ssr00_0x66006BEA /
// ssr01_0x47D75349 t4: LOD 0, no scale, y at least 0) [NV: RTXPT Rtxpt\Shaders\IntroSample\RTReflections.hlsl:96-101: a
// miss brings the environment along the ray's own direction]. Kept as a function: it names the game's read, which a shipped
// build and MUTANT_REFLECT_MIRROR_ENVIRONMENT's both take. [OURS OP-461: without the map's colour, which that pass blends in by -y, as NVIDIA's
// Donut a ground colour (donut/shaders/sky.hlsli:35-37): at most 0.45 % of the rays and 0.19 % of the light in eight takes (CONTROL_REFLECT_HORIZON).]
// In a battle of Attila as the screen shows it: the bare sky through the
// game's fog, out to the far plane, and the clouds over it, which the game draws after its fog: sky x (1 - cover) + cloud, the fog on
// the sky alone [NV: dx12_forest_ray_tracing cloud_density.h:657, haze behind the cloud alone, by the cloud's cover: there on the first
// view's part, her missed ray has none, dxvk-remix resolve.slangh:300-305 dims it; the game's screen does both;
// fog_raymarch.comp.hlsl:165-171, a miss is marched to the far plane]. The game's cube is sky x (1 - cover) + cloud already, its a the
// 1 - cover, fog_sky the bare sky: so only what the fog changes on the bare sky is added.
// a 0 (rt_environment_copy.cs_5_0.hlsl: the cover is not known; the campaign map, whose cube is a picture) and no fog: the cube, bit
// for bit. Warhammer III's form: the cube too. The matte sky light: NVIDIA's map holds the same fog, from one fixed place and for the way
// alone (rt_env_bake.hlsl FirstMips); the game's own ambient has none.
float3 SkyThroughFog(float3 start, float3 direction, bool seen) {
  const float3 upward = float3(direction.x, max(direction.y, 0.f), direction.z);
  const float4 sky = environment.SampleLevel(alpha_sampler, upward, 0.f);
  if (sky.a == 0.f || (path_flags & PATH_REFLECT_FOG) == 0u || sun[uint2(LEG_FOG_TEXEL, 0)].w != 0.f) return sky.rgb;
  const FogOnWay fog = FogBetween(start, start + direction * SKY_FOG_DISTANCE, seen);
  return BATTLE_SKY_OF(sky, fog.light, fog.left, fog_sky.SampleLevel(alpha_sampler, float4(upward, 0.f), 0.f));
}

#if defined(REFLECT_WHOLE_FORM)
// The sun texture's: the colour of the ground under the horizon, w 1 where this frame's is there (rt_ground.cs_5_0.hlsl).
static const uint GROUND_COLOUR_TEXEL = 14u;
// That sky for a way nobody traces, with the ground in it below the horizon as the game mixes it into its reflections
// (shaders/ssr01_0x47D75349.ps_5_0.hlsl) [NV: Donut sky.hlsli:35-37, a ground colour in the sky] [OURS OP-661: the map's mean colour, not
// the pixel's own place]. A ray that met nothing met no ground: its light is SkyThroughFog's.
float3 SkyOverGround(float3 start, float3 direction) {
  const float4 ground = sun[uint2(GROUND_COLOUR_TEXEL, 0)];
  if (ground.w == 0.f || direction.y >= 0.f) return SkyThroughFog(start, direction, true);
  return lerp(SkyThroughFog(start, normalize(float3(direction.x, 1e-4f, direction.z)), true), ground.rgb, saturate(-direction.y));
}
#endif

// The sky that the shine sends on in ReSTIR PT, a first surface's and a hit's alike: the one line a row for NVIDIA's one sky changes (R-2383).
#define PT_SHINE_SKY(start, direction, seen) SkyThroughFog(start, direction, seen)
#if defined(RT_HIT_MATERIALS)
// The sky along `direction` from `start` as a hit's material sends it on (SlotValue's units): `dome` by its matte lobe, the shine's sky by its shine.
float3 SlotSky(MaterialSlot slot, float3 view, float3 start, float3 direction, float3 dome) {
  float3 matte;
  float3 shine;
  SlotParts(slot, view, direction, matte, shine);
#if defined(MUTANT_SLOT_SKY_DOME)
  return (matte + shine) * dome;  // tests only
#else
  return (slot.matte < 1.f) ? ((matte * dome) + (shine * PT_SHINE_SKY(start, direction, false))) : (matte * dome);
#endif
}
#endif

// The specular occlusion into the output of the texture's own format: R8_UNORM at u21, and in the whole form's builds
// R16_FLOAT at u96 (only a host with the environment makes it so: rt_d3d12.hpp runs rt_reflect_filter_whole there). The
// other is a null view: a store to it goes nowhere.
void StoreOpen(uint2 id, float open) {
  specular_occlusion[id] = open;
#if defined(REFLECT_WHOLE_FORM)
  specular_open[id] = StoredHalf(open.xxxx).x;
#endif
}

// NVIDIA MathLib's Sequence::Weyl2D [NV: ml.hlsli:1715-1716].
float2 WeylPoint(float2 start, uint index) {
  return frac(start + float2(float(index * 12664745u), float(index * 9560333u)) / 16777216.f);
}

// A lobe sample's pair for NRD's specular occlusion: blue noise, "a must for REBLUR-based Ambient and Specular Occlusion
// denoisers" [NV: NRD README.md:909], in NRD-Sample's form: 8 frames for occlusion, the pixel moved by the bounce (1), the
// screen-constant shifts of its specular path (the even ones) [NV: RaytracingShared.hlsli:795-812, TraceOpaque.cs.hlsl:730,
// :737], from the texture's slices 4 to 11 (rt_nrd_blue_noise.hlsli); without it (null) `white`.
float2 OcclusionNoise(uint2 pixel, uint sample, float2 white) {
  uint mask_width, mask_height, mask_slices;
  sun_blue_noise.GetDimensions(mask_width, mask_height, mask_slices);
  if (mask_width == 0u) return white;
#if defined(NOISE_SEED_TERM)
  const uint3 texel = uint3((pixel + 1u + noise_seed * uint2(37u, 61u)) & 127u, 4u + ((frame + noise_seed) & 7u));
#else
  const uint3 texel = uint3((pixel + 1u) & 127u, 4u + (frame & 7u));
#endif
  return frac(sun_blue_noise[texel] * (255.f / 256.f) + (0.5f / 256.f) + WeylPoint(rsqrt(float2(5.f, 7.f)), 2u * sample)
              + WeylPoint(rsqrt(float2(11.f, 13.f)), 1u));
}

// The density of a reflected direction under visible-normal sampling (GgxVisibleNormal, then reflected): G1(v) D(h) /
// (4 n.v).
float GgxReflectionDensity(float n_dot_v, float n_dot_h, float alpha) {
  const float alpha2 = alpha * alpha;
  const float denominator = n_dot_h * n_dot_h * (alpha2 - 1.f) + 1.f;
  // No floor: the denominator is at least alpha^2 [NV: RTXPT Rtxpt\Shaders\PathTracer\BSDFs\Microfacet.hlsli evalNdfGGX]; one of
  // 1e-8 cut the peak below alpha 0.0075 (at 0.0064 to 53 %).
  const float d = alpha2 / (3.14159265f * denominator * denominator);
  const float g1 = 2.f * n_dot_v / max(n_dot_v + sqrt(alpha2 + (1.f - alpha2) * n_dot_v * n_dot_v), 1e-6f);
  return g1 * d / max(4.f * n_dot_v, 1e-6f);
}

// A reflected direction of a pixel's GGX lobe (`basis`: Basis(normal); `view_local`: the view in it; `cap_k`:
// GgxVisibleNormal's).
float3 GgxDirection(float3x3 basis, float3 view, float3 view_local, float alpha, float2 random, float cap_k) {
  return reflect(-view, mul(GgxVisibleNormal(view_local, alpha, random.x, random.y, cap_k), basis));
}

// A shading normal facing away from the view (a normal map's at grazing water, the screen's sides), or grazing it, turned
// toward the view in the plane of both, just far enough for n.v = BACK_FACING_COSINE (X48): the lobe's sampler (visible
// normals) needs the view above it, and today's clamp of n.v alone kept the view's other components, a view vector that is
// neither the real one nor unit. src: RTXPT ShadingData.hlsli:196-227 (AdjustShadingNormalAndComputeTangentSpace: the
// normal pulled toward V; its Falcor branch blends it toward the face normal), pbrt-v4 scattering.h:166. ours: the form
// (the shortest turn, not RTXPT's N + t V; no code copied) and its floor, the old clamp's 1e-3, so every pixel at n.v >=
// 1e-3 keeps today's lobe. RTXPT starts at 0.05 (Rtxpt/Shaders/PathTracer/Surface/ShadingData.hlsli:222-224, its k):
// Grazing-Angle Reflections (Experimental, dlaa_bridge.h RT_REFLECTION_GRAZE) is that floor, the reflection builds' _graze
// twins (build.ps1: -D BACK_FACING_COSINE=0.05f); the default builds stay today's to the byte. CONTROL_N_DOT_V_CLAMP:
// today's. A control helper may set it for every build (RENODX_TW_CONTROL_DEFINES; a #define, so a -D can).
#if !defined(BACK_FACING_COSINE)
#define BACK_FACING_COSINE 1e-3f
#endif
float3 ViewFacingNormal(float3 normal, float3 view) {
#if defined(CONTROL_N_DOT_V_CLAMP)
  return normal;
#else
  const float n_dot_v = dot(normal, view);
  if (n_dot_v >= BACK_FACING_COSINE) return normal;
  const float3 across = normal - n_dot_v * view;  // the normal's part across the view
  const float across_length = length(across);
  // A normal straight away from the view has no turn of its own: the view's (an exact limit, never met in a frame).
  if (!(across_length > 1.0001903e-6f)) return view;
  return BACK_FACING_COSINE * view + sqrt(1.f - BACK_FACING_COSINE * BACK_FACING_COSINE) * (across / across_length);
#endif
}

// The lobe about `normal` seen from `view`. `bounded`: the bounded cap, else the whole one.
ShineLobe ShineLobeOf(float3 normal, float3 view, float alpha, bool bounded) {
  ShineLobe lobe;
  lobe.basis = Basis(normal);
  const float n_dot_v = max(dot(normal, view), BACK_FACING_COSINE);  // the clamp: CONTROL_N_DOT_V_CLAMP's alone
  lobe.view = float3(dot(view, lobe.basis[0]), dot(view, lobe.basis[1]), n_dot_v);
  lobe.cap_k = 1.f;
  lobe.cap_share = 1.f;
  if (bounded) {
    const float a2 = saturate(alpha) * saturate(alpha);
    const float s = 1.f + length(lobe.view.xy);  // [NV: Microfacet.hlsli:117-121, Eq. 5 and 6; sgn omitted for a <= 1]
    lobe.cap_k = (1.f - a2) * s * s / (s * s + a2 * n_dot_v * n_dot_v);
    const float t = length(float3(alpha * lobe.view.xy, n_dot_v));
    lobe.cap_share = (lobe.cap_k * n_dot_v + t) / (n_dot_v + t);
  }
  return lobe;
}

#if defined(SHINE_FROM_BOUNCE)
// The shine of `pixel` as its Light Bounce ray serves it (ReflectPixel's lobe: its words, this pass's guides). Not asked: water, mirrors and
// surfaces that do not shine, a pixel under the limit, and one whose shine's normal the bend took over 45 degrees from the matte light's,
// whose ray would miss most of the lobe: grass, a leaf from its other side (not a sheet: its light has both sides) [OURS OP-664: NVIDIA has one
// normal for both lobes]. A river's waves are the reflections' to know: their words are another frame's here.
BounceShine BounceShineOf(uint2 pixel, float4 position, float sheet_share) {
  BounceShine shine = (BounceShine)0;
  if (shine_kept == 0u) return shine;
  const float4 f0_texel = specular_f0_guide[pixel];
  const float4 guide = guide_normals[pixel];
  const float roughness = saturate(guide_roughness[pixel]);  // linear, its square the lobe's width: the limit comes with Squared Lobe alone
  if (f0_texel.a >= 0.5f || GuideHas(guide.a, NO_SHINE_MARK) || ReflectsAsMirror(roughness, true) || !PastShineLimit(pixel, roughness)) return shine;
  const Neighbours neighbours = LoadNeighbours(int2(pixel));
  const float3 pixel_normal = PixelNormalOf(pixel, position, guide.xyz, neighbours);
  const float3 surface_normal = SurfaceNormalOf(int2(pixel), position, neighbours);
  shine.view = normalize(Camera() - position.xyz);
  shine.plane = PlaneKnown(int2(pixel), position, surface_normal, neighbours, true) ? surface_normal : 0.f;
  const float3 normal = LobeNormal(pixel_normal, shine.plane, shine.view);
#if !defined(SHINE_DRAWN_LOBE)  // else the shine's ray starts and weighs by its own normal, whatever the matte light's is
  if (sheet_share <= 0.f && dot(normal, pixel_normal) <= 0.70710678f) return shine;
#endif
  shine.asked = true;
  shine.f0 = LobeF0(f0_texel.rgb);
  shine.alpha = ReflectAlphaOf(roughness, true);
  shine.lobe = ShineLobeOf(normal, shine.view, shine.alpha, true);
  shine.chance = ShineChance(shine.f0, shine.lobe.view.z, guide_albedo[pixel].rgb);
#if defined(SHINE_CHANCE_WHOLE)
  shine.chance = ShineChanceWhole(shine.f0, shine.alpha, shine.lobe.view.z, guide_albedo[pixel].rgb);
#endif
  shine.drew = Random(uint4(pixel, frame, DIM_SHINE_LIMIT + 1u)) < shine.chance;
#if defined(SHINE_DRAWN_LOBE)
  if (shine.drew) {
    const float4 start_place = StartPlace(position);
    const float3 leaving = any(shine.plane != 0.f) ? shine.plane : ViewFacingNormal(pixel_normal, shine.view);
    shine.origin = any(DrawnFaceAt(int2(pixel), start_place).normal != 0.f)
                       ? start_place.xyz
                       : BounceOrigin(start_place, leaving, PlanarOf(position, leaving, neighbours), view_projection[1], view_projection[3]);
  }
#endif
  return shine;
}
#endif

// A pixel's GGX lobe's density toward a point (of its reflected directions; 0: below the surface). Reflection Reuse's
// target: a sample's light (luminance) by it. The normal as the lobe's (ViewFacingNormal: a neighbour's too).
float LobeDensity(float3 receiver, float3 normal, float3 view, float alpha, float3 target) {
  normal = ViewFacingNormal(normal, view);
  const float3 direction = normalize(target - receiver);
  if (dot(normal, direction) <= 0.f) return 0.f;
  return GgxReflectionDensity(max(dot(normal, view), BACK_FACING_COSINE), saturate(dot(normal, normalize(view + direction))), alpha);
}

// Whether a pixel's reflection rays leave from facets of its river's waves (WaterFacetRay), not from the guides' one lobe.
bool FollowsWaves(uint2 pixel, float3 view) {
  return WaterLobeWords(pixel).x != 0u && view.y > 0.f;
}

// Merge for Own ReSTIR's texels: a black sample is taken while the sum is 0 [NV: RTXDI-Library GI/Reservoir.hlsli:223, 0 <= 0], so that
// a reservoir of black samples has a place, and what tests one by its place treats it as a lit one.
void MergeWithPlace(inout Reservoir reservoir, Reservoir other, float weight, float random) {
  if (reservoir.weight <= 0.f) {
    reservoir.hit = other.hit;
    reservoir.hit_normal = other.hit_normal;
  }
  Merge(reservoir, other, weight, random);
}

// The render pixel an Own ReSTIR texel stands for this frame: one of its 2 x 2, a different one each frame.
uint2 ReservoirPixel(uint2 texel) {
  return min(texel * 2u + uint2(frame & 1u, (frame >> 1) & 1u), uint2(width, height) - 1u);
}

// Own ReSTIR's reservoirs (at half the render pixels, for the lobes Reflection Reuse takes): a GGX sample of the lobe a
// frame (its target over its density: its light's luminance; the samples that met a surface only, as the reflections'
// light: the sky's is the game's), merged with last frame's at the same surface as the texel's lobe (its pixel changes
// each frame: near walls a pixel's shift moves the lobe's density at a sample far); kept with the weights' mean in
// place of W (ReflectPixel merges neighbours'). R-1536: a texel outside the band costs its roughness load and one store;
// on the sky in the band, its position load too: the position is loaded only in the band, and only the texture holding M
// is written, as the empty reservoir's (all 0). The other keeps an older frame's sample, which no reader takes at M 0:
// ReflectPixel counts a reservoir by its M (a neighbour's other fields only in its shift test, both of whose outcomes
// leave it uncounted), and the history below merges only M > 0.
void ReflectReservoirTexel(uint2 id) {
  if (any(id >= (uint2(width, height) + 1u) / 2u)) return;
  const uint set = ((path_flags & PATH_REFLECT_PARITY) != 0u) ? 1u : 0u;
  const uint2 pixel = ReservoirPixel(id);
  const float roughness = GuideRoughness(saturate(guide_roughness[pixel]));
  const float alpha = ReflectAlpha(roughness);
  float4 position = 0.f;
  // None for a river's waves: a GGX sample is not one of their rays (ReflectPixel).
  if (alpha >= REFLECT_REUSE_ALPHA && roughness <= ROUGH_LIMIT && WaterLobeWords(pixel).x == 0u) position = positions[pixel];
  if (position.w <= 0.f) {
#if RT_RESERVOIR_COMPACT
    reflect_samples[set][id] = 0u;
#else
    reflect_data[set][id] = 0u;
#endif
    return;
  }
  Reservoir reservoir = (Reservoir)0;
  const float3 view = normalize(Camera() - position.xyz);
  const float3 normal = ViewFacingNormal(PixelNormal(pixel, position), view);
  const float n_dot_v = max(dot(normal, view), BACK_FACING_COSINE);  // the clamp: CONTROL_N_DOT_V_CLAMP's alone
  const float4 start_place = StartPlace(position);
  DrawnFace face = DrawnFaceAt(int2(pixel), start_place);
  KnowSoldier(face);
  start_card = face.soldier - 1u;
  // From the drawn place itself where the draw gave it, as the short bounce's [NV: RTXDI FullSample BrdfRayTracing.hlsl:66-69].
  float3 origin = start_place.xyz;
  if (all(face.normal == 0.f)) origin = BounceOrigin(start_place, normal, Planar(int2(pixel), position, normal), view_projection[1], view_projection[3]);
  const float3x3 basis = Basis(normal);
  const float3 direction = GgxDirection(basis, view, float3(dot(view, basis[0]), dot(view, basis[1]), n_dot_v), alpha,
                                        float2(Random(uint4(pixel, frame, DIM_TEXEL_DIRECTION)), Random(uint4(pixel, frame, DIM_TEXEL_DIRECTION + 1u))),
                                        1.f);
  if (dot(normal, direction) > 0.f && !UnderTriangle(face, direction)) {
    float first_distance;
    float3 first_normal;
#if defined(PATH_CONE)
    path_start = ScreenCone(position.w, GgxReflectionDensity(n_dot_v, saturate(dot(normal, normalize(view + direction))), alpha), sqrt(alpha));
#endif
#if defined(PATH_NEEAT)
    path_place.pixel = pixel;
#endif
    const float3 sample_light = PathRadiance(origin, direction, 1.0e4f, RayBegin(face, BounceRayTMin(position.w / UnitsPerMetre())), 1.f, pixel, 32u, false, SHORT_GO_ON(false) first_distance, first_normal);
    if (first_distance < 1e29f) {
      Reservoir candidate;
      candidate.hit = GlobalPlace(origin + direction * first_distance);
      candidate.hit_normal = first_normal;
#if defined(SMOKE_LIT)
      // As it reaches the texel: the fog and the smoke of the way are in the sample, ReflectPixel pays neither again [NV: RTX Remix
      // resolve.slangh:375, integrator_indirect.slangh:418, :1241].
      candidate.light = ThroughSmoke(ThroughFog(sample_light, origin, origin + direction * first_distance), origin, direction, first_distance);
#else
      candidate.light = sample_light;
#endif
      candidate.count = 1.f;
      candidate.weight = 0.f;
      MergeWithPlace(reservoir, candidate, Luminance(candidate.light), Random(uint4(pixel, frame, DIM_TEXEL_MERGE)));
    }
  }
  uint2 previous_pixel;
  if ((path_flags & PATH_REFLECT_OWN_HISTORY) != 0u && SeenLastFrame(position.xyz, previous_pixel)) {
    const uint2 previous_texel = min(previous_pixel / 2u, (uint2(width, height) + 1u) / 2u - 1u);
    Reservoir previous = LoadReservoir(reflect_samples[1u - set], reflect_data[1u - set], previous_texel);
    if (dot(LoadReceiverNormal(reflect_data[1u - set], previous_texel), normal) < 0.8f) previous.count = 0.f;
#if !defined(CONTROL_HISTORY_NO_DEPTH)
    // Its own surface: the pixel ReservoirPixel gave that texel last frame (frame - 1).
    const uint2 held_pixel = min(previous_texel * 2u + uint2((frame - 1u) & 1u, ((frame - 1u) >> 1) & 1u), uint2(width, height) - 1u);
    if (!HistoryDepthMatches(KeptPosition(held_pixel), position.xyz)) previous.count = 0.f;
#endif
    float invalidity = 0.f;
    // R-1847: REUSE_TEST_NO_VALIDATE (the host's RT_RESTIR_HISTORY_RTXDI row) skips this Validate too, as the bounce's.
    // [REF RTXDI GI/TemporalResampling.hlsli:171, GI/Reservoir.hlsli:229: RTXDI's history is not re-traced]
    // CONTROL_REFLECT_VALIDATE_UNGATED (tests): the form before, the hybrid's byte proof (build_all's H').
#if defined(CONTROL_REFLECT_VALIDATE_UNGATED)
    if (previous.count > 0.f && previous.weight > 0.f && frame % REUSE_VALIDATION_PERIOD == 0u) invalidity = Validate(previous, origin, face, false);
#else
    if (previous.count > 0.f && previous.weight > 0.f && frame % REUSE_VALIDATION_PERIOD == 0u && (reuse_tests & REUSE_TEST_NO_VALIDATE) == 0u) {
      invalidity = Validate(previous, origin, face, false);
    }
#endif
    previous.count = min(previous.count, exp2(log2(REUSE_HISTORY) * (1.f - invalidity)));
    if (previous.count > 0.f && LobeDensity(origin, normal, view, alpha, EyePlace(previous.hit)) > 0.f) {
      MergeWithPlace(reservoir, previous, previous.weight * previous.count, Random(uint4(pixel, frame, DIM_TEXEL_MERGE + 1u)));
    }
  }
  reservoir.weight = (reservoir.count > 0.f) ? reservoir.weight / reservoir.count : 0.f;
  StoreReservoir(reflect_samples[set], reflect_data[set], id, reservoir, normal);
}

// Reflections and specular occlusion of a render pixel (accumulated by world position).
void ReflectPixel(uint2 id) {
  if (id.x >= width || id.y >= height) return;
#if !defined(UNIFIED_PT)
  // Until the water's own pass (step W): the paths' pixels are done, the sky's too; the water's mark is specular_f0's alpha.
  if (REFLECT_WHOLE_BUILD && (lights_in_bounce & LIGHTS_SHINE_IN_PATHS) != 0u && specular_f0_guide[id].a < 0.5f) return;
#endif
  // Its screen loads at once (LoadNeighbours).
  const float4 position = positions[id];
  const float3 guide = GuideNormal(id);
  const float raw_roughness = ((path_flags & PATH_GUIDES) != 0u) ? guide_roughness[id] : 0.f;
  const Neighbours neighbours = LoadNeighbours(int2(id));
  const bool whole_outputs = REFLECT_WHOLE_BUILD && (path_flags & PATH_REFLECT_WHOLE) != 0u;
  // With the game's environment (PATH_REFLECT_ENVIRONMENT; not with Own ReSTIR below, whose light is the met surfaces'
  // alone: the host) a ray that meets nothing brings it, and a pixel is the sum of weight x light over its draws x the
  // lobe's mean weight (LobeMeanWeight), its share 1 [NV: NRD-Sample TraceOpaque.cs.hlsl:792-794, RaytracingShared.hlsli
  // :958-967; RTXPT Rtxpt\Shaders\IntroSample\RTReflections.hlsl:96-114]. Not over the sum of the weights, the split's form:
  // at one ray that is the plain light, so the brightness moved with the number of rays (up to 4 % at alpha 0.04-0.1, 10 %
  // at 0.55 where bright and dark split the lobe). Without it (older hosts, no cube) the split below, as it was [OURS].
  const bool whole = REFLECT_WHOLE_BUILD && (path_flags & PATH_REFLECT_ENVIRONMENT) != 0u;
  if (position.w <= 0.f || (path_flags & PATH_GUIDES) == 0u) {
    if (whole_outputs) {
#if !defined(MUTANT_REFLECT_WHOLE_SKY)
      reflection[id] = 0.f;  // MUTANT_REFLECT_WHOLE_SKY (tests): not written, the last frame's stay in the sky
      StoreOpen(id, 1.f);
#endif
    } else {
      specular_accumulated[id] = 0.f;
      specular_meta[id] = float2(1.f, 0.f);
    }
    if ((path_flags & PATH_RAW) != 0u) specular_hit_distance[id] = SKY_HIT_DISTANCE;
    if ((path_flags & PATH_NRD) != 0u) nrd_reflection[id] = float4(0.f, 0.f, 0.f, SKY_HIT_DISTANCE);
    return;
  }
  // Whole, a pixel whose material does not shine (the add-on's NO_SHINE_MARK; below it NRD's ids, 0 from hosts without them, -1 on water) gets no ray:
  // its light is multiplied by 0. Share 1: neither the game's environment nor its blur shows; the denoisers leave it out.
#if defined(CONTROL_REFLECT_MARK_ONE)
  if (whole && guide_normals[id].a >= 1.f) {  // tests: NRD's ids taken for the mark (grass, leaves, cloth, soldiers without a ray)
#else
  if (whole && GuideHas(guide_normals[id].a, NO_SHINE_MARK)) {
#endif
    if (whole_outputs) {
      reflection[id] = float4(0.f, 0.f, 0.f, 1.f);
      StoreOpen(id, 1.f);
    } else {
      specular_accumulated[id] = 0.f;
      specular_meta[id] = float2(1.f, 0.f);
    }
    if ((path_flags & PATH_RAW) != 0u) specular_hit_distance[id] = 0.f;
#if defined(CONTROL_REFLECT_MARK_IN_NRD)
    if ((path_flags & PATH_NRD) != 0u) nrd_reflection[id] = 0.f;  // tests: left in the denoiser's input, dark beside its neighbours
#else
    if ((path_flags & PATH_NRD) != 0u) nrd_reflection[id] = float4(0.f, 0.f, 0.f, -1.f);
#endif
    return;
  }
  const float3 view = normalize(Camera() - position.xyz);
  const float3 pixel_normal = PixelNormalOf(id, position, guide, neighbours);
  const float3 facing_normal = ViewFacingNormal(pixel_normal, view);
  const float3 surface_normal = SurfaceNormalOf(int2(id), position, neighbours);
  // Only where the plane is a real one: the draw's own, or the depth's where its neighbours lie on it: at concave corners a ray toward the wall folded off a mixed normal came back open
  // (the reference: concave edges 1.35x its open share, traced reflections leaking at the bases of walls; ATN's debug36).
  const bool fold = PlaneKnown(int2(id), position, surface_normal, neighbours, whole);
  // Whole, the lobe's normal is bent until its mirror leaves the plane (rt_lobe_normal.hlsli); the ray still starts along the
  // surface's own, never the repaired one [NV: RTXPT ShadingData.hlsli:129-135 faceNCorrected].
  const float3 plane = fold ? surface_normal : 0.f;
#if defined(CONTROL_REFLECT_FOLD)
  const float3 normal = facing_normal;  // tests: neither bend nor pull, and a draw under the plane folded back up, as before
  const bool plane_ends = false;
#else
  const float3 normal = whole ? LobeNormal(pixel_normal, plane, view) : facing_normal;
  const bool plane_ends = whole;
#endif
  const float3 leaving = (whole && fold) ? plane : facing_normal;
  const float n_dot_v = max(dot(normal, view), BACK_FACING_COSINE);  // the clamp: CONTROL_N_DOT_V_CLAMP's alone
  const float4 start_place = StartPlace(position);
  // A river's waves (Far Water From Waves): the rays leave the level water, each off a facet of its own (WaterFacetRay). `normal` and the GGX lobe
  // are not theirs: no reuse asks that lobe's density for such a pixel, and `alpha` only says how long its history and how wide its filter is.
  const bool waves = FollowsWaves(id, view);
  DrawnFace face = NO_DRAWN_FACE;
  // Elsewhere from the drawn place itself where the draw gave it, as the short bounce's [NV: RTXDI FullSample BrdfRayTracing.hlsl:66-69].
  float3 origin = start_place.xyz;
  if (waves) {
    origin = BounceOrigin(start_place, float3(0.f, 1.f, 0.f), true, view_projection[1], view_projection[3]);
  } else {
    face = DrawnFaceAt(int2(id), start_place);
    if (all(face.normal == 0.f)) origin = BounceOrigin(start_place, leaving, PlanarOf(position, leaving, neighbours), view_projection[1], view_projection[3]);
  }
  KnowSoldier(face);
  start_card = face.soldier - 1u;  // his rays pass over his own card
  const float ray_begin = RayBegin(face, BounceRayTMin(position.w / UnitsPerMetre()));
  const float roughness = GuideRoughness(saturate(raw_roughness));
  const float alpha = waves ? (raw_roughness * raw_roughness) : ReflectAlpha(roughness);
  const bool mirror = !waves && ReflectsMirror(roughness);
  // NVIDIA's material on the light: each ray's Fresnel at its half vector, the lobe's own loss kept, then her many bounces [NV: RTXPT
  // Rtxpt\Shaders\IntroSample\RTReflections.hlsl:67, :101-109; the many bounces her path tracer's, BxDF.hlsli:251-271, :305-307, as in every other
  // part of ours, not her teaching sample's, DeferredLightingCombine.hlsl:93-104]. Without it the light is over the lobe's mean weight and
  // the game's blur multiplies the game's strength on.
#if defined(REFLECT_WHOLE_FORM)
  const float4 f0_texel = specular_f0_guide[id];
  const bool material = whole && (path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f;
  const float3 f0 = LobeF0(f0_texel.rgb);
#else
  const bool material = false;
  const float3 f0 = 0.f;
#endif
  // Whole, a ray at every roughness [NV: RTXPT RTReflections.hlsl:27-78], up to the player's limit: past it the sky along the drawn direction x
  // whether one ray round the normal gets out, her form without reflection rays [NV: RTXPT IntroSample/RTAOTrace.hlsl:63-93,
  // DeferredLightingCombine.hlsl:75-91]. Water, its waves and mirrors keep their rays. The guide holds the linear roughness itself (Squared Lobe).
  const bool traced = (path_flags & PATH_REFLECTIONS) != 0u && (whole || waves || roughness <= ROUGH_LIMIT);
#if defined(REFLECT_WHOLE_FORM)
  // Where the Light Bounce's ray served the shine, that word says so, not the number asked again: water and decals are drawn between the two
  // passes and give a pixel another roughness.
  const bool served = shine_kept != 0u && traced && material && !waves && !mirror && shine_sample[id].y != 0u;
  const bool past = !served && whole && traced && !waves && !mirror && f0_texel.a < 0.5f && PastShineLimit(id, saturate(raw_roughness));
#else
  const bool served = false;
  const bool past = false;
#endif
  const bool occlusion = (path_flags & PATH_SPECULAR_OCCLUSION) != 0u && !traced;
#if defined(REFLECT_ONE_SAMPLE)
  // Its build for a request of one sample a pixel (rt_reflect_one): the loop's sums and the lobe's basis are not kept across
  // the sample's path, and the pass fits the registers (the general build spilled them to local memory at 4K).
  const uint samples = 1u;
#else
  const uint samples = mirror ? 1u : max(path_samples, 1u);
#endif
  // A request without history (PATH_REFLECT_WHOLE) or with the environment draws as NVIDIA does: the bounded cap
  // (GgxVisibleNormal), one draw a sample, a draw still below the horizon counted with nothing [NV: RTXPT
  // Rtxpt\Shaders\PathTracer\BSDFs\BxDF.hlsli:340-356 `return false`; NRD-Sample RaytracingShared.hlsli:913, NoL 0], each kept
  // one weighed by the bounded cap's own density: G2 / G1 x cap_share, the bounded cap's share of the whole one, (k n.v + t)
  // / (n.v + t) [NV: Microfacet.hlsli:84-94 against :105-123, the two densities' ratio; BxDF.hlsli:353-354 eval / pdf].
  // Its kept draws have the whole cap's distribution above the horizon: GgxSampleWeight and the table hold. Hosts without
  // either keep the whole cap and its two redraws below, byte for byte (the lane's bar B4: their pictures stay until their
  // own row) [OURS until R-2369: the old hosts move to the bounded cap in the add-on's round, W4].
  const bool bounded = whole_outputs || whole;
#if defined(REFLECT_WHOLE_FORM)
  const ShineLobe drawn = ShineLobeOf(normal, view, alpha, bounded && !mirror);
  const float3x3 basis = drawn.basis;
  const float3 view_local = drawn.view;
  const float cap_k = drawn.cap_k;
  const float cap_share = drawn.cap_share;
#else
  // ShineLobeOf's words: through the function dxc gives these builds other bytes.
  const float3x3 basis = Basis(normal);
  const float3 view_local = float3(dot(view, basis[0]), dot(view, basis[1]), n_dot_v);
  float cap_k = 1.f;
  float cap_share = 1.f;
  if (bounded && !mirror) {
    const float a2 = saturate(alpha) * saturate(alpha);
    const float s = 1.f + length(view_local.xy);  // [NV: Microfacet.hlsli:117-121, Eq. 5 and 6; sgn omitted for a <= 1]
    cap_k = (1.f - a2) * s * s / (s * s + a2 * n_dot_v * n_dot_v);
    const float t = length(float3(alpha * view_local.xy, n_dot_v));
    cap_share = (cap_k * n_dot_v + t) / (n_dot_v + t);
  }
#endif
  // NRD denoises the occlusion too (REBLUR_SPECULAR_OCCLUSION, rt_nrd_front.hlsl NRD_FRONT_REFLECT_OCCLUSION): it takes
  // half its compressed hit distance, hit / (hit + range), a miss 1, the rays ended nowhere, the draws' plain mean, one below
  // the horizon 0 (a ray into the surface ends, its hit distance 0) [NV: NRD 8f54396 NRD.hlsli:800-805, README.md:365,
  // :378-379 (OCCLUSION: the mean); NRD-Sample sandbox 9262280 TraceOpaque.cs.hlsl]. Without NRD_AMBIENT in this request's
  // flags the rays are AMD FSR Ray Regeneration's: min(hit, range) / range, ended at the range.
  const bool nrd_occlusion = whole && occlusion && (path_flags & PATH_NRD) != 0u;
  // Where the game or the screen draws the reflection: the occlusion of the environment under it, one cosine-weighted ray round
  // the pixel's normal, the same at every roughness; below the surface's own plane it meets that surface [NV: RTXPT v1.9.0
  // Rtxpt/Shaders/IntroSample/RTAOTrace.hlsl:63-93, DeferredLightingCombine.hlsl:87; its reach SampleUI.h:365]. Along the
  // reflection instead, armour and walls seen from above meet their own ground and lose nearly all of it. The hosts that do not
  // ask for it keep that ray, its history and its filter until their own port.
  const bool round_normal = occlusion && !nrd_occlusion && (lights_in_bounce & LIGHTS_OCCLUSION_NORMAL) != 0u;
#if defined(MUTANT_REFLECT_OCCLUSION_SHORT)
  const bool long_history = false;  // tests: as many frames as the lobe's
#else
  const bool long_history = round_normal;
#endif
  float3 gathered = 0.f;
  float weights = 0.f;
  // Of the samples that met a surface (NRD's NRD_FrontEnd_SpecHitDistAveraging). Whole, 0 until a ray is traced: a pixel whose
  // draws all fell under its surface sent none [NV: RTXPT PathTracerBridgeDonut.hlsli:279]. CONTROL_REFLECT_HIT_SKY (tests): 65504.
#if defined(CONTROL_REFLECT_HIT_SKY)
  float nearest = SKY_HIT_DISTANCE;
#else
  float nearest = whole ? 0.f : SKY_HIT_DISTANCE;
#endif
  uint met = 0u;
#if defined(SMOKE_LIT)
  // The smoke's light on the rays that met nothing, which no reservoir holds, each by its whole weight [Lin et al. 2022 Eq. 20: what one
  // technique alone can make keeps its whole weight]. And what the smoke covers of the environment the add-on puts behind them.
  float3 smoke_sum = 0.f;
  float smoke_covers = 0.f;
#endif
  // The shares (met, open) are of the samples' G2 / G1 weights, the lobe's own (0 below the horizon: the lobe has none
  // there). Of the sample count they were the lobe's share above the horizon: an open plane's specular occlusion 0.965 to
  // 0.990 at the default lobe's rough end, 0.50 at Squared Lobe's roughness 1 head-on, and under a roof the game's sky in
  // the rest (reference suite I5, test/tw_rt_open_sky). `bounded`: every draw, after the loop x the lobe's mean weight.
  // `round_normal`: the open share is of the rays.
  float lobe = 0.f;
  float open = 0.f;
  // Reflection Reuse from ReSTIR GI (below): the draws the rays took (redraws too: the rays' light over them is the lobe's
  // integral, by Wald's identity, the scale of the reservoir's estimate; `bounded`: the weights carry cap_share, so the
  // reservoir's sample keeps the whole cap's density, LobeDensity). Its row test and the bounce texel under this pixel
  // are written where they are used: kept here, they lived across every ray's path and took registers from the whole
  // pass with the row off (R-1629 cost: Nsight, rt_reflect_omm 128 -> 168 registers a thread, +0.39 ms at 4K).
  float draws = 0.f;
  [loop]
  for (uint sample = 0u; sample < samples; ++sample) {
#if defined(REFLECT_WHOLE_FORM)
    if (served) {
      // This pixel's Light Bounce ray, its light by this lobe: D G2 F / (4 n.v) over the density the ray was drawn with, which the kept factor holds
      // [NV: RTXDI GI/FinalShading.hlsl:100-124]. No ray, no reservoir: it left this pixel this frame. The smoke and haze on a surface's light are in it.
      const uint2 kept = shine_sample[id];
      const float3 direction = OctahedralDecode(kept.x);
#if defined(SHINE_DRAWN_LOBE)
      // The shine's own light, whole, where that lobe drew the ray, else none (shine_sample).
      nearest = f16tof32((kept.y >> 16) & 0x7FFFu);  // the shine ray's own length; 0: the matte lobe drew it
      if (nearest > 0.f) {
        if (nearest < SKY_HIT_DISTANCE) {
          gathered = float3(f16tof32(kept.x), f16tof32(kept.x >> 16), f16tof32(kept.y));
#else
      const float factor = f16tof32(kept.y);
      nearest = f16tof32(kept.y >> 16);  // the shine ray's own length; 0: the matte lobe drew it
      const float n_dot_l = dot(normal, direction);
      if (n_dot_l > 0.f && dot(plane, direction) >= 0.f) {
        const float3 facet = normalize(view + direction);
        const float3 shine = (GgxReflectionDensity(n_dot_v, saturate(dot(normal, facet)), alpha) * GgxSampleWeight(n_dot_v, n_dot_l, alpha)) * MaterialShineFresnel(f0, dot(view, facet));
        if (factor > 0.f) {
          gathered = shine * factor * bounce[id].rgb;
#endif
        } else {
          // Into the open: the reflections' sky, as a missed ray's below; the matte light's is another [REF: OpenUSD UsdLux LightAPI
          // inputs:diffuse, inputs:specular: a sky a lobe, as the paths' PtSkies].
          float3 open_light = SkyThroughFog(origin, direction, true);
#if defined(PATH_FIREFLY)
#if defined(SHINE_DRAWN_LOBE)
          const float density = f16tof32(kept.y) * GgxReflectionDensity(n_dot_v, saturate(dot(normal, normalize(view + direction))), alpha) / cap_share
                                + (1.f - f16tof32(kept.y)) * SideCosine(pixel_normal, direction, SeenSheetShare(id)) / 3.14159265f;
          open_light *= FireflyShare(open_light, ScreenCone(position.w, density, sqrt(alpha), f16tof32(kept.y)).firefly_k);
#else
#if defined(SHINE_CHANCE_WHOLE)
          const float chance = ShineChanceWhole(f0, alpha, n_dot_v, guide_albedo[id].rgb);
#else
          const float chance = ShineChance(f0, n_dot_v, guide_albedo[id].rgb);
#endif
          open_light *= FireflyShare(open_light, ScreenCone(position.w, -1.f / factor, (nearest > 0.f) ? sqrt(alpha) : 1.f, (nearest > 0.f) ? chance : (1.f - chance)).firefly_k);
#endif
#endif
          float3 smoke_light = 0.f;
#if defined(SMOKE_LIT)
          if ((smoke_store & SMOKE_STORE_BOXES) != 0u) {
            open_light *= SmokeAlong(origin, direction, 1.0e4f * 1.001f, origin - direction * position.w, smoke_light, 1.f - smoothstep(0.16f, 0.2f, sqrt(alpha)));
          }
#endif
#if defined(SHINE_DRAWN_LOBE)
          gathered = (GgxSampleWeight(n_dot_v, max(dot(normal, direction), 0.f), alpha) * cap_share / f16tof32(kept.y))
                     * MaterialShineFresnel(f0, dot(view, normalize(view + direction))) * MaterialShineBounces(alpha, n_dot_v, f0) * (open_light + smoke_light);
#else
          gathered = shine * -factor * (open_light + smoke_light);
#endif
        }
      }
      draws = 1.f;
      lobe = 1.f;
      break;
    }
#endif
    // [OURS: an older host's redraw below the horizon (below) stays white noise; NVIDIA draws once, NRD-Sample
    // RaytracingShared.hlsli:844-849.]
    float2 draw = float2(Random(uint4(id, frame, DIM_GGX + sample * 2u)), Random(uint4(id, frame, DIM_GGX + sample * 2u + 1u)));
    if (nrd_occlusion) draw = OcclusionNoise(id, sample, draw);
#if defined(NRD_SAMPLER_ARMS)
    // R-1931's reflections site (rt_nrd_sampler.hlsli): under REBLUR its arm's pair for the sample's first draw, else
    // today's.
    draw = NrdLanePoint(NRD_SITE_REFLECT, 0u, (path_flags & PATH_NRD) != 0u, id, uint2(width, height), sample, samples, DIM_GGX + sample * 2u, draw);
#endif
    if (round_normal) {
      const float3 around = CosineDirection(facing_normal, draw.x, draw.y);
      draws += 1.f;
      lobe += 1.f;
      if (!(fold && dot(around, surface_normal) < 0.f) && !OCCLUDED_KIND_A_FROM(origin, around, ray_begin, reflection_range, NO_GRASS_SMOKE)) open += 1.f;
      continue;
    }
    // Read again for each sample: nothing of it lives across PathRadiance (R-1629: registers).
    const bool off_facet = FollowsWaves(id, view);
    float facet_density = 0.f;
    float3 direction;
    float n_dot_l = 1.f;
    [branch]
    if (off_facet) {
      direction = WaterFacetRay(UnpackWaterLobe(WaterLobeWords(id)), view, draw, facet_density);
    } else {
      direction = mirror ? reflect(-view, normal) : GgxDirection(basis, view, view_local, alpha, draw, cap_k);
      n_dot_l = dot(normal, direction);
    }
    draws += 1.f;
    // An older host's draw below the horizon drawn again, twice at most: the draws kept above it have the lobe's
    // distribution there, so the weighted shares stay exact (at the default lobe at most 6e-5 of the samples still below).
    [loop]
    for (uint redraw = 1u; redraw <= (bounded ? 0u : 2u) && n_dot_l <= 0.f; ++redraw) {
      direction = GgxDirection(basis, view, view_local, alpha,
                               float2(Random(uint4(id, frame, DIM_GGX + redraw * 32u + sample * 2u)),
                                      Random(uint4(id, frame, DIM_GGX + redraw * 32u + sample * 2u + 1u))),
                               1.f);
      n_dot_l = dot(normal, direction);
      draws += 1.f;
    }
    if (n_dot_l <= 0.f) continue;
    const float weight = (mirror || off_facet) ? 1.f : GgxSampleWeight(n_dot_v, n_dot_l, alpha) * cap_share;
    lobe += weight;
#if defined(PATH_CONE)
    // Its density for the cache's read gate: a mirror's widens no cone, so its ray reads no voxel there (rt_sharc_path.hlsli).
    if (off_facet) {
      path_start = ScreenCone(position.w, facet_density, sqrt(alpha));
    } else {
      path_start = ScreenCone(position.w, mirror ? 1e30f : (GgxReflectionDensity(n_dot_v, saturate(dot(normal, normalize(view + direction))), alpha) / cap_share),
                              mirror ? 0.f : sqrt(alpha));
    }
#endif
#if defined(PATH_NEEAT)
    // The path's whole throughput, the Fresnel and the many bounces in it where this request knows the material [NV: RTXPT
    // PathTracerNEE.hlsli:263-267 preScatterPath.GetThp(); PathTracer.hlsli:125; BxDF.hlsli:307, :354, a mirror's :329 without them];
    // without F0 the material's share is the composite's. It weighs the votes alone: the light takes the many bounces once, below.
    path_place.pixel = id;
    path_place.colour = weight * (material ? (MaterialShineFresnel(f0, dot(view, normalize(view + direction))) * (mirror ? 1.f : MaterialShineBounces(alpha, n_dot_v, f0))) : 1.f);
#endif
    // A normal map can turn a ray into its own surface: on waves, the more the view grazes them (the sides of the screen),
    // the riverbed under the water showed in them (ATN's debug36). Such a ray bounces off the surface, as off the next wave.
    // src: reference suite E5 names it a model term (for its `model` variant, or water reads BIAS); REF_REFLECT has no fold yet.
    // Whole, a draw under the plane counts with nothing [NV: RTXDI FullSample RAB_Surface.hlsli:316], as one under the lobe's horizon.
    // A river's facets have turned theirs up already.
    if (plane_ends && !off_facet && dot(plane, direction) < 0.f) continue;
    const bool folded = fold && !off_facet && dot(direction, surface_normal) < 0.f;
    if (fold && !off_facet) {
      direction -= 2.f * min(dot(direction, surface_normal), 0.f) * surface_normal;
    }
#if defined(REFLECT_WHOLE_FORM)
    if (past) {
      // Drawn apart from the direction, so their mean is the product of the two [NV: SampleUI.h:365 its reach]. [OURS OP-662: one direction
      // of the lobe, until the cube is filtered by roughness as hers.] No smoke on it [OURS OP-675: RTXPT's sky x occlusion has none,
      // DeferredLightingCombine.hlsl:75-91].
      const uint pair = DIM_SHINE_LIMIT + 2u + sample * 2u;
      const float3 around = CosineDirection(facing_normal, Random(uint4(id, frame, pair)), Random(uint4(id, frame, pair + 1u)));
      if (!(fold && dot(around, surface_normal) < 0.f) && !OCCLUDED_KIND_A_FROM(origin, around, ray_begin, reflection_range, NO_GRASS_SMOKE)) {
        float3 open_light = SkyOverGround(origin, direction);
#if defined(PATH_FIREFLY)
        open_light *= FireflyShare(open_light, path_start.firefly_k);  // as a missed ray's below
#endif
        gathered += (weight * (material ? MaterialShineFresnel(f0, dot(view, normalize(view + direction))) : 1.f)) * open_light;
      }
      nearest = SKY_HIT_DISTANCE;  // the light is the sky's: for NRD and FSR
      continue;
    }
#endif
    if (traced) {
      float first_distance;
      float3 first_normal;
      const float3 sample_light = PathRadiance(origin, direction, 1.0e4f, ray_begin, 1.f, id, 16u + sample, false, SHORT_GO_ON(false) first_distance, first_normal);
      const float3 material_weight = weight * (material ? MaterialShineFresnel(f0, dot(view, normalize(view + direction))) : 1.f);
      // The smoke on the way, as the Light Bounce's (PathTraceTexel).
      float3 smoke_light = 0.f;
#if defined(SMOKE_LIT)
      float smoke = 1.f;
      if ((smoke_store & SMOKE_STORE_BOXES) != 0u) {
        // A flame shows as a picture in a smooth surface, in a rough one as its torch's highlight alone [NV: Quake II RTX f2526e9
        // indirect_lighting.rgen:114-117, :243, the threshold 0.18 of global_ubo.h:77; its real mirrors, reflect_refract.rgen:516: whole].
        // Left out: her other half, a lamp's own highlight x (1 - this) (direct_lighting.rgen, path_tracer_rgen.h:823-827): the game's lamps draw
        // theirs in smooth surfaces too.
        // No light is reused where any of it is left (REFLECT_REUSE_ALPHA: 0.3 on this scale).
        // Water is a real mirror and has no lamp's highlight: a far river's roughness is its waves' width [the same line of hers].
        const float flames = waves ? 1.f : 1.f - smoothstep(0.16f, 0.2f, sqrt(alpha));
        smoke = SmokeAlong(origin, direction, min(first_distance, 1.0e4f) * 1.001f, origin - direction * position.w, smoke_light, flames);
      }
#else
      const float smoke = 1.f;
#endif
      if (first_distance < 1e29f) {
        const float3 shown_light = ThroughFog(sample_light, origin, origin + direction * first_distance) * smoke + smoke_light;
        // Reflection Reuse from ReSTIR GI: a ray the reservoir could have made (its target above 0 at the texel's rays'
        // start: ReuseTarget's, lit, above the texel's surface, within the Light Bounce's reach, which the reflections'
        // request carries in sky_range; RTXDI's Basic support test, GI/SpatialResampling.hlsli:152-170) keeps the rays'
        // share alone; the rest (past the reach, unlit, folded: the reservoir's sample is not the folded integrand's) its
        // whole weight [G22 Eq. 20: the weights sum to 1 over the techniques that make the sample]. Lit: as that target saw the light, so with the
        // smoke and the haze only where the reservoirs hold them (behind either a black hit is in them too).
        // MUTANT_REFLECT_REUSE_NO_REACH (tests): the reach left out (Fable M4's bias, the reach bar's must-fail).
        float own_share = 1.f;
        if ((path_flags & PATH_REFLECT_REUSE) != 0u && !mirror && alpha >= REFLECT_REUSE_ALPHA && !folded
            && Luminance(((path_flags & PATH_REUSE_HAZE) != 0u) ? shown_light : (((path_flags & PATH_REUSE_SMOKE) != 0u) ? sample_light * smoke + smoke_light : sample_light)) > 0.f
            && !FollowsWaves(id, view)) {
          const uint set = REUSE_SET;
          const uint2 bounce_texel = CheckerboardActive(min(id / bounce_scale, uint2(bounce_width, bounce_height) - 1u), bounce_field);
          const float4 start = THIS_SURFACE_ORIGIN[bounce_texel];
          const float3 to_point = origin + direction * first_distance - start.xyz;
          if (start.w > 0.f && dot(LoadReceiverNormal(reuse_data[RESERVOIR_OUT], bounce_texel), to_point) > 0.f
#if !defined(MUTANT_REFLECT_REUSE_NO_REACH)
              && dot(to_point, to_point) <= sky_range * sky_range
#endif
          ) {
            own_share = 1.f - REFLECT_REUSE_SHARE;
          }
        }
#if !defined(CONTROL_REFLECT_HORIZON)
        gathered += shown_light * (material_weight * own_share);
#endif
        weights += weight;
        nearest = (whole && nearest == 0.f) ? first_distance : min(nearest, first_distance);
        ++met;
      } else if (whole) {
        if (nearest == 0.f) nearest = SKY_HIT_DISTANCE;
        // Through the game's fog, as the eye sees the sky. CONTROL_REFLECT_HORIZON (tests): the missed rays below and above the horizon
        // counted in red and green. MUTANT_REFLECT_MIRROR_ENVIRONMENT (tests): read along the mirror direction.
#if defined(CONTROL_REFLECT_HORIZON)
        gathered += weight * float3((direction.y < 0.f) ? 1.f : 0.f, (direction.y > 0.f) ? 1.f : 0.f, 0.f);
#elif defined(MUTANT_REFLECT_MIRROR_ENVIRONMENT)
        gathered += weight * SkyThroughFog(origin, reflect(-view, normal), true);
#else
        float3 environment_light = SkyThroughFog(origin, direction, true);
#if defined(PATH_FIREFLY)
        // A mirror shows it whole [NV: PathTracer.hlsli:312-316, not in the pass that builds the mirrors' layers]. Cut with the fog on it, a hit's
        // light (SeenLightKept) before the fog on its way: the sky's air is part of the sky [NV: EnvMapBaker.hlsl:150-158, SampleProceduralSky.hlsli:285,
        // :328-332, cut as the map gives it, PathTracer.hlsli:281, :309-316], a way's stands in the path's weight [NV: PathTracerHandleHit.hlsli:238-247].
        if (!mirror) environment_light *= FireflyShare(environment_light, path_start.firefly_k);
#endif
        gathered += (material_weight * smoke) * environment_light;
#endif
#if defined(SMOKE_LIT)
        smoke_sum += material_weight * smoke_light;
      } else {
        smoke_sum += weight * smoke_light;
        smoke_covers += weight * (1.f - smoke);
#endif
      }
    } else if (occlusion) {
      if (nrd_occlusion) {
        RayDesc occlusion_ray;
        occlusion_ray.Origin = origin;
        occlusion_ray.Direction = direction;
        occlusion_ray.TMin = ray_begin;
        const bool compressed = (flags & NRD_AMBIENT) != 0u;
        occlusion_ray.TMax = compressed ? NRD_RAY_REACH : reflection_range;
        TRACE_NEAREST_REACHING(occlusion_hit, occlusion_ray, NO_GRASS_SMOKE)
        open += (occlusion_hit.CommittedStatus() != COMMITTED_NOTHING)
                    ? (occlusion_hit.CommittedRayT() / (compressed ? (occlusion_hit.CommittedRayT() + reflection_range) : reflection_range))
                    : 1.f;
      } else if (!OCCLUDED_KIND_A_FROM(origin, direction, ray_begin, reflection_range, NO_GRASS_SMOKE)) {
        open += weight;
      }
    }
  }
  const bool sent = lobe > 0.f;  // a draw stayed above the horizon: a ray left (`lobe` is another number below)
  // `bounded`: over every draw x the lobe's mean weight, so a draw below the horizon counts with nothing in the shares too,
  // the split's (light x the share that met, the open share) as the whole light [NV: RTXPT BxDF.hlsli:340-356; NRD-Sample
  // TraceOpaque.cs.hlsl:792-794]. Over the kept draws' weights alone a split pixel whose one draw fell below kept no ray
  // and showed the game's environment undimmed: 1.5 to 6.2 % of the pixels, a bias toward it (R-2322 Y12, d7hb M1). A
  // mirror's, NRD's occlusion and `round_normal`: the plain mean; NVIDIA's material: the plain mean too, x her many bounces
  // (MaterialShineBounces). MUTANT_REFLECT_NO_MEAN_WEIGHT (tests): not x the mean weight.
  if (bounded) {
#if defined(MUTANT_REFLECT_NO_MEAN_WEIGHT)
    lobe = draws;
#else
    lobe = draws * ((mirror || nrd_occlusion || round_normal || waves || material) ? 1.f : LobeMeanWeight(n_dot_v, alpha));
#endif
  }
  // Ray Reconstruction's specular hit distance: from this surface to the nearest one its own rays met (the sky's where none
  // did: the game's reflection is the sky's or a cube map's), at every roughness; where none were traced
  // RrHitDistanceWithoutRay's [NV: DLSS-RR Integration Guide 3.4.9, rrg.txt:531: the distance from the ray's origin to its
  // hit, 65504 for the sky]. 0 where every draw fell below the horizon: no ray left, the pixel has no reflection this frame
  // [NV: vk_denoise_dlssrr primary_rgen.slang:440, :447 "if first hit creates absorption event, provide a hitdist of 0";
  // vk_gltf_renderer gltf_pathtrace.slang:775; NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:173-174, :557].
  // The guide names one ray only (the default: every form below gives its distance). For several NVIDIA has two forms: the
  // nearest of them, which NRD-Sample handed Ray Reconstruction while it had several (today one path a pixel) [NV: NRD-Sample
  // of 12-08 Shaders/TraceOpaque.cs.hlsl:718, :766 -> DlssBefore.cs.hlsl:54-60; NRD
  // README.md:521, NRD.hlsli:780-784], taken here, and one sample's [NV: RTXPT Rtxpt/Shaders/PathTracerBridgeDonut.hlsli:
  // 316-335: its comment says the first's, but each sample's Start writes over it, so the last specular one's]. The
  // reservoir's sample below never joins it: that distance is no ray's of this
  // lobe, and a resampled sample's "cannot be simply passed" [NV: NRD README.md:523]. A mean of several rays' (before 12-19)
  // lay behind what the nearest of them showed.
  if ((path_flags & PATH_RAW) != 0u) {
#if defined(CONTROL_RR_DISTANCE_BY_ROUGHNESS)
    specular_hit_distance[id] = (sqrt(alpha) < 0.25f) ? nearest : 0.f;  // tests only: RTXPT's rule for the motion, on a traced length
#elif defined(CONTROL_RR_DISTANCE_NO_RAY_FAR)
    specular_hit_distance[id] = nearest;  // tests only: 65504 too where no ray left, as before 12-23
#elif defined(CONTROL_RR_DISTANCE_RTXPT)
    specular_hit_distance[id] = (traced && sent && !past && sqrt(alpha) <= 0.35f) ? nearest : 0.f;  // tests only: RTXPT's end for a length, PathTracerHandleHit.hlsli:119-129
#else
    // Past the limit no ray went along the lobe either.
    specular_hit_distance[id] = traced ? (sent ? (past ? RrHitDistanceWithoutRay(sqrt(alpha)) : nearest) : 0.f) : RrHitDistanceWithoutRay(sqrt(alpha));
#endif
  }
  float met_weights = weights;  // before Own ReSTIR below sets `weights` to 1
#if defined(REUSE_CLAMP_TRACE)
  float clamp_mark = 0.f;  // 1: Own ReSTIR clamped a merge here (REUSE_W_CLAMP's trace)
#endif
  // Reflection Reuse from ReSTIR GI (PATH_REFLECT_REUSE, rougher lobes): the Light Bounce's reservoir at this pixel's
  // texel joins the rays as RTXDI GI's final shading joins its reservoir to the initial sample (its defaults: final MIS,
  // final visibility): the reservoir's sample shaded by this lobe (D G2 / (4 n.v) there, F the pass's) by its light and
  // its W, at REFLECT_REUSE_SHARE, if in view; the rays at the rest where it could have made theirs (above). src: RTXDI
  // b67f61c FullSample GI/FinalShading.hlsl:83-118, Library Source/ReSTIRGI.cpp:79-80. Its scale: the rays' sum over
  // their draws. It joins `gathered` alone: the light x the share (what the composite takes) is the sum over the lobe's,
  // the share that met stays the rays' estimate (as Own ReSTIR's). A sky sample (no surface) is not the reflections'
  // light (the game's environment has the open share): out (Fable M5). Nor one below the folded surface: the folded
  // rays' integrand there is the fold's. MUTANT_REFLECT_REUSE_SKY (tests): a sky sample as a surface's (the sky bar's
  // must-fail).
  // Not past the limit, where no ray was sent.
  if ((path_flags & PATH_REFLECT_REUSE) != 0u && traced && !past && !served && !mirror && alpha >= REFLECT_REUSE_ALPHA && !waves) {
    const uint set = REUSE_SET;
    const uint2 bounce_texel = CheckerboardActive(min(id / bounce_scale, uint2(bounce_width, bounce_height) - 1u), bounce_field);
    const Reservoir bounce = LoadReservoir(reuse_samples[RESERVOIR_OUT], reuse_data[RESERVOIR_OUT], bounce_texel);
    const float3 start = THIS_SURFACE_ORIGIN[bounce_texel].xyz;
    const float3 hit = EyePlace(bounce.hit);
    const float3 to_hit = hit - origin;
    const float hit_distance = length(to_hit);
    const float n_dot_l = dot(normal, to_hit) / max(hit_distance, 1e-6f);
    // R-1629: W is a solid-angle weight at the texel's rays' start (THIS_SURFACE_ORIGIN, where PathTraceTexel made the
    // sample and the temporal merge moved it), not this pixel's: the reconnection Jacobian moves it here, the shared
    // one (ReuseJacobian, the module port's too). src: Lin et al. 2022 [G22] Eq. 13, 52; RTXDI-Library b67f61c
    // Utils/Math.hlsli:153-168 (RTXDI_CalculateJacobian), GI/SpatialResampling.hlsli:98, :115 (target x J). No range
    // drop or clamp: RTXDI GI's bridge rule (FullSample RAB_SpatialHelpers.hlsli:37-47: drop outside 0.1-10, clamp to 1/3-3)
    // sits under its Basic normalization, which takes a dropped candidate out of the sums; the final MIS's weights are
    // constants, so a dropped or clamped J is a bias here [G22 Eq. 20: the MIS weights a partition of unity]. As RTXDI's
    // ReSTIR PT, J unbounded, non-finite 0 (PT\HybridShift.hlsli:100-108; no inf here: ReuseJacobian's floor).
    // MUTANT_REFLECT_REUSE_NO_JACOBIAN (tests): J 1 (the Jacobian bar's must-fail).
#if defined(MUTANT_REFLECT_REUSE_NO_JACOBIAN)
    const float jacobian = 1.f;
#else
    const float jacobian = ReuseJacobian(bounce, start, origin);
#endif
    const float share = (bounce.weight > 0.f && hit_distance > 1e-3f && n_dot_l > 0.f
                         && (!fold || dot(to_hit, surface_normal) > 0.f)
#if !defined(MUTANT_REFLECT_REUSE_SKY)
                         && any(bounce.hit_normal != 0.f)
#endif
                         )
                            ? REFLECT_REUSE_SHARE * draws * LobeDensity(origin, normal, view, alpha, hit)
                                  * GgxSampleWeight(n_dot_v, n_dot_l, alpha) * bounce.weight * jacobian
                            : 0.f;
    if (share > 0.f && !SampleHidden(origin, face, hit, bounce.hit_normal, to_hit / hit_distance, VisibilityReach(hit_distance, SHADE_RAY_OFFSET * UnitsPerMetre()), SHADE_RAY_OFFSET)) {
      float3 reused_light = bounce.light;
      uint held = path_flags & (PATH_REUSE_SMOKE | PATH_REUSE_HAZE);
#if !defined(CONTROL_REFLECT_REUSE_STORED_LIGHT) && !defined(HITS_LIT_THERE)  // else both requests light their hits themselves
      // 3a: with PATH_LIGHT_FINAL this request's light is the game's light buffer, the Light Bounce's (stored with its
      // sample) the prepared light: the reused sample's light is read again as this request's rays read theirs (HitLight,
      // the cache as for a ray that long), the stored light where nobody knows it (off the screen: the paths' own unseen
      // route, the same in both requests). Its W stays: an unbiased contribution weight of the sample's point whatever
      // the integrand (src: Lin et al. 2022, "Generalized Resampled Importance Sampling", the reused W as 1 / p). The
      // re-read is ours [OURS: the two requests' lights are in different domains (the prepared light vs the game's light
      // buffer); RTXDI's GI keeps the stored radiance, GI/Reservoir.hlsli:229, for one request]. The
      // harness known answer carried the bounce's light (red vs green; HANDOFF "REFLECTION REUSE 'FROM ReSTIR GI' FIX").
      // CONTROL_REFLECT_REUSE_STORED_LIGHT: the stored light alone, as before 3a.
      if ((path_flags & PATH_LIGHT_FINAL) != 0u && any(bounce.hit_normal != 0.f)) {
        float3 light_now;
#if defined(PATH_FIREFLY)
        path_place = NO_PATH;
#endif
        if (HitLight(hit, bounce.hit, bounce.hit_normal, light_now, hit_distance >= CacheCellSize(hit))) {
          reused_light = light_now;
          held = 0u;
        }
      }
#endif
      // What the stored light has of its way stays as it is, as in RTX Remix's one reservoir for both lobes [NV: restir_gi_final_shading.comp.slang:
      // 279-285]; what it has not, and a light read again, takes this way's, as this request's rays do. The haze over a light with smoke in it, where
      // the Light Bounce had no haze, lies over both together [OURS OP-514].
      if ((held & PATH_REUSE_HAZE) == 0u) reused_light = ThroughFog(reused_light, origin, hit);
#if defined(SMOKE_LIT)
      if ((held & PATH_REUSE_SMOKE) == 0u) reused_light = ThroughSmoke(reused_light, origin, to_hit / hit_distance, hit_distance);
#endif
      gathered += reused_light * share;
#if defined(CONTROL_REFLECT_REUSE_DISTANCE)
      // Tests only: the reservoir's distance in both denoisers' hit distances, as before 12-19.
      nearest = min(nearest, hit_distance);
      if ((path_flags & PATH_RAW) != 0u) specular_hit_distance[id] = nearest;
#endif
      ++met;
      // A frame whose rays met nothing still shows the reservoir's light: the share set just above 0 carries it, the
      // light by it [OURS: the composite (rt_reflection.hlsli RtReflection) takes light x share and the environment for the
      // rest, so a share of 0 dropped it (biased dark where few rays meet a surface); the floor gives the environment at
      // most 1/1024 less in such frames; its bound keeps the light within half floats]. The whole light needs none.
      if (!whole && weights <= 0.f && lobe > 0.f) {
        weights = lobe * min(max(1.f / 1024.f, max(gathered.r, max(gathered.g, gathered.b)) / (lobe * 32768.f)), 1.f);
        met_weights = weights;
      }
    }
  }
  // Own ReSTIR (PATH_REFLECT_OWN, rougher lobes): the reflections' own reservoirs at this pixel's texel and neighbours' on
  // a surface alike (normal, roughness) resampled by this lobe's target, each by the generalized balance heuristic (this
  // lobe's density at its sample over the reservoirs' lobes' mean there; moved here by the Jacobian; at most
  // REUSE_W_CLAMP: no fireflies). The chosen sample's colour at the reservoirs' mean weight (their luminance: by the
  // lobes' ratios it was far noisier, near walls a pixel's shift moves a lobe's density at a sample far), if in view,
  // joins the rays' own by the samples each stands for (the share that met a surface stays the rays': the reservoirs
  // keep only those).
  if ((path_flags & PATH_REFLECT_OWN) != 0u && traced && !mirror && alpha >= REFLECT_REUSE_ALPHA && !waves) {
    const uint set = ((path_flags & PATH_REFLECT_PARITY) != 0u) ? 1u : 0u;
    // A neighbour's reservoir is loaded again to be merged, not kept from its tests: five of them with their receivers did
    // not fit the registers (Nsight GPU Trace at 4K: spilled to local memory).
    uint2 texels[REFLECT_NEIGHBOURS + 1u];
    float counts[REFLECT_NEIGHBOURS + 1u];  // 0: not a candidate
    float3 receivers[REFLECT_NEIGHBOURS + 1u];
    float3 receiver_normals[REFLECT_NEIGHBOURS + 1u];
    float3 receiver_views[REFLECT_NEIGHBOURS + 1u];
    float receiver_alphas[REFLECT_NEIGHBOURS + 1u];
    float total_count = 0.f;
    [unroll]
    for (uint neighbour = 0u; neighbour <= REFLECT_NEIGHBOURS; ++neighbour) {
      texels[neighbour] = 0u;
      counts[neighbour] = 0.f;
      receivers[neighbour] = origin;
      receiver_normals[neighbour] = normal;
      receiver_views[neighbour] = view;
      receiver_alphas[neighbour] = alpha;
      int2 texel = int2(id / 2u);
      if (neighbour != 0u) {
        const float angle = 6.2831853f * Random(uint4(id, frame, DIM_REFLECT_NEIGHBOUR + neighbour * 2u));
        const float radius = max(REFLECT_RADIUS * roughness, 1.f) * sqrt(Random(uint4(id, frame, DIM_REFLECT_NEIGHBOUR + neighbour * 2u + 1u)));
        texel += int2(round(float2(cos(angle), sin(angle)) * radius));
      }
      if (any(texel < 0) || any(texel >= int2((uint2(width, height) + 1u) / 2u))) continue;
      const uint2 other_pixel = ReservoirPixel(uint2(texel));
      const float4 other_position = positions[other_pixel];
      if (other_position.w <= 0.f || abs(other_position.w - position.w) > 0.1f * position.w) continue;
      const float3 other_normal = PixelNormal(other_pixel, other_position);
      const float other_roughness = GuideRoughness(saturate(guide_roughness[other_pixel]));
      if (dot(other_normal, normal) < 0.95f || abs(other_roughness - roughness) > 0.1f) continue;
      const Reservoir other = LoadReservoir(reflect_samples[set], reflect_data[set], uint2(texel));
      // Its sample seen from here at an angle within this lobe's width (near a wall neighbours a few pixels apart see it
      // far apart).
      if (neighbour != 0u && distance(other_position.xyz, position.xyz) > REFLECT_SHIFT * alpha * distance(EyePlace(other.hit), origin)) continue;
      texels[neighbour] = uint2(texel);
      counts[neighbour] = other.count;
      receivers[neighbour] = other_position.xyz;
      receiver_normals[neighbour] = other_normal;
      receiver_views[neighbour] = normalize(Camera() - other_position.xyz);
      receiver_alphas[neighbour] = ReflectAlpha(other_roughness);
      total_count += counts[neighbour];
    }
    Reservoir combined = (Reservoir)0;
    float weight_sum = 0.f;
    float counted = 0.f;
    [unroll]
    for (uint index = 0u; index <= REFLECT_NEIGHBOURS; ++index) {
      if (counts[index] <= 0.f) continue;
      const Reservoir other = LoadReservoir(reflect_samples[set], reflect_data[set], texels[index]);
      const float jacobian = ReuseJacobian(other, receivers[index], origin);
      if (!(jacobian > 0.1f && jacobian < 10.f)) continue;
      float densities = 0.f;
      [unroll]
      for (uint source = 0u; source <= REFLECT_NEIGHBOURS; ++source) {
        densities += counts[source]
                     * LobeDensity(receivers[source], receiver_normals[source], receiver_views[source], receiver_alphas[source], EyePlace(other.hit));
      }
      if (densities <= 0.f) continue;
      const float ratio = LobeDensity(origin, normal, view, alpha, EyePlace(other.hit)) * jacobian * total_count / densities;
#if defined(REUSE_CLAMP_TRACE)
      if (ratio > REUSE_W_CLAMP) clamp_mark = 1.f;
#endif
#if defined(REUSE_W_CLAMP_OFF)
      Merge(combined, other, other.weight * other.count * ratio, Random(uint4(id, frame, DIM_REFLECT_MERGE + index)));
#else
      Merge(combined, other, other.weight * other.count * min(ratio, REUSE_W_CLAMP), Random(uint4(id, frame, DIM_REFLECT_MERGE + index)));
#endif
      weight_sum += other.weight * other.count;
      counted += other.count;
    }
    const float3 to_hit = EyePlace(combined.hit) - origin;
    const float hit_distance = length(to_hit);
    // A reservoir of black samples counts as a lit one does, above beside those and here where all are black (weight_sum 0): left out, the
    // light came out too bright wherever a part of the lobe meets black [NV: RTXDI-Library GI/Reservoir.hlsli:217, :245-248, M counts and
    // is valid without a weight; RTXDI FullSample GI/FinalShading.hlsl:83-85].
    if (counted > 0.f
        && (weight_sum <= 0.f
            || (combined.weight > 0.f && hit_distance > 1e-3f && !UnderTriangle(face, to_hit)
                && !SampleHidden(origin, face, EyePlace(combined.hit), combined.hit_normal, to_hit / hit_distance, VisibilityReach(hit_distance, SHADE_RAY_OFFSET * UnitsPerMetre()), SHADE_RAY_OFFSET)))) {
#if defined(SMOKE_LIT)
      const float3 reused = combined.light / max(Luminance(combined.light), 1e-6f) * (weight_sum / counted);  // fog and smoke are in it
#else
      const float3 reused = ThroughFog(combined.light / max(Luminance(combined.light), 1e-6f) * (weight_sum / counted), origin, EyePlace(combined.hit));
#endif
      const float own_count = (weights > 0.f) ? (float)met : 0.f;
      gathered = (((weights > 0.f) ? gathered / weights : 0.f) * own_count + reused * counted) / (own_count + counted);
      weights = 1.f;
    }
  }
  // The share that met a surface. `bounded` (the split with bit 512 and no cube, R-2322 Y12): the lobe's estimate, which
  // one frame may read above 1 (at most 1.63 a draw, as the open share below) and is not clamped, or its mean would be
  // dark; the add-on's composite (rt_reflection.hlsli RtReflection: light x share + environment x (1 - share)) then takes
  // a little of the environment away in that frame, and the mean is the lobe's [OURS: the split is ours; NVIDIA's whole
  // form has no share].
  float4 current = float4((weights > 0.f) ? gathered / weights : 0.f,
                          (lobe > 0.f) ? (bounded ? (met_weights / lobe) : min(met_weights / lobe, 1.f)) : 0.f);
  if (whole) {
    current = (traced && lobe > 0.f) ? float4(gathered / lobe, 1.f) : 0.f;
  }
  // The game's light buffer can hold an Inf, and the history would keep it: no light then, the share stays [NV: RTXPT GIFinalShading.hlsl:116].
  if (!all(isfinite(current.rgb))) current.rgb = 0.f;
#if defined(SMOKE_LIT)
  // The composite's light x share + environment x (1 - share) must give the surfaces' light + `smoke_sum` + the environment the smoke
  // leaves (`whole`: all of it is light, its share 1). A glow that covers nothing still needs a share to travel in, as Reflection
  // Reuse's light above.
  if (lobe > 0.f && (smoke_covers > 0.f || any(smoke_sum > 0.f))) {
    const float3 shown = current.rgb * current.a + smoke_sum / lobe;
    const float share = whole ? 1.f : max(current.a + smoke_covers / lobe, min(max(1.f / 1024.f, max(shown.r, max(shown.g, shown.b)) / 32768.f), 1.f));
    current = float4(shown / share, share);
  }
#endif
  // NVIDIA's many bounces over the smoke's light too, which came by the same lobe.
#if defined(REFLECT_WHOLE_FORM) && defined(SHINE_DRAWN_LOBE)
  if (!served)  // that light has them: its weight took them with the bounce's guides [NV: BxDF.hlsli:351-354]
#endif
  if (material && !mirror) current.rgb *= MaterialShineBounces(alpha, n_dot_v, f0);
  // The share open to the game's environment: where the rays were traced what they met stands in for it (the reflection pass
  // dims the rest by this too: 1) [NV: RTXPT v1.9.0 IntroSample.cpp:167-172: no occlusion beside traced reflections], without
  // Specular Occlusion 1. `bounded`: the lobe's in one frame may read above 1 (at most 1.63 a draw: GgxSampleWeight x cap_share
  // over the table, at roughness 1 head-on) and is not clamped, or its
  // mean would be dark [OURS: NVIDIA has no raw occlusion signal for Ray Reconstruction]; under NRD the mean normalized hit
  // distance.
  float current_open = occlusion ? ((lobe > 0.f) ? open / lobe : 0.f) : 1.f;
  // NRD's hit distance: the nearest of the pixel's own rays (its SpecHitDistAveraging; the mean is farther, and REBLUR
  // blurred more near contact). Not the reservoir's: a resampled sample's distance is filtered by the lobe or, rejected, "in-lobe
  // hit distance must be used as the fallback" [NV: NRD README.md:523]; RTXDI's GI keeps the own ray's too [NV: RTXDI
  // FullSample LightingPasses/GI/FinalShading.hlsl:127-128 gives distance 0, for which ShadingHelpers.hlsli:151-152 keeps the
  // prior], as the Light Bounce here. 0 where every draw fell below the horizon and no ray left [NV: NRD 8f54396
  // NRD.hlsli:786-789; NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:173-174, :557]. `whole`: a pixel without traced rays is the occlusion's alone, and -1 in place of its
  // hit distance tells the reflections' front so (rt_nrd_front.hlsl `left_out`). NRD never sees the -1: the front writes
  // such a pixel past the denoising range and its signal 0 [NV: NRD README.md:880, :432, :508]; the front read the
  // reflection's share (u20) at every pixel for it before, +63 to +78 us at 4K (R-2322 Y14, d7hb b).
  if ((path_flags & PATH_NRD) != 0u) {
#if defined(MUTANT_REFLECT_NO_LEFT_OUT_MARK)
    nrd_reflection[id] = float4(current.rgb * current.a, nearest);  // MUTANT (tw_rt_open_sky part 11's control): no -1 mark
#else
    nrd_reflection[id] = float4(current.rgb * current.a, (whole && current.a <= 0.f) ? -1.f : (sent ? nearest : 0.f));
#endif
  }
  // Ray Reconstruction is the one denoiser (PATH_REFLECT_WHOLE): this frame's samples, stored here, no history before it
  // and no filter after [NV: DLSS-RR Integration Guide 3.5, rrg.txt:712-713, :756-757]. Its shares are over the draws x
  // the mean weight (`bounded`): a pixel whose draws all fell below the horizon adds 0 to the share that met and to the open
  // share, the pixels that kept a ray read more than their kept draws' share, and the mean of each is the lobe's.
  if (whole_outputs) {
#if defined(DIAGNOSTIC_REFLECT_STORE_SCALE)
    // DIAGNOSTIC_REFLECT_STORE_SCALE (lab, R-2322 Y8's From ReSTIR GI row): the light / 256 before the half store, so no
    // sample meets its 65504 limit (its reader multiplies back).
    current.rgb /= 256.f;
#endif
    // Alpha 2: this light holds its material, nothing is multiplied on (the add-on's blur: RT_BLUR_MATERIAL).
    reflection[id] = StoredHalf(float4(current.rgb, (material && current.a > 0.f) ? 2.f : current.a));
    StoreOpen(id, current_open);
    return;
  }
  // The built-in filter's history holds the light without its material: rt_reflect_filter multiplies it in again (alpha 2 there).
  if (material) current.rgb /= FilterFactor(f0, alpha, pixel_normal, view);
  // Mirrors keep no history; rougher lobes up to MAX_SPECULAR_FRAMES (last frame's where it saw this surface), and `round_normal`
  // at every roughness: its rays are spread the same everywhere [NV: RTXPT v1.9.0 AORenderer.cpp:45, one weight].
  float4 previous = 0.f;
  float2 previous_meta = float2(1.f, 0.f);
  uint2 previous_pixel;
  if ((path_flags & PATH_SPECULAR_HISTORY) != 0u && (!mirror || long_history) && SeenLastFrame(position.xyz, previous_pixel)) {
    previous = specular_history[previous_pixel];
    previous_meta = specular_meta_history[previous_pixel];
  }
  // Every draw below the horizon (Squared Lobe's widest lobes, few samples): nothing known this frame, last frame's light
  // and shares stay (else none met and none open: an open plane blocked that frame).
  if (lobe <= 0.f && !mirror && previous_meta.y > 0.f) {
    if (weights <= 0.f) current.rgb = previous.rgb;
    current.a = previous.a;
    if (occlusion) current_open = previous_meta.x;
  }
  const float lobe_frames = (mirror ? 1.f : lerp(2.f, MAX_SPECULAR_FRAMES, saturate(sqrt(alpha) * 3.f)));
  const float frames = min(previous_meta.y + 1.f, long_history ? MAX_SPECULAR_FRAMES : lobe_frames);
  // rgb: the light of what met something (the share-weighted mean over the frames, as fast as the share itself); a: the
  // share that met.
  const float share = lerp(previous.a, current.a, 1.f / frames);
  specular_accumulated[id] = StoredHalf(float4(lerp(previous.rgb, current.rgb, saturate(current.a / (frames * max(share, 1.0000651e-4f)))), share));
#if defined(REUSE_CLAMP_TRACE)
  specular_meta[id] = float2(clamp_mark, frames);
#else
  specular_meta[id] = StoredHalf(float4(lerp(previous_meta.x, current_open, 1.f / frames), frames, 0.f, 0.f)).xy;
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_
