/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The one place of the rough shine: the value, the chance and the draw of a GGX reflection, for torches (tw_point_light.hlsli),
// ReSTIR PT's lobes (dlaa_helper/rt_rtxdi_pt_bridge.hlsli) and materials at ray hits (dlaa_helper/rt_material.hlsli). No registers,
// no inputs: for fxc (SM4, SM5) and dxc (SM6) alike; the reflections without rays too (ssr_nvidia.hlsli, sky_filter.cs). RTXPT's method
// written new here: its files' licence does not allow a copy under this file's.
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

// The strength of a reflection that comes filtered by its roughness already: F0 x a + b, `split` (shine_table.cs), x the light that
// bounces on between the facets [NV: RTXPT 1.9.0 IntroSample/DeferredLightingCombine.hlsl:90-104, the split sum of Karis 2013 and
// Fdez-Aguera's many bounces of 2019]. A traced ray takes MaterialShineBounces instead [NV: BxDF.hlsli], Ray Reconstruction's guide a
// fit of the same two numbers (rr_specular.hlsli RrSpecularAlbedo). The far end as in MaterialShineFresnel.
// Left out: her factor on the scattered light beside it, 1 - (F0 x a + b) + the many bounces (:102). The game's light, its torches and the Light
// Bounce hold 1 - reflectance already (light_bounce.hlsli BounceDiffuseAlbedo) and the rays lay no more on it, as her path tracer [NV:
// BxDF.hlsli:845-850]; at the game's low F0 hers would even brighten it, by 1 to 2 %.
float3 MaterialShineOfFiltered(float3 f0, float2 split) {
  const float3 once = f0 * split.x + saturate(50.f * f0.g) * split.y;
  const float lost = 1.f - (split.x + split.y);
  const float3 average = f0 + (1.f - f0) / 21.f;
  return once * (1.f + average / (1.f - lost * average) * lost);
}

// Draw `index` of `count` of GGX's distribution, z along the normal: a half vector by Hammersley's points, out of the lobe's inner
// `share` [NV: RTXPT 1.9.0 CubemapProcessing.hlsl, BRDFLUTGenerator.hlsl; Karis 2013].
float3 MaterialShineFacet(uint index, uint count, float alpha_squared, float share) {
  const float angle = 6.28318531f * float(index) / float(count);
  const float rank = float(reversebits(index)) * 2.3283064365386963e-10f * share;
  const float cosine = sqrt((1.f - rank) / (1.f + (alpha_squared - 1.f) * rank));
  const float sine = sqrt(saturate(1.f - cosine * cosine));  // a narrow lobe's cosine rounds to over 1
  return float3(cos(angle) * sine, sin(angle) * sine, cosine);
}

// f x n.l.
float3 MaterialShine(float3 view, float3 light, float alpha, float3 f0) {
  if (min(view.z, light.z) < MATERIAL_SHINE_LEAST_COSINE) return 0.f;
  const float3 facet = normalize(view + light);
  const float masked = 1.f / (1.f + MaterialMasking(alpha, view.z) + MaterialMasking(alpha, light.z));
  return MaterialShineBounces(alpha, view.z, f0) * MaterialShineFresnel(f0, dot(view, facet)) * (MaterialFacets(alpha, facet.z) * masked * 0.25f / view.z);
}

// Not for fxc: no Direct3D 11 shader calls it, and its mere text moved the bytes of one of the game's torches (0xB8F368CF). But for
// rt_material.hlsli, which tw_rt_material compiles with fxc.
#if defined(__hlsl_dx_compiler) || defined(SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HLSLI_)
// ---- The unified path tracer's surface: what its shine leaves for the matte light, and the shine's many bounces for the two parts, the one
// that is no metal and the metal, each with its own F0. vk_gltf_renderer, Copyright (c) 2026 NVIDIA CORPORATION, Apache License 2.0
// (docs/licenses/APACHE_LICENSE-2.0.txt), changed by this mod [NV: vk_gltf_renderer 2026.12 bsdf_math.h.slang:412-419, :447-474;
// bsdf.h.slang:517-527; Kulla and Conty 2017, Turquin 2019].
// S: what the lobe sends back with a Fresnel of 1; W: the part of it that Schlick's (1 - v.h)^5 carries (dlaa_helper/rt_lobe_shares.hlsli
// LobeShares). A white surface in white light then sends back 1, whatever its roughness, metal, half metal or none.

