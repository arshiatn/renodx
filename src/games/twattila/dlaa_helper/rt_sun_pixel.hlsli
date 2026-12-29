/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun's part of a surface pixel (rt_trace.cs_6_5.hlsl main's block as it stood). Included INSIDE a kernel's main
// body (never at file scope: the includer defines RT_SUN_PIXEL_BODY around the #include), after its sky branch and
// SceneRayFlags(). Interface:
//   reads   `id` (uint3, SV_DispatchThreadID), `position` (float4, the pixel's; w > 0), `near_grass`, `filtered`,
//           `on_disk` (bool), rt_sun.hlsli's declarations;
//   writes  tint, and visibility or sun_rays, at id.xy; sun_tint;
//   declares in the includer's scope what rt_trace's ambient rays read, `depth_normal` (float3, the depth's), `exact` and
//           `planar` (bool), `start_place` (float4, StartPlace's), and its own locals (toward_sun, normal, offset, sun_part, edge_on, unselfed, sheets, sheet,
//           sun_unlit, sun_visibility, blocker_distance, tint_out): a second body in the same scope needs braces around one
//           of them.
// Includers: rt_trace (the hybrid), rt_pt_primary (the unified path tracing mode) and rt_late_sun (LATE_SURFACE: from `late`, a
// LateSurface of rt_late_surface.hlsli, in place of the screen's positions; water is in no ray tracing structure).
// Deviation (U2, ours + why): text, not the design's function with two callers: DXC 1.9.2609 optimises a function
// before inlining it and reorders blocks and dx.op declarations, so every function form changed rt_trace.h (W0); the
// text form keeps it byte-equal.
#if !defined(RT_SUN_PIXEL_BODY)
#error rt_sun_pixel.hlsli is a kernel main's body: define RT_SUN_PIXEL_BODY around its #include there
#endif

  sun_cards_only = true;  // SmokeTransmittance below asks the flat soldiers' own cards, turned to the sun
  const float4 toward_sun = sun[uint2(0, 0)];
  // The depth's normal: the AO's at every pixel (below). R-061: the AO took the triangle's normal where the sun's part
  // swapped it in (edge-on to the sun), so the AO changed with the sun's direction and the camera's distance (the band
  // EDGE_ON_PER_METRE widens). ours: one normal source for the AO; the sun keeps the exact one.
#if defined(LATE_SURFACE)
  const float3 depth_normal = late.normal;  // the triangle's own
#else
  const float3 depth_normal = SurfaceNormal(int2(id.xy), position);
#endif
  float3 normal = depth_normal;
  const float offset = SurfaceOffset(position.w);
  const bool sun_part = (flags & SUN_SHADOWS) != 0u && (flags & PART_AMBIENT) == 0u && toward_sun.w != 0.f;
#if !defined(LATE_SURFACE)  // geo_normals holds what lies under this surface
  // His own card of the sun's, which stands turned away from the drawn one, shades no pixel of his: at Sun Only too, without CARDS_MET.
  if (sun_part && geo_normals[id.xy] == TEXEL_FLAT_SOLDIER) start_card = SoldierCardAt(position, position.xyz - sun[uint2(1, 0)].xyz);
#endif
  // By the depth's normal such a surface turned to the sun and away pixel by pixel, frame by frame: whole facets of
  // round towers flickered between lit and shadowed, near and far (ATN's debug33-34). Exact where the depth's normal is
  // noise: every frame's jitter and the depth's steps turn that by a degree or more. The sun's part only (the AO pass,
  // PART_AMBIENT, traces no shown ray).
  // R-2609: every surface asks the same things (PixelSunStart), so the control alone.
#if defined(CONTROL_SUN_START_TWO_STEPS)
  const bool edge_on = sun_part && abs(dot(normal, toward_sun.xyz)) < EDGE_ON + (EDGE_ON_PER_METRE * position.w);
#else
  const bool edge_on = false;
#endif
  // Banners Without Self-Shadows: the cloth or sail the pixel shows, lit from either side as the game lights it: its
  // rays toward the sun from the camera's side, through itself. Without it the sheet traces as any surface (the control's
  // pixels turned away from the sun ask too while the scene holds a sheet, sun_side below: A-51, bug4.md (e)).
#if defined(LATE_SURFACE)
  const bool unselfed = late_layer == LATE_SOLID && (flags & SHEETS_UNSELFED) != 0u;  // water is no sheet; a sail's edge lies on one
