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
//   of the lobe open within reflection_range.
// World units: metres, y up.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_

#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "../rt_leg_fog.hlsli"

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
RWBuffer<uint2> cache_albedo : register(u13);         // rgba8 base colour (a 255; 0: none), that frame + 1
RWBuffer<uint> light_fit : register(u14);             // count, x, x^2, y rgb, x y rgb, base colour rgb
RWBuffer<float4> light_kept : register(u15);          // [0] rgb in shade, [1] rgb the sun adds, [2] the ambient, [3] base colour, [4] the game's ambient
                                                      // cube's scale to them (w 1: solved)
RWTexture2D<float4> specular_accumulated : register(u16);
RWTexture2D<float4> specular_history : register(u17);
RWTexture2D<float2> specular_meta : register(u18);         // specular occlusion, frames
RWTexture2D<float2> specular_meta_history : register(u19);
RWTexture2D<float4> reflection : register(u20);            // out: reflected light, the share of samples that met a surface
RWTexture2D<unorm float> specular_occlusion : register(u21);
RWTexture2D<float> specular_hit_distance : register(u31);  // out (PATH_RAW): Ray Reconstruction's guide, metres
RWTexture2D<float> nrd_hit_distance : register(u44);       // out (PATH_NRD, the Light Bounce's): metres
RWTexture2D<float4> nrd_reflection : register(u50);        // out (PATH_NRD, the reflections'): light x the share that met, metres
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
// >> 16 (G4), data.y >> 16 (32-byte); ReflectReservoirTexel's early return writes only that texture.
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
static const uint PATH_AMBIENT = 262144u;     // Path-Traced Ambient: a camera ray that escapes brings the sky's light
static const uint PATH_KEEP_LIGHT = 524288u;  // the learned lighting kept (the game's ambient away: Path-Traced Ambient)
static const uint PATH_KEEP_CUBE = 1073741824u;  // with it: its shade from the game's cube (KeptShade)
static const uint PATH_REFLECT_REUSE = 4194304u;  // the reflections resample ReSTIR GI's reservoirs (PATH_REUSE_PARITY: its set)
static const float REFLECT_REUSE_ALPHA = 0.09f;  // the lobes broad enough for the bounce's samples to land in
static const uint PATH_REFLECT_OWN = 8388608u;          // Own ReSTIR: the reflections' own reservoirs
static const uint PATH_REFLECT_OWN_HISTORY = 16777216u; // last frame's are last frame's
static const uint PATH_REFLECT_PARITY = 33554432u;      // this frame's set: 1 (else 0)
static const uint PATH_LIGHT_FINAL = 67108864u;         // a reflections request's: `light` is the light buffer the game's pass reads
static const uint PATH_NRD = 268435456u;                // NVIDIA's REBLUR denoises this request's light (rt_nrd_front.hlsl)
static const uint PATH_SKY_APART = 134217728u;          // Own Sky Rays: Path-Traced AO's sky past the reservoirs
static const uint PATH_REFLECT_FOG = 16384u;            // reflections: the game's fog between a pixel and what its rays met
static const uint PATH_REFLECT_STEADY = 32768u;         // Steadier Water Reflections (rt_reflect_filter.cs_6_5.hlsl)
static const uint PATH_SKY_HISTORY = 131072u;  // own_sky's other set the last paths' (the trace's PATH_LIGHT_HISTORY: another request's word)
static const uint PATH_SKY_PARITY = 1048576u;  // the paths write own_sky's set 1, the other is read (else 0; the trace's PATH_TINT)
static const uint PATH_SUN_LIGHT = 2097152u;   // with PATH_KEEP_LIGHT: RT_PATH_SUN_LIGHT, SUN_LIGHT_TEXEL holds the game's sun light (the trace's PATH_TINT_GUIDES)
static const uint REFLECT_NEIGHBOURS = 4u;
static const float REFLECT_RADIUS = 12.f;  // half-resolution texels at roughness 1
static const float REFLECT_SHIFT = 1.f;    // a neighbour at most this x alpha x its sample's distance away
static const float REUSE_HISTORY = 20.f;      // last frame's samples at most this many times this frame's
static const float REUSE_W_CLAMP = 10.f;      // a sample's weight at most this many times one ray's (kajiya's RESTIR_RESERVOIR_W_CLAMP; the bounce's: W x cos / pi)
// X08 (fidelity restir_gi_sharc_fog.md G-1) CLOSED = KEEP: the bounce clamps stay (gl_ x08 11-28, 4K, R 8).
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
// distance (nrd_hit_distance, metres, whichever pass wrote it; with NRD_HIT_CLAMP each ray clamped at REBLUR's
// normalization, D-25, rt_bounce's too; rt_nrd_finish.hlsl keeps the bounce's w, so the dumped bounce holds the value
// REBLUR read). NRD_HIT_CLAMP (lab helpers; off by default, ATN 12-04: judged by eye in the game batch first), D-25
// G2b: PathTraceTexel's REBLUR_PATH_HIT clamps each ray at REBLUR's normalization (rt_bounce.cs_6_5.hlsl's the same);
// without it (the default) a miss counts the range and hits past the normalization are kept.
// REUSE_VALIDATION_PERIOD (Validate every n-th frame) takes a -D (-D REUSE_VALIDATION_PERIOD=1: every frame).
#if (defined(REUSE_CLAMP_TRACE) + defined(REUSE_HISTORY_TRACE) + defined(NRD_HIT_TRACE)) > 1
#error "REUSE_CLAMP_TRACE, REUSE_HISTORY_TRACE and NRD_HIT_TRACE each write the bounce's w: one a build"
#endif
#if !defined(REUSE_VALIDATION_PERIOD)
#define REUSE_VALIDATION_PERIOD 3u
#endif
// The suspects', G1's and Validate's bits (32-4096, 65536 up) are read only in their own builds (REUSE_TESTS: rt_path_tests, rt_reuse_tests; the
// host takes them while one is set). Balanced ReSTIR Light (RT_PATH_REUSE_BALANCED): G1 Basic in the reuse's own builds
// (REUSE_BALANCED: rt_reuse*_balanced, the host's choice with the row), G1 Raytraced in their REUSE_BALANCED_RAYTRACED
// twins (rt_reuse*_balanced_raytraced: RT_PATH_REUSE_BALANCED_RAYTRACED), Validate's kept light read in the paths (the
// host sets it with the row); the other builds read none (0: the bits' code compiled out, the shipped code to the byte).
#if defined(REUSE_TESTS)
#define REUSE_SUSPECTS reuse_tests
#elif defined(REUSE_BALANCED_RAYTRACED)
#define REUSE_SUSPECTS REUSE_BIAS_RAYTRACED
#elif defined(REUSE_BALANCED)
#define REUSE_SUSPECTS REUSE_BIAS_BASIC
#elif defined(REUSE) || defined(REFLECT_RESERVOIR)
#define REUSE_SUSPECTS 0u
#else
#define REUSE_SUSPECTS (reuse_tests & REUSE_TEST_VALIDATE_KEEP_LIGHT)
#endif
// gi_route_1208 (w8pt_1208, ATN Q50 (c)): new routes behind their own defines, today's route the default until each is
// proven (then the default, today's a CONTROL_* define): PATH_TAIL_SKY (R-117 (b), PathRadiance's last vertex),
// PATH_SHORT_RANGE=<m> (R-575 (b), its first vertex, with Validate's rule; 0.3 = CONTACT_RANGE). Since 12-09 both are
// also a request's own choice in the test-rows builds (PATH_TEST_ROWS, build.ps1's *_rows twins, made on the first request
// that asks): Sky Light at Path End (LIGHTS_TAIL_SKY) and Short Ray Light Fix (LIGHTS_SHORT_RANGE, at CONTACT_RANGE);
// every other build keeps hab's code, so its DXIL stays hab's (nrdlook_1209's gate: the runtime test cost 5.8 %). R-103 (b)'s
// PATH_SKY_REVALIDATE was dropped (ATN 12-08). Their lab arms and controls (gi_route_1208.md 4.1, tests only):
// LAB_TAIL_OPEN=<0|1> (C1 / C2 / JZ: the tail's open share forced, no ray), MUTANT_TAIL_X3 (C5: today's tail x 3),
// MUTANT_TAIL_COIN (C6: a per-frame coin, p 0.5, no ray), MUTANT_SHORT_NO_DIRECT (C4: a continued short hit drops its
// own sun and lights), LAB_SHORT_NO_VALIDATE_RULE (JN / C8: R-575 (b) without Validate's rule).
// The fidelity fixes' controls (11-26 wave 3; -D in a build of its own: a lab stem swap, the WARP tests, or a whole control
// helper from build.ps1 with RENODX_TW_CONTROL_DEFINES, which it announces; one build A / B against the shipped one,
// never a player's): CONTROL_TARGET_PAST_RANGE (X02, ReuseTarget), CONTROL_HISTORY_NO_DEPTH
// (X05, HistoryDepthMatches' callers), CONTROL_TEMPORAL_NO_SHIFT (X04, PathTraceTexel), CONTROL_TEMPORAL_OWN_OFFSET
// (F-T1, PathTraceTexel), CONTROL_TEMPORAL_REBUILT_START (F-T1K, PathTraceTexel; these three, CONTROL_TEMPORAL_U58,
// move this frame's origins from u86-u87 to u58 in every stem that writes or reads them: a whole control helper only,
// never a single-stem lab swap, which would split the writer from its readers), CONTROL_F16_STORE_RAW (X11,
// StoredHalf; rt_trace.cs_6_5.hlsl's too), CONTROL_NRD_CHOSEN_HIT (X23), CONTROL_N_DOT_V_CLAMP (X48, ViewFacingNormal),
// CONTROL_SURFACE_CUT_OUTS_CULLED (X10, rt_scene.hlsli TraceSurface and PathRadiance's sky test),
// CONTROL_VISIBILITY_ALPHA_TESTED (X09, rt_scene.hlsli SURFACE_OCCLUDED's callers here), CONTROL_SURFACE_LEAVES_CULLED
// (rt_scene.hlsli LEAF_MICROMAPS: TRACE_SURFACE / SURFACE_OCCLUDED cull the leaves without their micromaps too),
// CONTROL_TRACE_NEAREST_65TH (Q5 row 7 (4), rt_scene.hlsli TRACE_NEAREST_PASSED: rt_trace's sun rays commit the 65th
// candidate as before), CONTROL_SUN_TURN_GRADIENT (X20, rt_trace.cs_6_5.hlsl: the sun spots' turn as gradient noise
// under RR too); lab arm AO_TURN_WHITE (rt_trace's AO turn as white noise under RR, G6);
// CONTROL_SER_FIRST_HINT (X13, PathRadiance), CONTROL_LAMP_FLOOR_UNLIT (LAMP 1 MM RULE, ReuseTexel),
// CONTROL_REFLECT_REUSE_STORED_LIGHT (3a, ReflectPixel), CONTROL_PATH_ONE_UNSEEN_HELD / CONTROL_PATH_ONE_TEXEL_HELD
// (D-2, UNSEEN_IN_GROUP / TEXEL_READ_AGAIN; both: today's bytes); tests only, D-2's mutants that must change the
// picture: MUTANT_D2_SLOT (PathRadiance), MUTANT_D2_ORIGIN / MUTANT_D2_POSITION (PathTraceTexel);
// CONTROL_CACHE_FIRST_EMPTY (D-18: CacheFind's empty-slot exit, CacheClaim without its find,
// rt_cache_fill.cs_6_5.hlsl's find-then-claim; today's bytes); D-18's lab overrides (control builds only):
// CACHE_LIFETIME_FRAMES=<n> (CACHE_LIFETIME), CACHE_PROBES=<n> (the window), CACHE_FIND_UNROLLED (CacheFindKey's
// unrolled select, T4's trial);
// REUSE_W_CLAMP_OFF / REUSE_CLAMP_TRACE (X08, at REUSE_W_CLAMP). X01's and X06's are bits (rt_reuse_bits.h).
#if defined(REUSE_NEAR)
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
static const float CACHE_RELEARN = 0.125f;  // the share of the paths that leaves the cache out (PathRadiance)
static const float LIGHT_FIT_X = 4096.f;
static const float LIGHT_FIT_Y = 64.f;
static const float LIGHT_FIT_MAX_Y = 16.f;
static const float LIGHT_FIT_BLEND = 0.1f;
static const float UNSEEN_ALBEDO = 0.35f;
static const float CONTACT_RANGE = 0.3f;  // metres (ContactShade)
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

// A cell's slot and key: its place and size, and the face its surface turns to (the normal's dominant axis and sign). Cells
// are 0.5 to 2 m where Total War's camera looks: by place alone a step's face in shade, a wall's back, took the light of
// the sunlit top or front beside it wherever the screen didn't see them (ATN: Path Tracing too bright out of sight).
void CacheCell(float3 world, float3 normal, out uint slot, out uint key) {
  const float size = CacheCellSize(world);
  const float3 magnitude = abs(normal);
  const uint axis = (magnitude.x >= max(magnitude.y, magnitude.z)) ? 0u : ((magnitude.y >= magnitude.z) ? 1u : 2u);
  // The axis's component by selects: indexed by a variable (normal[axis]) the normal went to a local array, a stack store
  // and load in every cache lookup (DXIL alloca; NVIDIA's local memory).
  const float along = (axis == 0u) ? normal.x : ((axis == 1u) ? normal.y : normal.z);
  const uint face = axis * 2u + ((along < 0.f) ? 1u : 0u);
  // The size is a power of two: its low mantissa bits are free for the face.
  const uint4 value = uint4(asuint(int3(floor(world / size))), asuint(size) | face);
  slot = CacheHash(value) & (CACHE_ENTRIES - 1u);
  key = CacheHash(value.yzwx + 0x9E3779B9u) | 1u;
}

#if !defined(CONTROL_CACHE_FIRST_EMPTY)
// D-18 (plan_1117\designs\d18_pt_determinism.md 3.2): the entry of `key` in its window [slot, slot + CACHE_PROBES):
// the first match in probe order, read past empty slots, so a slot the resolve freed never hides a key behind it (a
// hidden key was claimed again: ~0.5 % of the cells lived twice in game states, their places by the exchanges' order).
// False: entry is the window's last slot (no caller reads it). [OFFICIAL: SHaRC 1.8.3 HashGridCommon.h:289-313, Find:
// `[loop]`, the first match, HASH_GRID_LIMIT_EMPTY_SLOTS 0 by default, :97-98.] CACHE_FIND_UNROLLED (T4's trial, not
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

// This frame's pixel of a world position where the camera sees that same surface (false: off screen or hidden), facing the
// same way as `normal` (0: any). Within 5 cm and 2% of the depth (0.95 m at 45 m) the face beside it is "the same surface"
// too: a wall's back or a step's face in shade took the light of the sunlit top the camera saw there.
bool SeenNow(float3 world, float3 normal, out uint2 pixel) {
  pixel = 0u;
  const float4 clip = ClipOf(world, view_projection);
  if (clip.w <= 0.f) return false;
  const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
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
  const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
  if (any(uv < 0.f) || any(uv >= 1.f)) return false;
  pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = previous_positions[uint3(pixel, previous_positions_slice)];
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
    const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
    const uint2 edge = min(uint2(saturate(uv) * float2(width, height)), uint2(width, height) - 1u);
    if (any(uv != saturate(uv)) && positions[edge].w > 0.f) return guide_albedo[edge].rgb;
  }
  const float4 mean = light_kept[3];
  return (mean.w > 0.f) ? mean.rgb : UNSEEN_ALBEDO;
}

// The game's ambient cube's mean over its six directions (the sun texture's texels 3-8; rt_sun.cs_5_0.hlsl).
float3 AmbientCubeMean() {
  float3 mean = 0.f;
  [unroll]
  for (uint side = 3u; side < 9u; ++side) mean += sun[uint2(side, 0)].rgb;
  return mean / 6.f;
}

// Share of the game's ambient at its scale (texel 4's w) that Steady Bounce Light takes as the shade.
static const float KEPT_CUBE_SHARE = 1.f;

// The light in shade on a surface, with the game's ambient away: learned from the frames before it, so of whatever the view was
// then (ATN: too dark until toggled), or Steady Bounce Light's: the game's cube at its scale, of no view.
float3 KeptShade() {
  if ((path_flags & PATH_KEEP_CUBE) != 0u && sun[uint2(3, 0)].w != 0.f) return AmbientCubeMean() * sun[uint2(4, 0)].w * KEPT_CUBE_SHARE;
  return light_kept[0].rgb;
}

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

// Last frame's scene colour at a render pixel as light: squared back where the upscaler was given its square root.
float3 PreviousLight(uint2 pixel) {
  const float3 color = max(previous_color[pixel].rgb, 0.f);
  return (previous_square_root != 0u) ? color * color : color;
}

// The local lights' light on a surface the screen never saw: one of them picked by what it would give (LightArriving: its
// colour, its shader's falloff, its angle; reservoir sampling with one number) and weighted back by its odds, if a ray
// reaches it.
float3 LocalLight(float3 surface, float3 normal, float u) {
  float total = 0.f;
  float picked_weight = 0.f;
  float3 picked = 0.f;
  float3 picked_direction = 0.f;
  float picked_distance = 0.f;
  [loop]
  for (uint index = 0u; index < min(light_count, 32u); ++index) {
    float3 direction;
    float light_distance;
    const float3 arriving = LightArriving(index, surface, normal, direction, light_distance);
    const float weight = Luminance(arriving);
    if (weight <= 0.f) continue;
    total += weight;
    const float odds = weight / total;
    if (u < odds) {
      picked = arriving;
      picked_weight = weight;
      picked_direction = direction;
      picked_distance = light_distance;
      u /= odds;
    } else {
      u = saturate((u - odds) / max(1.f - odds, 1e-6f));
    }
  }
  if (picked_weight <= 0.f || OCCLUDED_KIND_A(surface, picked_direction, picked_distance - min(LIGHT_CLEARANCE, 0.5f * picked_distance), NO_GRASS_SMOKE)) {
    return 0.f;
  }
  return picked * (total / picked_weight);
}

// The sun's light a surface sends back (its base colour lit) once the sun's light is known (light_kept[1]: the game's, else
// learned): by the screen's traced `visibility` there (0 to 1), else (below 0) through a shadow ray from its `surface` (or
// from `behind` it through leaves, cloth and sails at their `transmittance`).
float3 SunLit(float3 surface, float3 behind, float3 normal, float3 albedo, float transmittance, float visibility) {
  const float4 toward_sun = sun[uint2(0, 0)];
  const float n_dot_l = dot(normal, toward_sun.xyz);
  const float sun_share = (n_dot_l > 0.f) ? n_dot_l : (-n_dot_l * transmittance);
  if (toward_sun.w == 0.f || sun_share <= 0.f || light_kept[1].w <= 0.f) return 0.f;
  if (visibility >= 0.f) return albedo * light_kept[1].rgb * (sun_share * visibility);
  if (OCCLUDED_KIND_A((n_dot_l > 0.f) ? surface : behind, toward_sun.xyz, 1.0e4f, NO_GRASS_SMOKE)) return 0.f;
  return albedo * light_kept[1].rgb * sun_share;
}

// Torch Light in Path-Traced GI (a paths request's LIGHTS_IN_PATHS): not in the reflections' builds, which never ask for
// it (its light loops in their code cost them 0.02 ms at 4K with the row off).
#if defined(REFLECT) || defined(REFLECT_RESERVOIR)
#define TORCH_LIGHT_IN_PATHS false
#else
#define TORCH_LIGHT_IN_PATHS ((lights_in_bounce & LIGHTS_IN_PATHS) != 0u)
#endif

// The local lights' light on a surface: two of them picked (less noise from fires and torches than one) by `seed`, Random's
// lanes (the second pick's dimension + 1).
float3 LocalLights(float3 surface, float3 normal, uint4 seed) {
  return 0.5f * (LocalLight(surface, normal, Random(seed)) + LocalLight(surface, normal, Random(seed + uint4(0u, 0u, 0u, 1u))));
}

// Torch Light in Path-Traced GI's ReGIR (PT DI step 3, T2; the PATH_REGIR builds): the paths request built its cells
// (rt_regir_presample.hlsl, LIGHTS_REGIR).
#if defined(PATH_REGIR)
#include "./rt_rtxdi_bridge.hlsli"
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
#define TORCH_LIGHT_COUNT (TORCH_REGIR ? 128u : 32u)  // the lights TorchLight covers (LocalLight's first 32)

// The local lights' light on a surface (`seed`: Random's lanes). With TORCH_REGIR all of them (not only the first 32):
// TORCH_CANDIDATES of its ReGIR cell's picks (RTXDI's; the uniform pick of all lights outside the onion) resampled by
// what each gives it (LightArriving, RTXDI's streaming RIS), the one kept weighted back by its RIS weight if a ray
// reaches it; its numbers RTXDI's sampler on the seed's kind + TORCH_KIND_SHIFT. Else LocalLights (the RTXDI-less builds:
// LocalLights itself, today's shaders to the byte; a function around it reordered dxc's SHaRC paths).
#if defined(PATH_REGIR)
float3 TorchLight(float3 surface, float3 normal, uint4 seed) {
  if (TORCH_REGIR) {
    RTXDI_RandomSamplerState rng = RabSampler(seed + uint4(0u, 0u, 0u, TORCH_KIND_SHIFT));
    const RAB_Surface at = {surface, normal};
    const RTXDI_LocalLightSelectionContext cell =
        RTXDI_InitializeLocalLightSelectionContextReGIRRIS(rng, RegirLights(), (RTXDI_RISBufferSegmentParameters)0, regir, at);
    RTXDI_DIReservoir kept = RTXDI_EmptyDIReservoir();
    float3 kept_light = 0.f;
    float3 kept_direction = 0.f;
    float kept_distance = 0.f;
    [loop]
    for (uint candidate = 0u; candidate < TORCH_CANDIDATES; ++candidate) {
      RAB_LightInfo light;
      uint index;
      float weight;
      RTXDI_SelectNextLocalLight(cell, RTXDI_GetNextRandom(rng), light, index, weight);
      float3 direction;
      float light_distance;
      const float3 arriving = (weight > 0.f) ? LightArriving(index, surface, normal, direction, light_distance) : 0.f;
      if (RTXDI_StreamSample(kept, index, 0.f, RTXDI_GetNextRandom(rng), Luminance(arriving), weight / (float)TORCH_CANDIDATES)) {
        kept_light = arriving;
        kept_direction = direction;
        kept_distance = light_distance;
      }
    }
    RTXDI_FinalizeResampling(kept, 1.f, 1.f);
    if (kept.weightSum <= 0.f || OCCLUDED_KIND_A(surface, kept_direction, kept_distance - min(LIGHT_CLEARANCE, 0.5f * kept_distance), NO_GRASS_SMOKE)) {
      return 0.f;
    }
    return kept_light * kept.weightSum;
  }
  return LocalLights(surface, normal, seed);
}
#else
#define TorchLight LocalLights
#endif

