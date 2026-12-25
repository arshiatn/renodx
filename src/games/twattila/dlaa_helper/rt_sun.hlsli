/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun's part of a render pixel (rt_trace.cs_6_5.hlsl's main had it): its visibility toward the sun (visibility, or
// sun_rays for the filtered soft shadows) and Coloured Shadows' tint. Two callers: rt_trace (the hybrid) and
// rt_pt_primary (the unified path tracing mode's primary kernel), the same code in both.
// ours: the hybrid's sun block, moved unchanged (G1-C included). Plain Monte Carlo over the sun's disk; the share a
// sheet of cloth lets through (OP-003) and its colour from the screen (OP-060) stand until the hits read their material
// (R-2386). No resampling: [V21 section 3.3], one light.
// rt_sun_pixel.hlsli is the block itself (text in main's body: W0). Its includer has rt_scene.hlsli and rt_camera.hlsli
// first. The trace's UAVs are all declared here, the ambient's too (rt_trace's AO; the mode writes ambient 1), in
// rt_trace's old order: DXC numbers the UAV ranges in declaration order, so that order keeps the hybrid's bytes (W0;
// ambient u1 declared in rt_trace instead renumbered U2..U5).

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_HLSLI_

#if defined(LATE_SURFACE)
RWTexture2D<unorm float> visibility : register(u133);  // the late surfaces' own (rt_late_sun.hlsl)
RWTexture2D<unorm float4> tint : register(u134);       // a 1: traced in this request
RWTexture2D<float2> sun_rays : register(u135);
#else
RWTexture2D<unorm float> visibility : register(u0);
RWTexture2D<unorm float> ambient : register(u1);
RWTexture2D<float2> sun_rays : register(u2);  // soft shadows: lit, blocker distance
RWTexture2D<float> ambient_history[2] : register(u28);  // the ambient visibility kept over frames (v11)
RWTexture2D<unorm float4> tint : register(u35);         // Coloured Shadows (PATH_TINT): 1 - the sun light's filter
#endif
Texture2D<float4> guide_albedo : register(t13);          // Ray Reconstruction's diffuse albedo guide (PATH_TINT_GUIDES)
// SIGMA's sun-disk samples (rt_sun_pixel.hlsli, NRD_SUN; the default, R-1819): NVIDIA Falcor's 2Dx1D spatio-temporal
// blue-noise masks (blue_noise\LICENSE.md, BSD-3), uploaded once by rt_d3d12.hpp: R the 128 x 128 x 64 mask, G the
// 64 x 64 x 64 one tiled 2 x 2, z the frame. Null (ReShade.ini [Total War] SigmaSunNoise=1, or a failed upload): the
// gradient noise. R-1931's lab builds (NRD_SAMPLER_ARMS) declare it in rt_nrd_sampler.hlsli, for every site's M arm.
#if !defined(NRD_SAMPLER_ARMS)
Texture2DArray<float2> sun_blue_noise : register(t17);
#endif
// The frames a cycle: NRD-Sample's 4 [NV: NRD README.md:596; NRD-Sample TraceOpaque.cs.hlsl:659,
// RaytracingShared.hlsli:769] (CONTROL_SIGMA_SPP4 is a no-op: this is the default); it matches NRD-Sample's sequence
// length only, not its stratification (4 consecutive slices of a 64-deep 1D blue-noise sequence are not a stratified
// 4-point set; Sobol's first 4 points are). CONTROL_SIGMA_MASKS (tests, T5's S1): the masks' depth, 64 [OURS: Falcor
// ships only 64-deep 2Dx1D masks]. CONTROL_SIGMA_S2B (tests, T5c / T5d's S2b, R-1853): 4 frames of our run of Belcour &
// Heitz 2021's optimizer (rt_d3d12.hpp uploads them into this texture): Sobol's first 4 points XOR-scrambled per pixel,
// as NRD-Sample's GetBlueNoise reads them with spp 4 (ranking 0 [OURS: the 2021 optimizer makes scrambling keys only]).
#if defined(CONTROL_SIGMA_MASKS) && !defined(CONTROL_SIGMA_S2B)
static const uint SUN_NOISE_FRAMES = 64u;
#else
static const uint SUN_NOISE_FRAMES = 4u;
#endif

// Coloured Shadows: the colour the sun's light took through cloth and sails on this ray (SunRay).
static float3 sun_tint = 1.f;

// The colour of cloth or a sail at `world` where the screen shows it (the diffuse albedo guide), as a filter brightest
// at 1; none elsewhere.
float3 ThinColour(float3 world) {
  if ((path_flags & PATH_TINT_GUIDES) == 0u) return 1.f;
  const float4 clip = ClipOf(world, view_projection);
  const float2 uv = clip.xy / max(clip.w, 9.998521e-7f) * float2(0.5f, -0.5f) + 0.5f + PictureShift(max(clip.w, 9.998521e-7f));
  if (clip.w <= 0.f || any(uv < 0.f) || any(uv >= 1.f)) return 1.f;
  const uint2 pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = positions[pixel];
  if (seen.w <= 0.f || distance(seen.xyz, world) > 0.05f + 0.009999653f * seen.w) return 1.f;
  // To eight bits: black cloth (the guide's 0.0001, rr_specular.hlsli RrDiffuseAlbedo) lets no sun through.
  const float3 albedo = round(saturate(guide_albedo[pixel].rgb) * 255.f) / 255.f;
  return albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 1.0004024e-3f);
}