#else
  const bool unselfed = (flags & SHEETS_UNSELFED) != 0u;
#endif
#if defined(CONTROL_SUN_START_TWO_STEPS)
  const bool sheets = sun_part && (unselfed || ((flags & SHEETS_MET) != 0u && dot(normal, toward_sun.xyz) <= 0.f));
#else
  // Before the rays only for SIGMA's facing test below. Else after a ray that met cloth near its start (the rays' loop): the
  // same picture, no search where no cloth stands in the way. Interim (OP-058): it goes with the soft shadow edge of R-2638.
  const bool sheets = sun_part && unselfed && (flags & SHEETS_MET) != 0u && (flags & NRD_SUN) != 0u;
#endif
  // Both ask the triangle the pixel shows (the surface the camera's way meets at it; none there: a blade of grass) with
  // one ray: its normal, facing the camera, for an edge-on surface; its record for the sheet.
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
        normal = HitSurfacePoint(record, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(),
                                 shown.Direction).face_normal;
      }
      // Every sheet this ray meets while the sun's part runs (without the row an edge-on one too: its exact normal may
      // turn it away).
      if (sun_part && ((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) {
        sheet = record;
      }
    }
  }
#if defined(LATE_SURFACE)
  const bool planar = true;
  const float4 start_place = position;
#else
  const bool planar = Planar(int2(id.xy), position, normal);
  const float4 start_place = StartPlace(position);
#endif
#if defined(CONTROL_SUN_START_TWO_STEPS) || defined(PT_ORIGIN_DUMP)
  const float3 origin = StartPast(RayOrigin(start_place, normal, planar), start_place);
#endif
#if defined(CONTROL_SUN_START_TWO_STEPS)
  const bool turned_to_sun = (unselfed && sheet != NO_SHEET) || dot(normal, toward_sun.xyz) > 0.f;
  // A blade of grass: the game lights it by its G-buffer normal whichever way the blade's card is turned, so its pixels
  // take the sun's rays as those turned to the sun do (ShowsGrass). So does a sheet turned away without Banners Without
  // Self-Shadows: by OccludedSolid its triangles turned away took other sails as solids (no light or colour through
  // them), no grass or smoke, and no blocker distance (no penumbra): steps along its seams (bug4.md (e)). Its own sheet
  // still shades it (its folds farther along the ray).
  const bool sun_side = !turned_to_sun && (sheet != NO_SHEET || (near_grass && sun_part && ShowsGrass(position)));
  const bool facing = turned_to_sun || sun_side;
#endif
  float sun_visibility = 1.f;
  float blocker_distance = 0.f;
#if defined(NRD_AO_HIT_DISTANCE)
  // SIGMA (R-2378 N37): no ray where the sun's unshadowed light is 0, its input then blocked at distance 0 [NV: NRD-Sample
  // TraceOpaque.cs.hlsl:586 `Luminance( Ldirect ) != 0`, sandbox 515d0d5; NRD README.md "NoL <= 0"]. That light is 0 where
  // the shading normal (the guides') faces away on a plain solid; cloth, leaves and near grass trace too (Attila's
  // standard light gives them none from behind, its skin light does). So does skin: its light reaches past the horizon (tw_sun_light.hlsli: the wrap light, the highlight, the lobe from
  // behind) [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:458, :491: the light tested is made with LIGHTING | SSS;
  // RaytracingShared.hlsli:1263-1266: skin is not cut by its facing]; the guides carry a bit for the surfaces whose light, by the game's own
  // formula, is not 0 (GUIDE_LIT_BEHIND). Where a game's highlight has no end at the horizon (GUIDE_GLINT): no ray only where the sun's whole disk is
  // under the surface's own triangle [NV: RTX Remix a437ee8 sphere_light.slangh:41-47 "completely hidden beneath the surface defined by the triangle
  // normal", the light's size counted; the triangle's where a mesh has no vertex normals, surface_interaction.slangh:434-437]. Not NRD-Sample's fade
  // from N.L 0.03 to 0.1 [NV: RaytracingShared.hlsli:1261-1266]: that is her light's own, the game's light has none. [OURS OP-277:
  // what else the pixel shows is asked by one extra ray across its own surface, as `shown` above, its
  // record's kind, its triangle's normal and ShowsGrass; NVIDIA tests the unshadowed light's
  // luminance, made of the material, and the G-buffer here holds none.] R-2609: this ray meets leaves too, so the record tells
  // them apart: what blocks the sun as a solid does (RECORD_GRASS: soldiers' and buildings' cut-outs too; the blades' own instances
  // are not asked) is lit as one.
  bool sun_unlit = false;
