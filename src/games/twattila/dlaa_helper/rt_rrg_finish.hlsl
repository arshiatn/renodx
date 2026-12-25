/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD FSR Ray Regeneration's outputs (rrg_d3d12.hpp; R-2413) into the shared textures the add-on reads, as rt_nrd_finish.hlsl
// does for NRD. Bindings: rt_rrg_constants.h. Of the outputs rgb or r alone: "A: Preserved" says nothing we could use
// (ffx_denoiser.h). A result that is not finite becomes the noisy value of its pixel. No value written is above a half
// float's largest.
// RRG_TRACE: the sun's visibility and the ambient; the sky 1.
// RRG_BOUNCE: the bounce's rgb, its w (the texel's distance from the camera, 0 the sky) kept. RRG_REFLECT: the light x the
// share that met back to the light of what met, 0 where nothing met, its a (the share; 2: a light with its material, which the
// pack divided out and this multiplies in again) kept; the specular occlusion, 1 at the
// pixels that hold light instead and in the sky. RRG_TORCHES: both lights' rgb, their a kept.
// Build (build.ps1): dxc -T cs_6_5 -E main -O3 -D RRG_<place> -Vn RT_RRG_FINISH_<place>.
#include "./rt_rrg.hlsli"

#if defined(RRG_TRACE)
Texture2D<float> denoised_sun : register(t40);
Texture2D<float> denoised_ambient : register(t41);
Texture2D<float> packed_sun : register(t42);
Texture2D<float> packed_ambient : register(t43);
Texture2D<float> packed_depth : register(t44);
RWTexture2D<unorm float> visibility : register(u0);
RWTexture2D<unorm float> ambient : register(u1);

bool RrgSurface(int2 pixel) { return abs(packed_depth[pixel]) < RRG_FAR; }
#elif defined(RRG_BOUNCE)
Texture2D<float4> denoised_light : register(t40);
Texture2D<float4> packed_light : register(t42);
RWTexture2D<float4> bounce : register(u0);
#elif defined(RRG_REFLECT)
Texture2D<float4> denoised_light : register(t40);
Texture2D<float> denoised_occlusion : register(t41);
Texture2D<float4> packed_light : register(t42);
Texture2D<float> packed_occlusion : register(t43);
Texture2D<float> packed_depth : register(t44);
Texture2D<unorm float4> packed_specular_albedo : register(t45);
Texture2D<float4> packed_normals : register(t46);
RWTexture2D<float4> reflection : register(u0);
RWTexture2D<float> specular_open : register(u1);
#elif defined(RRG_TORCHES)
Texture2D<float4> denoised_diffuse : register(t40);
Texture2D<float4> denoised_specular : register(t41);
Texture2D<float4> packed_diffuse : register(t42);
Texture2D<float4> packed_specular : register(t43);
Texture2D<float> packed_depth : register(t44);
RWTexture2D<float4> diffuse : register(u0);
RWTexture2D<float4> specular : register(u1);
#else
#error "rt_rrg_finish.hlsl: one of RRG_TRACE, RRG_BOUNCE, RRG_REFLECT, RRG_TORCHES"
#endif

float3 Shown(float3 denoised, float3 noisy) { return all(isfinite(denoised)) ? HeldLight(denoised) : noisy; }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= rrg.size)) return;
#if defined(RRG_TRACE)
  if (!RrgSurface(int2(id.xy))) {
    visibility[id.xy] = 1.f;
    ambient[id.xy] = 1.f;
    return;
  }
  const float sun = Shown(denoised_sun[id.xy].xxx, (packed_sun[id.xy] >= RRG_FAR) ? 1.f : 0.f).x;
  visibility[id.xy] = saturate(sun);
  // A checkerboard's pair shares its traced pixel's.
  const uint2 packed_at = uint2(((rrg.flags & RRG_CHECKERBOARD) != 0u) ? (id.x >> 1u) : id.x, id.y);
  ambient[id.xy] = saturate(Shown(denoised_ambient[id.xy].xxx, packed_ambient[packed_at].xxx).x);
#elif defined(RRG_BOUNCE)
  const float camera_distance = bounce[id.xy].w;
  if (!(camera_distance > 0.f)) return;
  bounce[id.xy] = float4(Shown(denoised_light[id.xy].rgb, packed_light[id.xy].rgb), camera_distance);
#elif defined(RRG_REFLECT)
  if (abs(packed_depth[id.xy]) >= RRG_FAR) {
    specular_open[id.xy] = 1.f;
    return;
  }
  const bool holds_light = (rrg.signals & RRG_SIGNAL_INDIRECT_SPECULAR) != 0u
                           && round(packed_normals[id.xy].a * 3.f) != float(RRG_MATERIAL_LIGHT_LEFT_OUT);
  // A pixel left out keeps no light, share 1 or 0 (rt_path.hlsli ReflectPixel: a material that does not shine has 1): AMD's
  // history or blur may still hold some there, as NRD's did (rt_nrd_finish.hlsl).
  const float share = reflection[id.xy].a;
  float3 light = Shown(denoised_light[id.xy].rgb, packed_light[id.xy].rgb);
  if (share > 1.75f) light *= RrgMaterial(packed_specular_albedo[id.xy].rgb);
  reflection[id.xy] = float4((holds_light && share > 0.f) ? min(light / max(min(share, 1.f), 1e-3f), RRG_FAR) : 0.f, share);
  specular_open[id.xy] = holds_light ? 1.f : saturate(Shown(denoised_occlusion[id.xy].xxx, packed_occlusion[id.xy].xxx).x);
#else
  if (abs(packed_depth[id.xy]) >= RRG_FAR) return;
  diffuse[id.xy] = float4(Shown(denoised_diffuse[id.xy].rgb, packed_diffuse[id.xy].rgb), diffuse[id.xy].a);
  specular[id.xy] = float4(Shown(denoised_specular[id.xy].rgb, packed_specular[id.xy].rgb), specular[id.xy].a);
#endif
}
