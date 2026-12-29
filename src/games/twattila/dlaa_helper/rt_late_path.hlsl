/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Light Bounce's paths from a solid thing the game draws forward over its finished light (missiles, soldiers and siege engines
// that fade), from that thing's own place, triangle and normal in the same frame (rt_d3d12.hpp Late, layer 1): the ground's paths and constants
// (rt_path.hlsli PathTraceTexel without reuse), once more from a second list of surfaces [NV: RTXDI FullSample
// SceneRenderer.cpp:1133-1145 and GlassPass.hlsl:119-121, the surfaces drawn after the opaque picture traced from their own place;
// RTXPT Docs/Design.md:40, :90, each of its layers of surfaces its own paths, resampling on the dominant one alone].
// No reservoirs, no kept sky, none of the denoiser's inputs of the ground, which holds the same pixels.
// Build (build.ps1): dxc -T cs_6_5 -D LATE_SURFACE; for a REBLUR of these surfaces' own (rt_d3d12.hpp nrd_late_bounce_) with NRD_HIT_CLAMP
// too, a build apart as the ground's: Ray Reconstruction's carries none of it. A plain .hlsl: the add-on's CMake glob builds every
// *.cs_6_5.hlsl without the define.
#define PATH_ROULETTE
#define SMOKE_READ
#define SMOKE_LIT
#include "./rt_path.hlsli"
#include "./rt_late_bounce.hlsli"

RWTexture2D<float4> late_bounce : register(u187);  // the light arriving there; w 1: traced (the add-on clears it to 0)
#if defined(NRD_HIT_CLAMP)
RWTexture2D<float4> late_signal : register(u190);  // the same light, a: REBLUR's hit distance; rt_nrd_front.hlsl packs it in place
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  const LateSurface late = LateSurfaceAt(int2(id.xy));
  if (late.position.w <= 0.f) return;
  const ForwardSurface own = UnpackForwardSurface(late_material[id.xy], late_drawn[id.xy]);
  const float3 plane = normalize(late.normal);
  const float3 normal = LateBounceNormal(own, late);
  // Along the triangle's own normal [NV: RTXPT PathTracerHelpers.hlsli:27-37 ComputeRayOrigin(position, faceNormal)].
  const float3 origin = StartPast(BounceOrigin(late.position, plane, true, view_projection[1], view_projection[3]), late.position);
  roulette_runs = (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;
  roulette_colour = own.albedo * (1.f - own.reflectance);  // what the mix multiplies the light by (late_combine.ps_5_0.hlsl)
#if defined(PATH_NEEAT)
  path_place.pixel = id.xy;
  path_place.colour = roulette_colour;
#endif
  const uint samples = max(path_samples, 1u);
  const float3 sky_calibration = SkyCalibration(normal);
  const float first_range = FirstRange();
#if defined(BOUNCE_CAMERA_RANGE)
  past_bounce_range = bounce_camera_range > 0.f && late.position.w > bounce_camera_range;
#endif
  float3 arriving = 0.f;
#if defined(NRD_HIT_CLAMP)
  float hit_sum = 0.f;
  nrd_reach = NRD_RAY_REACH;
#endif
  [loop]
  for (uint path = 0u; path < samples; ++path) {
    const float3 direction = CosineDirection(normal, Random(uint4(id.xy, frame, DIM_FIRST_DIRECTION + path * 2u)),
                                             Random(uint4(id.xy, frame, DIM_FIRST_DIRECTION + path * 2u + 1u)));
    // Into its own triangle: a path that brings nothing, still one of the samples [NV: RTXDI FullSample BrdfRayTracing.hlsl:134-138], for
    // REBLUR at a distance of 0 [NV: NRD 8f54396 README.md "`hitT` may be `0` for rays pointing inside the surface"].
    if (dot(plane, direction) <= 0.f) continue;
#if defined(PATH_CONE)
    path_start = ScreenCone(late.position.w, dot(normal, direction) / 3.14159265f, 1.f);
#endif
    float first_distance;
    float3 first_normal;
    float3 light = PathRadiance(origin, direction, first_range, 0.f, sky_calibration, id.xy, path, true, SHORT_GO_ON(true) first_distance, first_normal);
    // The hit through the whole way's haze, then through the smoke, whose own light has the haze up to each card: as the ground's
    // (rt_path.hlsli PathTraceTexel; there RTX Remix's places for it).
    const bool open_way = first_distance >= 1e29f;
    if (!open_way || (path_flags & PATH_AMBIENT) != 0u) {
      float way = open_way ? 1.0e4f : first_distance;
      // Grass that kept the sky out ends the way for the smoke too: PathTraceTexel's lines, from this surface's finished start.
      if (open_way && (smoke_store & SMOKE_STORE_BOXES) != 0u && all(light == 0.f)) {
        RayDesc grass_ray;
        grass_ray.Origin = origin;
        grass_ray.Direction = direction;
        grass_ray.TMin = 0.f;
        grass_ray.TMax = min(first_range, GRASS_AMBIENT_RANGE);
        TRACE_TESTED(grass_query, RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, grass_ray, scene_ray_flags, GRASS_STILL)
        if (grass_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) way = grass_query.CommittedRayT();
      }
      float3 smoke_light = 0.f;
      const float smoke = SmokeOnWay(origin, direction, way, smoke_light);
      light = (open_way ? light : ThroughFog(light, origin, origin + direction * first_distance)) * smoke + smoke_light;
    }
    arriving += light;
#if defined(NRD_HIT_CLAMP)
    // As the ground's (rt_path.hlsli REBLUR_PATH_HIT): each ray's own distance compressed, then their mean [NV: README.md:333-373].
#if !defined(CONTROL_LATE_NO_HIT_DISTANCE)  // tests: never handed over, which must fail the bars
    hit_sum += ReblurCompressed(nrd_first_hit, ReblurRequestHitNormalization(late.position.xyz, view_projection[3]));
#endif
#endif
  }
  late_bounce[id.xy] = float4(arriving / samples, 1.f);
#if defined(NRD_HIT_CLAMP)
  late_signal[id.xy] = float4(arriving / samples, hit_sum / samples);
#endif
}
