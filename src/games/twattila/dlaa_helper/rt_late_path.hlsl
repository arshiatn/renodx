/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Light Bounce's paths from a solid thing the game draws forward over its finished light (missiles, soldiers and siege engines
// that fade), from that thing's own place, triangle and normal in the same frame (rt_d3d12.hpp Late, layer 1): the ground's paths and constants
// (rt_path.hlsli PathTraceTexel without reuse), once more from a second list of surfaces [NV: RTXDI FullSample
// SceneRenderer.cpp:1133-1145 and GlassPass.hlsl:119-121, the surfaces drawn after the opaque picture traced from their own place;
// RTXPT Docs/Design.md:40, :90, each of its layers of surfaces its own paths, resampling on the dominant one alone].
// No reservoirs, no kept sky, no denoiser's inputs: those are the ground's, which holds the same pixels.
// Build (build.ps1): dxc -T cs_6_5 -D LATE_SURFACE. A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl without the define.
// CONTROL_LATE_NORMAL_NOT_BENT (tests, tw_late_sun case=bounce): the drawn normal as it is, which must fail the slope row.
#define PATH_ROULETTE
#define SMOKE_READ
#define SMOKE_LIT
#define SMOKE_LIT_BOUNCE
#include "./rt_path.hlsli"
#include "./rt_late_surface.hlsli"
#include "../forward_surface.hlsli"

Texture2D<uint4> late_material : register(t90);  // forward_surface.hlsli's two targets, by the add-on's draw (Shared::rt_late_material,
Texture2D<uint2> late_drawn : register(t91);     // rt_late_drawn)
RWTexture2D<float4> late_bounce : register(u187);  // the light arriving there; w 1: traced (the add-on clears it to 0)

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  const LateSurface late = LateSurfaceAt(int2(id.xy));
  if (late.position.w <= 0.f) return;
  const ForwardSurface own = UnpackForwardSurface(late_material[id.xy], late_drawn[id.xy]);
  const float3 plane = normalize(late.normal);
#if defined(CONTROL_LATE_NORMAL_NOT_BENT)
  const float3 normal = own.normal;
#else
  // [NV: RTXDI FullSample RasterizedGBuffer.hlsl:154-159, the normal turned to the viewer and bent before the surface is stored]
  const float3 normal = LobeNormal(own.normal, plane, normalize(Camera() - late.position.xyz));
#endif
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
  float3 arriving = 0.f;
  [loop]
  for (uint path = 0u; path < samples; ++path) {
    const float3 direction = CosineDirection(normal, Random(uint4(id.xy, frame, DIM_FIRST_DIRECTION + path * 2u)),
                                             Random(uint4(id.xy, frame, DIM_FIRST_DIRECTION + path * 2u + 1u)));
    // Into its own triangle: a path that brings nothing, still one of the samples [NV: RTXDI FullSample BrdfRayTracing.hlsl:134-138].
    if (dot(plane, direction) <= 0.f) continue;
#if defined(PATH_CONE)
    path_start = ScreenCone(late.position.w, dot(normal, direction) / 3.14159265f, 1.f);
#endif
    float first_distance;
    float3 first_normal;
    float3 light = PathRadiance(origin, direction, first_range, sky_calibration, id.xy, path, true, SHORT_GO_ON(true) first_distance, first_normal);
    // The smoke on the first way, then the haze over both, as the ground's.
    const bool open_way = first_distance >= 1e29f;
    if (!open_way || (path_flags & PATH_AMBIENT) != 0u) light = ThroughSmoke(light, origin, direction, open_way ? 1.0e4f : first_distance);
    arriving += open_way ? light : ThroughFog(light, origin, origin + direction * first_distance);
  }
  late_bounce[id.xy] = float4(arriving / samples, 1.f);
}
