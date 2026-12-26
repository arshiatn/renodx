/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): what NRD reads beside the trace's light (light_bounce_nrd_trace; light_bounce_nrd.hpp), a texel of the
// trace's grid each: its surface's view depth, world normal and material, and where it was last frame. The surface is the prepared
// geometry's, its block's top-left pixel, the one the trace left from.
#pragma warning(disable : 3557)  // light_bounce_geometry.hlsli LoadGeometry at level 0: its loop runs 0 times (/WX here)
#include "../light_bounce.hlsli"
#include "../light_bounce_geometry.hlsli"
#include "../material_id.hlsli"
#define MOTION_WITH_DEPTH
#include "../motion.hlsli"
#include "./light_bounce_nrd.hlsli"
#include "NRD.hlsli"

Texture2D<uint2> t_object_motion : register(t0);  // object_motion.hpp Targets
Texture2D<float3> t_drawn_motion : register(t1);
Texture2D<float> t_drawn_depth : register(t2);
Texture2D<uint2> t_stencil : register(t3);  // material_id.hpp Stencil (the game's MSAA: none, id 0)
RWTexture2D<float> view_z : register(u0);             // IN_VIEWZ, R32_FLOAT
RWTexture2D<float4> normal_roughness : register(u1);  // IN_NORMAL_ROUGHNESS, R10G10B10A2_UNORM
RWTexture2D<float4> motion : register(u2);            // IN_MV, R16G16B16A16_FLOAT

// frame_history::HistoryCameras: both frames' from this frame's eye, without the jitter; the inverse as the depth was drawn, with it.
cbuffer guides : register(b13) {
  float4x4 g_view_projection : packoffset(c0);
  float4x4 g_previous_view_projection : packoffset(c4);
  float4x4 g_inverse_view_projection : packoffset(c8);
  uint g_screen_motion : packoffset(c12.x);  // 0: nothing moved on its own (or no cameras): NRD follows the camera by its matrices
  uint g_motion_depth : packoffset(c12.y);   // 1: t_drawn_motion has the view depth's change in z
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float depth = asfloat(t_prepared_geometry.Load(int3(id.xy, 0)).x);
  const BounceGeometry texel = LoadGeometry(int2(id.xy), 0u, 0u);
  const float distance = length(texel.position);
  motion[id.xy] = 0.f;
  // The trace's own test, and the sky (Attila's depth buffer is cleared to 1), whose light NRD must not take in.
  if (depth == 1.f || !(distance > 1e-3f && distance < 1e5f)) {
    view_z[id.xy] = SKY_VIEW_Z;
    normal_roughness[id.xy] = NRD_FrontEnd_PackNormalAndRoughness(float3(0.f, 1.f, 0.f), 1.f, 0.f);
    return;
  }
  const int2 pixel = int2(id.xy * (uint)LB.scale);
  view_z[id.xy] = abs(texel.position.z);
  normal_roughness[id.xy] =
      NRD_FrontEnd_PackNormalAndRoughness(normalize(mul(texel.normal, (float3x3)inv_view)), 1.f, MaterialId(t_stencil.Load(int3(pixel, 0)).g));
  [branch]
  if (g_screen_motion != 0u) {
    // As bitmask_ssao.hlsli AoAccumulateAt: the camera's (behind the last one: 0, as NVIDIA's), or the surface's own where that is known.
    const float2 uv = (float2(pixel) + 0.5f + g_vpos_texel_offset) * g_viewport_dimensions.zw;
    const float4 homogeneous = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), g_inverse_view_projection);
    const float4 place = float4(homogeneous.xyz / homogeneous.w, 1.f);
    precise float4 now = mul(place, g_view_projection);
    precise float4 before = mul(place, g_previous_view_projection);
    precise float2 moved = 0.f;
    if (before.w > 0.f) moved = (before.xy / before.w - now.xy / now.w) * float2(0.5f, -0.5f) * g_viewport_dimensions.xy;
    // z: the view depth last frame less this one's [NV: NRD README.md:442; NRD-Sample RaytracingShared.hlsli GetMotion].
    precise float further = before.w - now.w;
    float3 own;
    if (ObjectMotionAt(t_object_motion, t_drawn_motion, t_drawn_depth, pixel, depth, own) == MOTION_KNOWN) {
      moved = own.xy;
      further = own.z;
    }
    if (g_motion_depth == 0u || !isfinite(further)) further = 0.f;
    // In texels: Nrd11::Run's `screen_motion`.
    motion[id.xy] = float4(all(isfinite(moved)) ? (moved / LB.scale) : 0.f, clamp(further, -MOTION_LARGEST, MOTION_LARGEST), 0.f);
  }
}
