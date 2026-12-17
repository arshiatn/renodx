/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray-traced fog shadows (dlaa_helper/rt_d3d12.hpp, bridge v11): per fog texel (a quarter of the render
// pixels each way) the sun's visibility along the camera's ray to the texel's surface: FOG_SAMPLES points, closer
// together near the camera (where shafts show; each weighted by the stretch it stands for), each one ray toward the
// sun (dimmed by the smoke it meets). The games' fog pass (twattila/rt_fog.hlsli) dims the sun's share of its colour by
// it: light shafts through gaps, the fog in shadow darker. A sky texel marches its camera ray FOG_RANGE far, as a
// surface beyond it does. Frames without a sun: 1. Noise moves every frame (DLAA / DLSS settle it). With FOG_LIGHTS (v18)
// the local lights' light at the same points into fog_lights (rgb): torches and fires glowing in the fog, their shafts
// and shadows too (rt_fog.hlsli adds it to the fog's colour).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_fog.h -Vn RT_FOG; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_FOG_OMM.
// FOG_VOLUME (rt_fog_volume, its _omm twin): Torch Light in Fog and Smoke's light volume (U6f) in place of the glow's
// march (rt_froxel.hlsli), dispatched after rt_froxel's passes with their root constants.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#if defined(FOG_VOLUME)
#include "./rt_froxel.hlsli"
#endif

RWTexture2D<unorm float> fog : register(u27);
RWTexture2D<float4> fog_lights : register(u34);

// The local lights' light at a point of the fog: one light picked by what it gives there (its colour's brightness times
// its shader's falloff, rt_scene.hlsli LightLinear; reservoir sampling with one number), weighted back by its odds,
// through a shadow ray that the smoke it meets dims. Its shadow ray and the sun's below are kind A (D-3 O-3, R-711):
// OCCLUDED_KIND_A.
float3 FogLightAt(float3 at, float u) {
  float total = 0.f;
  uint picked = 32u;
  float picked_weight = 0.f;
  [loop]
  for (uint light = 0u; light < min(light_count, 32u); ++light) {
    const float falloff = saturate(1.f - (distance(lights[light].xyz, at) / max(lights[light].w, 1.0002842e-3f)));
    const float weight = dot(light_colours[light].rgb, float3(0.2126f, 0.7152f, 0.0722f))
                         * (LightLinear(light) ? falloff : (falloff * falloff));
    if (weight <= 0.f) continue;
    total += weight;
    const float keep = weight / total;
    if (u < keep) {
      picked = light;
      picked_weight = weight;
      u /= keep;
    } else {
      u = (u - keep) / (1.f - keep);
    }
  }
  if (picked == 32u) return 0.f;
  const float3 to_light = lights[picked].xyz - at;
  const float light_distance = length(to_light);
  const float reach = light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance);
  if (light_distance <= 1e-3f || OCCLUDED_KIND_A(at, to_light / light_distance, reach, NO_GRASS_SMOKE)) {
    return 0.f;
  }
  const float falloff = saturate(1.f - (light_distance / max(lights[picked].w, 1e-3f)));
  // The smoke apart (rt_scene.hlsli SmokeTransmittance): a fog sample's ray counts 2 that dim it, 4 met at most (its rays
  // are as many as the sun's; here, not along the quads' normal, the chord's share is only near enough).
  if (LightLinear(picked)) {
    return light_colours[picked].rgb * (falloff * total / picked_weight * SmokeTransmittance(at, to_light / light_distance, reach, 2u));
  }
  return light_colours[picked].rgb
         * (falloff * falloff * total / picked_weight * SmokeTransmittance(at, to_light / light_distance, reach, 2u));
}

