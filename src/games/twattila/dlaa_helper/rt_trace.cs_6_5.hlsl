/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing (dlaa_helper/rt_d3d12.hpp; D3D12 inline ray queries) against the scene the addon captured
// (rt_scene.hpp: static terrain, buildings and props, tree trunks, leaves with their opacity masks, the units of the
// frame), per pixel from its world position: the sun's visibility (one ray toward the sun: 0 blocked, 1 lit; 1 for the
// sky, planar surfaces facing away and frames without a sun; for soft shadows also the blocker's distance into
// sun_rays, which NRD's SIGMA turns into penumbras) and the ambient visibility (cosine-weighted rays around the
// normal, as far as the range: the share that escapes, in NRD_AO_HIT_DISTANCE's builds for NRD their mean normalized hit
// distance; at a quarter rate
// one pixel of each 2 x 2 block, another each frame, traces for the block: the frame's, or the next of its surfaces where
// that one is the sky or past the edge); the local lights' shadows are a pass of their own after it
// (rt_lights.cs_6_5.hlsl).
// Leaves are alpha-tested (their holes let light through) and block; with Coloured Shadows cloth and sails let a share of
// the sun through in their colour (rt_sun.hlsli SunRay).
// The ambient visibility is kept over frames (v11): where the last trace saw the same surface (its positions, the last
// trace's camera) a fifth of the new one goes into its history.
// World units: metres, y up. Noise moves every frame, which DLAA / DLSS (or Ray Reconstruction) settle.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_trace.h -Vn RT_TRACE; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_TRACE_OMM.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_sun.hlsli"
#include "../material_id.hlsli"
#include "./rt_seen_cloth.hlsli"

// World normals (x 0: none); a: with GUIDE_LIT_BEHIND, GUIDE_GLINT or GUIDE_SHEET (material_id.hlsli).
Texture2D<float4> guide_normals : register(t12);
static const float AMBIENT_BLEND = 0.2f;
// The profile's split (RT_PROFILE, rt_d3d12.hpp): this dispatch the sun's part alone, or the ambient's.
static const uint PART_SUN = 1u << 30;
#include "./rt_nrd_normal.hlsli"
// This request's path_flags for the ambient's rays (rt_path.hlsli's words elsewhere).
static const uint PATH_GUIDES = 64u;              // guide_normals hold this frame's: the rays spread around them
#if defined(NRD_AO_HIT_DISTANCE)
#include "./rt_nrd_blue_noise.hlsli"
static const uint PATH_AO_NRD_PARAMETERS = 128u;  // the reach grows with the view depth, NVIDIA's B (without it: a test arm)
static const uint PATH_AO_SIGNAL = 256u;          // ambient_signal takes the mean itself, not rt_nrd_front its R8 copy
static const uint PATH_AO_OPEN_SHARE = 512u;      // NRD's AO without its hit distances (Faster AO, older add-ons): rt_trace's own rays
static const uint PATH_AO_CHECKERBOARD = 1024u;      // AMD's checkerboard: every second pixel traces its ambient, the others the next frame
static const uint PATH_AO_CHECKERBOARD_ODD = 2048u;  // this frame those with an odd x ^ y
// REBLUR's input (rt_nrd_front.hlsl's u53): R16_FLOAT, 0 to 2 [NV: NRD 8f54396 NRD.hlsli:800-805], where `ambient` is the
// add-on's R8.
RWTexture2D<float> ambient_signal : register(u53);
// The share of a leaf's diffuse draws that leave from its other side [NV: NRD-Sample Shared.hlsli:108 PT_LEAF_TRANSLUCENCY].
static const float LEAF_THROUGH_SHARE = 0.25f;
#endif
// The ambient visibility at a pixel kept over frames: the last trace's history where it saw the same surface. Also
// under Ray Reconstruction [OURS: NVIDIA's guide gives it the raw signal, but RR alone left ~20% of the noise (ATN's
// debug33: AO noisier since v107 took the history away)].
float KeptAmbient(uint2 pixel, float3 world, float ambient_now) {
  float kept = ambient_now;
  uint2 seen_pixel;
  if ((path_flags & PATH_AMBIENT_HISTORY) != 0u && SeenByLastTrace(world, seen_pixel)) {
    kept = lerp(ambient_history[(path_flags & PATH_AMBIENT_PARITY) != 0u ? 1u : 0u][seen_pixel], ambient_now, AMBIENT_BLEND);
  }
  // Stored as its nearest half (X11, rt_scene.hlsli StoredHalf): the R16F history's typed store rounds toward zero, a
  // dark drift of ~2.5-5 f16 ULP at a steady value.
  ambient_history[(path_flags & PATH_AMBIENT_PARITY) != 0u ? 0u : 1u][pixel] = StoredHalf(float4(kept, 0.f, 0.f, 0.f)).x;
  return kept;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id.xy];
  // Soft sun shadows: one ray toward a point of the sun's disk, under Ray Reconstruction (it denoises them) or with NRD's SIGMA,
  // that ray's blocker's distance too then (rt_nrd_front).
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
#define RT_SUN_PIXEL_BODY
#include "./rt_sun_pixel.hlsli"
#undef RT_SUN_PIXEL_BODY
  if ((flags & PART_SUN) != 0u) return;
