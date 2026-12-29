/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a mirror shows over the mirror's own guides, for Ray Reconstruction: on each pixel with this frame's record (rt_pt_psr.hlsli) the
// motion, the normal, the roughness and the two colours of the surface seen in it. The depth stays the mirror's.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/App/SceneRenderer.cpp:1645-1668 (which inputs), Shaders/DLSSRRInputFormattingPass.hlsl
// :19-20 (the two colours, unpacked, linear).
// A pixel's mark, the add-on's normals' alpha: -2 what was drawn over the surface since (glass, smoke, what fades), -1 water, 0 and above a
// surface of the game's G-buffer. The last shows the paths' record.
// Water with its own record of this frame (minus the stamp, rt_pt_water.hlsl) keeps its motion, normal, depth and hit distance: what it
// mirrors joins the two colours and the roughness as one layer more, by the light each layer brings.
// src: spec:rtxpt@303b408:Rtxpt/ProcessingPasses/DenoisingGuidesBaker.hlsl:366-452 (the weights :392-408, a sky without colours :415-437).
// The guides hold two of its layers, the water W and its bed B (aa_rr_guides.cs_5_0.hlsl): (1 - b) W + b B with b = (0.2 T + 0.01) / 0.27,
// T the bed's light through the water. The third, M, takes the share F of the water's 0.2 (1 - T): all three weigh 0.28.
// A sky in the water (1 in the record's motion.y) has no layer's colours; its light, without noise, is mixed into the matte colour of the
// three's sum: the root of what ReinhardMax leaves of it stands in the albedo's place.
// src: DenoisingGuidesBaker.hlsl:354-357, :475-479 (MIX_STABLE_RADIANCE, on as shipped).
// A solid mirror that shows the sky alone (2 there, rt_pt_psr.hlsli PT_PSR_SOLID_SKY) has no other layer: no colours, no roughness, and that light in
// the matte colour (a sky's layer is left out :428-429, the mix :475-479). Normal, motion and depth stay the mirror's.
#include "../rr_specular.hlsli"

Texture2D<float4> psr_motion : register(t0);
Texture2D<float4> psr_normal : register(t1);
Texture2D<uint> psr_albedo : register(t2);
Texture2D<uint> psr_specular : register(t3);
RWTexture2D<float2> motion : register(u0);
RWTexture2D<float4> normals : register(u1);
RWTexture2D<unorm float> roughness : register(u2);
// Without `unorm`: the two colour guides are R8G8B8A8_UNORM or R11G11B10_FLOAT.
RWTexture2D<float4> diffuse_albedo : register(u3);
RWTexture2D<float4> specular_albedo : register(u4);

cbuffer Frame : register(b0) {
  float stamp;  // rt_pt_psr.hlsli PT_PSR_STAMP
  uint2 size;
};

float4 Colour(uint packed) { return float4(float3(packed & 2047u, (packed >> 11) & 2047u, packed >> 22) / float3(2047.f, 2047.f, 1023.f), 1.f); }

[RootSignature("RootConstants(num32BitConstants=3, b0), DescriptorTable(SRV(t0, numDescriptors=4), UAV(u0, numDescriptors=5))")]
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= size)) return;
  const float4 seen_motion = psr_motion[pixel];
  const float mark = normals[pixel].w;
  const float4 seen_normal = psr_normal[pixel];
#if !defined(MUTANT_SOLID_SKY_LEFT)  // tests only: the mirror keeps its own guides
  if (seen_motion.w == -stamp && seen_motion.y == 2.f) {
    if (mark < 0.f) return;
    const float3 stable = Colour(psr_albedo[pixel]).rgb;
    const float mean = dot(stable, 1.f / 3.f);
    diffuse_albedo[pixel] = float4(RrDiffuseAlbedo(lerp(stable, (float3)0.5f, 0.2f) * (mean / (sqrt(mean) + 1e-7f)), 0.f), 1.f);
    specular_albedo[pixel] = float4((float3)0.f, 1.f);
    roughness[pixel] = 0.f;
    return;
  }
#endif
  if (seen_motion.w == -stamp && mark == -1.f) {
    const float share = seen_motion.x;
    const bool sky = seen_motion.y != 0.f;
#if defined(MUTANT_WATER_KEPT)
    const float taken = 0.f;  // tests only: the water keeps the share its mirrored layer takes
#else
    const float taken = 0.2f * share;
#endif
    const float brought = 0.2f * share + 0.01f;
    // The water's own as aa_rr_guides.cs_5_0.hlsl gave it: a river's waves (1 + theirs in the record's motion.z), else without Softer Water.
#if defined(MUTANT_WATER_WAVES_SMOOTH)
    const float water_roughness = 0.0300061f;  // tests only: near water's for the waves too
#else
    const float water_roughness = (seen_motion.z != 0.f) ? (seen_motion.z - 1.f) : 0.0300061f;
#endif
#if defined(MUTANT_WATER_COLOURS_TURNED)
    const float3 mirrored_diffuse = Colour(psr_specular[pixel]).rgb;  // tests only: the two planes taken for each other
    const float3 mirrored_specular = Colour(psr_albedo[pixel]).rgb;
#else
    const float3 mirrored_diffuse = sky ? (float3)0.f : Colour(psr_albedo[pixel]).rgb;
    const float3 mirrored_specular = Colour(psr_specular[pixel]).rgb;
#endif
    float3 diffuse = (0.27f * diffuse_albedo[pixel].rgb + brought * mirrored_diffuse) / 0.28f;
    if (sky) {
      const float3 stable = Colour(psr_albedo[pixel]).rgb;
      const float mean = dot(stable, 1.f / 3.f);
#if defined(MUTANT_WATER_SKY_FIRST)
      diffuse = diffuse_albedo[pixel].rgb;  // tests only: mixed in before the three's sum
#endif
      diffuse = lerp(diffuse, lerp(stable, (float3)0.5f, 0.2f), mean / (dot(diffuse, 1.f / 3.f) + sqrt(mean) + 1e-7f));
#if defined(MUTANT_WATER_SKY_FIRST)
      diffuse *= 0.27f / 0.28f;
#endif
    }
    diffuse_albedo[pixel] = float4(max(diffuse, 0.f), 1.f);
    specular_albedo[pixel] = float4(max((0.27f * specular_albedo[pixel].rgb - taken * seen_normal.rgb + brought * mirrored_specular) / 0.28f, 0.f), 1.f);
    roughness[pixel] = max((0.27f * roughness[pixel] - taken * water_roughness + brought * seen_normal.w) / 0.28f, 0.f);
    return;
  }
  if (seen_motion.w != stamp || mark < 0.f) return;
  motion[pixel] = seen_motion.xy;
  normals[pixel] = float4(seen_normal.xyz, mark);
  roughness[pixel] = seen_normal.w;
  // Never both 0 [NV: RTXPT 303b408 DenoisingGuidesBaker.hlsl:492-495].
  const float3 shine = Colour(psr_specular[pixel]).rgb;
#if defined(MUTANT_PSR_NO_FLOOR)
  diffuse_albedo[pixel] = Colour(psr_albedo[pixel]);  // tests only
#else
  diffuse_albedo[pixel] = float4(RrDiffuseAlbedo(Colour(psr_albedo[pixel]).rgb, shine), 1.f);
#endif
  specular_albedo[pixel] = float4(shine, 1.f);
}
