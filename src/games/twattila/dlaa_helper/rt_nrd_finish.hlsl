/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's NRD's denoised outputs (nrd_d3d12.hpp) into the shared textures the addon reads, on NRD's root signature: what
// the denoiser keeps as its history stays its own, encoded; NRD does not write the sky. NRD_FINISH_SUN (SIGMA_SHADOW_
// TRANSLUCENCY; SIGMA_BackEnd_UnpackShadow is the square) into the visibility: the translucency channel alone, as NVIDIA's
// rule (NRD.hlsli:1026-1031; NRD-Sample Composition.cs.hlsl:58-63, SIGMA_TRANSLUCENCY 1 reads .yzw only). The front packs
// the rays' lit share as the translucency (rt_nrd_front.hlsl:128, as NRD-Sample TraceOpaque.cs.hlsl:677-692), so the
// earlier lerp(y, 1, x) counted the lit share twice (2v - v^2: R-1850, sigk 12-12 +37 / 255 in the penumbra) into the
// visibility. NRD_FINISH_AMBIENT (REBLUR's occlusion) into the ambient. NRD_FINISH_BOUNCE (REBLUR) into the bounce's rgb,
// its w (the texel's distance from the camera, 0 the sky) kept; the positions' where the paths ran on a checkerboard (light_packed).
// NRD_FINISH_REFLECT (REBLUR, on the light x the share that
// met) back to the light of what met into the reflection's rgb (0 where nothing met), its a (the share, the helper's
// filter's; 2: a light with its material, which its front divided out and this multiplies in again) kept. NRD_FINISH_REFLECT_OCCLUSION (REBLUR's specular occlusion) into the specular occlusion, 1 where its front
// left the pixel out (the rays' own light stands there). NRD_FINISH_PAIR (REBLUR_DIFFUSE_SPECULAR, R-2412): the matte light
// into the bounce, whose composite puts the pixel's colour and the Strength on, the shine with its colour back into the
// addon's torch light; a frame without paths: both there, finished [NV: RTXDI FullSample CompositingPass.hlsl:98-106]. With the paths' shine in the
// sum (PAIR_PATHS_SHINE) it goes where that came from, the reflections' texture [OURS: the place alone], and the torch light is 0. With NRD_FINISH_PARTS
// too (dlaa_bridge.h RT_DI_PARTS, a frame without paths): the matte light without its colour and the shine with it, each in a texture of its own.
// Build (build.ps1, with NRD's Shaders folder): dxc -T cs_6_5 -D NRD_FINISH_<signal> -Vn RT_NRD_FINISH_<signal>.
#include "NRD.hlsli"

Texture2D<float4> denoised : register(t0);
#if defined(NRD_FINISH_PAIR)
#define TW_POINT_LIGHT_PARTS
#include "./rt_di_store.hlsli"
#include "./rt_nrd_pair.h"
#include "./rt_nrd_pair_colour.hlsli"
Texture2D<float4> denoised_shine : register(t1);
Texture2D<float> view_z : register(t2);
Texture2D<uint4> light_surface : register(t3);  // this frame's: read with PAIR_TORCHES
Texture2D<float4> positions : register(t4);     // w the distance from the camera
#if defined(NRD_FINISH_PARTS)
RWTexture2D<float4> torch_matte : register(u0);  // the addon's rt_di_light[0]
RWTexture2D<float4> torch_shine : register(u1);  // the addon's rt_di_light[1]
#else
RWTexture2D<float4> bounce : register(u0);
RWTexture2D<float4> torch_light : register(u1);  // the addon's rt_di_light[0]
Texture2D<unorm float4> specular_f0_guide : register(t5);  // as the front's, with PAIR_PATHS_SHINE
RWTexture2D<float4> reflection : register(u2);             // written with PAIR_PATHS_SHINE: the shine, 2 (it has its colour: RT_REFLECTION_MATERIAL)
// With PAIR_MIRRORS, as the front left them.
Texture2D<float4> mirrored_motion : register(t6);
Texture2D<uint> seen_matte_colour : register(t7);
Texture2D<uint> seen_shine_colour : register(t8);
#endif
cbuffer Pair : register(b0, space1) {  // NRD's root signature, as rt_nrd_finish_sh.hlsl's
  uint2 pair_size;
  float one_over_strength;
  uint pair_flags;  // PAIR_*
};
static const float SKY_VIEW_Z = 1.0e7f;  // rt_nrd_front.hlsl's

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= pair_size)) return;
#if defined(NRD_FINISH_PARTS)
  float3 matte = 0.f;
  float3 shine = 0.f;
  if (view_z[id.xy] < SKY_VIEW_Z) {
    const TwPointLightSurface surface = DiLightSurface(light_surface[id.xy], positions[id.xy].xyz);
    // As below: a pixel of neither light model has none.
    if (surface.model == TW_POINT_LIGHT_SLM || surface.model == TW_POINT_LIGHT_SKIN) {
      matte = REBLUR_BackEnd_UnpackRadiance(denoised[id.xy]).rgb;
      shine = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * TwPointLightShineColour(surface);
    }
  }
  const bool r11g11b10 = (pair_flags & PAIR_R11G11B10) != 0u;
  torch_matte[id.xy] = float4(DiRounded(DiKept(matte), r11g11b10), 0.f);
  torch_shine[id.xy] = float4(DiRounded(DiKept(shine), r11g11b10), 0.f);