// The light a surface the screen never saw sends back (its base colour lit): the sun's (SunLit) and the local lights'
// (LocalLights by `light_seed`). Not theirs where a surface the screen shows sends none of theirs back (SeenDiffuseLight,
// with the game's sun light, without Torch Light in Path-Traced GI): a surface out of sight sent more than it did once
// seen, the torches' share (the paths' probe, 640 x 360 at ATN's rows: the unseen route x1.17 the seen route's light over
// the screen's surfaces, x1.77 where the lights gave 30% of it, x0.98 without them; ATN 2026-11-16: wall corners out of
// sight too bright until seen, the radiance cache keeping their light).
float3 UnseenLight(float3 surface, float3 behind, float3 normal, float3 albedo, float transmittance, uint4 light_seed) {
  float3 emitted = SunLit(surface, behind, normal, albedo, transmittance, -1.f);
  const bool seen_without_lights = SeenLightRelit() && !TORCH_LIGHT_IN_PATHS;
  if ((path_flags & PATH_LOCAL_LIGHTS) != 0u && !seen_without_lights) emitted += albedo * TorchLight(surface, normal, light_seed);
  return emitted;
}

// The game's ambient cube by a direction (the sun texture's texels 3-8: +x, -x, +y, -y, +z, -z; rt_sun.cs_5_0.hlsl).
float3 AmbientCube(float3 direction) {
  const float3 squared = direction * direction;
  return squared.x * sun[uint2((direction.x < 0.f) ? 4u : 3u, 0)].rgb + squared.y * sun[uint2((direction.y < 0.f) ? 6u : 5u, 0)].rgb
         + squared.z * sun[uint2((direction.z < 0.f) ? 8u : 7u, 0)].rgb;
}

// The game's ambient on a surface facing `normal` with all its sky open: the cube as the game's sun light shaders take it
// at the normal (Attila's: its y four times over, normalized; texel 6's w 0, Warhammer III's: as it is) x their scale
// (texel 4's w: 1.44 with c11.x, ATN's debug32 desert came out darker and warmer without).
float3 OpenSky(float3 normal) {
  const float3 cube_normal = (sun[uint2(6, 0)].w != 0.f) ? normalize(normal * float3(1.f, 4.f, 1.f)) : normal;
  return AmbientCube(cube_normal) * sun[uint2(4, 0)].w;
}

// The sky's light along a path that escapes: the game's own ambient cube by the direction, scaled so its mean over
// directions is the learned shade light (`shade`, which stood for the whole sky before: bluer from above, the ground's
// colour from below now); the shade where the game gave none. With Path-Traced Ambient (the screen's shade the paths' own
// sky then) the cube by the scale learned before it (light_kept[2]).
float3 SkyLight(float3 direction, float3 shade) {
  if (sun[uint2(3, 0)].w == 0.f) return shade;
  if ((path_flags & PATH_KEEP_CUBE) != 0u) return AmbientCube(direction) * sun[uint2(4, 0)].w * KEPT_CUBE_SHARE;
  const float4 scale = light_kept[2];
  if ((path_flags & PATH_AMBIENT) != 0u && scale.w > 0.f) return scale.rgb * AmbientCube(direction);
  return shade * AmbientCube(direction) / max(AmbientCubeMean(), 1.00006895e-4f);
}

// Path-Traced Ambient: the camera rays' sky scaled so an open surface gets the game's own ambient at its normal, in the
// game's colour and brightness (ATN's debug29-30: the learned scale's sky came out darker and warmer): OpenSky over the
// sky's light a cosine-weighted ray brings there on average. 1 without. SkyLight is the cube's faces by the direction's
// squared components (every branch), whose cosine means over the hemisphere around `normal` are (1 + n_a^2) / 8 + n_a / 4
// for face a+ and (1 + n_a^2) / 8 - n_a / 4 for a- (16 fixed directions left open walls 1.6% dark under the harness's
// cube, colours shifted up to 1.7%: reference suite I4, test/tw_rt_open_sky).
float3 SkyCalibration(float3 normal) {
  if ((path_flags & PATH_AMBIENT) == 0u || sun[uint2(3, 0)].w == 0.f) return 1.f;
  const float3 shade = light_kept[0].rgb;
  const float3 base = (1.f + normal * normal) * 0.125f;
  const float3 side = normal * 0.25f;
  const float3 open = SkyLight(float3(1.f, 0.f, 0.f), shade) * (base.x + side.x) + SkyLight(float3(-1.f, 0.f, 0.f), shade) * (base.x - side.x)
                      + SkyLight(float3(0.f, 1.f, 0.f), shade) * (base.y + side.y) + SkyLight(float3(0.f, -1.f, 0.f), shade) * (base.y - side.y)
                      + SkyLight(float3(0.f, 0.f, 1.f), shade) * (base.z + side.z) + SkyLight(float3(0.f, 0.f, -1.f), shade) * (base.z - side.z);
  return OpenSky(normal) / max(open, 1.0001094e-4f);
}

// Path-Traced Ambient's sky arriving at a surface the screen shows (`world`, facing `normal`): the last paths' own there
// (own_sky at its bounce texel where last frame saw it), else the open sky as the game's ambient (or the learned shade
// without the game's cube).
float3 ScreenSky(float3 world, float3 normal) {
  uint2 previous_pixel;
  if ((path_flags & PATH_SKY_HISTORY) != 0u && SeenLastFrame(world, previous_pixel)) {
    const float4 kept = own_sky[((path_flags & PATH_SKY_PARITY) != 0u) ? 0u : 1u][min(previous_pixel / max(bounce_scale, 1u), uint2(bounce_width, bounce_height) - 1u)];
    if (kept.w > 0.f) return kept.rgb;
  }
  return (sun[uint2(3, 0)].w != 0.f) ? OpenSky(normal) : KeptShade();
}

// With Path-Traced Ambient and the game's sun light (SunLightGiven) the light a surface the screen shows at `pixel` sends
// back, of no view, as a surface's nobody saw: its base colour `albedo` lit by the sun (by the traced visibility at
// `pixel` where this frame's) and Path-Traced Ambient's own sky there (ScreenSky). The screen's light holds the game's
// sun and sky specular toward the camera (Attila's sun light shaders add them to the diffuse light), not toward a path's
// start: taken as the light a surface sends everywhere, the faces in shade came out 14 to 22% brighter seen from a view
// toward the sun than from beside it (harness HARNESS_PEDESTAL; ATN 2026-11-13). With Torch Light in Path-Traced GI
// (LIGHTS_IN_PATHS) the local lights' too, as an unseen surface's (TorchLight by `light_seed`), or (T1, the PATH_REGIR
// builds) rt_lights' torch light at `pixel` where its tile listed every light reaching it: no rays.
float3 SeenDiffuseLight(uint2 pixel, float3 world, float3 normal, float3 albedo, uint4 light_seed) {
  const float visibility = ((path_flags & PATH_SUN_TRACED) != 0u) ? traced_visibility[pixel] : -1.f;
  const float3 surface = world + normal * SurfaceOffset(distance(world, Camera()));
  float3 light_leaving = SunLit(surface, world, normal, albedo, 0.f, visibility) + albedo * ScreenSky(world, normal);
  if (TORCH_LIGHT_IN_PATHS && (path_flags & PATH_LOCAL_LIGHTS) != 0u) {
#if defined(SEEN_TORCH_LIGHT)
    // The reference build's (rt_reference.hlsli RefSeenTorchLight): every light's exact sum, not T1 / T2's draw.
    return light_leaving + albedo * SEEN_TORCH_LIGHT(surface, normal, light_seed);
#else
#if defined(PATH_REGIR)
    // ours: T1 (PT DI step 3, design 4): a screen hit takes rt_lights' torch light at its pixel (that tile's listed
    // lights' LightArriving times rt_lights' kept visibility bits, its own temporal reuse), no ray; probe seen / unseen
    // x1.07 at 29 / 128 lights (pd3r_ S5: gate not met, the base neither).
    const float4 traced = ((lights_in_bounce & LIGHTS_TORCH_IRRADIANCE) != 0u) ? torch_irradiance[pixel] : 0.f;
    if (traced.a > 0.f) return light_leaving + albedo * traced.rgb;
#endif
    light_leaving += albedo * TorchLight(surface, normal, light_seed);
#endif
  }
  return light_leaving;
}