static const uint PART_AMBIENT = 1u << 31;
// The helper: a thin sheet (cloth or a sail, RECORD_THIN) is in the scene (rt_d3d12.hpp TRACE_SHEETS; the bit of
// RT_START_PAST, which the trace's flags never carry). SunRay asks about cloth only then.
static const uint SHEETS_MET = 1u << 25;
// The sun's rays meet grass only while they are within GRASS_SHADOW_HEIGHT of their start's height (no blade is taller:
// nothing past that can shade the start), at most GRASS_SHADOW_REACH along them (a sun near the horizon), and only past
// the pixel's own blade: GRASS_SELF_SURFACE_OFFSETS of SurfaceOffset, at most GRASS_SELF_REACH. The swaying copy lies
// exactly under its blades' pixels, whose jittered depth put a ray's start before or behind the blade from frame to
// frame.
static const float GRASS_SHADOW_HEIGHT = 2.5f;  // metres
static const float GRASS_SHADOW_REACH = 40.f;   // metres
static const float GRASS_SELF_SURFACE_OFFSETS = 4.f;
static const float GRASS_SELF_REACH = 0.25f;    // metres
// TEST_GRASS_BLOCKER_CAP's cap on NearestBlocker over grass (R-876 fix 1a; MAX_CANDIDATES otherwise): each passed blade
// commits and shortens the ray, so the first few candidates already hold the near ones; 8, not 16, because R-876 needs
// ~3.6 ms off the grass arm and nrdd_1209's estimate is -3.4 ms at 8, -2.5 ms at 16 [OURS].
static const uint GRASS_BLOCKER_CANDIDATES = 8u;
// CONTROL_SUN_START_TWO_STEPS alone: a surface this edge-on to the sun (the cosine; more with distance: the depth's normal
// gets worse) asks its triangle which way it faces (the shown surface's ray in main).
static const float EDGE_ON = 0.1f;
static const float EDGE_ON_PER_METRE = 0.002000572f;

// A pixel on no cloth or sail (SunRay's `sheet`).
static const uint NO_SHEET = 0xFFFFFFFFu;
// How far along a sun ray a sheet's own triangles are passed (metres): a banner's height and its folds.
static const float SHEET_SELF_REACH = 3.f;
// Whether the last SunRay without a `sheet` met cloth or a sail within SHEET_SELF_REACH: alone then can the pixel's own
// sheet have dimmed or stopped it.
static bool sun_sheet_near = false;