#if defined(FOG_E7_TRUTH)
// The E7 truth twin (tests only: a control build, RENODX_TW_CONTROL_DEFINES=FOG_E7_TRUTH, CONTROL_BUILD.txt; a player's
// helper has none). The glow's reference for U6f's gates (d_u6f_1216_v3.md 7.1 Q-U6f, "E7 (all lights, V, smoke)";
// reference_suite.md E7: "1024 stratified points along the ray, all lights with their own rays"): FogLightAt's per-light
// term (colour x falloff, LIGHT_CLEARANCE, a kind A shadow ray, the smoke's 2) summed over every light FogLightAt's pick
// could take, without the pick and without its first-32 cap. In expectation over its pick FogLightAt is this sum over the
// first 32.
float3 FogLightsAllAt(float3 at) {
  float3 sum = 0.f;
  [loop]
  for (uint light = 0u; light < min(light_count, 128u); ++light) {
    const float pick_falloff = saturate(1.f - (distance(lights[light].xyz, at) / max(lights[light].w, 1.0002842e-3f)));
    if (dot(light_colours[light].rgb, float3(0.2126f, 0.7152f, 0.0722f)) * (LightLinear(light) ? pick_falloff : (pick_falloff * pick_falloff)) <= 0.f) {
      continue;
    }
    const float3 to_light = lights[light].xyz - at;
    const float light_distance = length(to_light);
    const float reach = light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance);
    if (light_distance <= 1e-3f || OCCLUDED_KIND_A(at, to_light / light_distance, reach, NO_GRASS_SMOKE)) continue;
    const float falloff = saturate(1.f - (light_distance / max(lights[light].w, 1e-3f)));
    sum += light_colours[light].rgb
           * ((LightLinear(light) ? falloff : (falloff * falloff)) * SmokeTransmittance(at, to_light / light_distance, reach, 2u));
  }
  return sum;
}

// The points: the integral's own weighting, uniform in distance along the camera's ray (reference_suite.md E7's integral,
// d_u6f_1216_v3.md S3's E_ray), stratified: FOG_TRUTH_STRATA strata a ray, FOG_TRUTH_POINTS of them a frame (stratum
// index x STRATA / POINTS + frame's cycle), each at its own uniform point, so FOG_TRUTH_STRATA / FOG_TRUTH_POINTS
// consecutive frames hold every stratum once; the harness's truth=4096 route averages 32 such cycles. [OURS: the cycle
// spreads the 1024 points over 128 frames, 8 a frame (a frame's rays stay near today's glow's x lights in reach).]
static const uint FOG_TRUTH_STRATA = 1024u;
// FOG_E7_POINTS (control define, 12-17 05:3x): more points a frame at the same 1024 strata and 4096 frames (pair M's
// 45-light glow needs ~9x the samples for the truth bar; rrb's truth file stays at 4096 frames). Must divide 1024.
#if defined(FOG_E7_POINTS)
static const uint FOG_TRUTH_POINTS = FOG_E7_POINTS;
#else
static const uint FOG_TRUTH_POINTS = 8u;
#endif
#endif

static const uint FOG_SAMPLES = 8u;
static const float FOG_RANGE = 400.f;      // metres along the camera's ray at most

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= (width + 3u) / 4u || id.y >= (height + 3u) / 4u) return;
  const uint2 pixel = min(id.xy * 4u + 2u, uint2(width, height) - 1u);
  const float4 position = positions[pixel];
  const float4 toward_sun = sun[uint2(0, 0)];
  const float3 camera = sun[uint2(1, 0)].xyz;
  float3 direction;
  float range;
  // The farthest a point may sit along the camera's ray (metres). The points stand for the fog in front of the
  // surface ([OFFICIAL: Hillaire 2015, "Physically Based and Unified Volumetric Rendering in Frostbite", SIGGRAPH
  // Advances: the scattering integral runs over the view ray's segment up to the opaque depth]), but point 7 at
  // ((7 + j) / 8)^2 of the range is the surface itself at j -> 1: its sun ray started on (or, by the depth's rounding,
  // under) the ground and was blocked (R-594, u0f_ 12-01: 1 - j < 3.6e-6, the texel 57 / 255 dark that frame). A ray's
  // origin on a surface needs an offset ([OFFICIAL: Waechter and Binder 2019, "A Fast and Robust Method for Avoiding
  // Self-Intersection", Ray Tracing Gems ch. 6: along the geometric normal, 6.2.2.4, by integer ULPs of a hit point
  // from barycentrics; they reject the old ray's direction, 6.2.2.3]). [OURS: back along the camera's ray (the old
  // ray) by the pixel's SurfaceOffset, as RayOrigin off a non-planar surface, LeavingOrigin and rt_camera.hlsli. A
  // point must stay on its own camera ray, the integral's segment; the error here is the depth's, which lies along
  // that ray, not a hit's ULPs; and the ray crossed its segment with nothing on it, so backing up along it leaves
  // every surface near the end without crossing one. At most half the way; a nearer point keeps its place (bit for
  // bit), and its weight stays the stretch it stands for.]
  float last = FOG_RANGE;
  if (position.w > 0.f) {
    const float surface_distance = distance(position.xyz, camera);
    direction = (position.xyz - camera) / max(surface_distance, 1.0003276e-3f);
    range = min(surface_distance, FOG_RANGE);
    last = surface_distance - min(SurfaceOffset(surface_distance), 0.5f * surface_distance);
  } else {
    // The sky's camera ray through the texel's pixel: the line through the camera where its clip planes (x = ndc.x w,
    // y = ndc.y w) meet, toward w > 0. Sky texels got no glow and no shafts while the hills a km away beside them got the
    // first FOG_RANGE's (the horizon lighter than the sky, DEBUG44 (d)). No camera registers: the sky as before (sun 1).
    const float2 ndc = (float2(pixel) + 0.5f) / float2(width, height) * float2(2.f, -2.f) + float2(-1.f, 1.f);
    const float3 along = cross(view_projection[0].xyz - ndc.x * view_projection[3].xyz, view_projection[1].xyz - ndc.y * view_projection[3].xyz);
    const float along_length = length(along);
    direction = along / max(along_length, 1e-30f) * ((dot(along, view_projection[3].xyz) < 0.f) ? -1.f : 1.f);
    range = (along_length > 0.f) ? FOG_RANGE : 0.f;
  }
  const bool glowing = (flags & FOG_LIGHTS) != 0u && light_count != 0u && range > 0.f;
  if (!glowing && (flags & FOG_LIGHTS) != 0u) fog_lights[id.xy] = 0.f;
  if (range <= 0.f || (toward_sun.w == 0.f && !glowing)) {
    fog[id.xy] = 1.f;
    return;
  }
