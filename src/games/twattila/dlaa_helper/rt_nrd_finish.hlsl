/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's NRD's denoised outputs (nrd_d3d12.hpp) into the shared textures the addon reads, on NRD's root signature: what
// the denoiser keeps as its history stays its own, encoded; NRD does not write the sky. NRD_FINISH_SUN (SIGMA_SHADOW_
// TRANSLUCENCY; SIGMA_BackEnd_UnpackShadow is the square) into the visibility: the translucency channel alone, as NVIDIA's
// rule (NRD.hlsli:1022-1027; NRD-Sample Composition.cs.hlsl:58-63, SIGMA_TRANSLUCENCY 1 reads .yzw only). The front packs
// the rays' lit share as the translucency (rt_nrd_front.hlsl:128, as NRD-Sample TraceOpaque.cs.hlsl:677-692), so the
// earlier lerp(y, 1, x) counted the lit share twice (2v - v^2: R-1850, sigk 12-12 +37 / 255 in the penumbra) into the
// visibility. NRD_FINISH_AMBIENT (REBLUR's occlusion) into the ambient. NRD_FINISH_BOUNCE (REBLUR) into the bounce's rgb,
// its w (the texel's distance from the camera, 0 the sky) kept. NRD_FINISH_REFLECT (REBLUR, on the light x the share that
// met) back to the light of what met into the reflection's rgb (0 where nothing met), its a (the share, the helper's
// filter's) kept. NRD_FINISH_REFLECT_OCCLUSION (REBLUR's specular occlusion) into the specular occlusion, 1 where its front
// left the pixel out (the rays' own light stands there).
// Build (build.ps1, with NRD's Shaders folder): dxc -T cs_6_5 -D NRD_FINISH_<signal> -Vn RT_NRD_FINISH_<signal>.
#include "NRD.hlsli"

Texture2D<float4> denoised : register(t0);
#if defined(NRD_FINISH_REFLECT_OCCLUSION)
#define NRD_FINISH_VIEW_Z  // the pixels left out are the front's
#endif
#if defined(NRD_FINISH_VIEW_Z)
// SUN and AMBIENT (R-876; RENODX_TW_TEST_NRD_OLD_FINISH: the positions variant): the sky from the front's view depth
// (R32F; its sky SKY_VIEW_Z, rt_nrd_front.hlsl) instead of the RGBA32F positions, the same pixels.
Texture2D<float> view_z : register(t1);
static const float SKY_VIEW_Z = 1.0e7f;  // rt_nrd_front.hlsl's
#else
Texture2D<float4> positions : register(t1);
#endif
#if defined(NRD_FINISH_SUN) || defined(NRD_FINISH_AMBIENT)
RWTexture2D<unorm float> written : register(u0);
#elif defined(NRD_FINISH_REFLECT_OCCLUSION)
RWTexture2D<float> written : register(u0);  // R16_FLOAT (rt_path.hlsli specular_open)
#else
RWTexture2D<float4> written : register(u0);
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#if defined(NRD_FINISH_BOUNCE)
  const float4 before = written[id.xy];
  if (before.w <= 0.f) return;
  written[id.xy] = float4(REBLUR_BackEnd_UnpackRadianceAndNormHitDist(denoised[id.xy]).rgb, before.w);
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
  const float4 shadow = SIGMA_BackEnd_UnpackShadow(denoised[id.xy]);  // NRD.hlsli:1022-1027: x shadow, yzw translucency
  written[id.xy] = shadow.y;
#elif defined(NRD_FINISH_AMBIENT) || defined(NRD_FINISH_REFLECT_OCCLUSION)
  written[id.xy] = denoised[id.xy].x;
#elif defined(NRD_FINISH_REFLECT)
  // [OURS] Share 0 (no ray met): REBLUR's blur still leaves the neighbours' light there and the divide made it x 1000 (the
  // fp16 store clamps it at 65504, D3D11.3 functional spec 3.2.2: never INF / NaN, but a bright value nothing should read).
  // Every composite weights the rgb by the share (rt_reflection.hlsli RtReflection), so 0 is what it adds there. NRD's own
  // remodulation has no such case: it keeps its factors off 0 (NRD.hlsli NRD_MaterialFactors).
  const float share = written[id.xy].a;
  const float3 light =
      (share > 0.f) ? (REBLUR_BackEnd_UnpackRadianceAndNormHitDist(denoised[id.xy]).rgb / max(share, 1e-3f)) : 0.f;
  written[id.xy] = float4(light, share);
#endif
#endif
}
