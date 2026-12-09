/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing (dlaa_helper/rt_d3d12.hpp; D3D12 inline ray queries) against the scene the addon captured
// (rt_scene.hpp: static terrain, buildings and props, tree trunks, leaves with their opacity masks, the units of the
// frame), per pixel from its world position: the sun's visibility (one ray toward the sun: 0 blocked, 1 lit; 1 for the
// sky, planar surfaces facing away and frames without a sun; for soft shadows also the blocker's distance into
// sun_rays, which rt_soft.cs_6_5.hlsl turns into penumbras) and the ambient visibility (cosine-weighted rays around the
// normal, as far as the range: the share that escapes; at a quarter rate one pixel of each 2 x 2 block, another each
// frame, traces for the block); the local lights' shadows are a pass of their own after it (rt_lights.cs_6_5.hlsl).
// Leaves are alpha-tested (their holes let light through); with Light Through Leaves (v11) each leaf the sun's ray
// meets also lets LEAF_TRANSMITTANCE of it through, and each cloth or sail THIN_TRANSMITTANCE.
// The ambient visibility is kept over frames (v11): where the last trace saw the same surface (its positions, the last
// trace's camera) a fifth of the new one goes into its history.
// World units: metres, y up. Noise moves every frame, which DLAA / DLSS (or Ray Reconstruction) settle.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_trace.h -Vn RT_TRACE; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_TRACE_OMM.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

RWTexture2D<unorm float> visibility : register(u0);
RWTexture2D<unorm float> ambient : register(u1);
RWTexture2D<float2> sun_rays : register(u2);  // soft shadows: lit, blocker distance
RWTexture2D<float> ambient_history[2] : register(u28);  // the ambient visibility kept over frames (v11)
RWTexture2D<unorm float4> tint : register(u35);         // Coloured Shadows (PATH_TINT): 1 - the sun light's filter
Texture2D<float4> guide_albedo : register(t13);          // Ray Reconstruction's diffuse albedo guide (PATH_TINT_GUIDES)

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

static const float AMBIENT_BLEND = 0.2f;
// The profile's split (RT_PROFILE, rt_d3d12.hpp): this dispatch the sun's part alone, or the ambient's.
static const uint PART_SUN = 1u << 30;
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
// A surface this edge-on to the sun (the cosine; more with distance: the depth's normal gets worse) asks its triangle
// which way it faces (the shown surface's ray in main).
static const float EDGE_ON = 0.1f;
static const float EDGE_ON_PER_METRE = 0.002000572f;
// The ambient visibility at a pixel kept over frames: the last trace's history where it saw the same surface. Also
// under Ray Reconstruction (NVIDIA's guide gives it the raw signal, but RR alone left ~20% of the noise: ATN's debug33,
// AO noisier since v107 took the history away).
float KeptAmbient(uint2 pixel, float3 world, float ambient_now) {
  float kept = ambient_now;
  uint2 seen_pixel;
  if ((path_flags & PATH_AMBIENT_HISTORY) != 0u && SeenByLastTrace(world, seen_pixel)) {
    kept = lerp(ambient_history[(path_flags & PATH_AMBIENT_PARITY) != 0u ? 1u : 0u][seen_pixel], ambient_now, AMBIENT_BLEND);
  }
  // Stored as its nearest half (X11): the R16F history's typed store rounds toward zero on the 5090, a dark drift of
  // ~2.5-5 f16 ULP at a steady value (rt_path.hlsli StoredHalf's sources). CONTROL_F16_STORE_RAW: today's plain store.
#if defined(CONTROL_F16_STORE_RAW)
  ambient_history[(path_flags & PATH_AMBIENT_PARITY) != 0u ? 0u : 1u][pixel] = kept;
#else
  ambient_history[(path_flags & PATH_AMBIENT_PARITY) != 0u ? 0u : 1u][pixel] = f16tof32(F32ToF16Nearest(kept));
#endif
  return kept;
}

// Some leaf (the leaves' meshes alone: LEAF_INSTANCE) along `direction` from `origin` between `near` and `far`: its
// distance (whichever the hardware met first, not the nearest), -1 none.
float LeafHit(float3 origin, float3 direction, float near, float far) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = near;
  ray.TMax = far;
  OCCLUDED_REACHING(query, ray, LEAVES)
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : -1.f;
}