#if defined(FOG_VOLUME)
  // The volume's glow (design 4.4 step 7; rt_froxel.hlsli VolumeRead): the cache's radial integral to t_read over t_end,
  // t_end the march's end (the surface, or FOG_RANGE), t_read Remix's leak guard before it, half a slice's range along the
  // ray [NV: cmp:384-387] (FROXEL_OFFSET_ZERO: none, information), the stretch after it counting zero as past Remix's
  // maxPathDistance. Arm A (FROXEL_FAR_STREAM): past the grid's end (view z near + D) today's FogLightAt stream, its
  // FOG_SAMPLES points in squared spacing over [t_grid, t_end], weighted by the stretch each stands for [OURS, ATN 12-16].
  // Arm F2 (FROXEL_SUN, information): the sun's visibility from the cache the same way; else today's sun march.
  const float4 r3 = FroxelRow(3u);
  const uint integral = ((froxel_flags & FROXEL_PARITY) != 0u) ? 0u : 1u;  // the set the column pass wrote
  const bool sun_volume = (froxel_flags & FROXEL_SUN) != 0u;
  const float t_grid = (froxel_near + froxel_range - (dot(camera, r3.xyz) + r3.w)) / max(dot(direction, r3.xyz), 1e-6f);
  const float guard = ((froxel_flags & FROXEL_OFFSET_ZERO) != 0u) ? 0.f : 0.5f * froxel_range / (float)froxel_slices;
  const float4 read = VolumeRead(camera + direction * min(max(range - guard, 0.f), t_grid), FroxelRow(0u), FroxelRow(1u), r3);
  // The column pass stores its integrals over the grid's far face (near + D, its fp16 headroom): multiplied back here.
  const float read_scale = read.w * (froxel_near + froxel_range);
  float3 glow = glowing ? froxel_y_read[integral].SampleLevel(froxel_sampler, read.xyz, 0.f).rgb * read_scale : 0.f;
  float lit = sun_volume ? froxel_sun_read[integral].SampleLevel(froxel_sampler, read.xyz, 0.f) * read_scale : 0.f;
  const bool far = (froxel_flags & FROXEL_FAR_STREAM) != 0u && range > t_grid;
  const float jitter = Random(uint4(id.xy, frame, DIM_FOG_JITTER));
  float march_lit = 0.f;
  float weights = 0.f;
  float3 far_glow = 0.f;
  float far_lit = 0.f;
  float far_weights = 0.f;
  [loop]
  for (uint index = 0u; index < FOG_SAMPLES; ++index) {
    const float along = (index + jitter) / FOG_SAMPLES;
    if (!sun_volume) {
      const float3 at = camera + direction * min(along * along * range, last);
      if (toward_sun.w != 0.f && !OCCLUDED_KIND_A(at, toward_sun.xyz, FOG_SUN_RANGE, NO_GRASS_SMOKE)) {
        march_lit += along * SmokeTransmittance(at, toward_sun.xyz, FOG_SUN_RANGE, 2u);
      }
      weights += along;
    }
    if (far) {
      const float3 at = camera + direction * min(t_grid + along * along * (range - t_grid), last);
      if (glowing) far_glow += along * FogLightAt(at, Random(uint4(id.xy, frame, DIM_FOG_LIGHT + index)));
      if (sun_volume && toward_sun.w != 0.f && !OCCLUDED_KIND_A(at, toward_sun.xyz, FOG_SUN_RANGE, NO_GRASS_SMOKE)) {
        far_lit += along * SmokeTransmittance(at, toward_sun.xyz, FOG_SUN_RANGE, 2u);
      }
      far_weights += along;
    }
  }
  if (far_weights > 0.f) {
    glow += far_glow / far_weights * (range - t_grid);
    lit += far_lit / far_weights * (range - t_grid);
  }
  if (sun_volume) {
    fog[id.xy] = (toward_sun.w != 0.f) ? saturate(lit / range) : 1.f;
  } else {
    fog[id.xy] = (weights > 0.f && toward_sun.w != 0.f) ? march_lit / weights : 1.f;
  }
  if (glowing) fog_lights[id.xy] = float4(StoredHalf(float4(glow / range, 0.f)).rgb, 0.f);
