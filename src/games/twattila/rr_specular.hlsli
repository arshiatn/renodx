/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Binding-free shading terms shared by the add-ons' Ray Reconstruction guides (fxc, cs_5_0) and the helper's rays (dxc,
// dlaa_helper/rt_camera.hlsli): one source for each formula.
#ifndef SRC_GAMES_TWATTILA_RR_SPECULAR_HLSLI_
#define SRC_GAMES_TWATTILA_RR_SPECULAR_HLSLI_

// Squared Lobe: under this alpha (linear roughness 0.04) a reflection is a mirror, one ray, and above it no lobe is made wider
// [NV: RTXPT BxDF.hlsli:52-54, :741-742, :824].
static const float MIRROR_ALPHA = 0.0016f;

// The other lobe, as wide as the game's own highlight: its alpha at gloss 1 (a scale, no limit), and the G-buffer's roughness its
// mirrors end at [OURS OP-082: a lobe of the game's width has no limit of NVIDIA's; one ray in place of alpha 0.0064 to 0.0071].
// src: reference suite E5 (a mirror is one exact ray): REF_REFLECT traces the same mirrors (rt_reference.cs_6_5.hlsl), so a
// compare cannot see this.
static const float LEAST_REFLECT_ALPHA = 0.0064f;
static const float MIRROR_ROUGHNESS = 0.05f;

// Whether a reflection of `roughness` (ReflectAlphaOf's) is traced as a mirror; the roughness guides hold 0 there.
bool ReflectsAsMirror(float roughness, bool squared_lobe) {
  return squared_lobe ? (roughness * roughness < MIRROR_ALPHA) : (roughness < MIRROR_ROUGHNESS);
}

// The roughness of the gloss in Attila's G-buffer (channel 1's w): 1 - the gloss as its texture stores it [NV: RTXPT
// PathTracerSurfaceBridgeDonut.hlsli:115, the texture's alpha, which no view decodes]. The game reads its gloss maps' red
// through an sRGB view and writes it on as it comes, so it is encoded again here. The width is near the game's own
// reflections: its sun reads the environment cube at level (1 - w) x 8. Never for a game whose sun takes 1 - w itself as the
// roughness (Warhammer I, II and III, Troy, Pharaoh, Shogun 2). A w that comes from no map (the ground's table, a vertex
// colour, blood, rain) goes the same way: the game's lights read every w alike.
float GlossRoughness(float gloss) {
  const float value = saturate(gloss);
  return 1.f - ((value <= 0.0031308f) ? (12.92f * value) : (1.055f * pow(value, 1.f / 2.4f) - 0.055f));
}

// ReflectAlphaOf's and ReflectsAsMirror's input for the gloss of Attila's G-buffer.
float GlossReflectRoughness(float gloss, bool squared_lobe) {
  return squared_lobe ? GlossRoughness(gloss) : saturate(1.f - gloss);
}

// A reflection's GGX alpha by the G-buffer's roughness. By default that is 1 - w, and the lobe GGX as wide as the game's own
// lights' highlight on it (a Gaussian whose share within 0.5 degrees is w^2); with `squared_lobe` (Squared Lobe) it is
// GlossRoughness (another game's G-buffer: its own roughness), and alpha its square. The helper's
// reflections' rays, NRD's guide (rt_nrd_front.hlsl) and Ray Reconstruction's roughness guide (aa_rr_guides) all.
// The fit: alpha = the standard deviation (radians) of the game's highlight over the reflection's angle: 0.95 to 1.05 of it at
// gloss 0.25 to 0.8, 1.19 at 0.9, 1.35 at 0.95. Equal widths at half the height would be 0.915 of it.
// The gloss of 0.25 in it is where the reflections' rays once ended, no width: a guide for a picture without those rays is GlossRoughness (rt_scene.hpp Configure).
float ReflectAlphaOf(float roughness, bool squared_lobe) {
  if (squared_lobe) return max(roughness * roughness, MIRROR_ALPHA);
  const float gloss = 1.f - roughness;
  return LEAST_REFLECT_ALPHA / max(gloss * gloss, 0.0625f);
}

// The linear roughness of the highlight Attila's own torches make (tw_point_light.hlsli), for whoever cleans that light: NRD's pair
// (rt_nrd_front.hlsl) and Ray Reconstruction (aa_rr_guides). Never for another game's: Rome II's bell is twice as wide (0xEB8E5349).
// The game's highlights lie round the mirrored direction. Skin's is Phong's. The other is a bell over the angle,
// lobe_sigma = 0.00696 / (gloss^2 + 0.004) radians wide (its own numbers: half a degree x sqrt(2 / pi), its disk's share at gloss 0):
// Phong's of exponent 1 / lobe_sigma^2 [REF: Wang et al., "All-Frequency Rendering of Dynamic, Spatially-Varying Reflectance", 2009,
// supplement: Blinn-Phong's sharpness is n, that of exp(-(x / m)^2) is 2 / m^2; NRD's spherical Gaussians are of the same source].
// Four times the exponent round the half vector [REF: Fisher and Woo, "R.E versus N.H Specular Highlights", Graphics Gems IV, 1994,
// pages 388 to 400], as a linear roughness [NV: Donut brdf.hlsli:33-36 SpecPowerToRoughness gives alpha]. Not ReflectAlphaOf's width:
// that one ends at gloss 0.25, for the reflections' rays, and nearly all of a battle lies below it, by day and by night.
float GameShineRoughness(float gloss, bool skin) {
  const float narrowness = (gloss * gloss + 0.004f) / 0.00696f;
  const float exponent = skin ? (63.f * gloss + 1.6f) : (narrowness * narrowness);
  return sqrt(sqrt(2.f / (4.f * exponent + 2.f)));
}

// Attila's roughness guide: the traced lobe's linear roughness, 0 for a mirror.
float ReflectGuideRoughness(float roughness, bool squared_lobe) {
  return ReflectsAsMirror(roughness, squared_lobe) ? 0.f : sqrt(ReflectAlphaOf(roughness, squared_lobe));
}

// The G-buffer roughness (ReflectAlphaOf's input) a roughness guide's value stands for. `lobe_guide`: the guide holds the
// traced lobe's linear roughness, Ray Reconstruction's unit (Attila's aa_rr_guides since 3989d8a89: sqrt(ReflectAlphaOf),
// 0 for a mirror), so ReflectAlphaOf's inverse; else (the other games' guides) the G-buffer roughness itself.
// Squared Lobe's inverse is the value itself. src: DLSS-RR programming guide 3.4.4 (the guide is the surface's linear
// roughness) and its appendix's alpha = fRoughness^2 (EnvBRDFApprox2); NRD README (IN_NORMAL_ROUGHNESS, "NRD requires
// linear roughness"): ReflectAlphaOf(ReflectRoughnessOf(g)) = g^2 for every opaque lobe guide (default lobe 0.0842-0.32),
// so the traced lobe is Ray Reconstruction's and NRD's own reading of the guide.
// [OURS: below the lobes' least linear roughness a value is kept as written, the guide's own, not a lobe's: a mirror's 0
// and water's raw roughness (aa_rr_guides and Rome II's rt_water_surface); as a lobe's linear roughness (alpha = g^2)
// Softer Water's 0.06 (R8 15) would trace alpha 0.0035 and lose its 3 x 3 filter. rt_scene.hpp asserts
// WATER_SOFT_ROUGHNESS stays below.]
float ReflectRoughnessOf(float guide, bool lobe_guide, bool squared_lobe) {
  const float least_linear = sqrt(LEAST_REFLECT_ALPHA);
  if (!lobe_guide || squared_lobe || guide < least_linear) return guide;
  // The default lobe's alpha is LEAST_REFLECT_ALPHA / gloss^2 (gloss at least 0.25): gloss = least_linear / guide.
  // [OURS: at least MIRROR_ROUGHNESS: the guide wrote no lobe below it, and its 8 bits round that lobe's 0.0842 down to
  // 21 / 255, which would invert to 0.029, a mirror.]
  return max(1.f - least_linear / guide, MIRROR_ROUGHNESS);
}

// Ray Reconstruction's specular hit distance of a pixel no reflection ray left this frame, by its reflection's linear
// roughness (Attila's guide; the helper's: the lobe's): 0, no reflection [NV: vk_gltf_renderer
// pathtrace_functions.h.slang:93 "0=no reflection, 65504=sky reflection"; NRD-Sample TraceOpaque.cs.hlsl:557, a path that
// did not begin with a specular ray], also where every draw of the helper's fell below the horizon; but
// 65504 (dlaa_bridge.h RR_SKY_HIT_DISTANCE) for the sky [NV: DLSS-RR Integration
// Guide 310.9.16 3.4.9; TraceOpaque.cs.hlsl:417-418] and for what is smooth: the game shows its environment cube there, a
// picture of the sky [OURS OP-240: NVIDIA's programs trace every smooth pixel, so none names a cube's]. Smooth: below the
// 0.25 from which on RTXPT lets a reflection move with its surface [NV: PathTracer.hlsli:24,
// DenoisingGuidesBaker.hlsl:541-553]. Where a ray or the screen's march went, its writer gives the real length at every
// roughness [NV: NRD-Sample TraceOpaque.cs.hlsl:557, vk_gltf_renderer gltf_pathtrace.slang:553-558, RTX Remix
// composite.comp.slang:1003-1009], 65504 for a miss [NV: gltf_pathtrace.slang:420-425, vk_denoise_dlssrr
// primary_rgen.slang:491-494; Remix alone 0, integrator_indirect.slangh:62, :369-379].
float RrHitDistanceWithoutRay(float roughness) {
  return (roughness < 0.25f) ? 65504.f : 0.f;
}

// Ray Reconstruction's specular albedo: F0 with its Fresnel, pre-integrated at this view and roughness. NVIDIA's DLSS-RR
// integration guide, 3.4.2 and its Appendix "Specular Albedo Calculation" (EnvBRDFApprox2, Ray Tracing Gems chapter 32;
// Streamline's ProgrammingGuideDLSS_RR.md 4.2.1), alpha the roughness guide's square. The shaders'
// own diffuse albedo keeps the bare F0: the game's sun takes it that way.
float3 RrSpecularAlbedo(float3 f0, float linear_roughness, float n_dot_v) {
  const float alpha = linear_roughness * linear_roughness;
  const float cosine = abs(n_dot_v);
  const float4 powers_of_cosine = float4(1.f, cosine, cosine * cosine, cosine * cosine * cosine);
  const float3 powers_of_alpha = float3(1.f, alpha, alpha * alpha * alpha);
  const float2x2 m1 = float2x2(0.99044f, -1.28514f, 1.29678f, -0.755907f);
  const float3x3 m2 = float3x3(1.f, 2.92338f, 59.4188f, 20.3225f, -27.0302f, 222.592f, 121.563f, 626.13f, 316.627f);
  const float2x2 m3 = float2x2(0.0365463f, 3.32707f, 9.0632f, -9.04756f);
  const float3x3 m4 = float3x3(1.f, 3.59685f, -1.36772f, 9.04401f, -16.3174f, 9.22949f, 5.56589f, 19.7886f, -20.2123f);
  const float bias = dot(mul(m1, powers_of_cosine.xy), powers_of_alpha.xy) / dot(mul(m2, powers_of_cosine.xyw), powers_of_alpha);
  const float scale = dot(mul(m3, powers_of_cosine.xy), powers_of_alpha.xy) / dot(mul(m4, powers_of_cosine.xzw), powers_of_alpha);
  // The guide's own rule for a specular reflectance of 0.
  return saturate(f0 * max(scale, 0.f) + max(bias * saturate(f0.g * 50.f), 0.f));
}

// Ray Reconstruction's diffuse albedo guide beside `specular`, its specular albedo guide: never both 0 [NV: RTXPT 303b408
// DenoisingGuidesBaker.hlsl:202, :492-495 "avoid settings both diff and spec albedo guides to 0"]. The guides' R11G11B10_FLOAT
// (dlaa_bridge.hpp, RTXPT's RenderTargets.cpp:186-189 too) holds it; 8 bits stored it as 0. NVIDIA's Godot fork 49a825d has the
// same rule (raytracing_common_inc.glsl:105-116); RTX Remix a437ee8 the opposite one: a diffuse albedo under 0.5 / 255 in every
// channel is 0 there, since values near 0 made Ray Reconstruction take the pixel for a very bright one
// (prepare_ray_reconstruction.comp.slang:294-299).
float3 RrDiffuseAlbedo(float3 diffuse, float3 specular) {
  const float least_albedo = 0.0001f;
  return (dot(diffuse + specular, 1.f / 3.f) < least_albedo) ? diffuse + least_albedo : diffuse;
}

// Ray Reconstruction's diffuse albedo guide where a surface gives off `light` of its own: its diffuse albedo pulled toward the
// brightness it shows [NV: RTXPT 303b408 DenoisingGuidesBaker.hlsl:350-357, :475-480 MIX_STABLE_RADIANCE, "stable radiance comes from
// emitters including sky; it is good to have it as guidance"; ReinhardMax: its PathTracer/Utils/Utils.hlsli:97-102]. `light`: the scene's,
// before the tone mapper, in the unit of Ray Reconstruction's colour, as there (Divinity 2's scene has the exposure in it already;
// Pharaoh's Ray Reconstruction still runs behind its tone mapper: R-2499). Before RrDiffuseAlbedo, as there; the specular albedo is
// not mixed, as there. For Ray Reconstruction alone (dlaa_bridge.h rr_diffuse_albedo): the rays take the surface's own colour.
float3 RrGlowAlbedo(float3 diffuse, float3 light) {
  light = clamp(light, 0.f, 65504.f);  // [NV: RTXPT 303b408 PathTracerHandleHit.hlsli:381]; not a number: 0
  const float brightest = max(1.0e-7f, max(light.r, max(light.g, light.b)));
  const float3 shown = sqrt(light * ((brightest / (brightest + 1.f)) / brightest));
  const float shown_mean = dot(shown, 1.f / 3.f);
  return lerp(diffuse, lerp(shown, 0.5f, 0.2f), shown_mean / (dot(diffuse, 1.f / 3.f) + sqrt(shown_mean) + 1.0e-7f));
}

#endif  // SRC_GAMES_TWATTILA_RR_SPECULAR_HLSLI_
