/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray-traced fog shadows (dlaa_helper/rt_d3d12.hpp, bridge v11): per fog texel (a quarter of the render
// pixels each way) the sun's visibility along the camera's ray to the texel's surface: FOG_SAMPLES points, closer
// together near the camera (where shafts show; each weighted by the stretch it stands for), each one ray toward the
// sun, dimmed by the smoke over it (rt_smoke_map.hlsli; at Rays: Maximum by the ray itself). The games' fog pass (twattila/rt_fog.hlsli) dims the sun's share of
// its colour by it: light shafts through gaps, the fog in shadow darker. A sky texel marches its camera ray FOG_RANGE far, as a
// surface beyond it does. Frames without a sun: 1. Noise moves every frame (DLAA / DLSS settle it). With FOG_LIGHTS (v18)
// the local lights' light at the same points into fog_lights (rgb): torches and fires glowing in the fog, their shafts
// and shadows too (rt_fog.hlsli adds it to the fog's colour).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_fog.h -Vn RT_FOG; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_FOG_OMM.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_smoke_map.hlsli"

RWTexture2D<unorm float> fog : register(u27);
RWTexture2D<float4> fog_lights : register(u34);

// The local lights' light at a point of the fog: one light picked by what it gives there (its colour's brightness times
// its shader's falloff, rt_scene.hlsli LightLinear; reservoir sampling with one number), weighted back by its odds,
// through a shadow ray that meets no smoke, as this light on the surfaces [NVIDIA: RTX Remix keeps its particles out of its
// volumes' light rays: rtx_instance_manager.cpp:1426-1437, volume_integrator_helpers.slangh:11-42]. Its shadow ray and the
// sun's below are kind A (D-3 O-3, R-711):
// OCCLUDED_KIND_A.
// [OURS until R-1942 8.1 G2 / U6f: the first 32 in importance order, the request's old light list size]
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
  const float reach = VisibilityReach(light_distance, SHADE_RAY_OFFSET);
  if (light_distance <= LIGHT_CENTRE_FLOOR || OCCLUDED_KIND_A(at, to_light / light_distance, reach, NO_GRASS_SMOKE)) {
    return 0.f;
  }
  const float falloff = saturate(1.f - (light_distance / max(lights[picked].w, 1e-3f)));
  return light_colours[picked].rgb * ((LightLinear(picked) ? falloff : (falloff * falloff)) * total / picked_weight);
}

static const uint FOG_SAMPLES = 8u;
static const float FOG_RANGE = 400.f;      // metres along the camera's ray at most
static const float FOG_SUN_RANGE = 1000.f;  // metres toward the sun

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
  // ray) by the pixel's SurfaceOffset, as RayOrigin off a non-planar surface and rt_camera.hlsli. A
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
  const float jitter = Random(uint4(id.xy, frame, DIM_FOG_JITTER));
  uint smoke_map_slices;
  const bool smoke_map = SmokeMapSent(smoke_map_slices);
  float lit = 0.f;
  float3 glow = 0.f;
  float weights = 0.f;
  [loop]
  for (uint index = 0u; index < FOG_SAMPLES; ++index) {
    // Squared spacing: a point at `along` stands for a stretch in proportion to it.
    const float along = (index + jitter) / FOG_SAMPLES;
    const float3 at = camera + direction * min(along * along * range, last);
    sun_cards_only = true;  // the sun's own cards of the flat soldiers are asked below
    const bool sun_open = toward_sun.w != 0.f && !OCCLUDED_KIND_A(at, toward_sun.xyz, FOG_SUN_RANGE, NO_GRASS_SMOKE);
    sun_cards_only = false;
    if (sun_open) {
      if ((flags & FOG_SMOKE_RAYS) == FOG_SMOKE_RAYS) {
        // By rays, let through or not by chance [NVIDIA: stochastic transparency, SmokeTransmittance]: the points of the march are
        // random too, and all the particles a ray would be 92 to 300 where all stands in smoke.
        lit += along * SmokeTransmittance(at, toward_sun.xyz, FOG_SUN_RANGE, 1.f, Random(uint4(id.xy, frame, DIM_FOG_JITTER + 1u + index)));
      } else if (!SunCardsBlock(at, toward_sun.xyz, FOG_SUN_RANGE)) {
        // Without the map (a game that sends none, or none made) the smoke lets the fog's sun through, as RTX Remix's particles do
        // [NVIDIA: RTX Remix a437ee8 volume_integrator_helpers.slangh:20-25].
        float smoke_light = 1.f;
        if (smoke_map) smoke_light = SmokeMapLightAt(at, smoke_map_slices);
        lit += along * smoke_light;
      }
    }
    if (glowing) glow += along * FogLightAt(at, Random(uint4(id.xy, frame, DIM_FOG_LIGHT + index)));
    weights += along;
  }
  fog[id.xy] = (weights > 0.f && toward_sun.w != 0.f) ? lit / weights : 1.f;
  if (glowing) fog_lights[id.xy] = float4(StoredHalf(float4((weights > 0.f) ? glow / weights : 0.f, 0.f)).rgb, 0.f);
}