// A pixel on no cloth or sail (SunRay's `sheet`).
static const uint NO_SHEET = 0xFFFFFFFFu;
// How far along a sun ray a sheet's own triangles are passed (metres): a banner's height and its folds.
static const float SHEET_SELF_REACH = 3.f;

// For NRD's SIGMA the nearest surface of `instances` along the sun's ray within [t_min, accepted] (an accept-first
// query's blocker, any one met: SIGMA takes its penumbra's width from the distance); else `accepted`.
float NearestBlocker(float3 origin, float3 direction, uint instances, float t_min, float accepted) {
  if ((flags & NRD_SUN) == 0u) return accepted;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = t_min;
  ray.TMax = accepted;
  TRACE_NEAREST_PASSED(query, ray, instances)
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : accepted;
}

// The ray toward the sun against `instances` (all, or all but grass): lit (1; 0 blocked; with Light Through Leaves the
// share the leaves met let through) and the nearest blocker's distance (soft shadows). From cloth or a sail (`sheet`:
// the record it shows) with Banners Without Self-Shadows: its own triangles within SHEET_SELF_REACH are passed, the
// rest as below, the nearest surface each time. The game lights a banner from both sides by its smooth normal; its
// coarse triangles, each turned to the sun or away, shaded it triangle by triangle (ATN's debug8: blocky, rectangly
// shadows on a unit banner).
float2 SunRay(float3 origin, float3 direction, uint instances, uint sheet) {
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
      TRACE_NEAREST_REACHING(layered, ray, instances)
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
      // TMin <= TMax always (X12): a hit within 1 cm of TMax made TMin > TMax, which the DXR spec's RayDesc rules out
      // (src: DirectX Raytracing functional spec, RayDesc: 0 <= TMin <= TMax).
      // An inert exact-limit guard: in every frame without a hit past 9,999.99 m the same rays.
      ray.TMin = min(met + 0.01f, ray.TMax);
    }
    return float2(0.f, first);
  }
  if ((flags & LEAF_LIGHT) == 0u) {
    if (sun_cone == 0.f || (flags & RECONSTRUCTED) != 0u) {
      OCCLUDED_REACHING(sun_query, ray, instances)
      return float2((sun_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 0.f : 1.f, 0.f);
    }
    TRACE_NEAREST_REACHING(query, ray, instances)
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
    OCCLUDED_REACHING(query, ray, instances)
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return float2(1.f, 0.f);
    const uint met_flags = records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16;
    if ((met_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (met_flags & RECORD_GRASS) != 0u) {
      return float2(0.f, NearestBlocker(origin, direction, instances, 0.f, query.CommittedRayT()));
    }
    if ((met_flags & RECORD_LEAF) != 0u) first_leaf = query.CommittedRayT();
  }
  float lit = 1.f;
  float first = 0.f;
  {
    OCCLUDED_REACHING(query, ray, NO_LEAVES & instances)
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      const uint met_flags = records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16;
      if ((met_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (met_flags & RECORD_GRASS) != 0u) {
        return float2(0.f, NearestBlocker(origin, direction, instances, 0.f, query.CommittedRayT()));
      }
      float last_sheet = -1.f;
      [loop]
      for (uint layer = 0u; layer < THIN_HITS; ++layer) {
        TRACE_NEAREST_REACHING(layered, ray, NO_LEAVES & instances)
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
        if (layer + 1u == THIN_HITS) return float2(0.f, first);
        ray.TMin = min(layered.CommittedRayT() + 0.01f, ray.TMax);  // TMin <= TMax (X12, as above)
      }
    }
  }
  const float leaf = (first_leaf >= 0.f) ? first_leaf : LeafHit(origin, direction, 0.f, 1.0e4f);
  if (leaf < 0.f) return float2(lit, first);
  // No LeafHit whose near >= far (X12: a leaf within 1 cm of 1e4 m; an inert exact-limit guard as above).
  const bool more = (leaf > 0.02f && LeafHit(origin, direction, 0.f, leaf - 0.01f) >= 0.f)
                    || (leaf + 0.01f < 1.0e4f && LeafHit(origin, direction, leaf + 0.01f, 1.0e4f) >= 0.f);
  return float2(lit * (more ? LEAF_TRANSMITTANCE * LEAF_TRANSMITTANCE : LEAF_TRANSMITTANCE),
                NearestBlocker(origin, direction, instances, 0.f, (first > 0.f) ? min(first, leaf) : leaf));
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

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id.xy];
  // Soft sun shadows: the rays' penumbras filtered (rt_soft), or under Ray Reconstruction one ray toward a point of the
  // sun's disk (it denoises them), or with NRD that ray and its blocker's distance too (rt_nrd_front).
  const bool filtered = sun_cone > 0.f && (flags & RECONSTRUCTED) == 0u;
  const bool on_disk = sun_cone > 0.f && ((flags & NRD_SUN) != 0u || !filtered);
  if (position.w <= 0.f) {
    if ((flags & PART_AMBIENT) == 0u) {
      visibility[id.xy] = 1.f;
      if ((path_flags & PATH_TINT) != 0u) tint[id.xy] = 0.f;
      if (filtered) sun_rays[id.xy] = float2(1.f, 0.f);
    }
    if ((flags & PART_SUN) == 0u) ambient[id.xy] = 1.f;
    return;
  }
  SceneRayFlags();
  // Grass Shadow Range: pixels past it trace without grass (its shadows short, a field's blades around every ray's
  // start).
  const bool near_grass = grass_shadow_range <= 0.f || position.w <= grass_shadow_range;
  const float4 toward_sun = sun[uint2(0, 0)];
  // The depth's normal: the AO's at every pixel (below). R-061: the AO took the triangle's normal where the sun's part
  // swapped it in (edge-on to the sun), so the AO changed with the sun's direction and the camera's distance (the band
  // EDGE_ON_PER_METRE widens). ours: one normal source for the AO; the sun keeps the exact one.
  const float3 depth_normal = SurfaceNormal(int2(id.xy), position);
  float3 normal = depth_normal;
  const float offset = SurfaceOffset(position.w);
  const bool sun_part = (flags & SUN_SHADOWS) != 0u && (flags & PART_AMBIENT) == 0u && toward_sun.w != 0.f;
  // By the depth's normal such a surface turned to the sun and away pixel by pixel, frame by frame: whole facets of
  // round towers flickered between lit and shadowed, near and far (ATN's debug33-34). Exact where the depth's normal is
  // noise: every frame's jitter and the depth's steps turn that by a degree or more. The sun's part only (the AO pass,
  // PART_AMBIENT, traces no shown ray).
  const bool edge_on = sun_part && abs(dot(normal, toward_sun.xyz)) < EDGE_ON + (EDGE_ON_PER_METRE * position.w);
  // Banners Without Self-Shadows: the cloth or sail the pixel shows, lit from either side as the game lights it: its
  // rays toward the sun from the camera's side, through itself. Without it (A-51, bug4.md (e)) the sheet's pixels
  // turned away from the sun ask too while the scene holds a sheet (sun_side below); those turned to it trace as any
  // surface.
  const bool unselfed = (flags & SHEETS_UNSELFED) != 0u;
  const bool sheets = sun_part && (unselfed || ((flags & SHEETS_MET) != 0u && dot(normal, toward_sun.xyz) <= 0.f));
  // Both ask the solid triangle the pixel shows (the surface the camera's way meets at it; none there: a leaf or a
  // blade) with one ray: its normal, facing the camera, for an edge-on surface; its record for the sheet.
  bool exact = false;
  uint sheet = NO_SHEET;
  if (edge_on || sheets) {
    const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
    RayDesc shown;
    shown.Origin = position.xyz + to_camera * (2.f * offset);
    shown.Direction = -to_camera;
    shown.TMin = 0.f;
    shown.TMax = 4.f * offset;
    TRACE_SURFACE(query, shown)
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      if (edge_on) {
        exact = true;
        normal = HitNormal(record, query.CommittedPrimitiveIndex(), shown.Direction, query.CommittedObjectToWorld3x4());
      }
      // Every sheet this ray meets while the sun's part runs (without the row an edge-on one too: its exact normal may
      // turn it away).
      if (sun_part && ((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) {
        sheet = record;
      }
    }
  }
  const bool planar = Planar(int2(id.xy), position, normal);
  const float3 origin = StartPast(RayOrigin(position, normal, planar), position);
  const bool turned_to_sun = (unselfed && sheet != NO_SHEET) || dot(normal, toward_sun.xyz) > 0.f;
  // A blade of grass: the game lights it by its G-buffer normal whichever way the blade's card is turned, so its pixels
  // take the sun's rays as those turned to the sun do (ShowsGrass). So does a sheet turned away without Banners Without
  // Self-Shadows: by OccludedSolid its triangles turned away took other sails as solids (no light or colour through
  // them), no grass or smoke, and no blocker distance (no penumbra): steps along its seams (bug4.md (e)). Its own sheet
  // still shades it (its folds farther along the ray).
  const bool sun_side = !turned_to_sun && (sheet != NO_SHEET || (near_grass && sun_part && ShowsGrass(position)));
  const bool facing = turned_to_sun || sun_side;
  float sun_visibility = 1.f;
  float blocker_distance = 0.f;
  float3 tint_out = 0.f;  // Coloured Shadows: 1 - the colour of the light that came through (0: none)
  // Every surface: facing the sun (by the depth's normal) with the sun's rays; facing away against solid surfaces only,
  // from past itself (a thick one meets itself, as its back faces in a shadow map; through a leaf or blade what stands
  // beyond: a leaf lit from behind stays lit), an edge-on one's start behind it (in front a ray at its tiny angle left
  // the facet before it crossed its plane: lit). Planar ones facing away kept 1 before, their shading's angle trusted
  // to darken them: grass shades with its own normal and normal-mapped walls light texels at grazing angles, both lit
  // in other objects' shadows (grass behind a city wall, a tower's edge, ATN 2026-10-29). Corners, cracks and edges
  // (normal from the depth wrong: the sun into the cracks where wall parts meet) start toward the camera.
  if (sun_part) {
    // With several rays a pixel (Ray Tracing at Output Resolution) each from its own spot of a planar pixel, averaged.
    // NRD's SIGMA one: it takes a ray's blocker distance and what came through blockers (their mean counted the lit
    // rays' distances as 0 and passed the lit share as translucency).
    const uint rays = ((flags & NRD_SUN) != 0u) ? 1u : clamp(shadow_rays, 1u, 8u);
    // The spots' turn (rays > 1 on planar pixels only): under RR white noise, new each frame, as rt_lights' X20 turn
    // (its src: the DLSS-RR Integration Guide 3.5, printed p17-18); its index past the disk's ray x 2 + 0 / 1 < 16.
    // Without RR the interleaved gradient noise as before. CONTROL_SUN_TURN_GRADIENT: the gradient noise under RR too.
#if defined(CONTROL_SUN_TURN_GRADIENT)
    const float turn = InterleavedGradientNoise(float2(id.xy) + 37.f);
#else
    const float turn = ((flags & RECONSTRUCTED) != 0u) ? Random(uint4(id.xy, frame, DIM_SUN_DISK + 2048u))
                                                       : InterleavedGradientNoise(float2(id.xy) + 37.f);
#endif
    float2 sum = 0.f;
    float3 tint_sum = 0.f;
    [loop]
    for (uint ray = 0u; ray < rays; ++ray) {
      sun_tint = 1.f;
      float3 toward = toward_sun.xyz;
      if (on_disk) {
        // Uniform over the sun's disk (sun_cone: the tan of its angular radius). For NRD gradient noise, 8 patterns in
        // turn (its guide: SIGMA settles such noise far better than white). src: denoisers R27 (SIGMA's blue-noise ask;
        // NRD_SUN only: RT_NRD is never sent under RR, so X20's white-noise rule does not reach it).
        // NOISE_SEED_TERM: the seed's tilt reads the pixel without these frame terms (rt_scene.hlsli), so the 8-frame
        // pattern stays.
        const float2 disk = ((flags & NRD_SUN) != 0u)
#if defined(NOISE_SEED_TERM)
                                ? float2(InterleavedGradientNoise(float2(id.xy) + 5.588238f * float(frame & 7u) + float(ray) * 17.f, float2(id.xy)),
                                         InterleavedGradientNoise(float2(id.yx) + 9.f + 7.137f * float(frame & 7u) + float(ray) * 29.f, float2(id.yx)))
#else
                                ? float2(InterleavedGradientNoise(float2(id.xy) + 5.588238f * float(frame & 7u) + float(ray) * 17.f),
                                         InterleavedGradientNoise(float2(id.yx) + 9.f + 7.137f * float(frame & 7u) + float(ray) * 29.f))
#endif
                                : float2(Random(uint4(id.xy, frame, DIM_SUN_DISK + ray * 2u)), Random(uint4(id.xy, frame, DIM_SUN_DISK + ray * 2u + 1u)));
        toward = normalize(toward + DiskPoint(toward, sun_cone, disk));
      }
      const float3 spot = (rays > 1u && planar) ? PixelSpot(int2(id.xy), SpotOf(ray, turn)) : 0.f;
      // Off along the normal and toward the sun; where not planar toward the camera. Grass apart, over the ray's first
      // stretch only (rays skimming whole fields toward a low sun cost the sun 22-27 ms zoomed into grass, ATN's
      // debug29). A blade turned away: from its sun side (its normal's side is the camera's: the ray would cross the
      // blade itself). A sheet turned away, as every other surface turned away (OccludedSolid): from `behind`, past
      // itself toward the sun and, edge-on, off its exact face along the normal, so a grazing ray never meets its own
      // plane (src: Waechter & Binder 2019, "A Fast and Robust Method for Avoiding Self-Intersection", Ray Tracing Gems
      // ch. 6: offset along the face normal to the leaving side; along the ray alone the margin goes to 0 at grazing
      // angles).
      const float3 behind = position.xyz + spot + (toward - (exact ? normal : 0.f)) * offset;
      const float3 start = !sun_side ? ((planar ? origin + toward * offset : origin) + spot)
                           : (sheet != NO_SHEET) ? behind : position.xyz + toward * offset;
      float2 result = facing ? SunRay(start, toward, NO_GRASS_SMOKE, unselfed ? sheet : NO_SHEET)
                             : float2(OccludedSolid(behind, toward, 1.0e4f) ? 0.f : 1.f, 0.f);
      if (facing && near_grass && result.x > 0.f) {
        RayDesc grass_ray;
        grass_ray.Origin = start;
        grass_ray.Direction = toward;
        grass_ray.TMin = min(GRASS_SELF_SURFACE_OFFSETS * offset, GRASS_SELF_REACH);
        grass_ray.TMax = min(GRASS_SHADOW_HEIGHT / max(toward.y, 1.0001413e-3f), GRASS_SHADOW_REACH);
        SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) grass;
        grass.TraceRayInline(scene, scene_ray_flags, GRASS, grass_ray);
        // Past MAX_CANDIDATES blades the grass counts as letting the sun through: grass whose micromaps are still on
        // their way (its set's corners, bake and templates: 1-2 s) makes every blade a candidate, and counted as
        // blocked it went black after each camera move until they came (ATN's debug29-30).
        uint candidates = 0u;
        while (grass.Proceed()) {
          if (++candidates > MAX_CANDIDATES) {
            grass.Abort();
          } else if (CANDIDATE_PASSES(grass)) {
            grass.CommitNonOpaqueTriangleHit();
          }
        }
        // Under NRD the nearest blade (from the grass ray's start: not the pixel's own blade), not the first one met.
        if (grass.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
          result = float2(0.f, NearestBlocker(start, toward, GRASS, grass_ray.TMin, grass.CommittedRayT()));
        }
      }
      // The smoke apart where the sun still comes through: Smoke Shadow Quality's particles that dim it (8, 16, 32 or
      // 64: 8u << its 2 bits).
      if (facing && result.x > 0.f) result.x *= SmokeTransmittance(start, toward, 1.0e4f, 8u << ((flags >> SMOKE_QUALITY_SHIFT) & 3u));
      sum += result;
      tint_sum += result.x * sun_tint;
    }
    sun_visibility = sum.x / rays;
    if (sum.x > 0.f) tint_out = 1.f - tint_sum / sum.x;
    blocker_distance = sum.y / rays;
  }
  if ((flags & PART_AMBIENT) == 0u) {
    if ((path_flags & PATH_TINT) != 0u) tint[id.xy] = float4(tint_out, 0.f);
    if (filtered) {
      sun_rays[id.xy] = float2(sun_visibility, blocker_distance);
    } else {
      visibility[id.xy] = sun_visibility;
    }
  }
  if ((flags & PART_SUN) != 0u) return;
  // At a quarter rate the block's other pixels leave their ambient to the one tracing this frame.
  const bool quarter = (flags & AMBIENT_QUARTER) != 0u;
  if (quarter && any(id.xy != (id.xy & ~1u) + uint2(frame & 1u, (frame >> 1) & 1u))) return;
  float ambient_visibility = 1.f;
  if ((flags & AMBIENT_OCCLUSION) != 0u && ambient_rays != 0u) {
    // The depth's normal and its own start where the sun's part took the triangle's (R-061; elsewhere the same values).
    const float3 ambient_origin = exact ? StartPast(RayOrigin(position, depth_normal, Planar(int2(id.xy), position, depth_normal)), position) : origin;
    // The rays spread over the hemisphere: each its band of the cosine-weighted disk's radius, the golden angle from
    // the last, the set turned per pixel by interleaved gradient noise and jittered within the bands. Less noise than
    // independent rays (Ray Reconstruction left ~20% of theirs), and what is left settles faster.
    // dev: DLSS-RR Integration Guide 3.5, printed p17-18 (white noise under RR; X20), because v96 chose the gradient
    // turn under RR by RR's residual (a third of white noise's, denoisers R25); it stays until the motion numbers (G6).
    // AO_TURN_WHITE (a lab arm for G6, never a player's): under RR white noise, new each frame (index 1: the band
    // jitter takes 0).
#if defined(AO_TURN_WHITE)
    const float turn = ((flags & RECONSTRUCTED) != 0u) ? Random(uint4(id.xy, frame, DIM_AO_JITTER + 1u))
                                                       : InterleavedGradientNoise(float2(id.xy));
#else
    const float turn = InterleavedGradientNoise(float2(id.xy));
#endif
    const float band_jitter = Random(uint4(id.xy, frame, DIM_AO_JITTER));
    uint escaped = 0u;
    [loop]
    for (uint ray = 0; ray < ambient_rays; ++ray) {
      const float3 direction = CosineDirection(depth_normal, ((float)ray + band_jitter) / (float)ambient_rays, frac(turn + (float)ray * 0.618034f));
      // Grass only within GRASS_AMBIENT_RANGE: its blades darken what they stand on, farther ones barely, and a ray
      // escaping through a field met every blade within the range.
      RayDesc ao_ray;
      ao_ray.Origin = ambient_origin;
      ao_ray.Direction = direction;
      ao_ray.TMin = 0.f;
      ao_ray.TMax = ambient_range;
      OCCLUDED_REACHING(ao_query, ao_ray, NO_GRASS_SMOKE)
      // AMBIENT_GRASS_SWAYING / AMBIENT_GRASS_SELF_SKIP (lab arms for R-1537 grc5, never a player's): the swaying
      // copies (GRASS, the sun's mask) in place of the still ones; with the skip, past the pixel's own blade as the
      // sun's grass ray (GRASS_SELF_*), the range shrunk by the same, not asked when the skip reaches the range.
#if defined(AMBIENT_GRASS_SWAYING) && defined(AMBIENT_GRASS_SELF_SKIP)
      const float grass_range = min(ambient_range, GRASS_AMBIENT_RANGE);
      const float skip = min(GRASS_SELF_SURFACE_OFFSETS * offset, GRASS_SELF_REACH);
      if (ao_query.CommittedStatus() != COMMITTED_TRIANGLE_HIT
          && !(near_grass && skip < grass_range && Occluded(ambient_origin + direction * skip, direction, grass_range - skip, GRASS))) {
        ++escaped;
      }
#elif defined(AMBIENT_GRASS_SWAYING)
      if (ao_query.CommittedStatus() != COMMITTED_TRIANGLE_HIT
          && !(near_grass && Occluded(ambient_origin, direction, min(ambient_range, GRASS_AMBIENT_RANGE), GRASS))) {
        ++escaped;
      }
#else
      if (ao_query.CommittedStatus() != COMMITTED_TRIANGLE_HIT
          && !(near_grass && Occluded(ambient_origin, direction, min(ambient_range, GRASS_AMBIENT_RANGE), GRASS_STILL))) {
        ++escaped;
      }
#endif
    }
    ambient_visibility = (float)escaped / ambient_rays;
  }
  const bool kept = (flags & AMBIENT_OCCLUSION) != 0u && ambient_rays != 0u && (flags & NRD_AMBIENT) == 0u;
  if (!quarter) {
    ambient[id.xy] = kept ? KeptAmbient(id.xy, position.xyz, ambient_visibility) : ambient_visibility;
    return;
  }
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    const uint2 pixel = (id.xy & ~1u) + uint2(corner & 1u, corner >> 1);
    if (pixel.x >= width || pixel.y >= height) continue;
    const float4 corner_position = positions[pixel];
    ambient[pixel] = (kept && corner_position.w > 0.f) ? KeptAmbient(pixel, corner_position.xyz, ambient_visibility) : ambient_visibility;
  }
}