// S and W, the mean over the view. By the roughness, not alpha.
float2 MaterialShineMeans(float roughness) {
  const float r = roughness;
  return float2(1.f + r * (-0.00089f + r * (0.01938f + r * (-0.39023f + r * (-2.90581f + r * (4.24539f + r * -1.55876f))))),
                0.04745f + r * (0.01333f + r * (-0.10274f + r * (-0.74968f + r * (2.25638f + r * (-2.1912f + r * 0.72941f))))));
}

// All the light that the part without metal sends back as shine at one angle; `shares`: S and W there.
float MaterialShineAll(float f0, float f90, float2 shares) {
  return (f0 * (shares.x - shares.y) + f90 * shares.y) * (1.f + f0 * (1.f / max(shares.x, 1e-3f) - 1.f));
}

// What that leaves for the matte light, the view's half; the light's half: 1 - MaterialShineAll at its own cosine.
float MaterialLeftView(float f0, float f90, float roughness, float2 shares) {
  return (1.f - MaterialShineAll(f0, f90, shares)) / max(1.f - MaterialShineAll(f0, f90, MaterialShineMeans(roughness)), 1e-4f);
}

static const float MATERIAL_DIELECTRIC = 0.04f;

float MaterialBrightness(float3 colour) { return sqrt(0.299f * colour.r * colour.r + 0.587f * colour.g * colour.g + 0.114f * colour.b * colour.b); }

// The share of metal, from the brightness of the matte colour (what the shine leaves of it) and of F0: Donut's SolveMetalness
// [NV: scene_material.hlsli:88-117; from glTF's examples, MIT, Copyright (c) 2016-2017 Gary Hsu].
float MaterialMetalness(float bright_matte, float bright_specular) {
  float metalness = 0.f;
  if (bright_specular >= MATERIAL_DIELECTRIC) {
    const float b = bright_matte / (1.f - MATERIAL_DIELECTRIC) + bright_specular - 2.f * MATERIAL_DIELECTRIC;
    const float root = max(b * b - 4.f * MATERIAL_DIELECTRIC * (MATERIAL_DIELECTRIC - bright_specular), 0.f);
    metalness = clamp((sqrt(root) - b) / (2.f * MATERIAL_DIELECTRIC), 0.f, 1.f);
  }
  return metalness;
}

// The two parts' F0 x F0, each by its share: what the many bounces of a half metal take, not the square of its mixed F0. An F0 under
// MATERIAL_DIELECTRIC stays as it is. [OURS OP-649: the share of metal is solved from the game's two colours, by Donut's rule; NVIDIA's surface
// brings its own.]
float3 MaterialF0Square(float bright_matte, float3 f0) {
  const float metal = MaterialMetalness(bright_matte, MaterialBrightness(f0));
  const float3 base = saturate((f0 - MATERIAL_DIELECTRIC * (1.f - metal)) / max(metal, 1e-6f));
  return (metal > 0.f) ? lerp(MATERIAL_DIELECTRIC * MATERIAL_DIELECTRIC, base * base, metal) : f0 * f0;
}

// How much of the lobe's light its single bounce loses, over what it keeps; 0 without the table (S 0): the factor is 1.
float MaterialLost(float s) { return (s > 0.f) ? (1.f / max(s, 1e-3f) - 1.f) : 0.f; }

// The shine's Fresnel x its many bounces, `cosine`: view and facet.
float3 MaterialShineOwn(float3 f0, float3 f0_square, float lost, float cosine) {
  const float far = saturate(50.f * f0.g);
  const float rise = pow(max(1.f - cosine, 0.f), 5.f);
  return f0 + (far - f0) * rise + lost * (f0_square + (far * f0 - f0_square) * rise);
}