// The light leaving a surface a ray met (false: nobody knows it): the screen's now where it shows that face, else (without
// this frame's light) last frame's, else the radiance cache's at the face `hit_normal` turns to (SHaRC's instead in
// PathRadiance with SHaRC Radiance Cache), unless `cached` is false.
bool HitLight(float3 hit, float3 hit_normal, out float3 light_there, bool cached = true) {
  light_there = 0.f;
  uint2 pixel;
  if ((path_flags & PATH_LIGHT) != 0u && SeenNow(hit, hit_normal, pixel)) {
    if ((path_flags & PATH_LIGHT_FINAL) != 0u) {
      light_there = max(light[pixel], 0.f);
      return true;
    }
    const float3 screen_light = max(light[min(pixel / max(bounce_scale, 1u), uint2(bounce_width, bounce_height) - 1u)], 0.f);
    if ((path_flags & PATH_KEEP_LIGHT) == 0u) {
      light_there = screen_light;
      return true;
    }
    const float3 albedo = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : HitAlbedo(hit, hit_normal);
    if (SunLightGiven()) {
      // The lights picked by the hit's own position (no frame): Validate's look at a reservoir's surface picks what its
      // path did (REUSE_TEST_SEEN_LIGHTS_FRAME, tests: keyed by the frame too).
      light_there = SeenDiffuseLight(pixel, hit, hit_normal, albedo, uint4(asuint(hit.xy), asuint(hit.z) ^ (((reuse_tests & REUSE_TEST_SEEN_LIGHTS_FRAME) != 0u) ? frame * 2654435769u : 0u), DIM_SEEN_LIGHTS));
    } else {
      // Path-Traced Ambient took the game's ambient away from the screen's light: the surface's base colour x the kept
      // shade (as an unseen surface's) in its place (walls a path met brought back almost nothing: ATN's debug29, dark).
      light_there = screen_light + albedo * KeptShade();
    }
    return true;
  }
  // Last frame's colour is the DLAA input: in Attila the tone mapper's output, in other units than this frame's light. Only
  // for games that pass none.
  if ((path_flags & (PATH_LIGHT | PATH_LIGHT_FINAL)) == 0u && SeenLastFrame(hit, pixel)) {
    light_there = PreviousLight(pixel);
    return true;
  }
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
#if defined(PATH_ONE_COMPUTE) && !defined(CONTROL_PATH_ONE_TEXEL_HELD)
#define TEXEL_READ_AGAIN
#endif

#if defined(UNSEEN_IN_GROUP)
// A path's first surface the screen never saw, for its radiance cache add when the path ends (PathRadiance). The
// reflections of one sample a pixel keep it in group memory, not in registers across every bounce (Nsight GPU Trace at 4K:
// 29 -> 36% occupancy), and since D-2 the paths' compute builds of one ray a texel too (at 128 registers they gained
// nothing, gpu2_'s c3; at 96 they spill); the general build keeps registers. A thread's slot by its pixel (`seed` is
// ReflectPixel's or PathTraceTexel's id; groups of 8 x 8, rt_path.cs_6_5.hlsl): its own slot, no barrier. [OURS: +3 KB
// a group (64 x 48 B) beside the driver's ~5 KB; NVIDIA's caution that group memory "can also set limits to the
// occupancy" stands, D-2's Nsight gate D2-N decides.]
struct UnseenSurface {
  float3 position;
  float3 normal;
  float3 throughput;
  float3 radiance_before;
};
groupshared UnseenSurface unseen_surfaces[64];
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
static const uint PROBE_DEEPER = 6u;    // surfaces past it nobody knew: their own light, the last one's base colour x shade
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
// L_N = E a (1 - a^N) / (1 - a). a = probe_mode's bits 16-23 / 200 (0: 0.5); both kinds stay the highest.
static const uint PROBE_FURNACE = 19u;
static const uint PROBE_FURNACE_REFERENCE = 20u;
static const uint PROBE_REFERENCE_BOUNCES = 6u;
// A furnace path that met nothing left the closed box (u0f_ 12-01, ours: u0a1b_'s k0 smoke lost one path in ~2e7, each
// a whole tail of the closed form, never at its first ray): left out of the texel's mean, counted in its blue (ProbeTexel;
// the reference's accumulate keeps rgb, its w is the luminance). PROBE_GRAZING: a hit of the path before the miss came
// within 0.6 degrees of its surface (the test of where they leave).
static const float PROBE_GRAZING = 0.01f;
static uint probe_left = 0u;       // the furnace path: 0 stayed in the box, 1 left it, 2 left it after a grazing hit
static bool probe_grazed = false;  // a furnace hit of the path's within PROBE_GRAZING of its surface
static bool probe_running = false;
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

// R-117 (b)'s tail ray (TAIL_SKY_ASKED): every request in its lab builds, a request's Sky Light at Path End in the
// test-rows builds; R-575 (b)'s short first rays (SHORT_RANGE_ASKED): every request at PATH_SHORT_RANGE's metres in its lab
// builds, a request's Short Ray Light Fix at CONTACT_RANGE in the test-rows builds.
#if defined(PATH_TAIL_SKY) || defined(MUTANT_TAIL_X3) || defined(MUTANT_TAIL_COIN) || defined(PATH_TEST_ROWS)
float FirstRange();  // below (R-117 (b)'s tail ray); the off build keeps hab's function order, so its DXIL stays hab's
#define TAIL_OPEN_TIMES * tail_open
#if defined(PATH_TEST_ROWS) && !defined(PATH_TAIL_SKY) && !defined(MUTANT_TAIL_X3) && !defined(MUTANT_TAIL_COIN)
#define TAIL_SKY_ASKED ((lights_in_bounce & LIGHTS_TAIL_SKY) != 0u)
#else
#define TAIL_SKY_ASKED true
#endif
#else
#define TAIL_OPEN_TIMES
#endif
#if defined(PATH_SHORT_RANGE) || defined(PATH_TEST_ROWS)
#define SHORT_GO_ON(value) value,
#if defined(PATH_SHORT_RANGE)
#define SHORT_RANGE_ASKED true
static const float SHORT_RANGE = PATH_SHORT_RANGE;
#else
#define SHORT_RANGE_ASKED ((lights_in_bounce & LIGHTS_SHORT_RANGE) != 0u)
static const float SHORT_RANGE = CONTACT_RANGE;
#endif
#else
#define SHORT_GO_ON(value)
#endif
#if defined(SHORT_RANGE_ASKED) || defined(MUTANT_SHORT_NO_DIRECT)
#define SCREEN_ROUTE_AND screen_route &&
#else
#define SCREEN_ROUTE_AND
#endif

// The light arriving along a ray (`first_distance`: how far its first surface is, 1e30: none; `first_normal` its normal;
// `sky_calibration`: SkyCalibration's, for the sky it meets first; `path`: its path id, rt_scene.hlsli DIM_*; `may_relearn`:
// CACHE_RELEARN of its hits leave the cache out; `short_go_on`: with SHORT_RANGE_ASKED a first surface nearer than
// SHORT_RANGE skips the screen's light, the Light Bounce's paths and the probe's camera rays that stand for them).
float3 PathRadiance(float3 origin, float3 direction, float range, float3 sky_calibration, uint2 seed, uint path, bool may_relearn,
                    SHORT_GO_ON(bool short_go_on) out float first_distance, out float3 first_normal) {
  first_distance = 1e30f;
  first_normal = 0.f;
  float3 radiance = 0.f;
  float3 throughput = 1.f;
  const float4 shade = float4(KeptShade(), light_kept[1].w);  // w: the sun's light known
  float3 leaving_normal = 0.f;  // past the first vertex: the surface the ray left (its sky's SkyCalibration)
  bool unseen = false;
#if defined(UNSEEN_IN_GROUP)
  const uint unseen_slot = (seed.y & 7u) * 8u + (seed.x & 7u);
#else
  float3 unseen_position = 0.f;
  float3 unseen_normal = 0.f;
  float3 unseen_throughput = 1.f;
  float3 radiance_before = 0.f;
#endif
  [loop]
  for (uint vertex = 0u; vertex <= PATH_BOUNCES; ++vertex) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = (vertex == 0u) ? range : bounce_range;
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    // Shader execution reordering (DXR 1.2, rt_path_ser.lib_6_9.hlsl) at every surface a path meets (X13): the hit as
    // a HitObject (HitObject::FromRayQuery of the query that committed it) plus a 1-bit hint; a miss runs in place. The
    // bit: the surface is off the screen (the projection alone), so it takes the unseen route (its own sun and lights,
    // the path going on) where an on-screen hit mostly ends on the screen's light. Every thread keeps its own path: the
    // same light as without it.
    // src: RTXPT PathTracerSample.hlsl:152-154 (MaybeReorderThread(hit, hint, 1) at every bounce, a miss shaded inline
    // before it) and SERUtils.hlsli:43-52 (FromRayQuery); hlsl-specs 0027 "HitObject::FromRayQuery",
    // "MaybeReorderThread with HitObject and coherence hint". No code copied. src: this repo's
    // talesofarise/rt_path.hlsli:40-48 and :101 (REORDER: FromRayQuery + MaybeReorderThread(hit, hint, 4) at a
    // path's first hit, the hint from its instance).
    // dev: RTXPT sets the hit group's shader table index (its materials' closest-hit records); ours has no hit group
    // records, and a HitObject from a RayQuery with none set needs no valid record (0027 "MaybeReorderThread with
    // HitObject"), so the sort is the hit's own (implementation-defined); the hint is ours, the unseen route's branch.
    // CONTROL_SER_FIRST_HINT: the hint alone at a path's first surface, no HitObject (before X13).
#if defined(PATH_REORDER) && defined(CONTROL_SER_FIRST_HINT)
    if (vertex == 0u && hit) {
      const float4 clip = ClipOf(origin + direction * query.CommittedRayT(), view_projection);
      const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
      dx::MaybeReorderThread((clip.w <= 0.f || any(uv < 0.f) || any(uv >= 1.f)) ? 1u : 0u, 1u);
    }
#elif defined(PATH_REORDER)
    if (hit) {
      const float4 clip = ClipOf(origin + direction * query.CommittedRayT(), view_projection);
      const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
#if defined(SURFACE_HIT_OBJECT)
      const dx::HitObject hit_object = query_object;  // rt_scene.hlsli TRACE_SURFACE's (TraceSurface's out)
#else
      const dx::HitObject hit_object = dx::HitObject::FromRayQuery(query);  // TRACE_SURFACE's RayQuery itself
#endif
      dx::MaybeReorderThread(hit_object, (clip.w <= 0.f || any(uv < 0.f) || any(uv >= 1.f)) ? 1u : 0u, 1u);
    }
#endif
    if (!hit) {
#if defined(PATH_PROBE)
      if (ProbeFurnace()) {
        probe_left = probe_grazed ? 2u : 1u;
        break;
      }
#endif
      // Past the first surface the sky (the game's ambient by direction); from the camera's pixel the game's own
      // ambient covers it, but with Path-Traced Ambient (the game's taken away: the paths' the occluded sky).
      // A solid cut-out stops the ray in TRACE_SURFACE (X10), so no sky through one; CONTROL_SURFACE_CUT_OUTS_CULLED's
      // TRACE_SURFACE culls them, and its sky test for the pixel itself stays with it (asked of every ray that escapes, the
      // bounce and the reflections cost 7 to 8% more, 4K harness). Past it calibrated at the surface the ray left, as the
      // first ray's at its start and the screen's open sky (OpenSky): uncalibrated, Kept Cube's sky left the off-screen hits'
      // light 2.2% dark on box faces (reference suite step 2, contact_sky). Its grass ray keeps Occluded's cap beside
      // OCCLUDED_KIND_A (GRASS_STILL: the grass windows the cap exists for, as the trace pass's AO keeps it, D-3 1.2).
      if (vertex > 0u) {
        const float3 sky_there = throughput * SkyLight(direction, shade.rgb) * SkyCalibration(leaving_normal);
        radiance += sky_there;
#if defined(PATH_PROBE)
        probe_sky += sky_there;
#endif
      } else if ((path_flags & PATH_AMBIENT) != 0u && !Occluded(origin, direction, min(range, GRASS_AMBIENT_RANGE), GRASS_STILL)
#if defined(OPACITY_MICROMAPS) && defined(CONTROL_SURFACE_CUT_OUTS_CULLED)
                 && !Occluded(origin, direction, range, CUT_OUTS)
#endif
      ) {
        radiance += SkyLight(direction, shade.rgb) * sky_calibration;
      }
      break;
    }
    const float3 position = origin + direction * query.CommittedRayT();
    if (vertex == 0u) first_distance = query.CommittedRayT();
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const float3 normal = HitNormal(record_index, query.CommittedPrimitiveIndex(), direction, query.CommittedObjectToWorld3x4());
    float3 light_there;
    // CACHE_RELEARN of the paths leave the radiance cache out and go on: a cell nobody sees took its first frame's paths and
    // kept them until it was dropped, as only a path that found no light there adds to it. The light from out of sight never
    // followed a change, the count of bounces among them (ATN: Bounces showed nothing). Not the reflections': a mirror's one
    // ray a frame, no history, no filter, showed each re-rolled hit as a warm dot jumping about a paused picture (ATN: water).
    const bool relearn = may_relearn && Random(uint4(seed, frame, DIM_PATH_RELEARN + path * 32u + vertex * 2u)) < CACHE_RELEARN;
    // No cached answer for a ray shorter than its cell (as SHaRC's): the cell may be the ray's own start's.
    // The Light Bounce's paths (`may_relearn`): a first surface the screen answers keeps its normal too. Without it ReSTIR GI
    // moved such a sample with a Jacobian of 1 and without ContactShade's re-scale, as if it were the sky (PT DI step 2's
    // reference suite, G0). The reflections' keep none (their Validate asks the screen alone of them).
    // Own ReSTIR (Glossy)'s twins keep it for every first surface: a reconnection needs it (d_r1558_1209 4.2).
#if defined(REFLECT_WIDE)
    if (vertex == 0u) first_normal = normal;
#else
    if (vertex == 0u && may_relearn) first_normal = normal;
#endif
    // R-575 (b) (gi_route_1208.md 3.2): a first surface nearer than SHORT_RANGE skips the screen's light, which lacks
    // that face's own bounce (at a concave junction mostly the receiver's), and takes the unseen route: its own sun and
    // lights, the path going on. src: NVIDIA SHaRC docs Integration.md:143 (no cached answer for a segment shorter than
    // its voxel), RTXPT PathTracerSHaRC.hlsli:272-276, Mueller et al. 2021 (NRC) sec. 3.4, Fig. 12; ours: the screen
    // route under that rule, the threshold ContactShade's CONTACT_RANGE (where reference round 2 put part of the gap).
#if defined(SHORT_RANGE_ASKED)
    const bool screen_route = !(SHORT_RANGE_ASKED && short_go_on && vertex == 0u && query.CommittedRayT() < SHORT_RANGE);
#elif defined(MUTANT_SHORT_NO_DIRECT)
    const bool screen_route = true;
#endif
    if (SCREEN_ROUTE_AND PROBE_SCREEN(vertex) && HitLight(position, normal, light_there, PROBE_CACHE() && !relearn && query.CommittedRayT() >= CacheCellSize(position))) {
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
#if defined(SHARC)
    // SHaRC Radiance Cache: what the screen does not know from SHaRC (by the surface's normal; not for a ray shorter than
    // its voxel's diagonal, SHaRC 1.8.3's rule; false: responsive lighting not skipped, it is off).
    const SharcHitData sharc_hit = {position, normal};
    if (query.CommittedRayT() > SharcVoxelSize(position) * 1.7320508f && SharcGetCachedRadiance(Sharc(), sharc_hit, light_there, false)) {
      radiance += throughput * light_there;
      break;
    }
#endif
    const float3 albedo = HitAlbedo(position, normal);
    const float offset = SurfaceOffset(distance(position, Camera()));
    const float3 surface = position + normal * offset;
#if defined(PATH_PROBE)
    if (ProbeFurnace()) {
      const uint albedo_code = (probe_mode >> 16) & 0xFFu;
      const float furnace_albedo = ((albedo_code == 0u) ? 100.f : (float)albedo_code) / 200.f;
      radiance += throughput * furnace_albedo;
      if (vertex == PATH_BOUNCES) break;
      throughput *= furnace_albedo;
      if (abs(dot(direction, normal)) < PROBE_GRAZING) {
        probe_grazed = true;
      }
      origin = LeavingOrigin(surface, direction, offset, query.CommittedRayT());
      direction = CosineDirection(normal, Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                  Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
      continue;
    }
#endif
    // Leaves, cloth and sails pass their share of light through (the sun's from behind; the path goes on through them
    // as often): green light under the trees.
    const uint record_flags = records[record_index].z >> 16;
    const float transmittance = ((record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) ? LEAF_TRANSMITTANCE : (((record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : 0.f);
    const float3 behind = position - normal * offset;
    const float3 emitted = UnseenLight(surface, behind, normal, albedo, transmittance,
                                       uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u))
#if defined(MUTANT_SHORT_NO_DIRECT)
                           * (screen_route ? 1.f : 0.f)
#endif
        ;
    // R-117 (b) (gi_route_1208.md 3.1, ATN Q50): the tail's open share. At the last vertex the path adds its surface's
    // base colour x KeptShade, the light of an open surface in shade (ATN's debug29 unseen-surface model); inside a
    // closed space the truth is ~0 (closed harness boxes x9.46 at 1 bounce). V: the ray the loop would trace next (its
    // origin, leaf / cloth pass and direction draws, unused at the last vertex today) finds no surface within
    // FirstRange, PT Ambient's open-sky reach (a deviation from the next ray's bounce_range: the tail stands for its
    // open shade). ours: no NVIDIA tracer has a tail model (RTXPT PathTracerHandleHit.hlsli:395-414 truncates cleanly,
    // arm C2); V is the paths' own visibility, SURFACE_OCCLUDED.
#if defined(TAIL_SKY_ASKED)
    float tail_open = 1.f;
    if (vertex == PATH_BOUNCES && TAIL_SKY_ASKED) {
#if defined(MUTANT_TAIL_X3)
      tail_open = 3.f;
#elif defined(MUTANT_TAIL_COIN)
      tail_open = (Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u + 1u)) < 0.5f) ? 1.f : 0.f;
#elif defined(LAB_TAIL_OPEN)
      tail_open = LAB_TAIL_OPEN;
#else
      const bool tail_through = transmittance > 0.f && Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)) < transmittance;
      const float3 tail_direction = CosineDirection(tail_through ? -normal : normal,
                                                    Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                                    Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
      if (SURFACE_OCCLUDED(tail_through ? behind : LeavingOrigin(surface, direction, offset, query.CommittedRayT()), tail_direction,
                           FirstRange())) {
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
    if (vertex == PATH_BOUNCES) probe_deeper += throughput * albedo * shade.rgb TAIL_OPEN_TIMES;
#endif
    if (!unseen) {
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
    if (vertex == PATH_BOUNCES) {
      radiance += throughput * (emitted + albedo * shade.rgb TAIL_OPEN_TIMES);
      break;
    }
    radiance += throughput * emitted;
    throughput *= albedo;
    const bool through = transmittance > 0.f && Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)) < transmittance;
    origin = through ? behind : LeavingOrigin(surface, direction, offset, query.CommittedRayT());
    leaving_normal = through ? -normal : normal;
    direction = CosineDirection(leaving_normal, Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                                Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
  }
  // The first unseen surface's light feeds the cache once the sun's light is known (the game's, or learned).
#if defined(UNSEEN_IN_GROUP)
  if (PROBE_ADDS() && unseen && shade.w > 0.f) {
    // MUTANT_D2_SLOT (tests only, D-2's D2-C: must change the picture): the next thread's slot, in the one-ray-a-texel
    // builds only (P1's; the reflections' group array predates D-2).
#if defined(MUTANT_D2_SLOT) && defined(PATH_ONE_COMPUTE)
    const UnseenSurface unseen_surface = unseen_surfaces[(unseen_slot + 1u) & 63u];
#else
    const UnseenSurface unseen_surface = unseen_surfaces[unseen_slot];
#endif
    if (all(unseen_surface.throughput > 1.0000807e-3f)) {
      CacheAdd(unseen_surface.position, unseen_surface.normal, (radiance - unseen_surface.radiance_before) / unseen_surface.throughput);
    }
  }
#else
  if (PROBE_ADDS() && unseen && shade.w > 0.f && all(unseen_throughput > 1.0000807e-3f)) {
    CacheAdd(unseen_position, unseen_normal, (radiance - radiance_before) / unseen_throughput);
  }
#endif
  return radiance;
}

struct Reservoir {
  float3 hit;
  float3 hit_normal;
  float3 light;   // leaving the surface toward the texel
  float weight;   // the resampling weights' sum while merging; W once finished
  float count;    // M: the samples it stands for
};

// A bounce texel's first rays' reach: Path-Traced Ambient's sky blocked as Ray-Traced AO's (within its reach, grass within
// GRASS_AMBIENT_RANGE): past it the sky (ATN 2026-10-30: the Light Bounce's 50 m made it far darker than RT AO's 6 m); the
// light bounced within it stays.
float FirstRange() {
  return ((path_flags & PATH_AMBIENT) != 0u) ? min(bounce_range, sky_range) : bounce_range;
}

// What a camera ray meets right beside its start lies in that start's own shade, which the light it brings back does not
// know: the underside of a dead body saw the ground under it as lit as the open ground, the body's lower edges glowed in
// the shade and no contact shadow showed (ATN's debug36 list).
float ContactShade(float hit_distance) {
  if ((reuse_tests & REUSE_TEST_NO_CONTACT) != 0u) return 1.f;
  return saturate(hit_distance / CONTACT_RANGE);
}

// The target function at a receiver: the sample's light (luminance) by the cosine toward it (the integrand without 1/pi),
// for a sample made at this receiver (its own, its history: the merges' and Finish's). 0 for a surface sample past this
// receiver's FirstRange (X02): its own rays end there (their sky, Own Sky Rays' mean or the sky sample, owns those
// directions), so such a sample lies outside its domain, and a neighbour's or the history's counted it twice (bright at
// the range's edge). ours: the target's support = the receiver's sampling domain (fidelity restir_gi_sharc_fog.md B2).
// Every merge inherits it: the history's, the spatial one's (the moved target below), G1's and G2's targets there. Not
// the reflections': their lobes' targets are LobeDensity's, to 1e4 m. CONTROL_TARGET_PAST_RANGE: today's (no test).
float ReuseTarget(float3 receiver, float3 receiver_normal, Reservoir reservoir) {
#if !defined(CONTROL_TARGET_PAST_RANGE)
  if (any(reservoir.hit_normal != 0.f) && distance(reservoir.hit, receiver) > FirstRange()) return 0.f;
#endif
  return Luminance(reservoir.light) * max(dot(receiver_normal, normalize(reservoir.hit - receiver)), 0.f);
}

// The same target for a sample made from another start (`sample_origin`: a neighbour's rays' start), whose light first moves
// to this receiver's ContactShade, kept in `reservoir` so the merge and the shading use the target's integrand: its light
// carried ContactShade at the neighbour's distance to the hit (a sample beside the neighbour's start, far from this one,
// stayed dark here; one beside this start lit it as if far). A surface's only (the sky's carried none); not in Lean Reuse,
// whose neighbour origin is its position, not its rays' start. REUSE_TEST_SKY_DIRECTION (G0): a sky sample (no surface, at
// its first ray's reach) moves too, as the same direction from this receiver (a point seen at another angle from here).
float ReuseTarget(float3 receiver, float3 receiver_normal, float3 sample_origin, inout Reservoir reservoir) {
  if ((REUSE_SUSPECTS & REUSE_TEST_SKY_DIRECTION) != 0u && all(reservoir.hit_normal == 0.f)
      && distance(reservoir.hit, sample_origin) >= 0.999f * FirstRange()) {
    reservoir.hit = receiver + (reservoir.hit - sample_origin);
  }
#if !defined(REUSE_LEAN)
  const float contact_there = ContactShade(distance(reservoir.hit, sample_origin));
  if (any(reservoir.hit_normal != 0.f) && contact_there > 1e-3f) {
    reservoir.light *= ContactShade(distance(reservoir.hit, receiver)) / contact_there;
  }
#endif
  return ReuseTarget(receiver, receiver_normal, reservoir);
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
// PairwiseWeights: its two numbers for a neighbour of W `neighbour_weight` counted `neighbour_count` (M_i x `neighbours`):
// x the canonical sample's share against it, y its merge weight (Own ReSTIR (Glossy) streams with them, ReflectPixel).
float2 PairwiseWeights(float neighbour_weight, float neighbour_count, float4 targets, float canonical_count) {
  const float neighbour_sum = neighbour_count * targets.x + canonical_count * targets.y;
  const float canonical_sum = neighbour_count * targets.z + canonical_count * targets.w;
  return float2((canonical_sum > 0.f) ? canonical_count * targets.w / canonical_sum : 1.f,
                (neighbour_sum > 0.f) ? targets.y * neighbour_weight * neighbour_count * targets.x / neighbour_sum : 0.f);
}
bool PairwiseMerge(inout Reservoir reservoir, inout float canonical_share, Reservoir neighbour, float4 targets, float neighbours,
                   float canonical_count, float random) {
  const float2 weights = PairwiseWeights(neighbour.weight, neighbour.count * neighbours, targets, canonical_count);
  canonical_share += weights.x;
  return Merge(reservoir, neighbour, weights.y, random);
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
                    float random, float3 receiver, float3 receiver_normal) {
  Merge(combined, canonical, canonical_target * canonical.weight * ((streamed > 0u) ? canonical_share : 1.f), random);
  const float target = ReuseTarget(receiver, receiver_normal, combined);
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

// W = the weights' sum over M times `target` (the sample kept's at the receiver; 0: nothing to show).
void Finish(inout Reservoir reservoir, float target) {
  reservoir.weight = (reservoir.count > 0.f && target > 0.f) ? reservoir.weight / (reservoir.count * target) : 0.f;
}

// REUSE_W_CLAMP in this receiver's units (W x cos / pi): a cosine ray's own W is pi / cos, so W <= 10 alone cut every
// sample past 72 degrees and darkened the shade beside boxes and walls (the reference harness: ATN's boxes -3.0 %).
void ClampWeight(inout Reservoir reservoir, float3 origin, float3 normal) {
  reservoir.weight = min(reservoir.weight, REUSE_W_CLAMP * 3.14159265f / max(dot(normal, normalize(reservoir.hit - origin)), 1e-3f));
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
  return F32ToF16Nearest(sqrt(min(weight, 4.29e9f)));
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
  reservoir.count = (float)(sample_point.w >> 16);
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
  reservoir.count = (float)(packed.y >> 16);
  reservoir.hit_normal = (packed.z != 0u) ? OctahedralDecode(packed.z) : 0.f;
  return reservoir;
#endif
}

// The normals packed never 0, the loads' "none": OctahedralEncode gives 0 for +z itself (ReSTIR GI took a hit facing +z
// for a sky sample and dropped a receiver's history facing +z each frame); 1 is +z with x 1 / 32767.
void StoreReservoir(RWTexture2D<ReservoirPoint> samples, RWTexture2D<ReservoirData> data, uint2 texel, Reservoir reservoir,
                    float3 receiver_normal) {
#if RT_RESERVOIR_COMPACT
  // A non-finite light or W: stored empty (the layout's comment).
  const bool finite = all(isfinite(reservoir.light)) && isfinite(reservoir.weight);
  const uint weight_count = PackWeight(reservoir.weight) | (min((uint)reservoir.count, 65535u) << 16);
  samples[texel] = uint4(asuint(reservoir.hit), finite ? weight_count : 0u);
  data[texel] = uint2(PackRgb9e5(reservoir.light), PackNormal16(reservoir.hit_normal) | (PackNormal16(receiver_normal) << 16));
#else
  samples[texel] = float4(reservoir.hit, reservoir.weight);
  data[texel] = uint4(F32ToF16Nearest(reservoir.light.r) | (F32ToF16Nearest(reservoir.light.g) << 16),
                      F32ToF16Nearest(reservoir.light.b) | (min((uint)reservoir.count, 65535u) << 16),
                      (dot(reservoir.hit_normal, reservoir.hit_normal) > 0.f) ? max(OctahedralEncode(reservoir.hit_normal), 1u) : 0u,
                      (dot(receiver_normal, receiver_normal) > 0.f) ? max(OctahedralEncode(receiver_normal), 1u) : 0u);
#endif
}

// A running average's value as an f16 texture (R16F / RGBA16F) keeps it: the nearest half (X11), stored exactly. A
// typed store of the float rounds toward zero on the 5090 (pdi5_ 11-26, testbin\scratch\pdi5_\f16store: typed R16_FLOAT
// and R16G16B16A16_FLOAT, as f32tof16, D3D11.3 3.2.2), so each frame's lerp toward a steady value stopped short below
// it: a dark bias of ~0.5-1 f16 ULP / blend share (fidelity rt_core.md B3). src: rt_scene.hlsli F32ToF16Nearest.
// CONTROL_F16_STORE_RAW: today's plain store.
float4 StoredHalf(float4 value) {
#if defined(CONTROL_F16_STORE_RAW)
  return value;
#else
  return f16tof32(uint4(F32ToF16Nearest(value.x), F32ToF16Nearest(value.y), F32ToF16Nearest(value.z), F32ToF16Nearest(value.w)));
#endif
}

// Lab lights of the reflections' hits (R-1558 bars 6a / 6c; never build.ps1's): LAB_REFLECT_CONSTANT_LIGHT every hit's 1,
// LAB_REFLECT_TWO_LIGHT 1 or 0 by a hash of its 25 cm cell (the same for every receiver of the point; builds without
// REFLECT_WIDE too: 6c's reference is a default twin). Else the light itself.
#if defined(LAB_REFLECT_CONSTANT_LIGHT) && defined(LAB_REFLECT_TWO_LIGHT)
#error "LAB_REFLECT_CONSTANT_LIGHT and LAB_REFLECT_TWO_LIGHT: one a build"
#endif
#if defined(LAB_REFLECT_TWO_LIGHT)
#define REFLECT_HIT_LIGHT(light, hit) ((float)(CacheHash(uint4(asuint(floor((hit) / 0.25f)), 0u)) & 1u))
#elif defined(LAB_REFLECT_CONSTANT_LIGHT)
#define REFLECT_HIT_LIGHT(light, hit) 1.f
#else
#define REFLECT_HIT_LIGHT(light, hit) (light)
#endif

// Validation of last frame's reservoir from `origin`: its light now (where the screen or the cache knows it; not with
// TORCH_REGIR) takes the stored light's place, and a change shortens the history (bright changes dimmed until they
// settle). The change (0: none, 1: all of the history goes). `contact`: its light in ContactShade's.
// A sample out of view now keeps its history (X01): the final ray (ReuseTexel's, ReflectPixel's) shades it 0. src: Lin et
// al. 2022, "Generalized Resampled Importance Sampling" (GRIS), as fidelity restir_gi_sharc_fog.md B1 derives it: dropping
// a technique by its own sample's visibility biases, E = int f (1 + q m_h), q = P(occluded), m_h ~ 20 / 21. The drop stays
// as the control: REUSE_TEST_VALIDATE_DROP's bit selects it (RENODX_TW_REUSE_VALIDATE_DROP, rt_d3d12.hpp).
float Validate(inout Reservoir previous, float3 origin, bool contact) {
  const float3 to_hit = previous.hit - origin;
  const float hit_distance = length(to_hit);
  if (hit_distance <= 9.999733e-4f || ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_DROP) != 0u && SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f))) {
    previous.count = 0.f;
    return 0.f;
  }
  // A contact sample without a normal is the Light Bounce's sky sample (Own Sky Rays off; a path's surface sample keeps its
  // normal): it keeps its light. HitLight would take a surface the screen shows beside its reach point for it (no sun), or
  // where none, OpenSky(normalize(0)): NaN, a W-clamp firefly.
  if (contact && all(previous.hit_normal == 0.f)) return 0.f;
  // R-575 (b)'s rule: a bounce sample nearer than SHORT_RANGE came by the unseen route, which HitLight does not take,
  // so it keeps its stored light, count and weight, as the sky sample does and as TORCH_REGIR keeps its light. src:
  // RTXDI-Library GI/TemporalResampling.hlsli:172, GI/Reservoir.hlsli:229 (the stored radiance kept, never re-read);
  // ours: the distance test. Its risk: a light change at such a hit ages out by REUSE_HISTORY only.
#if defined(SHORT_RANGE_ASKED) && !defined(LAB_SHORT_NO_VALIDATE_RULE)
  if (SHORT_RANGE_ASKED && contact && any(previous.hit_normal != 0.f) && hit_distance < SHORT_RANGE) return 0.f;
#endif
  // The cache's answer at the face of its stored normal, from a cell's size away at least (a reflection sample the screen
  // answered stored none: no face to look up).
  float3 light_now;
  const bool cached = (REUSE_SUSPECTS & REUSE_TEST_VALIDATE_NO_CACHE) == 0u && dot(previous.hit_normal, previous.hit_normal) > 0.f
                      && hit_distance >= CacheCellSize(previous.hit);
  // Such a sample under Path-Traced Ambient's sun light (the reflections', `contact` false; the screen's answer lit by
  // the normal, SeenDiffuseLight: without one no sun, and Attila's open sky NaN): the screen's normal where it shows it now.
  float3 hit_normal = previous.hit_normal;
  uint2 seen_pixel;
  if (!contact && all(hit_normal == 0.f) && SeenLightRelit() && SeenNow(previous.hit, hit_normal, seen_pixel)) {
    hit_normal = PixelNormal(seen_pixel, positions[seen_pixel]);
  }
  if (!HitLight(previous.hit, hit_normal, light_now, cached)) return 0.f;
  light_now = REFLECT_HIT_LIGHT(light_now, previous.hit);
  if (contact) {
    light_now *= ContactShade(hit_distance);
  }
  const float3 change = abs(previous.light - light_now) / max(previous.light + light_now, 1e-3f);
  const float ratio = Luminance(previous.light) / max(Luminance(light_now), 1e-8f);
  // Own ReSTIR (Glossy)'s twins have none: made for a luminance target, on its light-free W they scale the lobe's mass by
  // a light ratio (d_r1558_1209 4.2; REUSE_TEST_VALIDATE_NO_CUTS's form). The count's drop by the invalidity stays.
#if !defined(REFLECT_WIDE)
  if ((REUSE_SUSPECTS & REUSE_TEST_VALIDATE_NO_CUTS) == 0u) {
    previous.count *= clamp(ratio, 0.03f, 1.f);
    previous.weight *= clamp(ratio * 10.f, 0.01f, 1.f);
  }
#endif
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
// normal faces the ray that made it (rt_scene.hlsli HitNormal), so a receiver behind its surface (a thin two-sided card)
// gets 0, cut, not the front's light. src: RTXDI-Library Utils/Math.hlsli:144-151 (RTXDI_CalculatePartialJacobian's
// saturate), :153-166 (RTXDI_CalculateJacobian). Today's abs() is the control: REUSE_TEST_JACOBIAN_ABS's bit
// selects it (RENODX_TW_REUSE_JACOBIAN_ABS, rt_d3d12.hpp).
float ReuseJacobian(Reservoir other, float3 other_origin, float3 origin) {
  if (all(other.hit_normal == 0.f)) return 1.f;
  const float3 to_other = other_origin - other.hit;
  const float3 to_here = origin - other.hit;
  if ((REUSE_SUSPECTS & REUSE_TEST_JACOBIAN_ABS) != 0u) {
    return abs(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other)
           / max(abs(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here), 1e-8f);
  }
  return saturate(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other)
         / max(saturate(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here), 9.998409e-9f);
}

// LoadNeighbours' of last frame's positions (a history's ray start rebuilt: PlanarOf with them = last frame's Planar).
Neighbours PreviousNeighbours(uint2 pixel) {
  const int2 last = int2(width, height) - 1;
  Neighbours around;
  around.left = previous_positions[uint3(clamp(int2(pixel) - int2(1, 0), 0, last), previous_positions_slice)];
  around.right = previous_positions[uint3(clamp(int2(pixel) + int2(1, 0), 0, last), previous_positions_slice)];
  around.above = previous_positions[uint3(clamp(int2(pixel) - int2(0, 1), 0, last), previous_positions_slice)];
  around.below = previous_positions[uint3(clamp(int2(pixel) + int2(0, 1), 0, last), previous_positions_slice)];
  return around;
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

// The surface a bounce texel shows: its render pixel, world position (w: depth; 0: the sky), normal, rays' origin.
float4 TexelSurface(uint2 id, out float3 normal, out float3 origin) {
  const uint2 pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  // Its screen loads at once (LoadNeighbours).
  const float4 position = positions[pixel];
  const float3 guide = GuideNormal(pixel);
  const Neighbours neighbours = LoadNeighbours(int2(pixel));
  normal = 0.f;
  origin = position.xyz;
  if (position.w <= 0.f) return position;
  normal = PixelNormalOf(pixel, position, guide, neighbours);
  origin = StartPast(RayOrigin(position, normal, PlanarOf(position, normal, neighbours)), position);
  return position;
}

// Path tracing: a bounce texel's arriving light (the Light Bounce's trace output); with ReSTIR GI its paths' reservoir,
// merged with last frame's at the same surface (ReuseTexel writes the bounce).
void PathTraceTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  float3 normal;
  float3 origin;
  float4 position = TexelSurface(id, normal, origin);
  const bool reuse = (path_flags & PATH_REUSE) != 0u;
  if (reuse) {
    THIS_SURFACE_ORIGIN[id] = float4(origin, position.w);
    surface_normal[id] = float4(normal, 0.f);
  }
  const uint set = REUSE_SET;
  // With the game's sun light the sky its rays bring is kept for the light this surface sends back as the next frame's
  // paths meet it (ScreenSky).
  const bool sky_kept = (path_flags & (PATH_AMBIENT | PATH_SUN_LIGHT)) == (PATH_AMBIENT | PATH_SUN_LIGHT);
  const uint sky_set = ((path_flags & PATH_SKY_PARITY) != 0u) ? 1u : 0u;
  Reservoir reservoir = (Reservoir)0;
  if (position.w <= 0.f) {
    bounce[id] = 0.f;
    if (reuse) StoreReservoir(reuse_samples[set], reuse_data[set], id, reservoir, 0.f);
    if (sky_kept) own_sky[sky_set][id] = 0.f;
    return;
  }
#if defined(PATH_ONE_SAMPLE)
  // Its build for a request of one ray a texel (rt_path_one): the loop's sums and the reservoir are not kept across the
  // path (then 128 registers a thread at 4K, 29% occupancy; 96 and ~1 GB of spills a frame by 11-30: D-2's
  // UNSEEN_IN_GROUP and TEXEL_READ_AGAIN).
  const uint samples = 1u;
#else
  const uint samples = max(path_samples, 1u);
#endif
  const float3 sky_calibration = SkyCalibration(normal);
  const float first_range = FirstRange();
  // Path-Traced Ambient: the sky's samples too (ATN's debug29-30: without them its ambient was the ground's bounce alone,
  // darker and warmer over the reservoirs' 1-2 s).
  // Own Sky Rays: a reservoir shows one sample, whatever the rays, and a neighbour sees a sky sample (a point at the AO
  // range) at another angle, noise even where nothing blocks the sky. So the sky stays out: stratified rays as Ray-Traced
  // AO's, their plain mean (kept in the bounce for ReuseTexel to add).
  const bool sky_apart = (path_flags & PATH_SKY_APART) != 0u;
  const bool sky_samples = (path_flags & PATH_AMBIENT) != 0u && !sky_apart;
  // dev: the Own Sky Rays turn is interleaved gradient noise, a knowing departure from the Ray Reconstruction guide
  // (3.5, pp. 17-18), by analogy with rt_trace's AO turn (v96: Ray Reconstruction's residual a third of white noise's;
  // denoisers R25 / R26); unmeasured for these rays (X20's IGN table; G6's numbers to ATN). SKY_TURN_WHITE (a lab
  // arm, never build.ps1's; G6's numbers in motion): under Ray Reconstruction white noise instead, DIM_BAND_JITTER's
  // free index 1. dev: the paths' constants carry no RECONSTRUCTED bit (rt_d3d12.hpp's settings word for them:
  // TRACE_NRD_BOUNCE | RT_MICROMAPS), so PATH_PERMUTE stands for it (rt_d3d12.hpp's RT_PATH_RECONSTRUCTED ->
  // PATH_PERMUTE with ReSTIR GI, ATN's paths): without ReSTIR GI the arm is today's turn.
#if defined(SKY_TURN_WHITE)
  const float turn = ((path_flags & PATH_PERMUTE) != 0u) ? Random(uint4(id, frame, DIM_BAND_JITTER + 1u))
                                                         : InterleavedGradientNoise(float2(id));
#else
  const float turn = InterleavedGradientNoise(float2(id));
#endif
  const float band_jitter = Random(uint4(id, frame, DIM_BAND_JITTER));
  float3 sky = 0.f;
  float3 arriving = 0.f;
  float hit_sum = 0.f;
#if defined(TEXEL_READ_AGAIN)
  // D-2 P2: the one ray's values the reuse merges after the path (samples is 1: copies, no new live state).
  float3 ray_direction;
  float ray_distance;
  float3 ray_normal;
  float3 ray_light;
#endif
  // NRD_HIT_CLAMP (lab helpers; off by default, ATN 12-04: judged by eye in the game batch first), D-25 G2b: REBLUR's
  // hit distance, a ray's part, each ray clamped at REBLUR's normalization f, a miss
  // (1e30) counts as f, open [OFFICIAL: NRD README.md:333-344 and NRD-Sample TraceOpaque.cs.hlsl:732-758, :778: each
  // path's hitT normalized, then averaged; NRD.hlsli:55-58: "normalized hit distance is AO", an open ray is 1;
  // NRD-Sample Shared.hlsli:144, a miss's INF saturated to 1]. [OURS: clamped in metres at f and the mean stored, not
  // the normalized mean: nrd_hit_distance stays metres (R16F) for NRD_HIT_TRACE and the front's one normalization,
  // equal to NRD's order in real arithmetic, up to R16F's rounding; under Path-Traced AO a ray past the AO range is a
  // miss, its radiance the sky (ATN 10-30), where NRD-Sample traces to INF.] f at the texel's surface (TexelSurface's
  // centre pixel, the bounce front's) after the ray, so nothing new is live across its trace; with TEXEL_READ_AGAIN
  // (one ray, D-2) after the path, from the re-read surface. Without it (the default): a miss counts first_range and
  // hits past f are kept, as rt_bounce.cs_6_5.hlsl's.
#if defined(NRD_HIT_CLAMP)
#define REBLUR_PATH_HIT(distance) min(distance, ReblurHitNormalization(position.xyz, view_projection[3]))
#else
#define REBLUR_PATH_HIT(distance) min(distance, first_range)
#endif
  [loop]
  for (uint path = 0u; path < samples; ++path) {
    const float3 direction = CosineDirection(normal,
                                             sky_apart ? ((float)path + band_jitter) / (float)samples
                                                       : Random(uint4(id, frame, DIM_FIRST_DIRECTION + path * 2u)),
                                             sky_apart ? frac(turn + (float)path * 0.618034f)
                                                       : Random(uint4(id, frame, DIM_FIRST_DIRECTION + path * 2u + 1u)));
    float first_distance;
    float3 first_normal;
    const float3 sample_light = PathRadiance(origin, direction, first_range, sky_calibration, id, path, true, SHORT_GO_ON(true)
                                             first_distance, first_normal)
                                * ContactShade(first_distance);
    arriving += sample_light;
#if !defined(TEXEL_READ_AGAIN)
    hit_sum += REBLUR_PATH_HIT(first_distance);
#endif
    if (first_distance >= 1e29f) sky += sample_light;
#if defined(TEXEL_READ_AGAIN)
    ray_direction = direction;
    ray_distance = first_distance;
    ray_normal = first_normal;
    ray_light = sample_light;
#else
    // Cosine-weighted rays: the target over their density is pi times the light's luminance.
    Reservoir candidate;
    candidate.hit = origin + direction * min(first_distance, first_range);
    candidate.hit_normal = first_normal;
    candidate.light = sample_light;
    candidate.count = 1.f;
    candidate.weight = 0.f;
    Merge(reservoir, candidate, (first_distance < 1e29f || sky_samples) ? 3.14159265f * Luminance(sample_light) : 0.f,
          Random(uint4(id, frame, DIM_FIRST_MERGE + path * 2u)));
#endif
  }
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
  hit_sum = REBLUR_PATH_HIT(ray_distance);
#endif
#undef REBLUR_PATH_HIT
  if (sky_kept) own_sky[sky_set][id] = float4(sky / samples, 1.f);
  // REBLUR's hit distance: this texel's own rays' mean, with ReSTIR GI too (X23), not the reservoir's chosen sample's (a
  // pick by the target, which src: NRD.hlsli:521 says "cannot be simply passed"). CONTROL_NRD_CHOSEN_HIT: today's (the
  // reuse writes the chosen sample's, ReuseTexel).
#if defined(CONTROL_NRD_CHOSEN_HIT)
  if (!reuse && (path_flags & PATH_NRD) != 0u) nrd_hit_distance[id] = hit_sum / samples;
#else
  if ((path_flags & PATH_NRD) != 0u) nrd_hit_distance[id] = hit_sum / samples;
#endif
  if (!reuse) {
#if defined(NRD_HIT_TRACE)
    bounce[id] = float4(arriving / samples, hit_sum / samples);
#else
    bounce[id] = float4(arriving / samples, distance(position.xyz, Camera()));
#endif
    return;
  }
#if defined(TEXEL_READ_AGAIN)
  // D-2 P2: the rays' origin and the normal as this thread wrote them before the path (THIS_SURFACE_ORIGIN, u86 / u87
  // or the controls' u58, and surface_normal, u59: all R32G32B32A32_FLOAT, the same bits). A thread's own UAV write
  // read back needs no barrier [OFFICIAL: D3D11.3 Functional Spec 7.14.4: the first cache level is per thread group;
  // only another group's writes need globallycoherent]; the path's sample merges here, after them (the reservoir is
  // read only in this branch; Merge is pure, Random a hash).
  // MUTANT_D2_ORIGIN (tests only, D2-C: must change the picture): the origin one ulp off.
  origin = THIS_SURFACE_ORIGIN[id].xyz;
#if defined(MUTANT_D2_ORIGIN)
  origin.x = asfloat(asuint(origin.x) + 1u);
#endif
  normal = surface_normal[id].xyz;
  // The loop's merge, written once more for the one ray [OURS: a shared function reordered the general builds'
  // DXIL (D2-H: 48 headers), so the loop keeps today's text].
  Reservoir candidate;
  candidate.hit = origin + ray_direction * min(ray_distance, first_range);
  candidate.hit_normal = ray_normal;
  candidate.light = ray_light;
  candidate.count = 1.f;
  candidate.weight = 0.f;
  Merge(reservoir, candidate, (ray_distance < 1e29f || sky_samples) ? 3.14159265f * Luminance(ray_light) : 0.f,
        Random(uint4(id, frame, DIM_FIRST_MERGE)));
#endif
  uint2 previous_pixel;
  if ((path_flags & PATH_REUSE_HISTORY) != 0u && SeenLastFrame(position.xyz, previous_pixel)) {
#if defined(REUSE_HISTORY_TRACE)
    surface_normal[id].w = 1.f;
#endif
    uint2 previous_texel = previous_pixel / bounce_scale;
    // Under Ray Reconstruction a neighbour's in its 2 x 2 texels, a different one each frame (permutation sampling: it
    // takes neighbouring texels' samples as independent).
    if ((path_flags & PATH_PERMUTE) != 0u) previous_texel ^= uint2(frame & 1u, (frame >> 1) & 1u);
    previous_texel = min(previous_texel, uint2(bounce_width, bounce_height) - 1u);
    Reservoir previous = LoadReservoir(reuse_samples[1u - set], reuse_data[1u - set], previous_texel);
    // Last frame's reservoir was made for a surface facing about the same way and at its depth (its texel's centre pixel;
    // CONTROL_HISTORY_NO_DEPTH: the normal alone, today's), else a new history starts.
    if (dot(LoadReceiverNormal(reuse_data[1u - set], previous_texel), normal) < 0.8f) previous.count = 0.f;
    const float4 held = previous_positions[uint3(min(previous_texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u),
                                                 previous_positions_slice)];
#if !defined(CONTROL_HISTORY_NO_DEPTH)
    if (!HistoryDepthMatches(held, position.xyz)) previous.count = 0.f;
#endif
    // The temporal shift (X04, F-T1, F-T1K): the history's sample was made from last frame's rays' start at the texel
    // taken (under PATH_PERMUTE a 2 x 2 neighbour), so it moves here as the spatial merge's does: by the reconnection
    // Jacobian and its 0.1-10 cut, and its light to this receiver's ContactShade (the 4-argument ReuseTarget). That start
    // is the one kept (surface_origins' other set, written by that texel's paths last frame), so each move divides by the
    // factor the light carries and the moves telescope: in a held frame the stored light stays bit for bit (J, an fp32
    // rcp and mul, may land 1 ulp off 1 and reaches W alone, bounded), in motion f16 rounding per move.
    // src: RTXDI-Library GI/TemporalResampling.hlsli:98 (the temporal surface: the permuted pixel's previous G-buffer,
    // kept, not rebuilt) and :151-156 (RTXDI_CalculateJacobian from it, weightSum x J); RTXDI FullSample
    // RAB_SpatialHelpers.hlsli:37-40 (RAB_ValidateGISampleWithJacobian: 0.1-10; deviation, older code shared with the
    // spatial merge: its :45 also clamps J to 1/3-3, ours does not); Ouyang et al. 2021 Eq. 11 (the radiance stored at
    // the sample's point, the target at the receiver). ours: the rays' start in place of RTXDI's surface position, and
    // ContactShade is receiver-dependent, so it moves with the shift: the stored light carries it at its own start's
    // distance (J3 D4: the permuted hop, with this texel's offset on the neighbour's position and no move, carried all of
    // X10's excess; at centimetre cut-out hits on depth edges by inference). One start feeds the Jacobian and the move.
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
      const float3 held_normal = LoadReceiverNormal(reuse_data[1u - set], previous_texel);
      const uint2 held_pixel = min(previous_texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
      const Neighbours around = PreviousNeighbours(held_pixel);
      held_origin = StartPast(RayOrigin(held, held_normal, PlanarOf(held, held_normal, around)), held);
    }
#else
    const float4 kept_start = surface_origins[1u - set][previous_texel];
    const float3 held_origin = (kept_start.w > 0.f) ? kept_start.xyz : origin;
#endif
    const float jacobian = ReuseJacobian(previous, held_origin, origin);
    if (ShiftCut(jacobian, (REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) == 0u)) previous.count = 0.f;
    // deviation (ours, from the spatial merge's, whose merge target moves it): the move once, before Validate, which
    // compares the stored light with, and relights it at, this receiver's ContactShade (after it, a relit light moved twice).
    ReuseTarget(origin, normal, held_origin, previous);
#endif
    float invalidity = 0.f;
    if (previous.count > 0.f && previous.weight > 0.f && frame % REUSE_VALIDATION_PERIOD == 0u && (reuse_tests & REUSE_TEST_NO_VALIDATE) == 0u) {
      invalidity = Validate(previous, origin, true);
    }
    // REUSE_TEST_HISTORY_PLAIN (G0): the cap without the rays.
    previous.count = min(previous.count, exp2(log2(REUSE_HISTORY) * (1.f - invalidity)) * (((REUSE_SUSPECTS & REUSE_TEST_HISTORY_PLAIN) != 0u) ? 1u : samples));
    // deviation: from G22 Eq. 36 (Talbot over {canonical, history}): 1 / M, because our target has no visibility and the
    // history comes from a surface facing the same way at the reprojected point, so Talbot's weights reduce to 1 / M; the
    // bias left is the visibility domain, RTXDI's Raytraced temporal's (unified_pt.md:1771-1784, fa2 B6). No Talbot code.
    Merge(reservoir, previous, ReuseTarget(origin, normal, previous) * previous.weight * previous.count * jacobian,
          Random(uint4(id, frame, DIM_HISTORY_MERGE)));
  }
  Finish(reservoir, ReuseTarget(origin, normal, reservoir));
#if defined(REUSE_CLAMP_TRACE)
  Reservoir history_clamped = reservoir;
  ClampWeight(history_clamped, origin, normal);
  surface_normal[id].w = (history_clamped.weight < reservoir.weight) ? 1.f : 0.f;  // ReuseTexel reads it into the bounce
#endif
#if !defined(REUSE_W_CLAMP_OFF)
  if ((REUSE_SUSPECTS & REUSE_TEST_NO_HISTORY_CLAMP) == 0u) ClampWeight(reservoir, origin, normal);
#endif
  StoreReservoir(reuse_samples[set], reuse_data[set], id, reservoir, normal);
  if (sky_apart) bounce[id] = float4(sky / samples, 0.f);
}

#if defined(PATH_PROBE)
// RENODX_TW_PATH_PROBE (its build alone; after PathTraceTexel, whose paths keep the cache and own_sky as without it): the
// mode's light at each bounce texel into the bounce (rgb; w the share of rays that met the texel's own surface, 5 cm
// away, and with PROBE_SEEN took the screen's route there: 1 where the mode means what it says). No cache adds.
// The furnace's paths that left the box: out of rgb's mean, blue then less by 1/64 each (2/64 after a grazing hit).
void ProbeTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  float3 normal;
  float3 origin;
  const float4 position = TexelSurface(id, normal, origin);
  if (position.w <= 0.f) {
    bounce[id] = 0.f;
    return;
  }
  const uint kind = probe_mode & 0xFFu;
  // At most 94 rays: their path ids (33 + ray) x 32 stay inside Random's 4096 indices a kind.
  const uint rays = clamp((probe_mode >> 8) & 0xFFu, 1u, 94u);
  const uint2 pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float3 base = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO;
  if (kind >= PROBE_SEEN_SUN && kind < PROBE_FURNACE) {
    const float visibility = ((path_flags & PATH_SUN_TRACED) != 0u) ? traced_visibility[pixel] : -1.f;
    const float3 surface = position.xyz + normal * SurfaceOffset(distance(position.xyz, Camera()));
    float3 value = base;
    if (kind == PROBE_SEEN_SUN) value = SunLit(surface, position.xyz, normal, base, 0.f, visibility);
    if (kind == PROBE_SEEN_SKY) value = base * ScreenSky(position.xyz, normal);
    if (kind == PROBE_ALBEDO_UNSEEN) value = HitAlbedo(position.xyz, normal);
    if (kind == PROBE_UNSEEN_SUN) value = SunLit(surface, position.xyz, normal, base, 0.f, -1.f);
    if (kind == PROBE_UNSEEN_LOCAL) {
      value = 0.f;
      [loop]
      for (uint ray = 0u; ray < rays && (path_flags & PATH_LOCAL_LIGHTS) != 0u; ++ray) {
        value += UnseenLight(surface, position.xyz, normal, base, 0.f, uint4(id, frame, DIM_PROBE_LIGHTS + ray * 2u)) - SunLit(surface, position.xyz, normal, base, 0.f, -1.f);
      }
      value /= rays;
    }
    if (kind == PROBE_LIGHTS_PICKED) {
      value = 0.f;
      [loop]
      for (uint ray = 0u; ray < rays; ++ray) value += base * TorchLight(surface, normal, uint4(id, frame, DIM_PROBE_LIGHTS + ray * 2u));
      value /= rays;
    }
    if (kind == PROBE_LIGHTS_ALL) {
      value = 0.f;
      [loop]
      for (uint index = 0u; index < min(light_count, TORCH_LIGHT_COUNT); ++index) {
        float3 direction;
        float light_distance;
        const float3 arriving = LightArriving(index, surface, normal, direction, light_distance);
        if (Luminance(arriving) <= 0.f || OCCLUDED_KIND_A(surface, direction, light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance), NO_GRASS_SMOKE)) continue;
        value += base * arriving;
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
      const float3 arriving = PathRadiance(origin, direction, first_range, sky_calibration, id, 33u + ray, true, SHORT_GO_ON(true) first_distance, first_normal);
      if (probe_left != 0u) {
        left_marks += (float)probe_left;
        continue;
      }
      sum += arriving * (ProbeFurnace() ? 1.f : ContactShade(first_distance));
      valid += 1.f;
      continue;
    }
    const float3 light_leaving = PathRadiance(position.xyz + normal * 0.05f, -normal, 0.1f, 1.f, id, 33u + ray, true, SHORT_GO_ON(false) first_distance, first_normal);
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
  bounce[id] = float4(sum / max(valid, 1.f) - float3(0.f, 0.f, left_marks / 64.f), valid / rays);
}
#endif

#if defined(REUSE_BOIL)
// The boiling filter (its rt_reuse_boil build only; RENODX_TW_REUSE_BOIL, tests): NVIDIA's RTXDI-Library 3.2 boiling filter
// (NVIDIA RTX SDKs License; build.ps1 compiles its header from the copy in build\downloads\rtxdi: not part of this file; the
// helper's notices, credits.hpp, carry NVIDIA's sentence) on this frame's reservoirs between the paths and ReuseTexel, in
// place: a texel whose light x W stands far above its 8 x 8 group's mean (RTXDI's GI weight) is emptied, so neither its
// neighbours, its own bounce, next frame's history nor Reflection Reuse see it. Its groupshared sums are sized for waves of
// 32 lanes or more (RTXDI_BOILING_FILTER_MIN_LANE_COUNT, unchecked inside): narrower waves (Intel at 8 / 16, WARP) skip
// it, a uniform test before its barriers. REUSE_TEST_BOIL_PLANT (tests): the middle texel's W x 100 first.
#define RTXDI_ENABLE_BOILING_FILTER
#define RTXDI_BOILING_FILTER_GROUP_SIZE 8
#include "Rtxdi/Utils/BoilingFilter.hlsli"
static const float BOIL_STRENGTH = 0.2f;  // RTXDI's (0, 1]: a texel above (10 / 0.2 - 9 =) 41 x its group's mean

void BoilTexel(uint2 id, uint2 local) {
  if (WaveGetLaneCount() < RTXDI_BOILING_FILTER_MIN_LANE_COUNT) return;
  const uint set = REUSE_SET;
  const bool inside = id.x < bounce_width && id.y < bounce_height;
  Reservoir reservoir = (Reservoir)0;
  if (inside) reservoir = LoadReservoir(reuse_samples[set], reuse_data[set], id);
  if ((reuse_tests & REUSE_TEST_BOIL_PLANT) != 0u && all(id == uint2(bounce_width, bounce_height) / 2u)) {
    reservoir.weight *= 100.f;
#if RT_RESERVOIR_COMPACT
    reuse_samples[set][id] = uint4(asuint(reservoir.hit), PackWeight(reservoir.weight) | (reuse_samples[set][id].w & 0xFFFF0000u));
#else
    reuse_samples[set][id] = float4(reservoir.hit, reservoir.weight);
#endif
  }
  const bool drop = RTXDI_BoilingFilterInternal(local, BOIL_STRENGTH, Luminance(reservoir.light) * reservoir.weight);
  if (!inside || !drop || (reuse_tests & REUSE_TEST_BOIL) == 0u) return;
#if RT_RESERVOIR_COMPACT
  reuse_samples[set][id] = uint4(asuint(reservoir.hit), 0u);  // W 0, M 0
#else
  reuse_samples[set][id] = float4(reservoir.hit, 0.f);
  reuse_data[set][id] = reuse_data[set][id] & uint4(~0u, 0xFFFFu, ~0u, ~0u);  // M 0
#endif
}
#endif

#if defined(REUSE_RTXDI) || defined(REUSE_RTXDI_PACK)
// The RTXDI GI contest (the reference build's rt_reuse_rtxdi and rt_reuse_rtxdi_pack builds; RENODX_TW_REUSE_RTXDI, tests):
// NVIDIA's RTXDI-Library 3.2 spatial resampling (NVIDIA RTX SDKs License; build.ps1 compiles its headers from the copy in
// build\downloads\rtxdi: not part of this file; the helper's notices, credits.hpp, carry NVIDIA's sentence) in ReuseTexel's
// place on the same reservoirs: RtxdiPackTexel writes this frame's in its format (u73) and its neighbour offsets (u74),
// ReuseTexel then calls RTXDI_GISpatialResampling with our surfaces, target (without ContactShade's move: no sample origin
// in its interface; REUSE_TEST_NO_CONTACT matches the two), Jacobian cut and visibility, its bias correction from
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
  surface.depth = origin.w;
  return surface;
}
float3 RAB_GetSurfaceNormal(RAB_Surface surface) { return surface.normal; }
float3 RAB_GetSurfaceWorldPos(RAB_Surface surface) { return surface.origin; }
float RAB_GetSurfaceLinearDepth(RAB_Surface surface) { return surface.depth; }
RAB_Material RAB_GetMaterial(RAB_Surface surface) { return (RAB_Material)0; }
bool RAB_AreMaterialsSimilar(RAB_Material a, RAB_Material b) { return true; }
int2 RAB_ClampSamplePositionIntoView(int2 texel, bool previous) { return clamp(texel, 0, int2(bounce_width, bounce_height) - 1); }
float RAB_GetGISampleTargetPdfForSurface(float3 position, float3 radiance, RAB_Surface surface) {
  return Luminance(radiance) * max(dot(surface.normal, normalize(position - surface.origin)), 0.f);
}
bool RAB_ValidateGISampleWithJacobian(inout float jacobian) {
  return ((REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) != 0u) ? jacobian > 0.f : (jacobian > 0.1f && jacobian < 10.f);
}
bool RAB_GetConservativeVisibility(RAB_Surface surface, float3 position) {
  const float3 to_sample = position - surface.origin;
  return !SURFACE_OCCLUDED(surface.origin, normalize(to_sample), length(to_sample) * 0.99f);
}
#include "Rtxdi/Utils/RandomSamplerState.hlsli"
#include "Rtxdi/GI/SpatialResampling.hlsli"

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
  const float3 facing = THIS_SURFACE_ORIGIN[id].xyz - ours.hit;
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
#if defined(REUSE_COMPATIBLE)
static uint3 compatible_picks;  // the texels picked, x | y << 16 (~0: none, off the texels)
#endif
int2 ReuseNeighbourTexel(uint2 id, uint neighbour) {
#if defined(REUSE_COMPATIBLE)
  const uint pick = (neighbour == 0u) ? compatible_picks.x : ((neighbour == 1u) ? compatible_picks.y : compatible_picks.z);
  return (pick == ~0u) ? int2(-1, -1) : int2(pick & 0xFFFFu, pick >> 16);
#else
  const float angle = 6.2831853f * Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + neighbour * 2u));
  const float radius = REUSE_RADIUS * sqrt(Random(uint4(id, frame, DIM_REUSE_NEIGHBOUR + neighbour * 2u + 1u)));
  return int2(id) + int2(round(float2(cos(angle), sin(angle)) * radius));
#endif
}

