/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun's part of a render pixel (rt_trace.cs_6_5.hlsl's main had it): its visibility toward the sun (visibility, or
// sun_rays for the filtered soft shadows) and Coloured Shadows' tint. Two callers: rt_trace (the hybrid) and
// rt_pt_primary (the unified path tracing mode's primary kernel), the same code in both.
// ours: the hybrid's sun block, moved unchanged (G1-C included). Plain Monte Carlo over the sun's disk; leaf factors and
// tint are ATN's look values. No resampling: [V21 section 3.3], one light.
// rt_sun_pixel.hlsli is the block itself (text in main's body: W0). Its includer has rt_scene.hlsli and rt_camera.hlsli
// first. The trace's UAVs are all declared here, the ambient's too (rt_trace's AO; the mode writes ambient 1), in
// rt_trace's old order: DXC numbers the UAV ranges in declaration order, so that order keeps the hybrid's bytes (W0;
// ambient u1 declared in rt_trace instead renumbered U2..U5).

RWTexture2D<unorm float> visibility : register(u0);
RWTexture2D<unorm float> ambient : register(u1);
RWTexture2D<float2> sun_rays : register(u2);  // soft shadows: lit, blocker distance
RWTexture2D<float> ambient_history[2] : register(u28);  // the ambient visibility kept over frames (v11)
RWTexture2D<unorm float4> tint : register(u35);         // Coloured Shadows (PATH_TINT): 1 - the sun light's filter
Texture2D<float4> guide_albedo : register(t13);          // Ray Reconstruction's diffuse albedo guide (PATH_TINT_GUIDES)
// SIGMA's sun-disk samples (rt_sun_pixel.hlsli, NRD_SUN; the default, R-1819): NVIDIA Falcor's 2Dx1D spatio-temporal
// blue-noise masks (blue_noise\LICENSE.md, BSD-3), uploaded once by rt_d3d12.hpp: R the 128 x 128 x 64 mask, G the
// 64 x 64 x 64 one tiled 2 x 2, z the frame. Null (ReShade.ini [Total War] SigmaSunNoise=1, or a failed upload): the
// gradient noise.
Texture2DArray<float2> sun_blue_noise : register(t17);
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

// Cloth's and sails' hits this close along a ray (metres) are one sheet, its share and colour once: a banner's two
// sides, its emblem's surface, each 0.35 of the last, left no light at all (ATN's debug39: its shadow as dark as a
// solid's, no colour).
static const float THIN_SHEET = 0.1f;
// Surfaces a ray toward the sun goes through at most; past them it counts as blocked (it did not reach what stands
// behind).
static const uint THIN_HITS = 8u;

// The colour of cloth or a sail at `world` where the screen shows it (the diffuse albedo guide), as a filter brightest
// at 1; none elsewhere.
float3 ThinColour(float3 world) {
  if ((path_flags & PATH_TINT_GUIDES) == 0u) return 1.f;
  const float4 clip = ClipOf(world, view_projection);
  const float2 uv = clip.xy / max(clip.w, 9.998521e-7f) * float2(0.5f, -0.5f) + 0.5f;
  if (clip.w <= 0.f || any(uv < 0.f) || any(uv >= 1.f)) return 1.f;
  const uint2 pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = positions[pixel];
  if (seen.w <= 0.f || distance(seen.xyz, world) > 0.05f + 0.009999653f * seen.w) return 1.f;
  const float3 albedo = guide_albedo[pixel].rgb;
  return albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 1.0004024e-3f);
}

static const uint PART_AMBIENT = 1u << 31;
// The helper: a thin sheet (cloth or a sail, RECORD_THIN) is in the scene (rt_d3d12.hpp TRACE_SHEETS; the bit of
// RT_START_PAST, which the trace's flags never carry). Without it no pixel asks for its sheet with the row off.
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
// A surface this edge-on to the sun (the cosine; more with distance: the depth's normal gets worse) asks its triangle
// which way it faces (the shown surface's ray in main).
static const float EDGE_ON = 0.1f;
static const float EDGE_ON_PER_METRE = 0.002000572f;

// Some leaf (the leaves' meshes alone: LEAF_INSTANCE) along `direction` from `origin` between `near` and `far`: its
// distance (whichever the hardware met first, not the nearest), -1 none.
float LeafHit(float3 origin, float3 direction, float near, float far CONE_PARAMETER) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = near;
  ray.TMax = far;
  OCCLUDED_REACHING(query, ray, LEAVES, cone)
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : -1.f;
}

// A pixel on no cloth or sail (SunRay's `sheet`).
static const uint NO_SHEET = 0xFFFFFFFFu;
// How far along a sun ray a sheet's own triangles are passed (metres): a banner's height and its folds.
static const float SHEET_SELF_REACH = 3.f;