#if !defined(LATE_SURFACE)  // the ray would meet the bed under the water, not the water; its shading is the game's own draw
  if (sun_part && sheet == NO_SHEET && (flags & NRD_SUN) != 0u && (path_flags & PATH_GUIDES) != 0u) {
    const float4 guide = guide_normals[id.xy];
    const float3 shading_normal = guide.xyz;
    if (dot(shading_normal, shading_normal) > 0.5f && dot(shading_normal, toward_sun.xyz) <= 0.f
        && !GuideHas(guide.a, GUIDE_LIT_BEHIND)
        && !(near_grass && ShowsGrass(position))) {
      RayDesc own;
      own.Direction = normalize(position.xyz - sun[uint2(1, 0)].xyz);
      own.Origin = position.xyz - own.Direction * (2.f * offset);
      own.TMin = 0.f;
      own.TMax = 4.f * offset;
      TRACE_SURFACE(own_query, own)
      if (own_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        const uint own_record = own_query.CommittedInstanceID() + own_query.CommittedGeometryIndex();
        const uint shown_flags = records[own_record].z >> 16;
        // The triangle's own normal: the depth's turns to the sun and away by pixel and frame near N.L 0 (ATN's debug33-34).
        sun_unlit = ((shown_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (shown_flags & RECORD_GRASS) != 0u)
                    && (!GuideHas(guide.a, GUIDE_GLINT)
                        || dot(HitSurfacePoint(own_record, own_query.CommittedPrimitiveIndex(), own_query.CommittedTriangleBarycentrics(), own_query.CommittedObjectToWorld3x4(), own.Direction).face_normal, toward_sun.xyz) <= -sun_cone);
      }
    }
  }
#endif
  if (sun_unlit) sun_visibility = 0.f;
#define SUN_TRACED (sun_part && !sun_unlit)
#else
#define SUN_TRACED sun_part
#endif
  float3 tint_out = 0.f;  // Coloured Shadows: 1 - the colour of the light that came through (0: none)
  // R-2609: every surface with the sun's rays from its own place (PixelSunStart), whichever way it is turned: thin leaves by
  // their own alpha test and those beside them, a thick thing turned away by its own far side. Before
  // (CONTROL_SUN_START_TWO_STEPS), two steps of SurfaceOffset (0.44 m at 210 m) jumped over the nearest leaves, and:
  // Every surface: facing the sun (by the depth's normal) with the sun's rays; facing away against solid surfaces only,
  // from past itself (a thick one meets itself, as its back faces in a shadow map; through a leaf or blade what stands
  // beyond: a leaf lit from behind stays lit), an edge-on one's start behind it (in front a ray at its tiny angle left
  // the facet before it crossed its plane: lit). Planar ones facing away kept 1 before, their shading's angle trusted
  // to darken them: grass shades with its own normal and normal-mapped walls light texels at grazing angles, both lit
  // in other objects' shadows (grass behind a city wall, a tower's edge, ATN 2026-10-29). Corners, cracks and edges
  // (normal from the depth wrong: the sun into the cracks where wall parts meet) start toward the camera.
  if (SUN_TRACED) {
    // With several rays a pixel (Ray Tracing at Output Resolution) each from its own spot of a planar pixel, averaged
    // [Cook, Porter, Carpenter 1984, distributed ray tracing].
    // NRD's SIGMA one: it takes a ray's blocker distance and what came through blockers (their mean counted the lit
    // rays' distances as 0 and passed the lit share as translucency).
    const uint rays = ((flags & NRD_SUN) != 0u) ? 1u : clamp(shadow_rays, 1u, 8u);
    // The spots' turn (rays > 1 on planar pixels only): under RR white noise, new each frame, as rt_lights' X20 turn
    // (its src: the DLSS-RR Integration Guide 3.5, printed p17-18); its index past the disk's ray x 2 + 0 / 1 < 16.
    // Without RR the interleaved gradient noise as before. CONTROL_SUN_TURN_GRADIENT: the gradient noise under RR too.
#if defined(CONTROL_SUN_TURN_GRADIENT)
    const float turn = InterleavedGradientNoise(float2(id.xy) + 37.f);
#elif defined(WHITE_NOISE_SITES)
    const float turn = Random(uint4(id.xy, frame, DIM_SUN_DISK + 2048u));
#else
    const float turn = ((flags & RECONSTRUCTED) != 0u) ? Random(uint4(id.xy, frame, DIM_SUN_DISK + 2048u))
                                                       : InterleavedGradientNoise(float2(id.xy) + 37.f);
#endif
    float2 sum = 0.f;
    float blocked = 0.f;  // rays with a blocker's distance
    float3 tint_sum = 0.f;
#if !defined(CONTROL_SUN_START_TWO_STEPS)
    bool sheet_asked = false;  // once a pixel
#endif
    [loop]
    for (uint ray = 0u; ray < rays; ++ray) {
      sun_tint = 1.f;
      float3 toward = toward_sun.xyz;
      if (on_disk) {
        // Uniform over the sun's disk (sun_cone: the tan of its angular radius). NRD_SUN only (RT_NRD is never sent
        // under RR, so X20's white-noise rule does not reach it). Default (R-1819, T5d's S1s): blue noise for SIGMA
        // [NV: NRD-Sample TraceOpaque.cs.hlsl:654-663; Shared.hlsli:25 "a must have for SIGMA"; NRD README.md:591-611,
        // :602 names the tables] from the t17 texture (rt_sun.hlsli sun_blue_noise), the frame the slice; the
        // 8-bit values as bin centres, (k + 0.5) / 256 [NV: RaytracingShared.hlsli:772], so u never reaches 0 or 1.
        // DiskPoint takes the radius from u.x and the angle from u.y. [OURS OP-353: without the texture (null t17,
        // GetDimensions 0) the gradient noise, not every ray to one point.] Null t17 is also the look key (ReShade.ini
        // [Total War] SigmaSunNoise=1, rt_d3d12.hpp): T5d's S0, gradient noise, 8 patterns in turn [OURS].
        // NOISE_SEED_TERM: the seed moves the tables by a screen-constant offset and slice (they stay blue); the
        // gradient's tilt reads the pixel without its frame terms (rt_scene.hlsli), so its 8-frame pattern stays.
        // CONTROL_SIGMA_WHITE (tests, T5d's positive control W): white noise, NRD's baseline that SIGMA's blue-noise
        // ask is measured against.
#if defined(NOISE_SEED_TERM)
#define SUN_DISK_GRADIENT float2(InterleavedGradientNoise(float2(id.xy) + 5.588238f * float(frame & 7u) + float(ray) * 17.f, float2(id.xy)), \
                                 InterleavedGradientNoise(float2(id.yx) + 9.f + 7.137f * float(frame & 7u) + float(ray) * 29.f, float2(id.yx)))
#else
#define SUN_DISK_GRADIENT float2(InterleavedGradientNoise(float2(id.xy) + 5.588238f * float(frame & 7u) + float(ray) * 17.f), \
                                 InterleavedGradientNoise(float2(id.yx) + 9.f + 7.137f * float(frame & 7u) + float(ray) * 29.f))
#endif
#define SUN_DISK_WHITE float2(Random(uint4(id.xy, frame, DIM_SUN_DISK + ray * 2u)), Random(uint4(id.xy, frame, DIM_SUN_DISK + ray * 2u + 1u)))
#if defined(CONTROL_SIGMA_WHITE) || defined(WHITE_NOISE_SITES)  // the second: AMD FSR Ray Regeneration's rays (R-2413)
        const float2 disk = SUN_DISK_WHITE;
#else
// SUN_NOISE_FRAME, no local: one moves the bytes of the builds that keep `frame`.
#if defined(NRD_AO_HIT_DISTANCE)  // the builds SIGMA without history takes (rt_d3d12.hpp trace_ao_hit_pipeline_, late_sun_pipelines_[1])
#define SUN_NOISE_FRAME (((flags & SUN_NOISE_STILL) != 0u) ? 0u : frame)
#else  // the unified mode's primary has SIGMA too (rt_pt_primary, lab: in game it runs under Ray Reconstruction): the noise turns there
#define SUN_NOISE_FRAME frame
#endif
#if defined(NOISE_SEED_TERM)
        const uint3 noise_texel = uint3((id.xy + noise_seed * uint2(37u, 61u)) & 127u, (SUN_NOISE_FRAME + noise_seed) & (SUN_NOISE_FRAMES - 1u));
#else
        const uint3 noise_texel = uint3(id.xy & 127u, SUN_NOISE_FRAME & (SUN_NOISE_FRAMES - 1u));
#endif
        uint mask_width, mask_height, mask_slices;
        sun_blue_noise.GetDimensions(mask_width, mask_height, mask_slices);
        const float2 disk = ((flags & NRD_SUN) != 0u)
                                ? ((mask_width != 0u) ? (sun_blue_noise[noise_texel] * (255.f / 256.f) + (0.5f / 256.f)) : SUN_DISK_GRADIENT)
                                : SUN_DISK_WHITE;
#undef SUN_NOISE_FRAME
#endif
#undef SUN_DISK_WHITE
#undef SUN_DISK_GRADIENT
#if defined(NRD_SAMPLER_ARMS)
        // R-1931's sun site (rt_nrd_sampler.hlsli): under SIGMA its arm's point, else `disk`.
        toward = normalize(toward + DiskPoint(toward, sun_cone,
                                              NrdLanePoint(NRD_SITE_SUN, 0u, (flags & NRD_SUN) != 0u, id.xy, uint2(width, height), ray, rays,
                                                           DIM_SUN_DISK + ray * 2u, disk)));
#else
        toward = normalize(toward + DiskPoint(toward, sun_cone, disk));
#endif
      }
      float start_t_min = 0.f;  // where along it the ray begins (PixelSunStart)
#if defined(LATE_SURFACE)
      const float3 spot = (rays > 1u) ? LateSpot(int2(id.xy), late, SpotOf(ray, turn)) : 0.f;
#else
      const float3 spot = (rays > 1u && planar) ? PixelSpot(int2(id.xy), SpotOf(ray, turn), DrawnFaceAt(int2(id.xy), start_place)) : 0.f;
#endif
#if defined(CONTROL_SUN_START_TWO_STEPS)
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
      const bool asks = facing;
#else
      const bool asks = true;
#if defined(LATE_SURFACE)
      const float3 start = PixelSunStart(start_place, depth_normal, toward) + spot;  // geo_normals holds what lies under this surface
#else
      float3 start = PixelSunStart(int2(id.xy), start_place, depth_normal, toward, start_t_min) + spot;
      // Several rays a pixel on the ground: each spot asks for the traced ground under itself (no offset covers a slope beside it).
      if (rays > 1u && OnTracedGround(start_place)) start = PixelSunStart(StartPlace(float4(position.xyz + spot, position.w)), depth_normal, toward);
#endif
      float2 result = SunRay(start, toward, NO_GRASS_SMOKE, unselfed ? sheet : NO_SHEET, start_t_min);
      if (unselfed && !sheets && sun_sheet_near) {
        if (!sheet_asked) sheet = ShownSheet(position);
        sheet_asked = true;
        if (sheet != NO_SHEET) result = SunRay(start, toward, NO_GRASS_SMOKE, sheet, start_t_min);
      }
#endif
      if (asks && near_grass && result.x > 0.f) {
        RayDesc grass_ray;
        grass_ray.Origin = start;
        grass_ray.Direction = toward;
        grass_ray.TMin = min(GRASS_SELF_SURFACE_OFFSETS * offset, GRASS_SELF_REACH);
        grass_ray.TMax = min(GRASS_SHADOW_HEIGHT / max(toward.y, 1.0001413e-3f), GRASS_SHADOW_REACH);
#if defined(NRD_AO_HIT_DISTANCE)
        // SIGMA's blocker is the nearest hit, one ray for the shadow and its distance [NV: NRD README.md:526: accept-first
        // "can't be used", "potentially very long hit distances from random distant occluders"; NRD-Sample's sun ray]. Only
        // Grass Shadow Fix (GRASS_BLOCKER_FIRST) and the lab's capped search still end at the first blade. [OURS: past
        // MAX_CANDIDATES cards it is the nearest of those met, NVIDIA's ray has no such end: grass whose micromaps are still on
        // their way makes every blade a candidate (below).]
        const bool grass_nearest = (flags & NRD_SUN) != 0u && (flags & (GRASS_BLOCKER_FIRST | TEST_GRASS_BLOCKER_CAP)) == 0u;
        SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) grass;
        grass.TraceRayInline(scene, scene_ray_flags | (grass_nearest ? RAY_FLAG_NONE : RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH), GRASS, grass_ray);
#define GRASS_SEARCH_AGAIN ((flags & GRASS_BLOCKER_FIRST) == 0u && !grass_nearest)
#else
        SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) grass;
        grass.TraceRayInline(scene, scene_ray_flags, GRASS, grass_ray);