// ReSTIR GI's spatial reuse: a texel's reservoir merged with neighbours' on the same surface (their samples' density
// moved to this texel: the Jacobian of their surfaces' solid angles); the chosen surface's light, if in view, is the
// bounce.
void ReuseTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  const float4 position = positions[min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)];
  if (position.w <= 0.f) {
    bounce[id] = 0.f;
#if defined(TORCHES_IN_BOUNCE)
    if ((lights_in_bounce & LIGHTS_MODE) == LIGHTS_RATIO_MODE) light_ratio[((lights_in_bounce & LIGHTS_RATIO_SET) != 0u) ? 1u : 0u][id] = 0.f;
#endif
    return;
  }
  const float3 normal = surface_normal[id].xyz;
  const float3 origin = THIS_SURFACE_ORIGIN[id].xyz;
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
  const Reservoir own = LoadReservoir(reuse_samples[set], reuse_data[set], id);
  // G2 (pairwise MIS): the texel's own reservoir merged last, its share known once every neighbour was streamed.
  const bool pairwise = (REUSE_SUSPECTS & REUSE_BIAS_PAIRWISE) != 0u;
  Reservoir combined = (Reservoir)0;
  if (!pairwise) Merge(combined, own, ReuseTarget(origin, normal, own) * own.weight * own.count, Random(uint4(id, frame, DIM_REUSE_OWN)));
  const uint neighbours = ((reuse_tests & REUSE_TEST_NO_SPATIAL) != 0u) ? 0u : REUSE_NEIGHBOURS;
  const bool jacobian_cut = (REUSE_SUSPECTS & REUSE_TEST_NO_JACOBIAN_CUT) == 0u;
  uint merged = 0u;   // the neighbours merged (bits), for the bias correction's second walk
  uint chosen = ~0u;  // the one whose sample was kept (~0: the texel's own)
