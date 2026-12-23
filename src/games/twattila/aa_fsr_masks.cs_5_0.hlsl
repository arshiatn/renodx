/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// FSR's transparency and composition mask (u0) and reactive mask (u1) for what is see-through [REF: AMD's FSR 3.1 plugin for
// Unreal, PostProcessFFX_FSR3CreateReactiveMask.usf :96-97, :168-211 (MIT, Copyright (c) 2023-2024 Advanced Micro Devices,
// Inc.; 4.1.2's is the same), with the defaults its code ships (FFXFSR3Settings.cpp): ReactiveMaskTranslucencyBias 1,
// ReactiveHistoryTranslucencyBias 0.5, both luminance biases 0, ReactiveMaskPreDOFTranslucencyScale 0.8 (its guide's table
// says 1), ReactiveMaskPreDOFTranslucencyMax 0 (length)]. Its fade towards
// ReactiveMaskTranslucencyMaxDistance takes a see-through sky dome out: here the sky is in both pictures, so it is off (0), as
// AMD's plugin guide asks for a solid sky. Its reflection and roughness share is left out: not see-through things.
#include "./aa.hlsli"

Texture2D<float4> t_scene : register(t0);     // the lit scene with everything in it
Texture2D<float4> t_before : register(t1);    // without what is see-through (anti_aliasing.hpp ColorBefore); unbound: 0
Texture2D<float> t_share_left : register(t2);  // the share of the scene the particles leave (1: none drawn)
Texture2D<float> t_exposure : register(t3);   // the tone mapper's scale, 1x1 (exposure.cs_5_0.hlsl): Unreal's scene is pre-exposed
RWTexture2D<float> t_rw_composition : register(u0);
RWTexture2D<float> t_rw_reactive : register(u1);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  if (any(int2(pixel) >= int2(g_aa_metrics.zw))) return;
  const int3 texel = int3(pixel, 0);
  uint2 size;  // 0: no picture before
  t_before.GetDimensions(size.x, size.y);
  float left = t_share_left.Load(texel);
  if (size.x != 0u) {
    const float exposure = t_exposure.Load(int3(0, 0, 0));
    const float3 delta = abs(saturate(t_scene.Load(texel).rgb * exposure) - saturate(t_before.Load(texel).rgb * exposure));
    left = min(left, 1.f - 0.8f * saturate(length(delta)));
  }
  t_rw_composition[pixel] = 1.f - left;
  t_rw_reactive[pixel] = 0.5f * (1.f - left);
}