#else
  const bool torches = (pair_flags & PAIR_TORCHES) != 0u;
  if (view_z[id.xy] >= SKY_VIEW_Z) {
    if (torches) torch_light[id.xy] = 0.f;  // the sky's `reflection` is the first pass's (rt_pt_initial.hlsl)
    return;
  }
  const float3 matte = REBLUR_BackEnd_UnpackRadiance(denoised[id.xy]).rgb;
  TwPointLightSurface surface = (TwPointLightSurface)0;
  if (torches) surface = DiLightSurface(light_surface[id.xy], positions[id.xy].xyz);
  if ((pair_flags & PAIR_MIRRORS) != 0u && mirrored_motion[id.xy].w == PAIR_MIRRORED) {
    // Both parts of what a mirror shows, finished; the bounce would get the mirror's own colour and the Strength, so nothing there.
    const float3 seen = (matte * PairSeenColour(seen_matte_colour[id.xy])) + (REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * PairSeenColour(seen_shine_colour[id.xy]));
    reflection[id.xy] = float4(DiRounded(DiKept(seen), false), 2.f);
    bounce[id.xy] = float4(0.f, 0.f, 0.f, bounce[id.xy].w);
    if (torches) torch_light[id.xy] = 0.f;
    return;
  }
  if ((pair_flags & PAIR_PATHS_SHINE) != 0u) {
    const float3 shine = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * PairShineColour(torches, surface, specular_f0_guide[id.xy].rgb);
    reflection[id.xy] = float4(DiRounded(DiKept(shine), false), 2.f);
    if (torches) torch_light[id.xy] = 0.f;
  } else if (torches) {
    float3 light = 0.f;
    // [OURS: 0 at a pixel of neither light model, which the game's torches skip: the blur leaves its neighbours' light there.]
    if (surface.model == TW_POINT_LIGHT_SLM || surface.model == TW_POINT_LIGHT_SKIN) {
      light = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * TwPointLightShineColour(surface);
      if ((pair_flags & PAIR_PATHS) == 0u) light += matte * TwPointLightMatteColour(surface);
    }
    torch_light[id.xy] = float4(DiRounded(DiKept(light), (pair_flags & PAIR_R11G11B10) != 0u), 0.f);
  }
  if ((pair_flags & PAIR_PATHS) != 0u) {
    // [OURS] The w: the texel's distance from the camera, 0 where no path was traced or the pixel has no base colour; the
    // composite leaves such a texel out, and the torches' matte light with it, so with torches it gets the pixel's.
    const float before = bounce[id.xy].w;
    bounce[id.xy] = float4(matte * one_over_strength, (before == 0.f && (pair_flags & PAIR_TORCHES) != 0u) ? positions[id.xy].w : before);
  }
#endif
}
#else
// CONTROL_REFLECT_OLD_FINISH (tests): NRD's light on them too, what an older frame left there.
#if (defined(NRD_FINISH_REFLECT) && !defined(CONTROL_REFLECT_OLD_FINISH)) || defined(NRD_FINISH_REFLECT_OCCLUSION)
#define NRD_FINISH_VIEW_Z  // the pixels left out are the front's: the sky, and those without a ray (their own values stay)
#endif
#if defined(NRD_FINISH_VIEW_Z)
// SUN and AMBIENT (R-876; RENODX_TW_TEST_NRD_OLD_FINISH: the positions variant): the sky from the front's view depth
// (R32F; its sky SKY_VIEW_Z, rt_nrd_front.hlsl) instead of the RGBA32F positions, the same pixels.
Texture2D<float> view_z : register(t1);
static const float SKY_VIEW_Z = 1.0e7f;  // rt_nrd_front.hlsl's
#else
Texture2D<float4> positions : register(t1);
#endif
#if defined(NRD_FINISH_SUN)
RWTexture2D<unorm float> written : register(u0);
RWTexture2D<unorm float4> tint : register(u1);  // Coloured Shadows' filter, 1 - the colour; a null view without it, but for the late surfaces
#elif defined(NRD_FINISH_AMBIENT)
RWTexture2D<unorm float> written : register(u0);
#elif defined(NRD_FINISH_REFLECT_OCCLUSION)
RWTexture2D<float> written : register(u0);  // R16_FLOAT (rt_path.hlsli specular_open)
#else
RWTexture2D<float4> written : register(u0);
#endif
#if defined(NRD_FINISH_REFLECT)
#include "./rt_nrd_normal.hlsli"
#include "./rt_lobe_material.hlsli"
Texture2D<float4> positions : register(t2);
Texture2D<float4> guide_normals : register(t3);  // as the front read them, behind rt_reflect_normal.cs
Texture2D<float> guide_roughness : register(t4);
Texture2D<unorm float4> specular_f0_guide : register(t5);
cbuffer FinishReflect : register(b0, space1) {  // NRD's root signature, as rt_nrd_finish_sh.hlsl's
  float3 camera;
  uint lobe;  // 1: the roughness guide holds the lobe's (LIGHTS_LOBE_GUIDE); 2: Squared Lobe (PATH_SQUARED_LOBE)
};
#endif
#if defined(NRD_FINISH_BOUNCE)
cbuffer Finish : register(b0, space1) {  // NRD's root signature, as rt_nrd_finish_sh.hlsl's
  // 1: the paths ran on a checkerboard (at one texel a render pixel alone: rt_d3d12.hpp bounce_field), so their light and distances lie at
  // (x >> 1, y), not at their pixels. 2: and REBLUR refused the frame: `denoised` is its input, which lies so too, stretched over the
  // picture [NV: RTXDI FullSample fdbd9b3 CompositingPass.hlsl:67-73].
  uint light_packed;
};
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#if defined(NRD_FINISH_BOUNCE)
  const float camera_distance = (light_packed != 0u) ? positions[id.xy].w : written[id.xy].w;
  if (camera_distance <= 0.f) {
    if (light_packed != 0u) written[id.xy] = 0.f;  // a traced pixel's light lay here
    return;
  }
  written[id.xy] = float4(REBLUR_BackEnd_UnpackRadiance(denoised[uint2((light_packed == 2u) ? (id.x >> 1u) : id.x, id.y)]).rgb, camera_distance);