#if defined(REUSE_PAIRWISE_DEFENSIVE)
  float canonical_share = 1.f;  // X07's defensive arm: its own share first (PairwiseFinish)
#else
  float canonical_share = 0.f;  // G2: the own sample's shares against the neighbours streamed
#endif
  uint streamed = 0u;           // G2: the neighbours streamed
  const float own_target = pairwise ? ReuseTarget(origin, normal, own) : 0.f;  // G2: p_c(y_c)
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
    if (abs(candidate_depth - position.w) > 0.1f * position.w || dot(candidate_normal, normal) < 0.9f) continue;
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
        || dot(LoadReceiverNormal(reuse_data[set], uint2(texel)), normal) < 0.9f) {
      continue;
    }
    const float3 other_origin = other_position.xyz;
#else
    const float4 other_surface = THIS_SURFACE_ORIGIN[uint2(texel)];
    if (other_surface.w <= 0.f || abs(other_surface.w - position.w) > 0.1f * position.w || dot(surface_normal[uint2(texel)].xyz, normal) < 0.9f) continue;
    const float3 other_origin = other_surface.xyz;
#endif
    Reservoir other = LoadReservoir(reuse_samples[set], reuse_data[set], uint2(texel));
    if (other.count <= 0.f) continue;
    const float jacobian = ReuseJacobian(other, other_origin, origin);
    // G2 streams a neighbour whose shift is cut too: its sample adds nothing, but the own sample's share counts it.
    if (!pairwise && !(jacobian > 0.1f && jacobian < 10.f) && (jacobian_cut || !(jacobian > 0.f && jacobian < 1e30f))) continue;
    // The target moves `other`'s light to this receiver's ContactShade before the merge, which keeps that light (the random
    // number first: the order the merge's arguments had before, so the compiled shader stays the same).
    const float random = Random(uint4(id, frame, DIM_REUSE_MERGE + neighbour));
    float4 pair_targets = 0.f;
    if (pairwise) {
#if defined(REUSE_LEAN)
      const float3 other_normal = LoadReceiverNormal(reuse_data[set], uint2(texel));
#else
      const float3 other_normal = surface_normal[uint2(texel)].xyz;
#endif
      // p_i(y_i) before the move; the own sample moved to that receiver (as the merge moves a sample here), 0 where cut.
      pair_targets.x = ReuseTarget(other_origin, other_normal, other);
      Reservoir own_there = own;
      const float own_jacobian = ReuseJacobian(own, origin, other_origin);
      if (!ShiftCut(own_jacobian, jacobian_cut)) {
        pair_targets.z = ReuseTarget(other_origin, other_normal, origin, own_there) * own_jacobian;
      }
      pair_targets.w = own_target;
    }
    float target = ReuseTarget(origin, normal, other_origin, other);
    if ((REUSE_SUSPECTS & REUSE_TEST_NEIGHBOUR_VISIBILITY) != 0u && target > 0.f) {
      const float3 to_other = other.hit - origin;
      if (SURFACE_OCCLUDED(origin, normalize(to_other), length(to_other) * 0.99f)) target = 0.f;
    }
    merged |= 1u << neighbour;
    if (pairwise) {
      if (!ShiftCut(jacobian, jacobian_cut)) pair_targets.y = target * jacobian;
      ++streamed;
      PairwiseMerge(combined, canonical_share, other, pair_targets, (float)neighbours, own.count, random);
    } else if (Merge(combined, other, target * other.weight * other.count * jacobian, random)) {
      chosen = neighbour;
    }
  }
  const float target = pairwise ? 0.f : ReuseTarget(origin, normal, combined);
  if (pairwise) {
    PairwiseFinish(combined, own, own_target, canonical_share, streamed, Random(uint4(id, frame, DIM_REUSE_OWN + 1u)),
                   origin, normal);
  } else if ((REUSE_SUSPECTS & (REUSE_BIAS_BASIC | REUSE_BIAS_RAYTRACED)) == 0u || !(target > 0.f)) {
    Finish(combined, target);
  } else {
    // G1 (RTXDI's GI bias correction, our Jacobian rule): W = the weights' sum x p_chosen / (target x the sum of M_k p_k),
    // p_k the chosen sample's target at each merged texel (moved there as the merge moved it here), 0 where that texel
    // could not have made it: our 0.1-10 Jacobian cut from here to there, and with Raytraced where it does not see it.
    float chosen_target = target;
    float targets = target * own.count;
    [loop]
    for (uint neighbour = 0u; neighbour < neighbours; ++neighbour) {
      if ((merged & (1u << neighbour)) == 0u) continue;
      const uint2 texel = uint2(ReuseNeighbourTexel(id, neighbour));
#if defined(REUSE_LEAN)
      const float3 other_origin = positions[min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].xyz;
      const float3 other_normal = LoadReceiverNormal(reuse_data[set], texel);
#else
      const float3 other_origin = THIS_SURFACE_ORIGIN[texel].xyz;
      const float3 other_normal = surface_normal[texel].xyz;
#endif
      Reservoir there = combined;
      float target_there = ReuseTarget(other_origin, other_normal, origin, there);
      const float jacobian = ReuseJacobian(combined, origin, other_origin);
      if (jacobian_cut && !(jacobian > 0.1f && jacobian < 10.f)) target_there = 0.f;
      if ((REUSE_SUSPECTS & REUSE_BIAS_RAYTRACED) != 0u && target_there > 0.f) {
        const float3 to_hit = there.hit - other_origin;
        if (SURFACE_OCCLUDED(other_origin, normalize(to_hit), length(to_hit) * 0.99f)) target_there = 0.f;
      }
      if (chosen == neighbour) chosen_target = target_there;
      targets += target_there * LoadReservoir(reuse_samples[set], reuse_data[set], texel).count;
    }
    combined.weight = (targets > 0.f) ? combined.weight * chosen_target / (target * targets) : 0.f;
  }
#if defined(REUSE_CLAMP_TRACE)
  Reservoir spatial_clamped = combined;
  ClampWeight(spatial_clamped, origin, normal);
  const float clamp_marks = surface_normal[id].w + ((spatial_clamped.weight < combined.weight) ? 2.f : 0.f);
#endif
  if ((REUSE_SUSPECTS & REUSE_TEST_SPATIAL_CLAMP) != 0u) ClampWeight(combined, origin, normal);
#endif
  // The chosen surface in view of this one (no light through walls); the integrand over its density.
  const float3 to_hit = combined.hit - origin;
  const float hit_distance = length(to_hit);
#if defined(TORCHES_IN_BOUNCE)
  // Torch and Fire Light in the Light Bounce (helper111; 2: the local lights' light alone, a measurement) and Torch and
  // Fire Shadows from the Light Bounce (3), only in this build (rt_reuse_lights: every other is helper110's to the byte):
  // one of the first BOUNCE_LIGHTS local lights a texel each frame, picked by the light it would give unshadowed, apart
  // from the reservoir (in it the sun's bounce outweighed the torches: their samples seldom chosen); its shadow ray to a
  // point of its disk under Ray Reconstruction (light_size: the helper sets it then, as rt_lights' rays), stopping short
  // of its lamp.
  const uint lights_mode = lights_in_bounce & LIGHTS_MODE;
  float3 arriving = ((path_flags & PATH_SKY_APART) != 0u && (reuse_tests & REUSE_TEST_NO_SKY) == 0u && lights_mode != 2u) ? bounce[id].rgb : 0.f;
  if (lights_mode != 2u && combined.weight > 0.f && hit_distance > 1e-3f && !SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f)) {
    arriving += combined.light * (max(dot(normal, to_hit / hit_distance), 0.f) / 3.14159265f) * combined.weight;
  }
  float total = 0.f;  // the lights' unshadowed light here (luminance)
  bool lit = false;
  if (lights_mode != 0u && (path_flags & PATH_LOCAL_LIGHTS) != 0u) {
    const uint light_total = min(light_count, BOUNCE_LIGHTS);
    float3 direction;
    float light_distance;
    [loop]
    for (uint index = 0u; index < light_total; ++index) total += Luminance(LightArriving(index, origin, normal, direction, light_distance));
    if (total > 0.f) {
      const float next = Random(uint4(id, frame, DIM_REUSE_LIGHT)) * total;
      float running = 0.f;
      uint picked = 0u;
      float3 picked_light = 0.f;
      [loop]
      for (uint index = 0u; index < light_total && running <= next; ++index) {
        const float3 here = LightArriving(index, origin, normal, direction, light_distance);
        if (Luminance(here) <= 0.f) continue;
        running += Luminance(here);
        picked = index;
        picked_light = here;
      }
      float3 to_lamp = lights[picked].xyz - origin;
      if (light_size > 0.f) {
        to_lamp += DiskPoint(normalize(to_lamp), light_size, float2(Random(uint4(id, frame, DIM_REUSE_LIGHT + 1u)), Random(uint4(id, frame, DIM_REUSE_LIGHT + 2u))));
      }
      const float lamp_distance = length(to_lamp);
      // A lamp point within LIGHT_RAY_FLOOR of the origin (or a NaN distance) gets no ray and is lit, the rule of
      // rt_lights' reach test (rt_lights.cs_6_5.hlsl:85) and DiVisible (rt_di_surface.hlsli); CONTROL_LAMP_FLOOR_UNLIT:
      // unlit there, as before (LAMP 1 MM RULE).
#if defined(CONTROL_LAMP_FLOOR_UNLIT)
      lit = lamp_distance > 1e-3f && !OCCLUDED_KIND_A(origin, to_lamp / lamp_distance, lamp_distance - min(LIGHT_CLEARANCE, 0.5f * lamp_distance), NO_GRASS_SMOKE);
#else
      lit = !(lamp_distance > LIGHT_RAY_FLOOR)
            || !OCCLUDED_KIND_A(origin, to_lamp / lamp_distance, lamp_distance - min(LIGHT_CLEARANCE, 0.5f * lamp_distance),
                                NO_GRASS_SMOKE);
#endif
      // Its light over its odds (its luminance over the sum).
      if (lit && lights_mode != LIGHTS_RATIO_MODE) arriving += picked_light * (total / Luminance(picked_light));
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
      kept = light_ratio[1u - written][min(previous_pixel / bounce_scale, uint2(bounce_width, bounce_height) - 1u)];
    }
    const float most_frames = ((lights_in_bounce & LIGHTS_RATIO_FOLLOW) != 0u) ? RATIO_FRAMES_MOVING / (float)min(bounce_scale, 2u) : RATIO_FRAMES;
    const float frames = min(kept.z + 1.f, most_frames);
    light_ratio[written][id] = StoredHalf(float4(lerp(kept.xy, float2(lit ? total : 0.f, total), 1.f / frames), frames, position.w));
  }
#else
  float3 arriving = ((path_flags & PATH_SKY_APART) != 0u && (reuse_tests & REUSE_TEST_NO_SKY) == 0u) ? bounce[id].rgb : 0.f;
  if (combined.weight > 0.f && hit_distance > 1e-3f && !SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f)) {
    arriving += combined.light * (max(dot(normal, to_hit / hit_distance), 0.f) / 3.14159265f) * combined.weight;
  }
#endif
#if defined(REUSE_CLAMP_TRACE)
  bounce[id] = float4(arriving, clamp_marks);
#elif defined(REUSE_HISTORY_TRACE)
  bounce[id] = float4(arriving, surface_normal[id].w);
#else
  bounce[id] = float4(arriving, distance(position.xyz, Camera()));
#endif
#if defined(CONTROL_NRD_CHOSEN_HIT)
  if ((path_flags & PATH_NRD) != 0u) nrd_hit_distance[id] = (combined.weight > 0.f) ? hit_distance : bounce_range;
#endif
#if defined(NRD_HIT_TRACE)
  bounce[id].w = nrd_hit_distance[id];
#endif
}

// Fog in Reflections (PATH_REFLECT_FOG): the light a reflection's ray brings from `hit` to the pixel's `origin` through the
// game's fog on that leg (rt_leg_fog.hlsli; the fog from the pixel to the camera is the game's own, drawn over the pixel
// after). The hits' light is the scene's before its fog: far hills in a river came out darker than the hills themselves.
float3 ThroughFog(float3 light_there, float3 origin, float3 hit) {
  if ((path_flags & PATH_REFLECT_FOG) == 0u) return light_there;
  const float4 texels[5] = {sun[uint2(LEG_FOG_TEXEL, 0)], sun[uint2(LEG_FOG_TEXEL + 1u, 0)], sun[uint2(LEG_FOG_TEXEL + 2u, 0)],
                            sun[uint2(LEG_FOG_TEXEL + 3u, 0)], sun[uint2(LEG_FOG_TEXEL + 4u, 0)]};
  const LegFog fog = LegFogOf(texels);
  if (fog.set == 0.f) return light_there;
  const float3 left = LegFogLeft(fog, origin, hit, distance(origin, Camera()));
  return light_there * left + fog.source * (1.f - left);
}