#define GRASS_SEARCH_AGAIN ((flags & GRASS_BLOCKER_FIRST) == 0u)
#endif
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
        // Under NRD the blocker distance: GRASS_BLOCKER_FIRST (Grass Shadow Fix) the first blade met; else
        // the nearest blade from the grass ray's start (not the pixel's own blade), TEST_GRASS_BLOCKER_CAP of fewer blades.
        if (grass.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
          float blocker = grass.CommittedRayT();
          if (GRASS_SEARCH_AGAIN) {
            const uint candidates = ((flags & TEST_GRASS_BLOCKER_CAP) != 0u) ? GRASS_BLOCKER_CANDIDATES : TRACE_NEAREST_CANDIDATES;
            blocker = NearestBlocker(start, toward, GRASS, grass_ray.TMin, blocker, candidates);
          }
          // The first thing met, as SunRay's: cloth that hangs nearer than the blade keeps its distance (OP-285).
#if defined(CONTROL_BLADE_OVER_CLOTH)  // tests only: the blade's distance, whatever hangs nearer
          result = float2(0.f, blocker);
#else
          result = float2(0.f, (result.y > 0.f) ? min(result.y, blocker) : blocker);
#endif
        }
      }
      // The smoke apart where the sun still comes through; a far tree's or sprite soldier's card there is a blocker with its
      // distance.
      if (asks && result.x > 0.f) {
        float stopped_at;
        result.x *= SmokeTransmittance(start, toward, 1.0e4f, filtered, uint3(id.x | (id.y << 16u), frame, DIM_SMOKE + ray), stopped_at,
                                       ((flags & RECONSTRUCTED) != 0u) ? SMOKE_FAINT : 0.f,
                                       Random(uint4(id.xy, frame, DIM_SUN_DISK + 3072u + ray)));
        if (stopped_at > 0.f) result.y = (result.y > 0.f) ? min(result.y, stopped_at) : stopped_at;
      }
      sum += result;
