/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The one place of the rough shine: the value, the chance and the draw of a GGX reflection, for torches (tw_point_light.hlsli),
// ReSTIR PT's lobes (dlaa_helper/rt_rtxdi_pt_bridge.hlsli) and materials at ray hits (dlaa_helper/rt_material.hlsli). No registers,
// no inputs: for fxc (SM4, SM5) and dxc (SM6) alike. RTXPT's method written new here: its files' licence does not allow a copy under
// this file's.
#ifndef SRC_GAMES_TWATTILA_MATERIAL_SHINE_HLSLI_
#define SRC_GAMES_TWATTILA_MATERIAL_SHINE_HLSLI_

// RTXPT's GGX reflection [NV: BxDF.hlsli:245-372, Microfacet.hlsli]: height-correlated Smith, Schlick, x Turquin's factor for the
// light that bounces twice between the facets; its directions from the bounded visible normals (Eto and Tokuyoshi 2023), with
// their own density. All in the shading normal's frame (z along it); alpha = roughness x roughness, 0.0016 at least: under it
// RTXPT takes a perfect mirror [NV: BxDF.hlsli:54, :742].
static const float MATERIAL_SHINE_LEAST_COSINE = 1e-6f;

float MaterialShineCap(float3 view, float alpha) {
  const float s = 1.f + length(view.xy);
  const float a = saturate(alpha);
  return (1.f - a * a) * s * s / (s * s + a * a * view.z * view.z);
}

float MaterialFacets(float alpha, float n_dot_h) {
  const float a = alpha * alpha;
  const float d = (n_dot_h * a - n_dot_h) * n_dot_h + 1.f;
  return a / (d * d * 3.14159265f);
}

float MaterialMasking(float alpha, float cosine) {
  const float square = cosine * cosine;
  return 0.5f * (sqrt(1.f + alpha * alpha * max(1.f - square, 0.f) / square) - 1.f);
}

// 1 + F0 x the energy the single bounce loses at this roughness and angle [NV: BxDF.hlsli:245-272; Turquin 2019].
float3 MaterialShineBounces(float alpha, float n_dot_v, float3 f0) {
  return 1.f + f0 * lerp(0.2f * alpha, 0.32f * alpha + 1.94f * alpha * alpha, n_dot_v);
}

// Schlick at `cosine` (view and facet). Its far end is 1 from F0 0.02 up, as RTXPT's; below that it falls to 0 at 0: the game has
// surfaces that do not shine at all, RTXPT none [NV: DLSS-RR guide, EnvBRDFApprox2: bias x saturate(50 x F0.g); what
// rr_specular.hlsli tells Ray Reconstruction of them].
float3 MaterialShineFresnel(float3 f0, float cosine) {
  return f0 + (saturate(50.f * f0.g) - f0) * pow(max(1.f - cosine, 0.f), 5.f);
}

// f x n.l.
float3 MaterialShine(float3 view, float3 light, float alpha, float3 f0) {
  if (min(view.z, light.z) < MATERIAL_SHINE_LEAST_COSINE) return 0.f;
  const float3 facet = normalize(view + light);
  const float masked = 1.f / (1.f + MaterialMasking(alpha, view.z) + MaterialMasking(alpha, light.z));
  return MaterialShineBounces(alpha, view.z, f0) * MaterialShineFresnel(f0, dot(view, facet)) * (MaterialFacets(alpha, facet.z) * masked * 0.25f / view.z);
}

float MaterialShineDensity(float3 view, float3 light, float alpha) {
  if (min(view.z, light.z) < MATERIAL_SHINE_LEAST_COSINE) return 0.f;
  const float2 stretched = alpha * view.xy;
  const float t = sqrt(dot(stretched, stretched) + view.z * view.z);
  return MaterialFacets(alpha, normalize(view + light).z) / (2.f * (MaterialShineCap(view, alpha) * view.z + t));
}

// A direction of the lobe; under the horizon (z < MATERIAL_SHINE_LEAST_COSINE) it carries nothing.
float3 MaterialShineDirection(float3 view, float alpha, float2 random) {
  const float3 stretched = normalize(float3(alpha * view.xy, view.z));
  const float angle = 6.28318531f * random.x;
  const float bottom = MaterialShineCap(view, alpha) * stretched.z;
  const float z = (1.f - random.y) * (1.f + bottom) - bottom;
  const float side = sqrt(saturate(1.f - z * z));
  const float3 cap = stretched + float3(side * cos(angle), side * sin(angle), z);
  const float3 facet = normalize(float3(alpha * cap.xy, cap.z));
  return 2.f * dot(view, facet) * facet - view;
}

#endif  // SRC_GAMES_TWATTILA_MATERIAL_SHINE_HLSLI_