// Tangent, bitangent and `normal`.
float3x3 Basis(float3 normal) {
  const float3 helper = (abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
  const float3 tangent = normalize(cross(helper, normal));
  return float3x3(tangent, cross(normal, tangent), normal);
}

// A GGX microfacet normal seen from `view` (in the basis of the surface normal: z up) for roughness `alpha` (visible
// normals, Dupuy and Benyoub 2023's spherical caps).
float3 GgxVisibleNormal(float3 view, float alpha, float u, float v) {
  const float3 stretched = normalize(float3(alpha * view.xy, view.z));
  const float angle = 6.2831853f * u;
  const float z = (1.f - v) * (1.f + stretched.z) - stretched.z;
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

// The density of a reflected direction under visible-normal sampling (GgxVisibleNormal, then reflected): G1(v) D(h) /
// (4 n.v).
float GgxReflectionDensity(float n_dot_v, float n_dot_h, float alpha) {
  const float alpha2 = alpha * alpha;
  const float denominator = n_dot_h * n_dot_h * (alpha2 - 1.f) + 1.f;
  const float d = alpha2 / max(3.14159265f * denominator * denominator, 1e-8f);
  const float g1 = 2.f * n_dot_v / max(n_dot_v + sqrt(alpha2 + (1.f - alpha2) * n_dot_v * n_dot_v), 1e-6f);
  return g1 * d / max(4.f * n_dot_v, 1e-6f);
}

// A reflected direction of a pixel's GGX lobe (`basis`: Basis(normal); `view_local`: the view in it).
float3 GgxDirection(float3x3 basis, float3 view, float3 view_local, float alpha, float2 random) {
  return reflect(-view, mul(GgxVisibleNormal(view_local, alpha, random.x, random.y), basis));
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

// A pixel's GGX lobe's density toward a point (of its reflected directions; 0: below the surface). Reflection Reuse's
// target: a sample's light (luminance) by it. The normal as the lobe's (ViewFacingNormal: a neighbour's too).
float LobeDensity(float3 receiver, float3 normal, float3 view, float alpha, float3 target) {
  normal = ViewFacingNormal(normal, view);
  const float3 direction = normalize(target - receiver);
  if (dot(normal, direction) <= 0.f) return 0.f;
  return GgxReflectionDensity(max(dot(normal, view), BACK_FACING_COSINE), saturate(dot(normal, normalize(view + direction))), alpha);
}

// The render pixel an Own ReSTIR texel stands for this frame: one of its 2 x 2, a different one each frame.
uint2 ReservoirPixel(uint2 texel) {
  return min(texel * 2u + uint2(frame & 1u, (frame >> 1) & 1u), uint2(width, height) - 1u);
}

// Whether a pixel's reflected rays fold off its surface (ReflectPixel): only where the depth's plane is a real one (water,
// the ground): at concave corners the depth's normal mixes two faces, and a ray toward the wall folded off it came back
// open (the reference: concave edges 1.35x its open share, traced reflections leaking at the bases of walls). The
// neighbours on its surface only (the sky and those past a depth edge left out, ReuseTexel's 10 %): water beside a wading
// unit, a hull or the horizon still folds (ATN's debug36). `fold` (a bool its caller starts true) false where it does not
// (a statement: as a function the reflections' DXIL moved the test's compare, so it was not hab's).
#define REFLECT_FOLD_TEST(fold, position, surface_normal, neighbours)                                                \
  {                                                                                                                  \
    const float4 sides[4] = {neighbours.left, neighbours.right, neighbours.above, neighbours.below};                 \
    [unroll]                                                                                                         \
    for (uint side = 0u; side < 4u; ++side) {                                                                        \
      const float3 to_neighbour = sides[side].xyz - position.xyz;                                                    \
      if (sides[side].w > 0.f && abs(sides[side].w - position.w) <= 0.1f * position.w                                \
          && abs(dot(to_neighbour, surface_normal)) > 0.2f * length(to_neighbour)) {                                 \
        fold = false;                                                                                                \
      }                                                                                                              \
    }                                                                                                                \
  }

// Own ReSTIR's texel `texel` (declared here) of a pixel's `neighbour` (0: its own texel): a random one within
// max(REFLECT_RADIUS x roughness, 1) half-resolution texels (LAB_REFLECT_WIDE_FAR_NEIGHBOURS: 8 x as far, R-1558 6b's
// Jacobian spread). A statement, as REFLECT_FOLD_TEST: the reflections' DXIL stays hab's.
#if defined(LAB_REFLECT_WIDE_FAR_NEIGHBOURS)
static const float REFLECT_NEIGHBOUR_REACH = 8.f;
#else
static const float REFLECT_NEIGHBOUR_REACH = 1.f;
#endif
#define REFLECT_NEIGHBOUR_TEXEL(texel, id, neighbour, roughness)                                                               \
  int2 texel = int2(id / 2u);                                                                                                 \
  if (neighbour != 0u) {                                                                                                      \
    const float angle = 6.2831853f * Random(uint4(id, frame, DIM_REFLECT_NEIGHBOUR + neighbour * 2u));                        \
    const float radius = max(REFLECT_RADIUS * roughness, 1.f) * sqrt(Random(uint4(id, frame, DIM_REFLECT_NEIGHBOUR + neighbour * 2u + 1u))) \
                         * REFLECT_NEIGHBOUR_REACH;                                                                           \
    texel += int2(round(float2(cos(angle), sin(angle)) * radius));                                                            \
  }

// The lobes Own ReSTIR's passes take: today's broad enough (REFLECT_REUSE_ALPHA); Own ReSTIR (Glossy)'s twins
// (REFLECT_WIDE) every traced lobe that is no mirror's, from REFLECT_WIDE_ALPHA_FLOOR (0; R-1558 Q5's arms -D it). R-1536's
// early return reads the same test.
#if defined(REFLECT_WIDE)
#if !defined(REFLECT_WIDE_ALPHA_FLOOR)
#define REFLECT_WIDE_ALPHA_FLOOR 0.f
#endif
#define REFLECT_OWN_BAND(alpha, roughness) ((alpha) >= REFLECT_WIDE_ALPHA_FLOOR && (roughness) >= MIRROR_ROUGHNESS)
#else
#define REFLECT_OWN_BAND(alpha, roughness) ((alpha) >= REFLECT_REUSE_ALPHA)
#endif

#if defined(REFLECT_WIDE) || defined(REFLECT_LOBE_TABLE)
// E_lobe (R-1558 4.5, 7.1): a GGX lobe's whole weight, the integral of its reflection density x its sample weight G2 / G1
// over the directions above the horizon, at 64 x 32 nodes on log axes: n.v from 1e-3 (the default BACK_FACING_COSINE) to
// 1, alpha from 0.0064 to 0.5625 (ReflectAlphaOf's range). src: the split-sum DFG table's scale + bias at F0 = 1 (Karis
// 2013, "Real Shading in Unreal Engine 4"), height-correlated Smith as Filament's DFG; ours: the visible-normal quadrature,
// so the density and weight are the reflections' own (GgxVisibleNormal, GgxSampleWeight), and the log axes (the feature
// at n.v ~ alpha, conn.py 7g4). Filled once by rt_reflect_lobe_table (ReflectLobeTableTexel), read by the wide twins.
RWTexture2D<float> reflect_lobe_table : register(u88);
static const uint2 LOBE_TABLE_SIZE = uint2(64u, 32u);
static const float LOBE_TABLE_LOG_N_DOT_V = -6.9077553f;  // log(1e-3)
static const float LOBE_TABLE_MIN_ALPHA = 0.0064f;
static const float LOBE_TABLE_LOG_ALPHA_RANGE = 4.4760931f;  // log(0.5625 / 0.0064) (r1558c_1210 lobe_constants.py checks both)
static const uint LOBE_TABLE_QUADRATURE = 256u;          // midpoints a number: 256 x 256 a node

// A node's E_lobe: the midpoint quadrature of GgxSampleWeight x [above the horizon] over GgxVisibleNormal's two numbers,
// summed as 256 row sums and then one sum.
void ReflectLobeTableTexel(uint2 id) {
  if (any(id >= LOBE_TABLE_SIZE)) return;
  const float n_dot_v = min(exp(LOBE_TABLE_LOG_N_DOT_V * (1.f - id.x / (float)(LOBE_TABLE_SIZE.x - 1u))), 1.f);
  const float alpha = LOBE_TABLE_MIN_ALPHA * exp(LOBE_TABLE_LOG_ALPHA_RANGE * id.y / (float)(LOBE_TABLE_SIZE.y - 1u));
  const float3 view = float3(sqrt(1.f - n_dot_v * n_dot_v), 0.f, n_dot_v);
  float total = 0.f;
  [loop]
  for (uint row = 0u; row < LOBE_TABLE_QUADRATURE; ++row) {
    float row_sum = 0.f;
    [loop]
    for (uint column = 0u; column < LOBE_TABLE_QUADRATURE; ++column) {
      const float3 half_vector = GgxVisibleNormal(view, alpha, (column + 0.5f) / LOBE_TABLE_QUADRATURE, (row + 0.5f) / LOBE_TABLE_QUADRATURE);
      const float n_dot_l = 2.f * dot(view, half_vector) * half_vector.z - view.z;  // reflect(-view, half_vector).z
      if (n_dot_l > 0.f) row_sum += GgxSampleWeight(n_dot_v, n_dot_l, alpha);
    }
    total += row_sum;
  }
  reflect_lobe_table[id] = total / (float)(LOBE_TABLE_QUADRATURE * LOBE_TABLE_QUADRATURE);
}

// E_lobe at a lobe: the table's four nodes around it, bilinear in the log axes, n.v and alpha clamped to its ranges.
float ReflectLobeWeight(float n_dot_v, float alpha) {
  const float2 node = float2((1.f - log(clamp(n_dot_v, 1e-3f, 1.f)) / LOBE_TABLE_LOG_N_DOT_V) * (LOBE_TABLE_SIZE.x - 1u),
                             log(clamp(alpha, LOBE_TABLE_MIN_ALPHA, 0.5625f) / LOBE_TABLE_MIN_ALPHA) / LOBE_TABLE_LOG_ALPHA_RANGE
                                 * (LOBE_TABLE_SIZE.y - 1u));
  const uint2 low = min((uint2)node, LOBE_TABLE_SIZE - 2u);
  const float2 blend = saturate(node - low);
  return lerp(lerp(reflect_lobe_table[low], reflect_lobe_table[low + uint2(1u, 0u)], blend.x),
              lerp(reflect_lobe_table[low + uint2(0u, 1u)], reflect_lobe_table[low + 1u], blend.x), blend.y);
}
#endif

// REFLECT_BAND_TRACE and LAB_REFLECT_SUM_D mark Own ReSTIR (Glossy)'s twins only; a lab helper's control defines reach
// every dxc call (build.ps1), so the other compiles drop them, and the reflection filter shows specular_meta's x (the
// marks) unfiltered in the reflection's rgb (a 1): the harness's HARNESS_REFLECT_META_STATS reads it (R-1558 C4 (5)).
#if defined(REFLECT_BAND_TRACE) || defined(LAB_REFLECT_SUM_D)
#define REFLECT_META_OUT
#endif
#if !defined(REFLECT_WIDE)
#undef REFLECT_BAND_TRACE
#undef LAB_REFLECT_SUM_D
#endif
#if defined(REFLECT_WIDE)
// Own ReSTIR (Glossy) (R-1558 W1, round_notes attila64\designs\d_r1558_1209.md 4): reuse for every traced glossy lobe by
// ReSTIR PT's reconnection shift (Lin et al. 2022, "Generalized Resampled Importance Sampling" = GRIS, 7.2, Eq. 52:
// ReuseJacobian) where its connectability test passes on both sides (Lin, Kettunen, Wyman 2026, ReSTIR PT Enhanced, Eq. 5;
// RTXDI-Library PathReconnectibility.hlsli, read as the formula's reference, not copied), pairwise MIS (GRIS Eq. 37:
// PairwiseWeights) over a light-free target, the lobe's own weight (ReflectWideTarget), and an output linear in GRIS's
// sums (Eq. 16-18, 24): a = Sum d / E_lobe, rgb = S / Sum d, so rgb x a = S / E_lobe. M counts every candidate drawn
// (met, sky, below the horizon or folded); a technique is left out by its receiver's data alone, never by its sample's.
// Lab defines and mutants (tests only, never build.ps1's; d_r1558_1209 7.1, each a build of its own):
// REFLECT_WIDE_ALPHA_FLOOR=<a> (Q5), REFLECT_WIDE_ROUGH_MEAN=<r> (Q3's r_min 0.2 arm), REFLECT_WIDE_FOOTPRINT_SCALE=<s>
// (Q3's [P26] multiplier arm: 0.5, its 0.0002 for RTXDI's f^2 0.0004), LAB_REFLECT_WIDE_NO_PDF_TEST (Q3),
// CONTROL_REFLECT_WIDE_BARE_ORIGIN (rvr1558co M1's old form, bar 6b with history on must fail it: both shifts' other
// receiver at its bare position, not its rays' start), LAB_REFLECT_WIDE_NO_REBUILD (P1b's cost arm, never a quality
// row: a spatial neighbour's receiver from its own texel only, no LoadNeighbours / SurfaceNormalOf / fold test / Planar:
// the wide twin's ms against it is the per-neighbour rebuild's cost, the S4 risk), LAB_REFLECT_WIDE_NO_CRITERIA (every shift connectable), LAB_REFLECT_WIDE_TEMPORAL_TEST (the temporal shift tested too,
// RTXDI's), LAB_REFLECT_WIDE_NO_VALIDATE, LAB_REFLECT_WIDE_CLAMP (a reused contribution weight at most REUSE_W_CLAMP x
// an own ray's), LAB_REFLECT_WIDE_OCCLUDED_ZERO (Q4: an occluded pick's term dropped, not the own rays' form),
// LAB_REFLECT_WIDE_CANONICAL_ONLY (no reservoir streamed; the own rays' rgb and share shown: Off's frames, bar 6b's mass),
// LAB_REFLECT_WIDE_SHARE_MIX (a = (Sum d / E_lobe + the own share) / 2, rgb = S / (E_lobe a): the fallback arm),
// LAB_REFLECT_SUM_D (specular_meta's x = Sum d in the band, - where the pick's visibility ray failed, 0 outside),
// LAB_REFLECT_WIDE_SHORT_HISTORY (the band's specular history at most half today's frames, at least 2 [OURS: a screen
// arm's value]), LAB_REFLECT_WIDE_SELFTEST (with REFLECT_SELFTEST: ReflectWideSelfTest's entry, 7f),
// REFLECT_BAND_TRACE (specular_meta's x = the census class, ReflectPixel); MUTANT_REFLECT_WIDE_NO_JACOBIAN,
// _INVERTED_JACOBIAN, _ONE_SIDED (the pixel's test alone), _MET_ONLY_COUNT (the temporal canonical's M by its hit),
// _DROP_BLACK (a black hit out of the target's support), _SELECTED_LUM_MASS (FIX1's Lum target and output), _SKIP_EMPTY (an empty reservoir not streamed), _NO_RETARGET (a
// reservoir by its own receiver's target, no move), _NO_TEMPORAL_MIS (the history by its own target x M), _RGB_101,
// _RATIO_OUTPUT (rgb = S / Sum d, a = the own share), _DROP_FOLDED, _FOLDED_PAIRWISE, _SHARE_MIX_UNFOLDED_OWN (with
// LAB_REFLECT_WIDE_SHARE_MIX: its own share without the folded draws).
#if defined(LAB_REFLECT_SUM_D) + defined(REFLECT_BAND_TRACE) + defined(REUSE_CLAMP_TRACE) > 1
#error "LAB_REFLECT_SUM_D, REFLECT_BAND_TRACE and REUSE_CLAMP_TRACE each write specular_meta's x: one a build"
#endif
#if !defined(REFLECT_WIDE_ROUGH_MEAN)
#define REFLECT_WIDE_ROUGH_MEAN 0.1f  // RTXDI ReSTIRPT.cpp:56-60: r, the pdf threshold 1 / r^2
#endif
#if !defined(REFLECT_WIDE_FOOTPRINT_SCALE)
#define REFLECT_WIDE_FOOTPRINT_SCALE 1.f
#endif
static const float REFLECT_WIDE_FOOTPRINT_MEAN = 0.02f;  // RTXDI's f: the footprint threshold primary x f^2

// A receiver of the wide target: its rays' start, its lobe (normal: ViewFacingNormal's, view, alpha), the geometric normal it
// folds off (0: it does not fold, REFLECT_FOLD_TEST) and RTXDI's primary footprint 4 pi |x1 - camera|^2 / n1.v1
// (PathReconnectibility.hlsli:36-37).
struct ReflectReceiver {
  float3 origin;
  float3 normal;
  float3 view;
  float alpha;
  float3 plane;
  float footprint;
};

ReflectReceiver ReflectReceiverOf(float3 origin, float3 normal, float3 view, float alpha, float3 plane, float3 camera) {
  const float3 to_camera = camera - origin;
  const ReflectReceiver receiver = {origin, normal, view, alpha, plane,
                                    12.566371f * dot(to_camera, to_camera) / max(dot(normal, view), BACK_FACING_COSINE)};
  return receiver;
}

// An Own ReSTIR texel's receiver this frame (ReservoirPixel's render pixel), at the ray start its reservoir was drawn from
// (the reservoir pass's RayOrigin: PlanarOf with these neighbours = its Planar; rvr1558co M1: from the bare position
// ReuseJacobian read ~1 % high, compounding in the history, as ReSTIR GI's F-T1), with its position (w 0: none) and
// roughness for the neighbour selection.
ReflectReceiver ReflectNeighbour(uint2 texel, out float4 position, out float roughness) {
  const uint2 pixel = ReservoirPixel(texel);
  position = positions[pixel];
  roughness = saturate(guide_roughness[pixel]);
  const float3 view = normalize(Camera() - position.xyz);
#if defined(LAB_REFLECT_WIDE_NO_REBUILD)
  const float3 normal = ViewFacingNormal(PixelNormal(pixel, position), view);
  return ReflectReceiverOf(position.xyz + normal * SurfaceOffset(position.w), normal, view, ReflectAlpha(roughness), 0.f, Camera());
#else
  const Neighbours neighbours = LoadNeighbours(int2(pixel));
  const float3 surface_normal = SurfaceNormalOf(int2(pixel), position, neighbours);
  bool fold = true;
  REFLECT_FOLD_TEST(fold, position, surface_normal, neighbours)
  const float3 normal = ViewFacingNormal(PixelNormal(pixel, position), view);
#if defined(CONTROL_REFLECT_WIDE_BARE_ORIGIN)
  const float3 origin = position.xyz;
#else
  const float3 origin = RayOrigin(position, normal, PlanarOf(position, normal, neighbours));
#endif
  return ReflectReceiverOf(origin, normal, view, ReflectAlpha(roughness), fold ? surface_normal : 0.f, Camera());
#endif
}

// The wide target at a receiver (4.3): the lobe's reflection density toward the sample's point x its sample weight G2 / G1
// (the own rays' mean weighs each ray by it), 0 below its horizon or, where it folds, under its geometric plane. No light,
// no floor [OURS: GRIS's target freedom, d_r1558_1209 4.3]. MUTANT_REFLECT_WIDE_DROP_BLACK: a black sample's 0;
// MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS: x max(Lum, 1e-4) (FIX1's target, A-M1).
float ReflectWideTarget(ReflectReceiver receiver, float3 hit, float3 light) {
#if defined(MUTANT_REFLECT_WIDE_DROP_BLACK)
  if (!(Luminance(light) > 0.f)) return 0.f;
#endif
#if defined(MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS)
  const float light_factor = max(Luminance(light), 1e-4f);
#else
  const float light_factor = 1.f;
#endif
  const float3 direction = normalize(hit - receiver.origin);
  const float n_dot_l = dot(receiver.normal, direction);
  if (n_dot_l <= 0.f || (any(receiver.plane != 0.f) && dot(hit - receiver.origin, receiver.plane) <= 0.f)) return 0.f;
  return LobeDensity(receiver.origin, receiver.normal, receiver.view, receiver.alpha, hit)
         * GgxSampleWeight(max(dot(receiver.normal, receiver.view), BACK_FACING_COSINE), n_dot_l, receiver.alpha) * light_factor;
}

// RTXDI's GaussRand (RandomSamplerState.hlsli:93-101, read as the formula's reference): mean x (1 + sigma x a normal draw,
// Box-Muller). Its numbers from a hash of the sample's point, never 0 or 1 [OURS: no seed is stored, and a reconnection's
// two paths share the point, so both sides draw the same thresholds; conn.py N2].
float ReflectGauss(float3 hit, uint salt, float mean, float sigma) {
  const float u = ((CacheHash(uint4(asuint(hit), salt)) >> 8) + 0.5f) / 16777216.f;
  const float v = ((CacheHash(uint4(asuint(hit), salt + 1u)) >> 8) + 0.5f) / 16777216.f;
  return mean * (1.f + sigma * sqrt(-2.f * log(u)) * cos(6.2831853f * v));
}

// ReSTIR PT's connectability of a sample's point at a receiver (4.3; RTXDI PathReconnectibility.hlsli:30-67,
// HybridShiftPathTracerContext.hlsli:59-137, read as the formula's reference): rough, its lobe's density there at most
// 1 / r^2, and far, its ray footprint t^2 / (|n2.dir| pdf) at least f^2 x the primary footprint. The hit is a light vertex
// (Lambert light), so only the footprint at x1 -> x2 applies; the pdf test stays against parallax ([P26] 4.2).
bool ReflectConnectable(ReflectReceiver receiver, float3 hit, float3 hit_normal) {
#if defined(LAB_REFLECT_WIDE_NO_CRITERIA)
  return true;
#else
  const float3 to_hit = hit - receiver.origin;
  const float distance_squared = dot(to_hit, to_hit);
  const float density = LobeDensity(receiver.origin, receiver.normal, receiver.view, receiver.alpha, hit);
  if (!(density > 0.f)) return false;
#if !defined(LAB_REFLECT_WIDE_NO_PDF_TEST)
  const float rough_radius = ReflectGauss(hit, 0u, REFLECT_WIDE_ROUGH_MEAN, 0.01f);
  if (density * rough_radius * rough_radius > 1.f) return false;
#endif
  const float footprint_factor = ReflectGauss(hit, 2u, REFLECT_WIDE_FOOTPRINT_MEAN, 0.2f);
  return distance_squared >= REFLECT_WIDE_FOOTPRINT_SCALE * footprint_factor * footprint_factor * receiver.footprint
                             * max(abs(dot(hit_normal, to_hit * rsqrt(distance_squared))), 1e-3f) * density;
#endif
}

// A sample's reconnection between this pixel's receiver `here` and `there` (toward_here: from there to here): its Jacobian
// (ReuseJacobian, GRIS Eq. 52), 0 where cut: outside ShiftCut's 0.1-10 (symmetric under J -> 1 / J, so both directions cut
// together) or, `tested`, where either receiver's connectability test fails (MUTANT_REFLECT_WIDE_ONE_SIDED: the move's
// destination's alone, conn.py's one_sided).
// MUTANT_REFLECT_WIDE_NO_JACOBIAN: 1; _INVERTED_JACOBIAN: the inverse move's.
float ReflectWideShift(Reservoir sample, ReflectReceiver here, ReflectReceiver there, bool toward_here, bool tested) {
#if defined(MUTANT_REFLECT_WIDE_ONE_SIDED)
  if (tested && !(toward_here ? ReflectConnectable(here, sample.hit, sample.hit_normal) : ReflectConnectable(there, sample.hit, sample.hit_normal))) return 0.f;
#else
  if (tested && !ReflectConnectable(here, sample.hit, sample.hit_normal)) return 0.f;
  if (tested && !ReflectConnectable(there, sample.hit, sample.hit_normal)) return 0.f;
#endif
#if defined(MUTANT_REFLECT_WIDE_NO_JACOBIAN)
  return 1.f;
#else
#if defined(MUTANT_REFLECT_WIDE_INVERTED_JACOBIAN)
  toward_here = !toward_here;
#endif
  const float jacobian = toward_here ? ReuseJacobian(sample, there.origin, here.origin) : ReuseJacobian(sample, here.origin, there.origin);
  return ShiftCut(jacobian, true) ? 0.f : jacobian;
#endif
}

// Whether a technique (a neighbour that passes the selection, or the history its receiver keeps) is left out of the
// streams: never (an empty reservoir is one of the k, R-1536); MUTANT_REFLECT_WIDE_SKIP_EMPTY: an empty one (M 0 or W 0),
// today's gates.
bool ReflectWideSkips(Reservoir other) {
#if defined(MUTANT_REFLECT_WIDE_SKIP_EMPTY)
  return !(other.count > 0.f) || !(other.weight > 0.f);
#else
  return false;
#endif
}

// The temporal step (4.4, the reservoir pass): the canonical draw (M 1 whether it met; W 1 / p where it met in the target's
// support, else 0) and `previous`, last frame's reservoir at the same surface made for receiver `there` (`history` false:
// left out by its receiver's tests; M 0 or a W not finite is empty whatever its other bytes say, R-1536 / rvr1558co S1), by
// pairwise MIS through PairwiseWeights, moved by reconnection always [OURS: the same point a frame later, near-identity
// and bijective; LAB_REFLECT_WIDE_TEMPORAL_TEST adds RTXDI's test]. W as PairwiseFinish takes it, with the wide target in
// place of ReuseTarget. MUTANT_REFLECT_WIDE_NO_TEMPORAL_MIS: the history by its own target x W x M, no move (today's form).
Reservoir ReflectWideTemporalStep(ReflectReceiver here, Reservoir canonical, ReflectReceiver there, Reservoir previous, bool history,
                                  float2 random) {
  if (!(previous.count > 0.f && previous.weight < 1e30f)) previous = (Reservoir)0;
  history = history && !ReflectWideSkips(previous);
  const bool previous_kept = history && previous.weight > 0.f;
  const float canonical_target = (canonical.weight > 0.f) ? ReflectWideTarget(here, canonical.hit, canonical.light) : 0.f;
  Reservoir combined = (Reservoir)0;
#if defined(MUTANT_REFLECT_WIDE_NO_TEMPORAL_MIS)
  Merge(combined, canonical, canonical_target * canonical.weight * canonical.count, random.x);
  if (previous_kept) Merge(combined, previous, ReflectWideTarget(there, previous.hit, previous.light) * previous.weight * previous.count, random.y);
  Finish(combined, ReflectWideTarget(here, combined.hit, combined.light));
  return combined;
#else
#if defined(LAB_REFLECT_WIDE_TEMPORAL_TEST)
  const bool tested = true;
#else
  const bool tested = false;
#endif
  float canonical_share = 1.f;
  if (history) {
    float4 targets = float4(0.f, 0.f, 0.f, canonical_target);
    if (previous_kept) {
      targets.x = ReflectWideTarget(there, previous.hit, previous.light);
      targets.y = ReflectWideTarget(here, previous.hit, previous.light) * ReflectWideShift(previous, here, there, true, tested);
    }
    if (canonical_target > 0.f && previous.count > 0.f) {
      targets.z = ReflectWideTarget(there, canonical.hit, canonical.light) * ReflectWideShift(canonical, here, there, false, tested);
    }
    canonical_share = 0.f;
    PairwiseMerge(combined, canonical_share, previous, targets, 1.f, canonical.count, random.y);
  }
  Merge(combined, canonical, canonical_target * canonical.weight * canonical_share, random.x);
  const float target = ReflectWideTarget(here, combined.hit, combined.light);
  combined.weight = (target > 0.f) ? combined.weight / target : 0.f;  // one technique streamed at most: max(streamed, 1) = 1
  return combined;
#endif
}

// The temporal step's canonical candidate (4.4): the reservoir pass's draw, M 1 whether it `met` a surface
// (MUTANT_REFLECT_WIDE_MET_ONLY_COUNT: only if it met), W 1 / p where it met in the target's support (its hit, normal and
// light: the trace stays outside, O-S3).
Reservoir ReflectWideCanonical(ReflectReceiver here, bool met, float3 hit, float3 hit_normal, float3 light) {
  Reservoir canonical = (Reservoir)0;
  canonical.count = 1.f;
  if (met) {
    canonical.hit = hit;
    canonical.hit_normal = hit_normal;
    canonical.light = light;
    const float density = LobeDensity(here.origin, here.normal, here.view, here.alpha, hit);
    if (density > 0.f && ReflectWideTarget(here, hit, light) > 0.f) canonical.weight = 1.f / density;
  }
#if defined(MUTANT_REFLECT_WIDE_MET_ONLY_COUNT)
  canonical.count = met ? 1.f : 0.f;
#endif
  return canonical;
}

// Own ReSTIR (Glossy)'s spatial sums (4.5): `chosen` the pick Y by the resampling weights (its weight their running sum =
// Sum d), S the weights x the light, the pick's own weight and light (LAB_REFLECT_WIDE_OCCLUDED_ZERO) and whether it is
// an own ray (no visibility ray then).
struct ReflectWideSums {
  Reservoir chosen;
  float3 light_sum;
#if defined(MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS)
  float lum_mass;  // FIX1's mass: the weights over max(Lum(y), 1e-4)
#endif
  float chosen_weight;
  float3 chosen_light;
  bool chosen_own;
};

// One term of S and Sum d (a resampling weight / k, or a folded draw's g / Samples) of a sample with light `light`.
void ReflectWideAdd(inout ReflectWideSums sums, Reservoir sample, float weight, float3 light, bool own, float random) {
  if (!(weight > 0.f)) return;
  sums.light_sum += weight * light;
#if defined(MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS)
  sums.lum_mass += weight / max(Luminance(sample.light), 1e-4f);
#endif
  if (Merge(sums.chosen, sample, weight, random)) {
    sums.chosen_weight = weight;
    sums.chosen_light = light;
    sums.chosen_own = own;
  }
}

// One reservoir streamed (4.5): moved from its receiver `there` (counted M_i x k) to `here` (the own rays,
// `canonical_count`) where the shift is defined, its resampling weight m_i p_r(y') W_i |J| / k (GRIS Eq. 19 with
// PairwiseWeights' m_i) into S and Sum d. Empty (M 0 first, R-1536; W 0 or not finite): nothing added, still one of the k.
// MUTANT_REFLECT_WIDE_NO_RETARGET: by its own receiver's target, no move. LAB_REFLECT_WIDE_CLAMP: W |J| at most
// REUSE_W_CLAMP / p_r(y'), REUSE_W_CLAMP x an own ray's. Returns the weight added.
float ReflectWideStream(inout ReflectWideSums sums, ReflectReceiver here, ReflectReceiver there, Reservoir other, float k,
                        float canonical_count, float random) {
  if (!(other.count > 0.f) || !(other.weight > 0.f && other.weight < 1e30f)) return 0.f;
  const float target_there = ReflectWideTarget(there, other.hit, other.light);
#if defined(MUTANT_REFLECT_WIDE_NO_RETARGET)
  const float moved_target = target_there;
#else
  const float jacobian = ReflectWideShift(other, here, there, true, true);
  const float moved_target = ReflectWideTarget(here, other.hit, other.light) * jacobian;
#endif
  float weight = other.weight;
#if defined(LAB_REFLECT_WIDE_CLAMP) && !defined(MUTANT_REFLECT_WIDE_NO_RETARGET)
  weight = min(weight, REUSE_W_CLAMP / max(LobeDensity(here.origin, here.normal, here.view, here.alpha, other.hit) * jacobian, 1e-30f));
#endif
  const float merge_weight = PairwiseWeights(weight / k, other.count * k, float4(target_there, moved_target, 0.f, 0.f), canonical_count).y;
  ReflectWideAdd(sums, other, merge_weight, ThroughFog(other.light, here.origin, other.hit), false, random);
  return merge_weight;
}

// An own first draw's pairwise share against one streamed reservoir's technique (its receiver `there`, M `there_count`,
// counted x k against the own rays' `canonical_count`): PairwiseWeights' canonical share with the draw moved to there
// (z, 0 where the shift is cut) and its target here (`draw_target`, w). An empty technique (M 0) leaves it 1.
float ReflectWideOwnShare(Reservoir draw, float draw_target, ReflectReceiver here, ReflectReceiver there, float there_count, float k,
                          float canonical_count) {
  const float moved_target = (there_count > 0.f) ? ReflectWideTarget(there, draw.hit, draw.light) * ReflectWideShift(draw, here, there, false, true)
                                                 : 0.f;
  return PairwiseWeights(0.f, there_count * k, float4(0.f, 0.f, moved_target, draw_target), canonical_count).x;
}

// The own rays' M_c (4.5): every own ray drawn (`samples`); MUTANT_REFLECT_WIDE_MET_ONLY_COUNT: those that `met` so far.
#if defined(MUTANT_REFLECT_WIDE_MET_ONLY_COUNT)
#define REFLECT_WIDE_CANONICAL_COUNT(samples, met) ((float)(met))
#else
#define REFLECT_WIDE_CANONICAL_COUNT(samples, met) ((float)(samples))
#endif

// Whether an own first draw takes pairwise shares: not a folded one, whose term (the lobe's weight under the plane x the
// light along the mirrored ray) no reservoir samples, so its share is 1 (MUTANT_REFLECT_WIDE_FOLDED_PAIRWISE: every draw).
#if defined(MUTANT_REFLECT_WIDE_FOLDED_PAIRWISE)
#define REFLECT_WIDE_DRAW_PAIRWISE(folded) true
#else
#define REFLECT_WIDE_DRAW_PAIRWISE(folded) (!(folded))
#endif

// An own first draw streamed (4.5): `weight` (g / Samples: its target p g x its W 1 / p over the draws) x its share, the
// mean of its ReflectWideOwnShare's over the k reservoirs (`share_sum`; 1 with none, or folded), 0 where its target here
// is 0 (MUTANT_REFLECT_WIDE_DROP_FOLDED: a folded draw's 0 too). Returns the weight added.
float ReflectWideStreamOwn(inout ReflectWideSums sums, Reservoir draw, float draw_target, float share_sum, float k, bool folded, float weight,
                           float3 light, float random) {
#if defined(MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS)
  weight *= max(Luminance(draw.light), 1e-4f);  // its target over its density: g Lum
#endif
  float share = 1.f;
  if (REFLECT_WIDE_DRAW_PAIRWISE(folded)) {
    share = (draw_target > 0.f) ? ((k > 0.f) ? share_sum / k : 1.f) : 0.f;
  }
#if defined(MUTANT_REFLECT_WIDE_DROP_FOLDED)
  if (folded) share = 0.f;
#endif
  ReflectWideAdd(sums, draw, share * weight, light, true, random);
  return share * weight;
}

// The output (4.5): a = Sum d / E_lobe (not clamped), rgb = S / Sum d (0 where Sum d is 0), so rgb x a = S / E_lobe. False
// (`output` 0): this frame shows the own rays' rgb and share, as where the pick Y from a reservoir is `occluded`
// (LAB_REFLECT_WIDE_OCCLUDED_ZERO: the pick's term dropped instead; LAB_REFLECT_WIDE_CANONICAL_ONLY: always). `own_share`
// (today's share; for MUTANT_REFLECT_WIDE_RATIO_OUTPUT's a and LAB_REFLECT_WIDE_SHARE_MIX's a = (Sum d / E_lobe + it) / 2,
// rgb = S / (E_lobe a)). MUTANT_REFLECT_WIDE_RGB_101: rgb x 1.01. MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS (FIX1's output):
// a = its mass / E_lobe, rgb = chroma(Y) x Sum d / its mass.
bool ReflectWideOutput(ReflectWideSums sums, bool occluded, float e_lobe, float own_share, out float4 output) {
  output = 0.f;
  // An E_lobe that is not positive (the table not filled: a host fault) would put an infinite a into the history: the own
  // rays' form instead.
  if (!(e_lobe > 0.f)) return false;
  float sum_d = sums.chosen.weight;
  float3 light_sum = sums.light_sum;
#if defined(LAB_REFLECT_WIDE_OCCLUDED_ZERO)
  if (occluded) {
    light_sum -= sums.chosen_weight * sums.chosen_light;
    sum_d -= sums.chosen_weight;
    occluded = false;
  }
#endif
#if defined(LAB_REFLECT_WIDE_CANONICAL_ONLY)
  return false;
#else
  if (occluded) return false;
  output = float4((sum_d > 0.f) ? light_sum / sum_d : 0.f, sum_d / e_lobe);
#if defined(MUTANT_REFLECT_WIDE_SELECTED_LUM_MASS)
  output = float4(sums.chosen_light / max(Luminance(sums.chosen_light), 1e-6f) * (sum_d / max(sums.lum_mass, 1e-30f)), sums.lum_mass / e_lobe);
#elif defined(MUTANT_REFLECT_WIDE_RATIO_OUTPUT)
  output.a = min(own_share, 1.f);
#elif defined(LAB_REFLECT_WIDE_SHARE_MIX)
  output.a = (sum_d / e_lobe + own_share) * 0.5f;
  output.rgb = (output.a > 0.f) ? light_sum / (e_lobe * output.a) : 0.f;
#endif
#if defined(MUTANT_REFLECT_WIDE_RGB_101)
  output.rgb *= 1.01f;
#endif
  return true;
#endif
}

#if defined(REFLECT_SELFTEST)
// The shared functions' self-test (R-1558 7f, LAB_REFLECT_WIDE_SELFTEST's helper builds only): records in (u89: a uint
// count, 3 more, then REFLECT_SELFTEST_IN_FLOATS a record), every compared number out (u90: REFLECT_SELFTEST_OUT_FLOATS a
// record), so testbin\scratch\r1558c_1210\selftest_cmp.py checks the twins' own code against its float64 port. A
// receiver: origin, normal, view, alpha, plane, footprint (14 floats); a reservoir: hit, its normal, light, W, M (11).
// Temporal (kind 0): history, two numbers, here, there, the canonical draw (a reservoir whose W is its met flag), the
// history; out the reservoir, both shifts, targets x-w, the canonical's W and M. Spatial (kind 1): the neighbours present,
// draws, Samples, M_c, occluded, n.v, alpha, the own share, here, 5 x (a receiver and its reservoir), 4 x 20 (a draw: its
// reservoir, first draw, folded, g / Samples, its light here, a number, met), 5 numbers; out each draw's and reservoir's
// weight, Sum d, S, E_lobe, shown, the output, the pick (own, hit), each draw's share sum, k (ReflectWideSkips').
RWByteAddressBuffer reflect_selftest_in : register(u89);
RWByteAddressBuffer reflect_selftest_out : register(u90);
static const uint REFLECT_SELFTEST_IN_FLOATS = 256u;
static const uint REFLECT_SELFTEST_OUT_FLOATS = 64u;

ReflectReceiver SelfTestReceiver(uint at) {
  const ReflectReceiver receiver = {asfloat(reflect_selftest_in.Load3(at * 4u)), asfloat(reflect_selftest_in.Load3((at + 3u) * 4u)),
                                    asfloat(reflect_selftest_in.Load3((at + 6u) * 4u)), asfloat(reflect_selftest_in.Load((at + 9u) * 4u)),
                                    asfloat(reflect_selftest_in.Load3((at + 10u) * 4u)), asfloat(reflect_selftest_in.Load((at + 13u) * 4u))};
  return receiver;
}
Reservoir SelfTestReservoir(uint at) {
  const Reservoir reservoir = {asfloat(reflect_selftest_in.Load3(at * 4u)), asfloat(reflect_selftest_in.Load3((at + 3u) * 4u)),
                               asfloat(reflect_selftest_in.Load3((at + 6u) * 4u)), asfloat(reflect_selftest_in.Load((at + 9u) * 4u)),
                               asfloat(reflect_selftest_in.Load((at + 10u) * 4u))};
  return reservoir;
}

void ReflectWideSelfTest(uint index) {
  if (index >= reflect_selftest_in.Load(0u)) return;
  const uint in_at = 4u + index * REFLECT_SELFTEST_IN_FLOATS;
  const uint out_at = index * REFLECT_SELFTEST_OUT_FLOATS;
  float numbers[REFLECT_SELFTEST_OUT_FLOATS];
  [unroll]
  for (uint clear = 0u; clear < REFLECT_SELFTEST_OUT_FLOATS; ++clear) {
    numbers[clear] = 0.f;
  }
  const float header[9] = {asfloat(reflect_selftest_in.Load(in_at * 4u)), asfloat(reflect_selftest_in.Load((in_at + 1u) * 4u)),
                           asfloat(reflect_selftest_in.Load((in_at + 2u) * 4u)), asfloat(reflect_selftest_in.Load((in_at + 3u) * 4u)),
                           asfloat(reflect_selftest_in.Load((in_at + 4u) * 4u)), asfloat(reflect_selftest_in.Load((in_at + 5u) * 4u)),
                           asfloat(reflect_selftest_in.Load((in_at + 6u) * 4u)), asfloat(reflect_selftest_in.Load((in_at + 7u) * 4u)),
                           asfloat(reflect_selftest_in.Load((in_at + 8u) * 4u))};
  if (header[0] == 0.f) {
    const ReflectReceiver here = SelfTestReceiver(in_at + 4u);
    const ReflectReceiver there = SelfTestReceiver(in_at + 18u);
    const Reservoir drawn = SelfTestReservoir(in_at + 32u);  // its W: the met flag
    const Reservoir canonical = ReflectWideCanonical(here, drawn.weight != 0.f, drawn.hit, drawn.hit_normal, drawn.light);
    const Reservoir previous = SelfTestReservoir(in_at + 43u);
    const Reservoir result = ReflectWideTemporalStep(here, canonical, there, previous, header[1] != 0.f, float2(header[2], header[3]));
#if defined(LAB_REFLECT_WIDE_TEMPORAL_TEST)
    const bool tested = true;
#else
    const bool tested = false;
#endif
    const float result_numbers[19] = {result.hit.x, result.hit.y, result.hit.z, result.hit_normal.x, result.hit_normal.y, result.hit_normal.z,
                                      result.light.x, result.light.y, result.light.z, result.weight, result.count,
                                      ReflectWideShift(previous, here, there, true, tested), ReflectWideShift(canonical, here, there, false, tested),
                                      ReflectWideTarget(there, previous.hit, previous.light), ReflectWideTarget(here, previous.hit, previous.light),
                                      ReflectWideTarget(there, canonical.hit, canonical.light), ReflectWideTarget(here, canonical.hit, canonical.light),
                                      canonical.weight, canonical.count};
    [unroll]
    for (uint number = 0u; number < 19u; ++number) {
      numbers[number] = result_numbers[number];
    }
  } else {
    const uint present = (uint)header[1];
    const uint draws = (uint)header[2];
    const ReflectReceiver here = SelfTestReceiver(in_at + 9u);
    uint selected = 0u;
    uint k = 0u;
    [loop]
    for (uint candidate = 0u; candidate < present; ++candidate) {
      if (ReflectWideSkips(SelfTestReservoir(in_at + 37u + candidate * 25u))) continue;
      selected |= 1u << candidate;
      ++k;
    }
    ReflectWideSums sums = (ReflectWideSums)0;
    sums.chosen_own = true;
    uint met = 0u;
    [loop]
    for (uint draw_index = 0u; draw_index < draws; ++draw_index) {
      const uint draw_at = in_at + 148u + draw_index * 20u;
      const Reservoir draw = SelfTestReservoir(draw_at);
      if (asfloat(reflect_selftest_in.Load((draw_at + 18u) * 4u)) == 0.f) continue;  // a ray that met nothing
      ++met;
      if (asfloat(reflect_selftest_in.Load((draw_at + 11u) * 4u)) == 0.f) continue;  // a redrawn ray: no canonical candidate
      const bool folded = asfloat(reflect_selftest_in.Load((draw_at + 12u) * 4u)) != 0.f;
      const float draw_target = ReflectWideTarget(here, draw.hit, draw.light);
      float share_sum = 0.f;
      if (REFLECT_WIDE_DRAW_PAIRWISE(folded) && draw_target > 0.f && k > 0u) {
        [loop]
        for (uint neighbour = 0u; neighbour < present; ++neighbour) {
          if ((selected & (1u << neighbour)) == 0u) continue;
          share_sum += ReflectWideOwnShare(draw, draw_target, here, SelfTestReceiver(in_at + 23u + neighbour * 25u),
                                           SelfTestReservoir(in_at + 37u + neighbour * 25u).count, (float)k,
                                           REFLECT_WIDE_CANONICAL_COUNT(header[4], met));
        }
      }
      numbers[23u + draw_index] = share_sum;
      numbers[draw_index] = ReflectWideStreamOwn(sums, draw, draw_target, share_sum, (float)k, folded,
                                                 asfloat(reflect_selftest_in.Load((draw_at + 13u) * 4u)),
                                                 asfloat(reflect_selftest_in.Load3((draw_at + 14u) * 4u)),
                                                 asfloat(reflect_selftest_in.Load((draw_at + 17u) * 4u)));
    }
    [loop]
    for (uint neighbour = 0u; neighbour < present; ++neighbour) {
      if ((selected & (1u << neighbour)) == 0u) continue;
      numbers[4u + neighbour] = ReflectWideStream(sums, here, SelfTestReceiver(in_at + 23u + neighbour * 25u),
                                                  SelfTestReservoir(in_at + 37u + neighbour * 25u), (float)k, REFLECT_WIDE_CANONICAL_COUNT(header[4], met),
                                                  asfloat(reflect_selftest_in.Load((in_at + 228u + neighbour) * 4u)));
    }
    const float e_lobe = ReflectLobeWeight(header[6], header[7]);
    float4 output;
    const bool shown = ReflectWideOutput(sums, header[5] != 0.f, e_lobe, header[8], output);
    const float spatial_numbers[14] = {sums.chosen.weight, sums.light_sum.x, sums.light_sum.y, sums.light_sum.z, e_lobe, shown ? 1.f : 0.f,
                                       output.r, output.g, output.b, output.a, sums.chosen_own ? 1.f : 0.f,
                                       sums.chosen.hit.x, sums.chosen.hit.y, sums.chosen.hit.z};
    [unroll]
    for (uint number = 0u; number < 14u; ++number) {
      numbers[9u + number] = spatial_numbers[number];
    }
    numbers[27] = (float)k;
  }
  [unroll]
  for (uint store = 0u; store < REFLECT_SELFTEST_OUT_FLOATS; ++store) {
    reflect_selftest_out.Store((out_at + store) * 4u, asuint(numbers[store]));
  }
}
#endif
#endif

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
  const float roughness = saturate(guide_roughness[pixel]);
  const float alpha = ReflectAlpha(roughness);
  float4 position = 0.f;
  if (REFLECT_OWN_BAND(alpha, roughness) && roughness <= ROUGH_LIMIT) position = positions[pixel];
  if (position.w <= 0.f) {
#if RT_RESERVOIR_COMPACT
    reflect_samples[set][id] = 0u;
#else
    reflect_data[set][id] = 0u;
#endif
    return;
  }
#if !defined(REFLECT_WIDE)
  Reservoir reservoir = (Reservoir)0;
#endif
  const float3 view = normalize(Camera() - position.xyz);
  const float3 normal = ViewFacingNormal(PixelNormal(pixel, position), view);
  const float n_dot_v = max(dot(normal, view), BACK_FACING_COSINE);  // the clamp: CONTROL_N_DOT_V_CLAMP's alone
  const float3 origin = RayOrigin(position, normal, Planar(int2(pixel), position, normal));
  const float3x3 basis = Basis(normal);
  const float3 direction = GgxDirection(basis, view, float3(dot(view, basis[0]), dot(view, basis[1]), n_dot_v), alpha,
                                        float2(Random(uint4(pixel, frame, DIM_TEXEL_DIRECTION)), Random(uint4(pixel, frame, DIM_TEXEL_DIRECTION + 1u))));
#if defined(REFLECT_WIDE)
  // Own ReSTIR (Glossy): the draw is the canonical candidate (ReflectWideCanonical); last frame's reservoir streamed unless
  // its receiver's tests leave it out (ReflectWideTemporalStep). The reservoir keeps W, not today's weights' mean.
  const Neighbours neighbours = LoadNeighbours(int2(pixel));
  const float3 surface_normal = SurfaceNormalOf(int2(pixel), position, neighbours);
  bool fold = true;
  REFLECT_FOLD_TEST(fold, position, surface_normal, neighbours)
  const ReflectReceiver here = ReflectReceiverOf(origin, normal, view, alpha, fold ? surface_normal : 0.f, Camera());
  bool met = false;
  float3 hit = 0.f;
  float3 hit_normal = 0.f;
  float3 hit_light = 0.f;
  if (dot(normal, direction) > 0.f) {
    float first_distance;
    const float3 sample_light = PathRadiance(origin, direction, 1.0e4f, 1.f, pixel, 32u, false, SHORT_GO_ON(false) first_distance, hit_normal);
    if (first_distance < 1e29f) {
      met = true;
      hit = origin + direction * first_distance;
      hit_light = REFLECT_HIT_LIGHT(sample_light, hit);
    }
  }
  const Reservoir canonical = ReflectWideCanonical(here, met, hit, hit_normal, hit_light);
  Reservoir previous = (Reservoir)0;
  ReflectReceiver there = here;
  bool history = false;
  uint2 previous_pixel;
  if ((path_flags & PATH_REFLECT_OWN_HISTORY) != 0u && SeenLastFrame(position.xyz, previous_pixel)) {
    const uint2 previous_texel = min(previous_pixel / 2u, (uint2(width, height) + 1u) / 2u - 1u);
    previous = LoadReservoir(reflect_samples[1u - set], reflect_data[1u - set], previous_texel);
    const float3 previous_normal = LoadReceiverNormal(reflect_data[1u - set], previous_texel);
    const uint2 held_pixel = min(previous_texel * 2u + uint2((frame - 1u) & 1u, ((frame - 1u) >> 1) & 1u), uint2(width, height) - 1u);
    const float4 held = previous_positions[uint3(held_pixel, previous_positions_slice)];
    history = dot(previous_normal, normal) >= 0.8f;
#if !defined(CONTROL_HISTORY_NO_DEPTH)
    history = history && HistoryDepthMatches(held, position.xyz);
#endif
    if (history) {
#if !defined(LAB_REFLECT_WIDE_NO_VALIDATE)
      float invalidity = 0.f;
      if (previous.count > 0.f && previous.weight > 0.f && frame % REUSE_VALIDATION_PERIOD == 0u) invalidity = Validate(previous, origin, false);
      previous.count = min(previous.count, exp2(log2(REUSE_HISTORY) * (1.f - invalidity)));
#else
      previous.count = min(previous.count, REUSE_HISTORY);
#endif
      // Last frame's camera: where rows 0, 1 and 3 of its view-projection vanish [OURS: no previous camera is bound;
      // jitter adds multiples of row 3 to rows 0 / 1, so the point stays exact]. Its roughness and plane: this frame's.
      const float4 row_x = previous_view_projection[0];
      const float4 row_y = previous_view_projection[1];
      const float4 row_w = previous_view_projection[3];
      const float3 previous_camera = -(row_x.w * cross(row_y.xyz, row_w.xyz) + row_y.w * cross(row_w.xyz, row_x.xyz)
                                       + row_w.w * cross(row_x.xyz, row_y.xyz)) / dot(row_x.xyz, cross(row_y.xyz, row_w.xyz));
      // Its ray start (rvr1558co M1): RayOrigin's as last frame took it, with last frame's Planar (its positions around
      // its pixel) and last frame's camera. Under RT_RESERVOIR_COMPACT (an 8 + 8-bit stored normal) the rebuilt Planar
      // could flip, ReSTIR GI's D5 note below; that layout is off today.
      const float3 previous_view = normalize(previous_camera - held.xyz);
      const bool held_planar = PlanarOf(held, previous_normal, PreviousNeighbours(held_pixel));
#if defined(CONTROL_REFLECT_WIDE_BARE_ORIGIN)
      const float3 held_origin = held.xyz;
#else
      const float3 held_origin = held.xyz + (held_planar ? previous_normal : previous_view) * SurfaceOffset(held.w);
#endif
      there = ReflectReceiverOf(held_origin, previous_normal, previous_view, alpha, here.plane, previous_camera);
    }
  }
  const Reservoir reservoir = ReflectWideTemporalStep(here, canonical, there, previous, history,
                                                      float2(Random(uint4(pixel, frame, DIM_TEXEL_MERGE)), Random(uint4(pixel, frame, DIM_TEXEL_MERGE + 1u))));
#else
  if (dot(normal, direction) > 0.f) {
    float first_distance;
    float3 first_normal;
    const float3 sample_light = PathRadiance(origin, direction, 1.0e4f, 1.f, pixel, 32u, false, SHORT_GO_ON(false) first_distance, first_normal);
    if (first_distance < 1e29f) {
      Reservoir candidate;
      candidate.hit = origin + direction * first_distance;
      candidate.hit_normal = first_normal;
      candidate.light = sample_light;
      candidate.count = 1.f;
      candidate.weight = 0.f;
      Merge(reservoir, candidate, Luminance(sample_light), Random(uint4(pixel, frame, DIM_TEXEL_MERGE)));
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
    if (!HistoryDepthMatches(previous_positions[uint3(held_pixel, previous_positions_slice)], position.xyz)) previous.count = 0.f;
#endif
    float invalidity = 0.f;
    if (previous.count > 0.f && previous.weight > 0.f && frame % REUSE_VALIDATION_PERIOD == 0u) invalidity = Validate(previous, origin, false);
    previous.count = min(previous.count, exp2(log2(REUSE_HISTORY) * (1.f - invalidity)));
    if (previous.count > 0.f && LobeDensity(origin, normal, view, alpha, previous.hit) > 0.f) {
      Merge(reservoir, previous, previous.weight * previous.count, Random(uint4(pixel, frame, DIM_TEXEL_MERGE + 1u)));
    }
  }
  reservoir.weight = (reservoir.count > 0.f) ? reservoir.weight / reservoir.count : 0.f;
#endif
  StoreReservoir(reflect_samples[set], reflect_data[set], id, reservoir, normal);
}

// Reflections and specular occlusion of a render pixel (accumulated by world position).
void ReflectPixel(uint2 id) {
  if (id.x >= width || id.y >= height) return;
  // Its screen loads at once (LoadNeighbours).
  const float4 position = positions[id];
  const float3 guide = GuideNormal(id);
  const float raw_roughness = ((path_flags & PATH_GUIDES) != 0u) ? guide_roughness[id] : 0.f;
  const Neighbours neighbours = LoadNeighbours(int2(id));
  if (position.w <= 0.f || (path_flags & PATH_GUIDES) == 0u) {
    specular_accumulated[id] = 0.f;
    specular_meta[id] = float2(1.f, 0.f);
    if ((path_flags & PATH_RAW) != 0u) specular_hit_distance[id] = SKY_HIT_DISTANCE;
    if ((path_flags & PATH_NRD) != 0u) nrd_reflection[id] = float4(0.f, 0.f, 0.f, SKY_HIT_DISTANCE);
    return;
  }
  const float3 view = normalize(Camera() - position.xyz);
  const float3 normal = ViewFacingNormal(PixelNormalOf(id, position, guide, neighbours), view);
  const float3 surface_normal = SurfaceNormalOf(int2(id), position, neighbours);
  bool fold = true;
  REFLECT_FOLD_TEST(fold, position, surface_normal, neighbours)
  const float n_dot_v = max(dot(normal, view), BACK_FACING_COSINE);  // the clamp: CONTROL_N_DOT_V_CLAMP's alone
  const float3 origin = RayOrigin(position, normal, PlanarOf(position, normal, neighbours));
  const float roughness = saturate(raw_roughness);
  const float alpha = ReflectAlpha(roughness);
  const bool mirror = roughness < MIRROR_ROUGHNESS;
  const bool traced = (path_flags & PATH_REFLECTIONS) != 0u && roughness <= ROUGH_LIMIT;
  const bool occlusion = (path_flags & PATH_SPECULAR_OCCLUSION) != 0u && !traced;
#if defined(REFLECT_ONE_SAMPLE)
  // Its build for a request of one sample a pixel (rt_reflect_one): the loop's sums and the lobe's basis are not kept across
  // the sample's path, and the pass fits the registers (the general build spilled them to local memory at 4K).
  const uint samples = 1u;
#else
  const uint samples = mirror ? 1u : max(path_samples, 1u);
#endif
  const float3x3 basis = Basis(normal);
  const float3 view_local = float3(dot(view, basis[0]), dot(view, basis[1]), n_dot_v);
  float3 gathered = 0.f;
  float weights = 0.f;
  float distances = 0.f;  // of the samples that met a surface
  float nearest = SKY_HIT_DISTANCE;  // the nearest of them (NRD's NRD_FrontEnd_SpecHitDistAveraging)
  uint met = 0u;
  // The shares (met, open) are of the samples' G2 / G1 weights, the lobe's own (0 below the horizon: the lobe has none
  // there). Of the sample count they were the lobe's share above the horizon: an open plane's specular occlusion 0.965 to
  // 0.990 at the default lobe's rough end, 0.50 at Squared Lobe's roughness 1 head-on, and under a roof the game's sky in
  // the rest (reference suite I5, test/tw_rt_open_sky).
  float lobe = 0.f;
  float open = 0.f;
#if defined(REFLECT_WIDE)
  // Own ReSTIR (Glossy) (4.5): the k reservoirs streamed are picked first, by their receivers' data alone (today's
  // selection: depth 10 %, normal 0.95, roughness 0.1; empty ones included), so each own first draw takes its pairwise
  // share against them as it is traced. A neighbour's receiver is loaded again where it is used, not kept across the
  // rays' traces (the registers).
  const bool wide = (path_flags & PATH_REFLECT_OWN) != 0u && traced && !mirror && REFLECT_OWN_BAND(alpha, roughness);
  const uint set = ((path_flags & PATH_REFLECT_PARITY) != 0u) ? 1u : 0u;
  const ReflectReceiver here = ReflectReceiverOf(origin, normal, view, alpha, fold ? surface_normal : 0.f, Camera());
  uint selected = 0u;    // the reservoirs streamed (bits of REFLECT_NEIGHBOUR_TEXEL's neighbours)
  float streamed = 0.f;  // k
#if !defined(LAB_REFLECT_WIDE_CANONICAL_ONLY)
  if (wide) {
    [unroll]
    for (uint neighbour = 0u; neighbour <= REFLECT_NEIGHBOURS; ++neighbour) {
      REFLECT_NEIGHBOUR_TEXEL(texel, id, neighbour, roughness)
      if (any(texel < 0) || any(texel >= int2((uint2(width, height) + 1u) / 2u))) continue;
      float4 other_position;
      float other_roughness;
      const ReflectReceiver there = ReflectNeighbour(uint2(texel), other_position, other_roughness);
      if (other_position.w <= 0.f || abs(other_position.w - position.w) > 0.1f * position.w) continue;
      if (dot(there.normal, normal) < 0.95f || abs(other_roughness - roughness) > 0.1f) continue;
      if (ReflectWideSkips(LoadReservoir(reflect_samples[set], reflect_data[set], uint2(texel)))) continue;
      selected |= 1u << neighbour;
      ++streamed;
    }
  }
#endif
  ReflectWideSums sums = (ReflectWideSums)0;
  sums.chosen_own = true;
#if defined(MUTANT_REFLECT_WIDE_SHARE_MIX_UNFOLDED_OWN)
  float unfolded_lobe = 0.f;
  float unfolded_met = 0.f;
#endif
#endif
#if defined(REFLECT_BAND_TRACE)
  // R-1558's census (7.1, a one-frame trace): 0 untraced or a mirror, 4 the band's first own draw folded, 6 it missed
  // (the sky or below the horizon), 5 it met a black hit, 3 alpha >= 0.09, 1 it is connectable at its own receiver
  // (an upper bound on the reuse: one side's test), 2 glossy; the first of 0, 4, 6, 5, 3, 1 / 2 that fits.
  float band_class = (traced && !mirror && REFLECT_OWN_BAND(alpha, roughness)) ? 6.f : 0.f;
#endif
  [loop]
  for (uint sample = 0u; sample < samples; ++sample) {
    float3 direction = mirror ? reflect(-view, normal)
                              : GgxDirection(basis, view, view_local, alpha,
                                             float2(Random(uint4(id, frame, DIM_GGX + sample * 2u)),
                                                    Random(uint4(id, frame, DIM_GGX + sample * 2u + 1u))));
    float n_dot_l = dot(normal, direction);
#if defined(REFLECT_WIDE)
    const bool first_draw = n_dot_l > 0.f;  // a redrawn ray is no canonical candidate: its first draw adds 0 (4.5)
#endif
    // A draw below the horizon drawn again, twice at most: the draws kept above it have the lobe's distribution there, so
    // the weighted shares stay exact (at the default lobe at most 4e-5 of the samples still below).
    [loop]
    for (uint redraw = 1u; redraw <= 2u && n_dot_l <= 0.f; ++redraw) {
      direction = GgxDirection(basis, view, view_local, alpha,
                               float2(Random(uint4(id, frame, DIM_GGX + redraw * 32u + sample * 2u)),
                                      Random(uint4(id, frame, DIM_GGX + redraw * 32u + sample * 2u + 1u))));
      n_dot_l = dot(normal, direction);
    }
    if (n_dot_l <= 0.f) continue;
    const float weight = mirror ? 1.f : GgxSampleWeight(n_dot_v, n_dot_l, alpha);
    lobe += weight;
    // A normal map can turn a ray into its own surface: on waves, the more the view grazes them (the sides of the screen),
    // the riverbed under the water showed in them (ATN's debug36). Such a ray bounces off the surface, as off the next wave.
    // src: reference suite E5 names it a model term (for its `model` variant, or water reads BIAS); REF_REFLECT has no fold yet.
#if defined(REFLECT_WIDE)
    const bool folded = fold && dot(direction, surface_normal) < 0.f;
#if defined(MUTANT_REFLECT_WIDE_SHARE_MIX_UNFOLDED_OWN)
    if (!folded) unfolded_lobe += weight;
#endif
#if defined(REFLECT_BAND_TRACE)
    if (sample == 0u && first_draw && folded && band_class != 0.f) band_class = 4.f;
#endif
#endif
    if (fold) {
      direction -= 2.f * min(dot(direction, surface_normal), 0.f) * surface_normal;
    }
    if (traced) {
      float first_distance;
      float3 first_normal;
      const float3 sample_light = PathRadiance(origin, direction, 1.0e4f, 1.f, id, 16u + sample, false, SHORT_GO_ON(false) first_distance, first_normal);
      if (first_distance < 1e29f) {
        const float3 hit = origin + direction * first_distance;
        const float3 hit_light = REFLECT_HIT_LIGHT(sample_light, hit);
        const float3 light_here = ThroughFog(hit_light, origin, hit);
        gathered += light_here * weight;
        weights += weight;
        distances += first_distance;
        nearest = min(nearest, first_distance);
        ++met;
#if defined(REFLECT_BAND_TRACE)
        if (sample == 0u && first_draw && band_class == 6.f) {
          band_class = !(Luminance(hit_light) > 0.f) ? 5.f : ((alpha >= REFLECT_REUSE_ALPHA) ? 3.f : (ReflectConnectable(here, hit, first_normal) ? 1.f : 2.f));
        }
#endif
#if defined(REFLECT_WIDE)
#if defined(MUTANT_REFLECT_WIDE_SHARE_MIX_UNFOLDED_OWN)
        if (!folded) unfolded_met += weight;
#endif
        // An own first draw streamed (ReflectWideStreamOwn), its shares against the k reservoirs' receivers loaded again.
        if (wide && first_draw) {
          const Reservoir draw = {hit, first_normal, hit_light, 0.f, 1.f};
          const float draw_target = ReflectWideTarget(here, hit, hit_light);
          float share_sum = 0.f;
          if (REFLECT_WIDE_DRAW_PAIRWISE(folded) && draw_target > 0.f && streamed > 0.f) {
            [unroll]
            for (uint neighbour = 0u; neighbour <= REFLECT_NEIGHBOURS; ++neighbour) {
              if ((selected & (1u << neighbour)) == 0u) continue;
              REFLECT_NEIGHBOUR_TEXEL(neighbour_texel, id, neighbour, roughness)
              const uint2 texel = uint2(neighbour_texel);
              float4 other_position;
              float other_roughness;
              const ReflectReceiver there = ReflectNeighbour(texel, other_position, other_roughness);
              share_sum += ReflectWideOwnShare(draw, draw_target, here, there, LoadReservoir(reflect_samples[set], reflect_data[set], texel).count,
                                               streamed, REFLECT_WIDE_CANONICAL_COUNT(samples, met));
            }
          }
          ReflectWideStreamOwn(sums, draw, draw_target, share_sum, streamed, folded, weight / samples, light_here,
                               Random(uint4(id, frame, DIM_REFLECT_MERGE + 8u + sample)));
        }
#endif
      }
    } else if (occlusion && !OCCLUDED_KIND_A(origin, direction, reflection_range, NO_GRASS_SMOKE)) {
      open += weight;
    }
  }
  float met_weights = weights;  // before the reuses below set `weights` to 1
#if defined(REUSE_CLAMP_TRACE)
  float clamp_mark = 0.f;  // 1: Own ReSTIR clamped a merge here (REUSE_W_CLAMP's trace)
#endif
  // Reflection Reuse from ReSTIR GI (PATH_REFLECT_REUSE, rougher lobes): the Light Bounce's reservoir at this pixel's
  // texel as a second candidate, resampled with the rays' own light (generalized RIS, its weights 1/2: the rays' light
  // by its target over their density, the reservoir's by the lobe's density at it times its W); one ray to the chosen
  // reservoir sample.
  if ((path_flags & PATH_REFLECT_REUSE) != 0u && traced && !mirror && alpha >= REFLECT_REUSE_ALPHA) {
    const uint set = REUSE_SET;
    const Reservoir bounce = LoadReservoir(reuse_samples[set], reuse_data[set], min(id / bounce_scale, uint2(bounce_width, bounce_height) - 1u));
    const float3 to_hit = bounce.hit - origin;
    const float hit_distance = length(to_hit);
    const float3 own = (weights > 0.f) ? gathered / weights : 0.f;
#if defined(CONTROL_REFLECT_REUSE_STORED_LIGHT)
    const float3 bounce_light = ThroughFog(bounce.light, origin, bounce.hit);
#else
    // 3a: with PATH_LIGHT_FINAL this request's light is the game's light buffer, the Light Bounce's (stored with its
    // sample) the prepared light: the reused sample's light is read again as this request's rays read theirs (HitLight,
    // the cache as for a ray that long), the stored light where nobody knows it (off the screen: the paths' own unseen
    // route, the same in both requests). Its W stays: an unbiased contribution weight of the sample's point whatever
    // the integrand (src: Lin et al. 2022, "Generalized Resampled Importance Sampling", the reused W as 1 / p). The
    // re-read is ours [OURS: the two requests' lights are in different domains (the prepared light vs the game's light
    // buffer); RTXDI's GI keeps the stored radiance, GI/Reservoir.hlsli:229, for one request]. The
    // harness known answer carried the bounce's light (red vs green; HANDOFF "REFLECTION REUSE 'FROM ReSTIR GI' FIX").
    // CONTROL_REFLECT_REUSE_STORED_LIGHT: the stored light, as before.
    float3 reused_light = bounce.light;
    if ((path_flags & PATH_LIGHT_FINAL) != 0u && bounce.weight > 0.f && any(bounce.hit_normal != 0.f)) {
      float3 light_now;
      if (HitLight(bounce.hit, bounce.hit_normal, light_now, hit_distance >= CacheCellSize(bounce.hit))) {
        reused_light = light_now;
      }
    }
    const float3 bounce_light = ThroughFog(reused_light, origin, bounce.hit);
#endif
    const float bounce_weight = (bounce.weight > 0.f && hit_distance > 1e-3f)
                                    ? Luminance(bounce_light) * LobeDensity(origin, normal, view, alpha, bounce.hit) * bounce.weight
                                    : 0.f;
    const float own_weight = Luminance(own);
    const float total = own_weight + bounce_weight;
    if (total > 0.f) {
      const bool bounce_chosen = Random(uint4(id, frame, DIM_REFLECT_CHOICE)) * total < bounce_weight
                                 && !SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f);
      const float3 chosen = bounce_chosen ? bounce_light : own;
      gathered = chosen / max(Luminance(chosen), 1e-6f) * (0.5f * total);
      weights = 1.f;
      if (bounce_chosen) {
        distances += hit_distance;
        nearest = min(nearest, hit_distance);
        ++met;
        met_weights += lobe / samples;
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
#if defined(REFLECT_WIDE)
  // Own ReSTIR (Glossy)'s output (4.5): the k reservoirs streamed into S and Sum d, then a = Sum d / E_lobe, rgb = S / Sum d
  // (rgb x a = S / E_lobe, linear: the history, the filter and NRD read rgb x a and a), a not clamped. A pick Y from a
  // reservoir gets one visibility ray (SURFACE_OCCLUDED's form at :2652 before R-801); occluded, this frame shows the own
  // rays' rgb and share (today's rule) [OURS: the occluder's light is unknown; zero would darken edges].
  bool wide_output = false;
  float4 wide_current = 0.f;
#if defined(LAB_REFLECT_SUM_D)
  float sum_d_mark = 0.f;
#endif
  if (wide) {
    [unroll]
    for (uint neighbour = 0u; neighbour <= REFLECT_NEIGHBOURS; ++neighbour) {
      if ((selected & (1u << neighbour)) == 0u) continue;
      REFLECT_NEIGHBOUR_TEXEL(neighbour_texel, id, neighbour, roughness)
      const uint2 texel = uint2(neighbour_texel);
      float4 other_position;
      float other_roughness;
      const ReflectReceiver there = ReflectNeighbour(texel, other_position, other_roughness);
      ReflectWideStream(sums, here, there, LoadReservoir(reflect_samples[set], reflect_data[set], texel), streamed, REFLECT_WIDE_CANONICAL_COUNT(samples, met),
                        Random(uint4(id, frame, DIM_REFLECT_MERGE + neighbour)));
    }
    const float sum_d = sums.chosen.weight;
    bool occluded = false;
    if (!sums.chosen_own && sum_d > 0.f) {
      const float3 to_hit = sums.chosen.hit - origin;
      const float hit_distance = length(to_hit);
      occluded = !(hit_distance > 1e-3f) || SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f);
      if (!occluded) {
        distances += hit_distance;
        nearest = min(nearest, hit_distance);
        ++met;
      }
    }
#if defined(LAB_REFLECT_SUM_D)
    sum_d_mark = occluded ? -sum_d : sum_d;
#endif
    const float e_lobe = ReflectLobeWeight(n_dot_v, alpha);
    // The own share: today's, the lobe's weight that met over its weight drawn above the horizon (no own weight: Sum d's).
#if defined(MUTANT_REFLECT_WIDE_SHARE_MIX_UNFOLDED_OWN)
    const float own_share = (unfolded_lobe > 0.f) ? unfolded_met / unfolded_lobe : sum_d / e_lobe;
#else
    const float own_share = (lobe > 0.f) ? met_weights / lobe : sum_d / e_lobe;
#endif
    wide_output = ReflectWideOutput(sums, occluded, e_lobe, own_share, wide_current);
  }
#else
  if ((path_flags & PATH_REFLECT_OWN) != 0u && traced && !mirror && alpha >= REFLECT_REUSE_ALPHA) {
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
      REFLECT_NEIGHBOUR_TEXEL(texel, id, neighbour, roughness)
      if (any(texel < 0) || any(texel >= int2((uint2(width, height) + 1u) / 2u))) continue;
      const uint2 other_pixel = ReservoirPixel(uint2(texel));
      const float4 other_position = positions[other_pixel];
      if (other_position.w <= 0.f || abs(other_position.w - position.w) > 0.1f * position.w) continue;
      const float3 other_normal = PixelNormal(other_pixel, other_position);
      const float other_roughness = saturate(guide_roughness[other_pixel]);
      if (dot(other_normal, normal) < 0.95f || abs(other_roughness - roughness) > 0.1f) continue;
      const Reservoir other = LoadReservoir(reflect_samples[set], reflect_data[set], uint2(texel));
      // Its sample seen from here at an angle within this lobe's width (near a wall neighbours a few pixels apart see it
      // far apart).
      if (neighbour != 0u && distance(other_position.xyz, position.xyz) > REFLECT_SHIFT * alpha * distance(other.hit, origin)) continue;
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
      if (other.weight <= 0.f) continue;
      const float jacobian = ReuseJacobian(other, receivers[index], origin);
      if (!(jacobian > 0.1f && jacobian < 10.f)) continue;
      float densities = 0.f;
      [unroll]
      for (uint source = 0u; source <= REFLECT_NEIGHBOURS; ++source) {
        densities += counts[source]
                     * LobeDensity(receivers[source], receiver_normals[source], receiver_views[source], receiver_alphas[source], other.hit);
      }
      if (densities <= 0.f) continue;
      const float ratio = LobeDensity(origin, normal, view, alpha, other.hit) * jacobian * total_count / densities;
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
    const float3 to_hit = combined.hit - origin;
    const float hit_distance = length(to_hit);
    if (combined.weight > 0.f && hit_distance > 1e-3f && !SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f)) {
      const float3 reused = ThroughFog(combined.light / max(Luminance(combined.light), 1e-6f) * (weight_sum / counted), origin, combined.hit);
      const float own_count = (weights > 0.f) ? (float)met : 0.f;
      gathered = (((weights > 0.f) ? gathered / weights : 0.f) * own_count + reused * counted) / (own_count + counted);
      weights = 1.f;
    }
  }
#endif
  float4 current = float4((weights > 0.f) ? gathered / weights : 0.f, (lobe > 0.f) ? min(met_weights / lobe, 1.f) : 0.f);
#if defined(REFLECT_WIDE)
  if (wide_output) current = wide_current;
#endif
  // The share of the lobe open to the game's environment: where the rays were traced what they met stands in for it
  // (the reflection pass dims the rest by this too: 1), without Specular Occlusion 1.
  float current_open = occlusion ? ((lobe > 0.f) ? open / lobe : 0.f) : 1.f;
  // Ray Reconstruction's specular hit distance: the mean distance to what the samples met (the sky's where none did, as
  // where none were traced: the game's reflection is the sky's or a cube map's).
  if ((path_flags & PATH_RAW) != 0u) specular_hit_distance[id] = (met != 0u) ? distances / met : SKY_HIT_DISTANCE;
  // NRD's: the nearest (its SpecHitDistAveraging; the mean is farther, and REBLUR blurred more near contact).
  if ((path_flags & PATH_NRD) != 0u) nrd_reflection[id] = float4(current.rgb * current.a, nearest);
  // Mirrors keep no history; rougher lobes up to MAX_SPECULAR_FRAMES (last frame's where it saw this surface).
  float4 previous = 0.f;
  float2 previous_meta = float2(1.f, 0.f);
  uint2 previous_pixel;
  if ((path_flags & PATH_SPECULAR_HISTORY) != 0u && !mirror && SeenLastFrame(position.xyz, previous_pixel)) {
    previous = specular_history[previous_pixel];
    previous_meta = specular_meta_history[previous_pixel];
  }
  // Every draw below the horizon (Squared Lobe's widest lobes, few samples): nothing known this frame, last frame's shares
  // stay (else none met and none open: an open plane blocked that frame). Not in Own ReSTIR (Glossy)'s band: its a = Sum d /
  // E_lobe is defined there (the reservoirs may hold samples), and last frame's would be a sample-dependent value (4.5).
#if defined(REFLECT_WIDE)
  if (lobe <= 0.f && !mirror && previous_meta.y > 0.f && !wide) {
#else
  if (lobe <= 0.f && !mirror && previous_meta.y > 0.f) {
#endif
    current.a = previous.a;
    if (occlusion) current_open = previous_meta.x;
  }
#if defined(REFLECT_WIDE) && defined(LAB_REFLECT_WIDE_SHORT_HISTORY)  // `wide` lives in the wide twins only
  const float frames_kept = lerp(2.f, MAX_SPECULAR_FRAMES, saturate(sqrt(alpha) * 3.f)) * (wide ? 0.5f : 1.f);
  const float frames = min(previous_meta.y + 1.f, mirror ? 1.f : max(frames_kept, 2.f));
#else
  const float frames = min(previous_meta.y + 1.f, mirror ? 1.f : lerp(2.f, MAX_SPECULAR_FRAMES, saturate(sqrt(alpha) * 3.f)));
#endif
  // rgb: the light of what met something (the share-weighted mean over the frames, as fast as the share itself); a: the
  // share that met.
  const float share = lerp(previous.a, current.a, 1.f / frames);
  specular_accumulated[id] = StoredHalf(float4(lerp(previous.rgb, current.rgb, saturate(current.a / (frames * max(share, 1.0000651e-4f)))), share));
#if defined(REUSE_CLAMP_TRACE)
  specular_meta[id] = float2(clamp_mark, frames);
#elif defined(LAB_REFLECT_SUM_D)
  specular_meta[id] = float2(sum_d_mark, frames);
#elif defined(REFLECT_BAND_TRACE)
  specular_meta[id] = float2(band_class, frames);
#else
  specular_meta[id] = StoredHalf(float4(lerp(previous_meta.x, current_open, 1.f / frames), frames, 0.f, 0.f)).xy;
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PATH_HLSLI_