// How a surface with a shine shares the light at one view, made once a view: the part without metal's F0 (the largest colour's, at most
// MATERIAL_DIELECTRIC) and its far end, what its shine leaves for the matte light (the view's half), and the shine's many bounces.
struct MaterialSplit {
  float f0;
  float f90;
  float left;
  float lost;
  float3 f0_square;
};
// `shares`: S and W at the view, in the shine's own frame. `bright_matte`: MaterialMetalness'.
MaterialSplit MaterialSplitOf(float bright_matte, float3 f0, float roughness, float2 shares) {
  MaterialSplit split;
  split.f0 = min(max(f0.r, max(f0.g, f0.b)), MATERIAL_DIELECTRIC);
  split.f90 = saturate(50.f * f0.g);
  split.left = MaterialLeftView(split.f0, split.f90, roughness, shares);
  split.lost = MaterialLost(shares.x);
  split.f0_square = MaterialF0Square(bright_matte, f0);
  return split;
}
// The form of the matte light beside a shine, a word for test builds: 0 this one; 1 RTX Remix's; 2 the one before (the plain sum at a first
// surface, Frostbite's at a hit). The shine is the same in all three.
#if !defined(MATTE_FORM)
#define MATTE_FORM 0
#endif
// Of the matte light from the front, over Lambert's. `shares` at the light's cosine about the matte light's own normal.
#if MATTE_FORM == 0
float3 MaterialMatteFront(MaterialSplit split, float2 shares, float3 colour, float alpha, float3 normal, float3 view, float3 light) {
  return split.left * (1.f - MaterialShineAll(split.f0, split.f90, shares));
}
#elif MATTE_FORM == 1
// [NV: dxvk-remix src/dxvk/shaders/rtx/utility/brdf.slangh:174-199 evalHammonDiffuse, MIT; Hammon 2017]. Her roughness here is alpha.
float3 MaterialMatteFront(MaterialSplit split, float2 shares, float3 colour, float alpha, float3 normal, float3 view, float3 light) {
  const float n_dot_h = dot(normal, normalize(view + light));
  const float facing = 0.5f + 0.5f * dot(light, view);
  const float rough_part = (n_dot_h > 1e-6f) ? facing * (0.9f - 0.4f * facing) * ((0.5f + n_dot_h) / n_dot_h) : 0.f;
  const float smooth_part = 1.05f * (1.f - pow(1.f - saturate(dot(normal, light)), 5.f)) * (1.f - pow(1.f - saturate(dot(normal, view)), 5.f));
  return lerp(smooth_part, rough_part, alpha) + colour * (3.14159265f * 0.1159f * alpha);
}
#else
float3 MaterialMatteFront(MaterialSplit split, float2 shares, float3 colour, float alpha, float3 normal, float3 view, float3 light) { return 1.f; }
#endif
// Of the light that comes through from behind: what the part without metal does not mirror at the view, never by the mixed F0 of a half metal
// [NV: vk_gltf_renderer bsdf.h.slang:453-454, :651-655].
float MaterialMatteBehind(MaterialSplit split, float n_dot_v) {
#if MATTE_FORM == 0
  return 1.f - (split.f0 + (split.f90 - split.f0) * pow(max(1.f - n_dot_v, 0.f), 5.f));
#else
  return 1.f;
#endif
}
// The game's matte colour has the shine's F0 taken off already, as the colour of glTF's older material; what is left is counted here, so that
// goes back in [NV: Donut scene_material.hlsli:88-117]. A hit's colour has it back from MaterialConvert.
#if MATTE_FORM == 2
float MaterialMatteWhole(MaterialSplit split) { return 1.f; }
#else
float MaterialMatteWhole(MaterialSplit split) { return 1.f / (1.f - split.f0); }
#endif

// f x n.l by that share. MaterialShine's lobe, written out in both: one function for the two moves the hybrid's kernels.
float3 MaterialShineSplit(float3 view, float3 light, float alpha, float3 f0, MaterialSplit split) {
  if (min(view.z, light.z) < MATERIAL_SHINE_LEAST_COSINE) return 0.f;
  const float3 facet = normalize(view + light);
  const float masked = 1.f / (1.f + MaterialMasking(alpha, view.z) + MaterialMasking(alpha, light.z));
  return MaterialShineOwn(f0, split.f0_square, split.lost, dot(view, facet)) * (MaterialFacets(alpha, facet.z) * masked * 0.25f / view.z);
}

#endif  // defined(__hlsl_dx_compiler) || defined(SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HLSLI_)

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