// The ambient's rays meet grass here. A macro, not a local: without the lab define the source is today's to the token (a
// local alone changed rt_trace_ao_hit's bytes).
#if defined(LAB_GRASS_AMBIENT_RANGE)
#define AMBIENT_GRASS true  // tests only (rt_scene.hlsli): the screen AO knows no Grass Shadow Range
#else
#define AMBIENT_GRASS near_grass
#endif
#define AMBIENT_INSTANCES (AMBIENT_GRASS ? SceneRays() : SOLID_THINGS)
  // At a quarter rate the block's other pixels leave their ambient to the one tracing this frame. [OURS: ATN 12-12
  // R-1581: under NRD's AO too, although NVIDIA advises against such a rotated grid (README.md:936: it "significantly
  // bumps entropy of non-noisy inputs"; its form, quarter-resolution tracing and denoising at pixelPos / 2, is R-1852,
  // parked by the same ruling). A block with a sky or missing corner leans to the surface after it in the turn, which traces
  // in that corner's frame too (two of the four).]
  const bool quarter = (flags & AMBIENT_QUARTER) != 0u;
#if defined(CONTROL_QUARTER_FRAME_CORNER)
  // Before R-2340b:S4 (tests only): the frame's corner alone, so a block where it was the sky or past an odd edge kept the
  // AO of the frames before on its surfaces, or none.
  if (quarter && any(id.xy != (id.xy & ~1u) + uint2(frame & 1u, (frame >> 1) & 1u))) return;
#else
  if (quarter) {
    const uint own_corner = (id.x & 1u) + (id.y & 1u) * 2u;
    for (uint earlier = frame & 3u; earlier != own_corner; earlier = (earlier + 1u) & 3u) {
      const uint2 pixel = (id.xy & ~1u) + uint2(earlier & 1u, earlier >> 1);
      if (pixel.x < width && pixel.y < height && positions[pixel].w > 0.f) return;
    }
  }
#endif
#if defined(WHITE_NOISE_SITES)
  // RT AO at Half Resolution under AMD FSR Ray Regeneration: AMD's own half rate [denoising.md 2.5.1; its sample's PathTracing.cs.hlsl
  // :383-386, 524-533]. The pixels left out keep the last frame's ambient, which its denoiser never reads.
  if ((path_flags & PATH_AO_CHECKERBOARD) != 0u
      && ((id.x ^ id.y) & 1u) != (((path_flags & PATH_AO_CHECKERBOARD_ODD) != 0u) ? 1u : 0u)) return;
#endif
  float ambient_visibility = 1.f;
#if defined(NRD_AO_HIT_DISTANCE)
  float nrd_signal = 2.f;  // ambient_signal's