#else
#if defined(NRD_FINISH_VIEW_Z)
  if (view_z[id.xy] >= SKY_VIEW_Z) {
#else
  if (positions[id.xy].w <= 0.f) {
#endif
#if defined(NRD_FINISH_REFLECT)
    return;
#else
    written[id.xy] = 1.f;
    return;
#endif
  }
#if defined(NRD_FINISH_SUN)
  const float4 shadow = SIGMA_BackEnd_UnpackShadow(denoised[id.xy]);  // NRD.hlsli:1026-1031: x shadow, yzw translucency
  // The addon multiplies the sun by the visibility and by 1 - tint: together the denoised light, colour and all.
  const float brightest = max(shadow.y, max(shadow.z, shadow.w));
  written[id.xy] = brightest;
  // No light: no filter, as rt_sun_pixel.hlsli leaves it (some of the game's lights read the colour without the shadow).
  // Alpha stays the trace's: the share cloth lets through (rt_sun_pixel.hlsli), or on late surfaces late_combine.ps_5_0.hlsl's "traced".
  tint[id.xy] = float4((brightest > 0.f) ? 1.f - shadow.yzw / brightest : 0.f, tint[id.xy].a);
#elif defined(NRD_FINISH_AMBIENT) || defined(NRD_FINISH_REFLECT_OCCLUSION)
  // The denoised mean of 2 t / (t + f) read out as t / (t + f), a miss 1.
  // [OURS OP-243: NVIDIA's is saturate(2 t / (t + f)) (README.md:942), 1 already where half the rays met something at f: 0.882
  // on night1 against the rays' exact open share 0.737; this 0.763, the form before 8f54396 0.777. "Of course you can choose
  // any AO formula" (NRD's author, issue #100 no. 126).] NRD_AO_SATURATE (tests; the maintainer's picture pair): NVIDIA's.
#if defined(NRD_AO_SATURATE)
  written[id.xy] = REBLUR_BackEnd_UnpackOcclusion(denoised[id.xy].x);
#else
  written[id.xy] = REBLUR_BackEnd_UnpackOcclusion(0.5f * denoised[id.xy].x);
#endif
#elif defined(NRD_FINISH_REFLECT)
  // [OURS] Share 0 (no ray met): REBLUR's blur still leaves the neighbours' light there and the divide made it x 1000 (the
  // fp16 store clamps it at 65504, D3D11.3 functional spec 3.2.2: never INF / NaN, but a bright value nothing should read).
  // Every composite weights the rgb by the share (rt_reflection.hlsli RtReflection), so 0 is what it adds there. NRD's own
  // remodulation has no such case: it keeps its factors off 0 (NRD.hlsli NRD_MaterialFactors).
  const float share = written[id.xy].a;
  float3 light = (share > 0.f) ? (REBLUR_BackEnd_UnpackRadiance(denoised[id.xy]).rgb / max(min(share, 1.f), 1e-3f)) : 0.f;
  if (share > 1.75f) {  // 2: with its material (the split's share reads up to 1.63)
    const bool squared_lobe = (lobe & 2u) != 0u;
    const float alpha = ReflectAlphaOf(ReflectRoughnessOf(saturate(guide_roughness[id.xy]), (lobe & 1u) != 0u, squared_lobe), squared_lobe);
    light *= NrdReflectionFactor(guide_normals[id.xy].xyz, camera - positions[id.xy].xyz, LobeF0(specular_f0_guide[id.xy].rgb), alpha);
  }
  written[id.xy] = float4(light, share);
#endif
#endif
}
#endif