#else
  const float jitter = Random(uint4(id.xy, frame, DIM_FOG_JITTER));
  float lit = 0.f;
  float3 glow = 0.f;
  float weights = 0.f;
  [loop]
  for (uint index = 0u; index < FOG_SAMPLES; ++index) {
    // Squared spacing: a point at `along` stands for a stretch in proportion to it.
    const float along = (index + jitter) / FOG_SAMPLES;
    const float3 at = camera + direction * min(along * along * range, last);
    if (toward_sun.w != 0.f && !OCCLUDED_KIND_A(at, toward_sun.xyz, FOG_SUN_RANGE, NO_GRASS_SMOKE)) {
      lit += along * SmokeTransmittance(at, toward_sun.xyz, FOG_SUN_RANGE, 2u);
    }
#if !defined(FOG_E7_TRUTH)
    if (glowing) glow += along * FogLightAt(at, Random(uint4(id.xy, frame, DIM_FOG_LIGHT + index)));
#endif
    weights += along;
  }
  fog[id.xy] = (weights > 0.f && toward_sun.w != 0.f) ? lit / weights : 1.f;
#if defined(FOG_E7_TRUTH)
  // The sun's march above is today's; the glow is the truth's (FogLightsAllAt over the frame's stratified points), stored
  // at its nearest half as the shipped glow below (u6f_1216 cf367f70a, ATN 12-17 Q1 (B)), so the truth's 4096-frame mean
  // carries no one-frame truncation (fable_u6f_rtn_check_1217.md S1).
  if (glowing) {
    const uint cycle = frame % (FOG_TRUTH_STRATA / FOG_TRUTH_POINTS);
    [loop]
    for (uint stratum = 0u; stratum < FOG_TRUTH_POINTS; ++stratum) {
      const float s = ((stratum * (FOG_TRUTH_STRATA / FOG_TRUTH_POINTS) + cycle) + Random(uint4(id.xy, frame, DIM_FOG_LIGHT + stratum))) / FOG_TRUTH_STRATA;
      glow += FogLightsAllAt(camera + direction * min(s * range, last));
    }
    fog_lights[id.xy] = float4(StoredHalf(float4(glow / FOG_TRUTH_POINTS, 0.f)).rgb, 0.f);
  }
#else
  // The RGBA16F glow at its nearest half (rt_scene.hlsli StoredHalf), as the volume's twin above.
  if (glowing) fog_lights[id.xy] = float4(StoredHalf(float4((weights > 0.f) ? glow / weights : 0.f, 0.f)).rgb, 0.f);
#endif
#endif
}