#if defined(CONTROL_SMOKE_IS_A_BLOCKER)  // tests only: every dimmed ray counted, smoke's without a distance too
      blocked += (result.x < 1.f) ? 1.f : 0.f;
#else
      blocked += (result.y > 0.f) ? 1.f : 0.f;
#endif
      tint_sum += result.x * sun_tint;
    }
    sun_visibility = sum.x / rays;
    if (sum.x > 0.f) tint_out = 1.f - tint_sum / sum.x;
    // The blockers' mean [Fernando 2005, Percentage-Closer Soft Shadows: the average depth of the blockers alone]; a lit ray has none.
#if defined(CONTROL_BLOCKERS_OF_ALL_RAYS)  // tests only: the lit rays counted as blockers at 0
    blocker_distance = sum.y / rays;
#else
    blocker_distance = sum.y / max(blocked, 1.f);
#endif
  }
  if ((flags & PART_AMBIENT) == 0u) {
#if defined(LATE_SURFACE)
    tint[id.xy] = float4(tint_out, 1.f);  // also without Coloured Shadows: alpha is the answer
#else
    if ((path_flags & PATH_TINT) != 0u) tint[id.xy] = float4(tint_out, 0.f);
#endif
    if (filtered) {
      sun_rays[id.xy] = float2(sun_visibility, blocker_distance);
    } else {
      visibility[id.xy] = sun_visibility;
    }
  }
#if defined(PT_ORIGIN_DUMP)
  // Lab (U2 3.3; a control build's define, never a player's): an 8-bit hash of the rays' origin and the normal written
  // over visibility, so the dumps of both callers (rt_trace, rt_pt_primary) compare them. Ours: no new UAV (the VRAM row
  // stays 0); a pixel whose origin or normal differs keeps its byte with odds 1 in 256, so a control's FAIL counts pixels.
  uint origin_hash = asuint(origin.x) * 0x9E3779B1u ^ asuint(origin.y) * 0x85EBCA77u ^ asuint(origin.z) * 0xC2B2AE3Du
                     ^ asuint(normal.x) * 0x27D4EB2Fu ^ asuint(normal.y) * 0x165667B1u ^ asuint(normal.z) * 0xD3A2646Bu;
  origin_hash ^= origin_hash >> 16;
  origin_hash ^= origin_hash >> 8;
  visibility[id.xy] = float(origin_hash & 0xFFu) / 255.f;
#endif
  sun_cards_only = false;
  start_card = NO_CARD;
#undef SUN_TRACED
#undef GRASS_SEARCH_AGAIN
