/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): each trace texel's denoised light (NRD's REBLUR_DIFFUSE_SH outputs, light_bounce_nrd.hpp) and its surface's
// distance from the camera (0: the sky), its world normal and its material, as light_bounce_resolve leaves them: what the next frame's
// Multi-Bounce reads (light_bounce_history.hlsli). NRD's own output cannot stand there: its alpha is the hits' distance.
#pragma warning(disable : 3557)  // light_bounce_geometry.hlsli LoadGeometry at level 0: its loop runs 0 times (/WX here)
#define BOUNCE_OWN_MOTION
#include "../light_bounce.hlsli"
#include "../light_bounce_geometry.hlsli"
#include "../light_bounce_history.hlsli"
#include "./light_bounce_nrd.hlsli"
#include "NRD.hlsli"

Texture2D<float4> t_sh0 : register(t0);     // OUT_DIFF_SH0 (no Run this frame: IN_DIFF_SH0)
Texture2D<float4> t_sh1 : register(t1);     // OUT_DIFF_SH1 (IN_DIFF_SH1)
Texture2D<float> t_view_z : register(t2);   // IN_VIEWZ
Texture2D<uint2> t_stencil : register(t3);  // material_id.hpp Stencil (the game's MSAA: none, id 0)
RWTexture2D<float4> written : register(u0);  // R16G16B16A16_FLOAT, the trace's grid
RWTexture2D<float4> surface : register(u1);  // R10G10B10A2_UNORM, the next frame's t_history_surface

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const int3 texel = int3(id.xy, 0);
  // NRD writes no sky texel: what its outputs hold there is no light of this frame.
  if (t_view_z.Load(texel) >= SKY_VIEW_Z) {
    written[id.xy] = 0.f;
    surface[id.xy] = 0.f;
    return;
  }
  const BounceGeometry geometry = LoadGeometry(texel.xy, 0u, 0u);
  written[id.xy] = float4(NRD_SG_ExtractColor(REBLUR_BackEnd_UnpackSh(t_sh0.Load(texel), t_sh1.Load(texel).xyz)), length(geometry.position));
  const uint stencil = t_stencil.Load(int3(id.xy * (uint)LB.scale, 0)).g;
  surface[id.xy] = BouncePackedSurface(geometry.normal, MaterialId(stencil));
}