// The cloth or sail a pixel shows (its record), or NO_SHEET: the surface the camera's way meets at the pixel's place.
uint ShownSheet(float4 position) {
  const float offset = SurfaceOffset(position.w);
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  RayDesc shown;
  shown.Origin = position.xyz + to_camera * (2.f * offset);
  shown.Direction = -to_camera;
  shown.TMin = 0.f;
  shown.TMax = 4.f * offset;
  TRACE_SURFACE(query, shown)
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return NO_SHEET;
  const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  return (((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) ? record : NO_SHEET;
}

// For NRD's SIGMA the nearest surface of `instances` along the sun's ray within [t_min, accepted] (an accept-first
// query's blocker, any one met: SIGMA takes its penumbra's width from the distance); else `accepted`. Past `candidates`
// alpha-tested surfaces the nearest passed so far.
float NearestBlocker(float3 origin, float3 direction, uint instances, float t_min, float accepted, uint candidates) {
  if ((flags & NRD_SUN) == 0u) return accepted;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = accepted;
  TRACE_NEAREST_PASSED(query, ray, instances, candidates)
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : accepted;
}

// The ray toward the sun against `instances`: the share of its light that arrives (x, its brightest channel; the colour in
// sun_tint) and the distance of the first thing met (y, for soft shadows; 0 none). Cloth, sails and banners are see-through
// where Coloured Shadows is on: one ray, each of their hits times its filter in whatever order they come, until something
// solid; leaves block it [NV: RTXDI FullSample RAB_VisibilityTest.hlsli GetFinalVisibility, RAB_RTShaders.hlsli
// ConsiderTransparentMaterial; leaves: dx12_forest raytrace_beauty_gi.rgen.hlsl shadowRayVisible, RTXPT
// AlphaTestVisibilityRay; vk_gltf_renderer pathtrace_functions.h.slang: a scattering sheet's light is one "which a
// straight-through shadow ray must not pass"]. A leaf's own light through it: where a ray hits it (R-2749).
// Cloth has a distance for SIGMA too, though light came through: a pixel with a distance and light left is SIGMA's third kind
// of input, whose tile is blurred [NV: NRD 8f54396 SIGMA_ClassifyTiles.cs.hlsl:58-67; README.md:954-995, a penumbra radius
// beside the light that is left]. [OURS OP-285, R-2916: the first thing met where cloth and a solid both stand in the way.
// NRD-Sample TraceOpaque.cs.hlsl:491-514 counts a ray that got through its glass as lit: a tile of lit pixels alone is neither
// blurred nor kept over frames (:86-91), so the edge of a cloth's coloured shadow stays one ray a pixel, 0.35 off in a frame;
// 0.05 in her sample, whose glass lets 0.88 through, ours 0.35 at most.] CONTROL_CLOTH_LIT (tests): NRD-Sample's.
// From cloth or a sail (`sheet`: the record it shows) with Banners Without Self-Shadows: its own triangles within
// SHEET_SELF_REACH are passed. The game lights a banner from both sides by its smooth normal; its coarse triangles, each
// turned to the sun or away, shaded it triangle by triangle (ATN's debug8: blocky, rectangly shadows on a unit banner).
#define SUN_SHEET_NEAR(query)                                                                                                   \
  sun_sheet_near = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT && query.CommittedRayT() < SHEET_SELF_REACH                 \
                   && ((records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16)                           \
                       & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN;
float2 SunRay(float3 origin, float3 direction, uint instances, uint sheet) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  const bool nearest = sun_cone != 0.f && (flags & RECONSTRUCTED) == 0u;
  sun_sheet_near = false;
  if ((flags & SHEETS_MET) == 0u || ((flags & CLOTH_LIGHT) == 0u && sheet == NO_SHEET)) {
    if (!nearest) {
      OCCLUDED_REACHING(sun_query, ray, instances)
      SUN_SHEET_NEAR(sun_query)
      return float2((sun_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 0.f : 1.f, 0.f);
    }
    TRACE_NEAREST_REACHING(query, ray, instances)
    SUN_SHEET_NEAR(query)
    return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? float2(0.f, query.CommittedRayT()) : float2(1.f, 0.f);
  }
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, scene_ray_flags | (nearest ? RAY_FLAG_NONE : RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH), instances, ray);
  float3 light = 1.f;
#if defined(CONTROL_CLOTH_LIT)
  const bool cloth_distance = (flags & NRD_SUN) == 0u;
#else
  const bool cloth_distance = true;
#endif
  float first = ray.TMax;
  while (query.Proceed()) {
    const uint record = query.CandidateInstanceID() + query.CandidateGeometryIndex();
    const uint record_flags = records[record].z >> 16;
    const float met = query.CandidateTriangleRayT();
    if (record == sheet && met < SHEET_SELF_REACH) continue;
    if (!CANDIDATE_PASSES(query)) continue;
    if ((flags & CLOTH_LIGHT) != 0u && (record_flags & RECORD_THIN) != 0u) {
      if (sheet == NO_SHEET && met < SHEET_SELF_REACH) sun_sheet_near = true;
      light *= ThinFilter(record_flags, ThinColour(origin + direction * met));
      if (cloth_distance) first = min(first, met);
      if (any(light > LEAST_LIGHT)) continue;
    }
    query.CommitNonOpaqueTriangleHit();
  }
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return float2(0.f, min(first, query.CommittedRayT()));
  const float lit = max(light.r, max(light.g, light.b));
  sun_tint = light / lit;
  return float2(lit, (cloth_distance && lit < 1.f) ? first : 0.f);
}

// Whether a pixel shows grass: one of its cards (shown, swaying, or the still copy of a swaying one) crosses the
// camera's way within the surface's offsets of the pixel's place. By its normal a blade's card is turned to the sun or away as
// the camera and the sun stand, and the game lights it from either side: under NRD's sun denoiser its pixels keep their sun
// ray where a solid's turned away have none (rt_sun_pixel.hlsli). [Until R-2609 pixels turned away asked solid things alone:
// seen against the sun a whole field lost the shadows of grass, leaves and smoke, ATN's debug41.]
bool ShowsGrass(float4 position) {
  return ShowsCard(position, GRASS | GRASS_STILL);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_HLSLI_
