/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's last pass over Ray Reconstruction's two colour guides, right before it runs: the game's battle fog lies in the
// picture, so it lies over the guides too, with the same opacity. Ray Reconstruction divides the picture by the guide; the
// fog's light over a bare surface's colour "wears the surface texture and blows up on dark albedo" [NV:
// dx12_forest_ray_tracing fog_apply.comp.hlsl:39, :226-254]. Written in place as there (typed unordered access loads: every
// card that runs Ray Reconstruction has them; without them the shader is not made and the guides stay).
// With the row Shine Detail (RTX Remix) alone, before the fog: RTX Remix's roughness factor on the shine guide [NV: dxvk-remix a437ee8
// prepare_ray_reconstruction.comp.slang:87-92, :277-281]. Water has one factor [OURS OP-678: by the pixel's one mixed roughness; RTX Remix lays
// one on each surface by its own and adds them (:281, :291)]. Ray Reconstruction alone may read it so: every other reader has the guide from before.
// cs_5_0 for the add-on (fxc); in a frame whose mirrors the helper paints into the guides, cs_6_0 there, behind them (dlaa_helper/rr_guides.hpp;
// dxc, -D RR_LAST_GUIDES_ROOT).
#include "./rt_battle_fog.hlsli"

Texture2D<float> t_depth : register(t0);  // the final depth
Texture2D<float4> t_sun : register(t1);   // the bridge's rt_sun: this frame's fog; unbound: no fog was drawn, all 0
Texture2D<unorm float> t_roughness : register(t2);  // Ray Reconstruction's roughness guide (linear roughness); unbound: no factor
RWTexture2D<float4> diffuse_albedo : register(u0);  // R11G11B10_FLOAT (dlaa_bridge.hpp)
RWTexture2D<float4> specular_albedo : register(u1);
cbuffer guides_camera : register(b0) {  // anti_aliasing.hpp GuidesCamera
  float4x4 g_inverse_view_projection;
  float3 g_camera_position;
  float g_pixel_angle;  // GuidesCamera::pixel_angle
  float2 g_inverse_render_size;
};

#if defined(RR_LAST_GUIDES_ROOT)
[RootSignature("RootConstants(num32BitConstants=22, b0), DescriptorTable(SRV(t0, numDescriptors=3), UAV(u0, numDescriptors=2))")]
#endif
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  if (any(uv >= 1.f)) return;
  const float depth = t_depth[id.xy];
  const float4 there = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), g_inverse_view_projection);
  const float3 place = there.xyz / there.w;
  const float3 ray = place - g_camera_position;
  // The test arm (RENODX_TW_RR_GRAY_GUIDES), before the fog as there: brighter, and gray where a pixel covers more than a leaf
  // [NV: raytrace_beauty_gi.rgen.hlsl:1256-1289; renderer_settings.hpp:90, :96; raytrace_utils.h:44-47]. Not on the sky.
  if (g_pixel_angle > 0.f && depth < 1.f) {
    diffuse_albedo[id.xy] = float4(lerp(min(diffuse_albedo[id.xy].rgb * 4.f, 1.f), 0.5f,
                                        0.5f * smoothstep(0.02f, 0.15f, length(ray) * g_pixel_angle)), 1.f);
  }
  uint2 roughness_size;
  t_roughness.GetDimensions(roughness_size.x, roughness_size.y);
  const bool factored = roughness_size.x != 0u;
  bool changed = factored;
  float3 shine = specular_albedo[id.xy].rgb;
  // Her constants, and her end at 1: her guide's ten bits hold no more [NV: rtx_resources.cpp:1445], R11G11B10_FLOAT would. The sky's 0 stays.
  // Before the fog [OURS OP-677: no program of NVIDIA has both; RTX Remix takes every dimming out of this guide before the factor (:269-273), the
  // forest scales the finished guide (fog_apply.comp.hlsl:250-253)].
  if (factored) shine = saturate(shine * (0.15f * pow(1.f / (t_roughness[id.xy] + 0.1f), 1.5f)));
  const float4 numbers = t_sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  if (numbers.w == BATTLE_FOG_MARK) {
    // The point the fog's own draw takes: what is drawn after it and writes depth (the alpha overlays: ropes, nets, sail edges,
    // parts of soldiers; the campaign's shroud) has the same fog in its colour, at its own place; the sky's depth is the
    // cleared one, its fog the far plane's.
    const float2 fog = BattleFogOf(t_sun[uint2(BATTLE_FOG_TEXEL, 0)], t_sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)], numbers,
                                   length(ray), length(ray.xz), place.y);
    const float left = 1.f - fog.x;
    if (left < 0.999f) {
      // The factor the fog lays on the light that falls on it. There one colour for all light (fog_common.h:395-397); here the sun's
      // and the torches' light takes the fog's colour, the sky's share takes none (battlefog00): 1, as the sky's own picture has
      // there (raytrace_beauty_gi.rgen.hlsl:910) [OURS OP-331: the weight between the two is the game's own blend; her rule has one
      // colour]. Its floor: hers, one step of her ten bits, which "keeps the divide off exact zero"; R11G11B10_FLOAT holds it.
      const float3 reflectance = clamp(lerp(t_sun[uint2(BATTLE_FOG_TEXEL + 3u, 0)].rgb, 1.f, saturate(2.f * fog.y * numbers.y)),
                                       1.f / 1023.f, 1.f);
      diffuse_albedo[id.xy] = float4(lerp(reflectance, diffuse_albedo[id.xy].rgb, left), 1.f);
      shine *= left;
      changed = true;
    }
  }
  if (changed) specular_albedo[id.xy] = float4(shine, 1.f);
}
