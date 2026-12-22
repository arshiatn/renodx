/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The pixels whose Softer Away from the Caster read a marked pixel: the shipped sss_soft_pcss.cs_5_0.hlsl (fxc /I its
// folder) with its penumbra and occlusion reads also reading t5's marks there (bit 1: that penumbra may differ run to run,
// bit 2: that occlusion may), the pass's own steps on the GPU from the values it reads, so every tap where the pass puts
// it; u1 gets the bits its taps found. tw_d3d11_replay's SoftReach (Bend's penumbra race pixels, R-621).
Texture2D<uint> t_reach_marks : register(t5);
RWTexture2D<uint> t_rw_reach : register(u1);

static uint g_reach = 0u;

float ReachRead(float value, int2 pixel, uint bit)
{
  g_reach |= t_reach_marks[pixel] & bit;
  return value;
}

#define SSS_SOFT_PENUMBRA(pixel) ReachRead(t_sss_penumbra[pixel], pixel, 1u)
#define SSS_SOFT_OCCLUSION(pixel) ReachRead(t_sss_occlusion[pixel], pixel, 2u)
#include "sss_soft_pcss.cs_5_0.hlsl"

[numthreads(8, 8, 1)]
void reach(uint2 pixel : SV_DispatchThreadID)
{
  const int2 size = int2(g_sss_render_size);
  if (any(int2(pixel) >= size)) return;
  const SssSoftReceiver receiver = SssSoftReceiverAt(int2(pixel));
  SssSoftOcclusion(receiver, size, max(SssSoftRadius(receiver, size, g_sss_soft_radius), g_sss_softness));
  t_rw_reach[pixel] = g_reach;
}
