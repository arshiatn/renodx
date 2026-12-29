/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Particle Resolution's small cards marked (particle_layer.hpp, stencil 1): the lit particles' draw once more with this shader in the
// place of theirs, at the render's size. It keeps the pixels of the cards the layer leaves out (particle_small.hlsli) that hold
// something by the game's own rule (shaders/vfx00_0xACE33D5D, up to its discard) [OURS OP-646: four of five pixels of a card are empty,
// and at each mark all the particles are drawn again]. Its own slots: one shader for the 13 builds, whose pictures and constants stand at
// two places.
// NOT [earlydepthstencil], which vfx00 has: the stencil would be written before the discards, for each card's whole quad.
#include "./particle_small.hlsli"

cbuffer cb_vfx_emitter_constants_common : register(b9) {
  uint4 behaviour_mask[512] : packoffset(c0);
}
cbuffer cb_vfx_emitter_constants_ps : register(b10) {
  float4 ps_alpha_crush_params[512] : packoffset(c2560);
}
SamplerState s_pictures : register(s12);
Texture2DArray<float4> t_pictures : register(t50);

void main(
  float4 v0 : SV_POSITION0,
  float4 v1 : COLOR0,
  nointerpolation uint4 v2 : TEXCOORD0,
  float2 v3 : TEXCOORD1,
  float2 w3 : LOCAL_POS0,
  float4 v4 : TEXCOORD2,
  float4 v5 : TEXCOORD3,
  float4 v6 : TEXCOORD4,
  float3 v7 : TEXCOORD5,
  float3 v8 : TEXCOORD6
  )
{
  const uint4 behaviour = behaviour_mask[v2.x];
  const bool pictured = (behaviour.x & 0x20000u) != 0u;
  const float2 across = ddx_coarse(v3);
  const float2 down = ddy_coarse(v3);
  const float card_level = ParticleCardLevel(v3, t_pictures);
  if (pictured && !(card_level > PL.small_level)) discard;

  float4 base = v1;
  float3 added = 0.f;
  if (pictured) {
    // Its two cells mixed; the colour past the opacity is added light.
    const float4 cell = t_pictures.SampleGrad(s_pictures, float3(v3, behaviour.y), across, down);
    const float4 next_cell = t_pictures.SampleGrad(s_pictures, float3(v8.xy, behaviour.y), across, down);
    const float4 picture = v8.z * (next_cell - cell) + cell;
    base = float4(min(picture.rgb, picture.a) * v1.rgb, picture.a) * v1.a;
    added = v1.rgb * v1.a * saturate(picture.rgb - picture.a);
  }
  if ((behaviour.x & 0x400000u) != 0u) {
    // The alpha crush: an opacity cut that moves over the particle's life, from y to a random share of its end.
    const float4 crush = ps_alpha_crush_params[v2.x];
    const float2 noise = frac(float2(3276.f, 4099.f) * v7.x);
    const float end = (crush.y == crush.z) ? noise.x * (max(crush.y, 1.f - crush.w) - 1.f) + 1.f
                                           : noise.y * (max(crush.y, crush.z * (1.f - crush.w)) - crush.z) + crush.z;
    const float cut = saturate((v4.w - crush.y) / max(0.001f, end - crush.y));
    float left = saturate(base.a - cut) / (1.001f - cut);
    if ((uint)crush.x != 0u && left < cut) left = 0.f;
    if (base.a != 0.f) base.rgb *= left / base.a;
    base.a = left;
  }
  if (all(float4(base.rgb + added, base.a) < 0.02f)) discard;
}