// For NRD's SIGMA the nearest surface of `instances` along the sun's ray within [t_min, accepted] (an accept-first
// query's blocker, any one met: SIGMA takes its penumbra's width from the distance); else `accepted`. Past `candidates`
// alpha-tested surfaces the nearest passed so far.
float NearestBlocker(float3 origin, float3 direction, uint instances, float t_min, float accepted,
                     uint candidates CONE_PARAMETER) {
  if ((flags & NRD_SUN) == 0u) return accepted;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = accepted;
  TRACE_NEAREST_PASSED(query, ray, instances, candidates, cone)
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : accepted;
}

// The ray toward the sun against `instances` (all, or all but grass): lit (1; 0 blocked; with Light Through Leaves the
// share the leaves met let through) and the nearest blocker's distance (soft shadows). From cloth or a sail (`sheet`:
// the record it shows) with Banners Without Self-Shadows: its own triangles within SHEET_SELF_REACH are passed, the
// rest as below, the nearest surface each time. The game lights a banner from both sides by its smooth normal; its
// coarse triangles, each turned to the sun or away, shaded it triangle by triangle (ATN's debug8: blocky, rectangly
// shadows on a unit banner).
float2 SunRay(float3 origin, float3 direction, uint instances, uint sheet CONE_PARAMETER) {
#if defined(MUTANT_CONE_ONE_SITE)
  cone = cone_pixel_spread * float2(distance(origin, sun[uint2(1, 0)].xyz), 1.f);  // H0's control: this site alone
#endif
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  if (sheet != NO_SHEET) {
    float lit = 1.f;
    float first = 0.f;
    float last_sheet = -1.f;
    [loop]
    for (uint layer = 0u; layer < THIN_HITS; ++layer) {
      TRACE_NEAREST_REACHING(layered, ray, instances, cone)
      if (layered.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return float2(lit, first);
      const float met = layered.CommittedRayT();
      const uint record = layered.CommittedInstanceID() + layered.CommittedGeometryIndex();
      if (record != sheet || met >= SHEET_SELF_REACH) {
        const uint record_flags = records[record].z >> 16;
        if (first == 0.f) first = met;
        if ((flags & LEAF_LIGHT) == 0u || (record_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (record_flags & RECORD_GRASS) != 0u) return float2(0.f, first);
        const bool thin = (record_flags & (RECORD_MASKED | RECORD_THIN)) == RECORD_THIN;
        if (!thin || last_sheet < 0.f || met - last_sheet > THIN_SHEET) {
          lit *= thin ? THIN_TRANSMITTANCE : LEAF_TRANSMITTANCE;
          if (lit < 0.02f) return float2(0.f, first);
          if ((path_flags & PATH_TINT) != 0u) sun_tint *= ThinColour(ray.Origin + ray.Direction * met);
        }
        if (thin) last_sheet = met;
      }
      // Past a hit within 1 cm of TMax nothing is left: a triangle is met only where TMin < t < TMax (src: DirectX
      // Raytracing functional spec, Ray extents: Raytracing.md:2553; TMin <= TMax: :2564). The ray stops there (X12).
      // With the old clamp TMin = TMax, WARP met a band at ~1e4 m again on every layer (its t within 2 ULP of TMax)
      // until THIN_HITS ran out, and the ray counted as blocked.
      const float past = met + 0.01f;
      if (past >= ray.TMax) return float2(lit, first);
      ray.TMin = past;
    }
    return float2(0.f, first);
  }
  if ((flags & LEAF_LIGHT) == 0u) {
    if (sun_cone == 0.f || (flags & RECONSTRUCTED) != 0u) {
      OCCLUDED_REACHING(sun_query, ray, instances, cone)
      return float2((sun_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 0.f : 1.f, 0.f);
    }
    TRACE_NEAREST_REACHING(query, ray, instances, cone)
    return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? float2(0.f, query.CommittedRayT()) : float2(1.f, 0.f);
  }
  // Light Through Leaves: one ray first against everything: none met, lit (most rays in the open; every lit pixel was
  // traced twice, the sun 10 of a frame's 34 ms in ATN's third profile); a solid or grass met first, blocked; a leaves'
  // mesh met first, that the first leaf. Otherwise the leaves' meshes (their own instances) apart from the rest: the
  // rest as without it (the first surface met: a solid or grass blocks); where that is cloth, a sail or a swaying leaf,
  // the old way: the nearest surface each time, each passing its share, a solid or grass blocking. Then the leaves:
  // none, one or more than one (any-hit rays around the first met), each LEAF_TRANSMITTANCE. Stepping through every
  // leaf layer took 16 ms at 4K in dense leaves (0.9 without Light Through Leaves; ATN's 17-18 ms traces panning over
  // forests).
  float first_leaf = -1.f;
  {
    OCCLUDED_REACHING(query, ray, instances, cone)
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return float2(1.f, 0.f);
    const uint met_flags = records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16;
    if ((met_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (met_flags & RECORD_GRASS) != 0u) {
      return float2(0.f, NearestBlocker(origin, direction, instances, 0.f, query.CommittedRayT(),
                                        TRACE_NEAREST_CANDIDATES CONE_ARGUMENT(cone)));
    }
    if ((met_flags & RECORD_LEAF) != 0u) first_leaf = query.CommittedRayT();
  }
  float lit = 1.f;
  float first = 0.f;
  {
    OCCLUDED_REACHING(query, ray, NO_LEAVES & instances, cone)
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      const uint met_flags = records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16;
      if ((met_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (met_flags & RECORD_GRASS) != 0u) {
        return float2(0.f, NearestBlocker(origin, direction, instances, 0.f, query.CommittedRayT(),
                                          TRACE_NEAREST_CANDIDATES CONE_ARGUMENT(cone)));
      }
      float last_sheet = -1.f;
      [loop]
      for (uint layer = 0u; layer < THIN_HITS; ++layer) {
        TRACE_NEAREST_REACHING(layered, ray, NO_LEAVES & instances, cone)
        if (layered.CommittedStatus() != COMMITTED_TRIANGLE_HIT) break;
        if (layer == 0u) first = layered.CommittedRayT();
        const uint record_flags = records[layered.CommittedInstanceID() + layered.CommittedGeometryIndex()].z >> 16;
        const bool thin = (record_flags & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN;
        if (!thin || last_sheet < 0.f || layered.CommittedRayT() - last_sheet > THIN_SHEET) {
          lit *= ((record_flags & RECORD_GRASS) != 0u)    ? 0.f
                 : ((record_flags & RECORD_MASKED) != 0u) ? LEAF_TRANSMITTANCE
                 : thin                                   ? THIN_TRANSMITTANCE
                                                          : 0.f;
          if (lit < 0.02f) return float2(0.f, first);
          if ((path_flags & PATH_TINT) != 0u) sun_tint *= ThinColour(ray.Origin + ray.Direction * layered.CommittedRayT());
        }
        if (thin) last_sheet = layered.CommittedRayT();
        if (layered.CommittedRayT() + 0.01f >= ray.TMax) break;  // nothing left past it (X12, as above)
        if (layer + 1u == THIN_HITS) return float2(0.f, first);
        ray.TMin = layered.CommittedRayT() + 0.01f;
      }
    }
  }
  const float leaf = (first_leaf >= 0.f) ? first_leaf : LeafHit(origin, direction, 0.f, 1.0e4f CONE_ARGUMENT(cone));
  if (leaf < 0.f) return float2(lit, first);
  // No LeafHit whose near >= far (X12: a leaf within 1 cm of 1e4 m; nothing left past it, as above).
  const bool more = (leaf > 0.02f && LeafHit(origin, direction, 0.f, leaf - 0.01f CONE_ARGUMENT(cone)) >= 0.f)
                    || (leaf + 0.01f < 1.0e4f
                        && LeafHit(origin, direction, leaf + 0.01f, 1.0e4f CONE_ARGUMENT(cone)) >= 0.f);
  return float2(lit * (more ? LEAF_TRANSMITTANCE * LEAF_TRANSMITTANCE : LEAF_TRANSMITTANCE),
                NearestBlocker(origin, direction, instances, 0.f, (first > 0.f) ? min(first, leaf) : leaf,
                               TRACE_NEAREST_CANDIDATES CONE_ARGUMENT(cone)));
}

// Whether a pixel shows grass: one of its cards (shown, swaying, or the still copy of a swaying one) crosses the
// camera's way within the surface's offsets of the pixel's place. By the depth's normal a blade's card is turned to the
// sun or away as the camera and the sun stand, and the pixels turned away took OccludedSolid's answer: no shadow from
// grass, leaves or smoke. Seen against the sun a whole field lost those shadows, seen with it it had them all (ATN's
// debug41: shadows darker or lighter by the sun and the camera's angle, smoke's shadows missing on grass).
bool ShowsGrass(float4 position) {
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  const float reach = 2.f * SurfaceOffset(position.w);
  RayDesc ray;
  ray.Origin = position.xyz + to_camera * reach;
  ray.Direction = -to_camera;
  ray.TMin = 0.f;
  ray.TMax = 2.f * reach;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, GRASS | GRASS_STILL, ray);
  // A card there is enough, no alpha test: the pixel passed the game's own.
  if (query.Proceed()) query.CommitNonOpaqueTriangleHit();
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}