#endif
  if ((flags & AMBIENT_OCCLUSION) != 0u && ambient_rays != 0u) {
    // By the depth's normal, whatever the sun's part took (R-061: `exact`, a control's alone); under Ray Reconstruction, where the request brings
    // this frame's guides, by the G-buffer's, as RT AO at Half Resolution's (rt_ao_half.hlsl) [NV: RTXPT 303b408 IntroSample\RTAOTrace.hlsl:66,
    // :82; NRD-Sample TraceOpaque.cs.hlsl:518].
#if defined(NRD_AO_HIT_DISTANCE)
#define START_NORMAL depth_normal
#else
    const bool drawn_normal = (flags & RECONSTRUCTED) != 0u && (path_flags & PATH_GUIDES) != 0u;
    float3 rays_normal = depth_normal;
    [branch]
    if (drawn_normal) {
      rays_normal = NrdNormal(guide_normals[id.xy].xyz, depth_normal, sun[uint2(1, 0)].xyz - position.xyz);
    }
    bool card_asked = false;
    bool card = false;
#define START_NORMAL rays_normal
#endif
    // At the drawn place each ray leaves from its own side of the triangle (RayStart).
    DrawnFace face = DrawnFaceAt(int2(id.xy), start_place);
    KnowSoldier(face);
    start_card = face.soldier - 1u;
    const bool at_place = any(face.normal != 0.f);
    float3 ambient_origin;
    if (at_place) {
      ambient_origin = PastHidden(start_place);
    } else {
      ambient_origin = StartPast(RayOrigin(start_place, START_NORMAL, (exact || any(START_NORMAL != depth_normal)) ? Planar(int2(id.xy), position, START_NORMAL) : planar), start_place);
    }
    // The rays spread over the hemisphere: each its band of the cosine-weighted disk's radius, the golden angle from
    // the last, the set turned per pixel and jittered within the bands.
    // Under Ray Reconstruction the turn is white noise, new each frame, NVIDIA's form [NV: DLSS-RR Integration Guide 3.5,
    // rrg.txt:715 "white noise", :727 no screen-space dithering, :728 no sampling pattern shared across the screen]
    // (R-2015, ATN 12-19: after RR at preset F, still, its AO noise -6.8 SE (better), its edges as the gradient's, its |bias|
    // +7.0 SE worse (0.0003); a moving camera is not judged at preset F (G6 12-01, preset E: white was worse in a pan);
    // index 1: the band jitter takes 0), in every frame RR reconstructs, also where an old add-on's or the lab's RT_AO_REBLUR
    // has REBLUR denoise the AO first (NVIDIA runs no NRD under RR, so no form of its; R-1931's references on `refw` take that
    // turn).
    // Off RR the interleaved gradient noise [OURS: the built-in AO history has no NVIDIA form; less noise than independent
    // rays, and what is left settles faster]. NRD's hit-distance rays take NVIDIA's 8-frame blue noise in its place
    // (NrdOcclusionNoise, below); its open share (Faster AO and older add-ons: rt_trace's own builds, which Ray
    // Reconstruction's requests run too) keeps the gradient [OURS-8 (R-1931)].
#if defined(CONTROL_TURNS_SWAPPED)
    const float turn = ((flags & RECONSTRUCTED) == 0u) ? Random(uint4(id.xy, frame, DIM_AO_JITTER + 1u))  // tests only
                                                       : InterleavedGradientNoise(float2(id.xy));
#elif defined(WHITE_NOISE_SITES)
    // AMD FSR Ray Regeneration (R-2413): white noise [denoising.md:944-955], as Ray Reconstruction's.
    const float turn = Random(uint4(id.xy, frame, DIM_AO_JITTER + 1u));
#else
    const float turn = ((flags & RECONSTRUCTED) != 0u) ? Random(uint4(id.xy, frame, DIM_AO_JITTER + 1u))
                                                       : InterleavedGradientNoise(float2(id.xy));
#endif
    const float band_jitter = Random(uint4(id.xy, frame, DIM_AO_JITTER));
    uint escaped = 0u;
#if defined(NRD_AO_HIT_DISTANCE)
    // NRD Hit Distance AO (the default where the add-on sets dlaa_bridge.h RT_SCENE_AO_HIT_DISTANCE, ATN 12-11 16:49;
    // rt_trace_ao_hit's builds, R-1820, R-2808): for NRD (REBLUR's occlusion, rt_nrd_front.hlsl) each ray's compressed hit
    // distance, 2 t / (t + f), a miss 2, averaged [NV: NRD 8f54396 NRD.hlsli:28-41, :800-805, README.md:333-373 (OCCLUSION:
    // the mean is the input)], the rays ended nowhere (NRD_RAY_REACH), with the HitDistanceParameters the host gives this
    // REBLUR (rt_d3d12.hpp "NRD REBLUR (AO)"; README.md:942: the same parameters both ends): f = A + 0.1 viewZ, A = 3 m
    // [NV: NRD-Sample main a4f1be9 NRDSample.cpp:255, :3745; C is 1 at a diffuse ray's roughness] or the AO reach row's own
    // range [NV: A is the AO's reach, NRD issue 94].
    // `ambient` takes half of it, 0 to 1, as the finish reads the denoised one out (rt_nrd_finish.hlsl). WHITE_NOISE_SITES
    // (AMD FSR Ray Regeneration's rays): `ambient` is min(t, f) / f and the rays end at f; NRD, which draws them until AMD's
    // is shown, gets its own from the same rays.
    // The nearest hit, so the rays are not accept-first here; the grass ray's hit counts at its own t. Without the bit (rt_trace's own builds) NRD
    // gets the open share [OURS: ATN 11-22's; the add-on's Faster AO (Experimental) row and the form older add-ons keep
    // (ATN 12-11 16:49): this route was closer to a 1536-ray truth on all 7 parts, noisier on ground, and cost +0.30 ms
    // (battle) / +4.18 ms (forest) in NS-6 (swl2b_1211, BARS 321EC223)]. The built-in denoisers and RR keep the share.
    const bool nrd_hit_distance = (flags & NRD_AMBIENT) != 0u && (path_flags & PATH_AO_OPEN_SHARE) == 0u;
    float reached = 0.f;
#if defined(WHITE_NOISE_SITES)
    float reached_nrd = 0.f;
#endif
    const float ray_range = ambient_range
                            + (((path_flags & PATH_AO_NRD_PARAMETERS) != 0u) ? abs(ClipOf(position.xyz, view_projection).w) * REBLUR_HIT_DISTANCE_PARAMETERS.y : 0.f);
    // The hemisphere NRD's IN_NORMAL names (rt_nrd_front.hlsl): the shading normal's, turned to the side the camera sees
    // (NrdNormal). A draw below the surface is not traced and counts with hit distance 0 [NV: NRD-Sample
    // TraceOpaque.cs.hlsl:518, RaytracingShared.hlsli:1243-1245, its throughput 0 ends the path before its first hit].
    // Leaves: one draw in four, by a white-noise number of its own, goes through the leaf: turned round, from past its
    // thickness, traced wherever it points [NV: RaytracingShared.hlsli:1043, :1071, :1203-1206, :1244].
    // Grass: every draw below a blade leaves from its other side [NV: dx12_forest_ray_tracing raytrace_beauty_gi.rgen.hlsl
    // :472-473, the start on the side of the card the ray points to; :654-660, two-sided foliage's rays spread round the
    // world's up, which is the normal the games' blades hold].
    // [OURS: a leaf's or a blade's pixel is known by a ray across it, asked once and only at the first draw that needs the
    // answer: NVIDIA reads its material's flag, the G-buffer holds none. The start past the card is this one's start mirrored
    // at the pixel's place: the cards have no thickness of their own. Where the draw gave its triangle it named the plant too: there only
    // a plant is asked whether it is a leaf, and what is none is a blade.]
    // Only this route tests the draws below the surface: without it the rays stay around the depth's normal,
    // the built-in AO's too: the guides are there for the sun's SIGMA then.
    const float3 guide = (nrd_hit_distance && (path_flags & PATH_GUIDES) != 0u) ? guide_normals[id.xy].xyz : 0.f;
    const float3 ray_normal = NrdNormal(guide, depth_normal, sun[uint2(1, 0)].xyz - position.xyz);
    bool leaf_asked = false;
    bool leaf = false;
    bool blade_asked = false;
    bool blade = false;
    float3 ray_start = ambient_origin;
    // The rays' numbers: NVIDIA's blue noise (its diffuse paths are the odd ones [NV: NRD-Sample TraceOpaque.cs.hlsl:661];
    // Cosine::GetRay's roles, the azimuth from x, the cosine from y [NV: ml.hlsli:2445-2449]). A quarter rate's cell is its
    // 2 x 2 block, REBLUR's grid here [OURS-3]. Not under Ray Reconstruction, as NVIDIA's (Shared.hlsli:47 `!gRR`): its white
    // turn above. The lab's sampler builds keep the gradient as their arm G.
#if defined(NRD_SAMPLER_ARMS)
    const bool blue_noise = nrd_hit_distance && (flags & RECONSTRUCTED) == 0u && ((nrd_sampler_arms >> (8u * NRD_SITE_AO)) & NRD_ARM_FAMILY) != NRD_ARM_G;
#elif defined(WHITE_NOISE_SITES)
    const bool blue_noise = false;
#else
    const bool blue_noise = nrd_hit_distance && (flags & RECONSTRUCTED) == 0u;
#endif
#define AMBIENT_NORMAL ray_normal
#define AMBIENT_RAY_RANGE ray_range
#define AMBIENT_START ray_start
#else
#define AMBIENT_NORMAL rays_normal
#define AMBIENT_RAY_RANGE ambient_range
#define AMBIENT_START ray_start
#endif
    [loop]
    for (uint ray = 0; ray < ambient_rays; ++ray) {
#if defined(NRD_AO_HIT_DISTANCE) || defined(NRD_SAMPLER_ARMS)
      float2 pair = float2(((float)ray + band_jitter) / (float)ambient_rays, frac(turn + (float)ray * 0.618034f));
#if defined(NRD_AO_HIT_DISTANCE)
      if (blue_noise) {
        const float2 blue = NrdOcclusionNoise(quarter ? (id.xy >> 1u) : id.xy, 2u * ray + 1u, float2(pair.y, 1.f - pair.x));
        pair = float2(1.f - blue.y, blue.x);
      }
#endif
#if defined(NRD_SAMPLER_ARMS)
      // R-1931's AO site (rt_nrd_sampler.hlsli): under REBLUR its arm's pair, else today's. At AO Rate Quarter the cell is
      // the 2 x 2 block, which is REBLUR's grid here (one value a block a frame), and t the frame (design 5.1, [OURS-3]).
      pair = NrdLanePoint(NRD_SITE_AO, 0u, (flags & NRD_AMBIENT) != 0u, quarter ? (id.xy >> 1u) : id.xy,
                          quarter ? ((uint2(width, height) + 1u) >> 1u) : uint2(width, height), ray, ambient_rays, DIM_AO_JITTER + 2u + ray * 2u, pair);
#endif
      float3 direction = CosineDirection(AMBIENT_NORMAL, pair.x, pair.y);
#else  // no local: one moves the bytes Ray Reconstruction's requests run
      const float3 direction = CosineDirection(AMBIENT_NORMAL, ((float)ray + band_jitter) / (float)ambient_rays, frac(turn + (float)ray * 0.618034f));
#endif
      // A solid's ray under its own triangle meets that triangle and counts as blocked [NV: RTXPT IntroSample\RTAOTrace.hlsl:44, :80-93].
      if (UnderFace(face, direction)) continue;
#if defined(NRD_AO_HIT_DISTANCE)
      if (nrd_hit_distance) {
        const bool below = dot(depth_normal, direction) < 0.f;
        const bool through_leaf = Random(uint4(id.xy, frame, DIM_AO_LEAF + ray)) < LEAF_THROUGH_SHARE;
        if ((below || through_leaf) && !leaf_asked && (!at_place || face.plant)) {
          leaf_asked = true;
          leaf = ShowsCard(position, LEAVES);
        }
        if (below && !leaf && !blade_asked) {
          blade_asked = true;
          if (at_place) {
            blade = face.plant;
          } else {
            blade = ShowsCard(position, GRASS | GRASS_STILL);
          }
        }
        if (leaf && through_leaf) {
          direction = -direction;
        } else if (below && !blade) {
          continue;
        }
        ray_start = (leaf ? through_leaf : below) ? position.xyz + (position.xyz - RayOrigin(position, depth_normal, Planar(int2(id.xy), position, depth_normal))) : ambient_origin;
      }
#else
      // A leaf's or a blade's ray starts on the side of the card it points to, or the card itself blocks half of an upright blade's, whose
      // normal is the ground's (rt_ao_half.hlsl's rule) [NV: dx12_forest_ray_tracing 86e32b7 raytrace_beauty_gi.rgen.hlsl:472-473].
      float3 ray_start = ambient_origin;
      if (drawn_normal && !at_place && dot(depth_normal, direction) < 0.f) {
        if (!card_asked) {
          card_asked = true;
          card = ShowsCard(position, LEAVES | GRASS | GRASS_STILL);
        }
        if (card) ray_start = position.xyz + (position.xyz - RayOrigin(position, depth_normal, Planar(int2(id.xy), position, depth_normal)));
      }
#endif
      // Grass at Every Ray: over the whole range, in the ray that meets everything. Else only within GRASS_AMBIENT_RANGE, with a ray
      // of its own: its blades darken what they stand on, farther ones barely, and a ray escaping through a field met every blade
      // within the range.
      RayDesc ao_ray;
      ao_ray.Origin = at_place ? RayStart(ambient_origin, face, direction) : AMBIENT_START;
      ao_ray.Direction = direction;
      ao_ray.TMin = RayBegin(face, AMBIENT_RAY_TMIN);
      ao_ray.TMax = AMBIENT_RAY_RANGE;
#if defined(NRD_AO_HIT_DISTANCE)
      if (nrd_hit_distance) {
        // ao_ray.TMax becomes the nearest hit's t.
#if !defined(WHITE_NOISE_SITES)
        ao_ray.TMax = NRD_RAY_REACH;
#endif
        TRACE_NEAREST_REACHING(ao_hit, ao_ray, AMBIENT_INSTANCES)
        bool met = ao_hit.CommittedStatus() != COMMITTED_NOTHING;
        if (met) ao_ray.TMax = ao_hit.CommittedRayT();
        if (AMBIENT_GRASS && !GrassInEveryRay()) {
          RayDesc grass_ray = ao_ray;
          grass_ray.TMax = min(ao_ray.TMax, GRASS_AMBIENT_RANGE);
          TRACE_TESTED(grass_hit, RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, grass_ray, scene_ray_flags, GRASS_STILL)
          if (grass_hit.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
            ao_ray.TMax = grass_hit.CommittedRayT();
            met = true;
          }
        }
#if defined(WHITE_NOISE_SITES)
        reached += ao_ray.TMax / ray_range;
        reached_nrd += ReblurCompressed(met ? ao_ray.TMax : 1e30f, ray_range);
#else
        reached += 0.5f * ReblurCompressed(met ? ao_ray.TMax : 1e30f, ray_range);
#endif
        continue;
      }
#endif
      OCCLUDED_REACHING(ao_query, ao_ray, AMBIENT_INSTANCES)
      if (ao_query.CommittedStatus() == COMMITTED_NOTHING
          && !(AMBIENT_GRASS && !GrassInEveryRay() && Occluded(ao_ray.Origin, direction, min(AMBIENT_RAY_RANGE, GRASS_AMBIENT_RANGE), GRASS_STILL, ao_ray.TMin))) {
        ++escaped;
      }
    }
#if !defined(NRD_AO_HIT_DISTANCE)
    ambient_visibility = (float)escaped / ambient_rays;
#else
    ambient_visibility = (nrd_hit_distance ? reached : (float)escaped) / ambient_rays;
#if defined(WHITE_NOISE_SITES)
    nrd_signal = reached_nrd / ambient_rays;
#else
    nrd_signal = 2.f * ambient_visibility;
#endif
#endif
  }
  const bool kept = (flags & AMBIENT_OCCLUSION) != 0u && ambient_rays != 0u && (flags & NRD_AMBIENT) == 0u;
  if (!quarter) {
    ambient[id.xy] = kept ? KeptAmbient(id.xy, position.xyz, ambient_visibility) : ambient_visibility;
#if defined(NRD_AO_HIT_DISTANCE)
    if ((path_flags & PATH_AO_SIGNAL) != 0u) ambient_signal[id.xy] = nrd_signal;
#endif
    return;
  }
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    const uint2 pixel = (id.xy & ~1u) + uint2(corner & 1u, corner >> 1);
    if (pixel.x >= width || pixel.y >= height) continue;
    const float4 corner_position = positions[pixel];
    if (corner_position.w <= 0.f) continue;  // its own thread writes the sky's 1
    ambient[pixel] = kept ? KeptAmbient(pixel, corner_position.xyz, ambient_visibility) : ambient_visibility;
#if defined(NRD_AO_HIT_DISTANCE)
    if ((path_flags & PATH_AO_SIGNAL) != 0u) ambient_signal[pixel] = nrd_signal;
#endif
  }
}
