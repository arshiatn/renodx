/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a solid thing the game draws forward over its finished light (missiles, soldiers and siege engines that fade) mirrors, from that
// thing's own place, triangle, normal, gloss and colours in the same frame (rt_d3d12.hpp Late, layer 1), in place of the environment cube
// its own draw reads: the ground's whole reflections and their constants (rt_path.hlsli ReflectPixel), once more from a second list of
// surfaces, as rt_late_path.hlsl's paths. One GGX ray (Reflection Rays: a few) at every roughness, its Fresnel at the half vector, the sky
// where it meets nothing [NV: RTXPT 303b408 IntroSample/RTReflections.hlsl:27-114]; the smooth end a mirror [NV: BxDF.hlsli:52-54]; the
// many bounces of the lobe [NV: BxDF.hlsli:251-271, :305-307], as the ground's (../material_shine.hlsli).
// The noise as it comes: Ray Reconstruction cleans the finished picture, with this distance in its guide (aa_rr_surface_guides).
// Build (build.ps1): dxc -T cs_6_5 -D LATE_SURFACE -D REFLECT_WHOLE_FORM.
#define REFLECT
#define SMOKE_READ
#define SMOKE_LIT
#include "./rt_path.hlsli"
#include "./rt_late_bounce.hlsli"

RWTexture2D<float4> late_reflection : register(u191);  // dlaa_bridge.h Shared::rt_late_reflection (the add-on clears it to 0)

static const float NO_RAY_LEFT = -1.f;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  const LateSurface late = LateSurfaceAt(int2(id.xy));
  if (late.position.w <= 0.f) return;
  const ForwardSurface own = UnpackForwardSurface(late_material[id.xy], late_drawn[id.xy]);
  const float3 f0 = ForwardF0(own);
  if (all(f0 == 0.f)) {  // no shine: no ray, as at the ground's NO_SHINE_MARK
    late_reflection[id.xy] = float4(0.f, 0.f, 0.f, NO_RAY_LEFT);
    return;
  }
  const float3 plane = normalize(late.normal);
  const float3 normal = LateBounceNormal(own, late);
  const float3 view = normalize(Camera() - late.position.xyz);
  const float3 origin = StartPast(BounceOrigin(late.position, plane, true, view_projection[1], view_projection[3]), late.position);
  const float roughness = GlossReflectRoughness(1.f - own.roughness, (path_flags & PATH_SQUARED_LOBE) != 0u);
  const float alpha = ReflectAlpha(roughness);
  const bool mirror = ReflectsMirror(roughness);
  const bool material = (path_flags & PATH_REFLECT_MATERIAL) != 0u;
  const uint samples = mirror ? 1u : max(path_samples, 1u);
  const float n_dot_v = max(dot(normal, view), BACK_FACING_COSINE);
  const float3x3 basis = Basis(normal);
  const float3 view_local = float3(dot(view, basis[0]), dot(view, basis[1]), n_dot_v);
  // The bounded cap and its share of the whole one, as ReflectPixel's [NV: Microfacet.hlsli:84-94, :105-123].
  const float a2 = saturate(alpha) * saturate(alpha);
  const float s = 1.f + length(view_local.xy);
  const float cap_k = (1.f - a2) * s * s / (s * s + a2 * n_dot_v * n_dot_v);
  const float t = length(float3(alpha * view_local.xy, n_dot_v));
  const float cap_share = (cap_k * n_dot_v + t) / (n_dot_v + t);
  float3 gathered = 0.f;
  float nearest = 0.f;  // 0: no ray left yet
  [loop]
  for (uint sample = 0u; sample < samples; ++sample) {
    const float2 draw = float2(Random(uint4(id.xy, frame, DIM_GGX + sample * 2u)), Random(uint4(id.xy, frame, DIM_GGX + sample * 2u + 1u)));
    const float3 direction = mirror ? reflect(-view, normal) : GgxDirection(basis, view, view_local, alpha, draw, cap_k);
    const float n_dot_l = dot(normal, direction);
    // Under the horizon or into its own triangle: a draw that brings nothing, still one of them.
    if (n_dot_l <= 0.f || dot(plane, direction) < 0.f) continue;
    const float3 half_vector = normalize(view + direction);
    const float3 weight = (mirror ? 1.f : (GgxSampleWeight(n_dot_v, n_dot_l, alpha) * cap_share)) * (material ? MaterialShineFresnel(f0, dot(view, half_vector)) : 1.f);
#if defined(PATH_CONE)
    path_start = ScreenCone(late.position.w, mirror ? 1e30f : (GgxReflectionDensity(n_dot_v, saturate(dot(normal, half_vector)), alpha) / cap_share),
                            mirror ? 0.f : sqrt(alpha));
#endif
#if defined(PATH_NEEAT)
    path_place.pixel = id.xy;
    path_place.colour = weight * ((material && !mirror) ? MaterialShineBounces(alpha, n_dot_v, f0) : 1.f);
#endif
    float first_distance;
    float3 first_normal;
#if defined(RT_HIT_MATERIALS)
    water_mirror_start = mirror;
#endif
    float3 light = PathRadiance(origin, direction, 1.0e4f, 0.f, 1.f, id.xy, 16u + sample, false, SHORT_GO_ON(false) first_distance, first_normal);
    float smoke = 1.f;
    float3 smoke_light = 0.f;
    if ((smoke_store & SMOKE_STORE_BOXES) != 0u) {
      const float flames = 1.f - smoothstep(0.16f, 0.2f, sqrt(alpha));  // as ReflectPixel's
      smoke = SmokeAlong(origin, direction, min(first_distance, 1.0e4f) * 1.001f, origin - direction * late.position.w, smoke_light, flames);
    }
    const bool met = first_distance < 1e29f;
    if (met) {
      light = ThroughFog(light, origin, origin + direction * first_distance);
    } else {
      light = SkyThroughFog(origin, direction, true);
#if defined(PATH_FIREFLY)
      if (!mirror) light *= FireflyShare(light, path_start.firefly_k);
#endif
      light *= WATER_LEFT(true, origin, direction, 1.0e4f);
    }
    gathered += (light * smoke + smoke_light) * weight;
    const float distance = met ? first_distance : SKY_HIT_DISTANCE;
    nearest = (nearest == 0.f) ? distance : min(nearest, distance);
  }
  float3 light = gathered / samples;
  if (material) {
    if (!mirror) light *= MaterialShineBounces(alpha, n_dot_v, f0);
  } else {
    // Without NVIDIA's material on the ground's either: the light over the lobe's mean weight x the game's own strength.
    light *= ForwardGameShine(own, -view) / (mirror ? 1.f : LobeMeanWeight(n_dot_v, alpha));
  }
  if (!all(isfinite(light))) light = 0.f;  // the game's light buffer can hold an Inf
  late_reflection[id.xy] = StoredHalf(float4(light, (nearest > 0.f) ? max(nearest, 1e-4f) : NO_RAY_LEFT));
}
