/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): what a puff lets through between the edges of a layer's two slices, multiplied
// into them, as smoke_map_splat: the game's own picture of it (vfx00 0xACE33D5D: opacity x mix(this cell, the next).a, cut to 1
// by the blend), its shade growing evenly along the light's way through a sphere.
Texture2DArray<float4> pictures : register(t0);  // the game's g_tex_diffuse
SamplerState linear_clamp : register(s0);

float2 main(float4 position : SV_Position, float4 picture : TEXCOORD0, nointerpolation float3 opacity : TEXCOORD1,
            float2 across : TEXCOORD2, nointerpolation float3 edges : TEXCOORD3) : SV_Target
{
  const float drawn = lerp(pictures.Sample(linear_clamp, float3(picture.xy, opacity.z)).a, pictures.Sample(linear_clamp, float3(picture.zw, opacity.z)).a, opacity.y);
  const float alpha = (opacity.z < 0.f) ? 1.f : drawn;
  if (opacity.x <= 0.f) return 0.f;
  if (opacity.x * alpha <= 0.f) discard;  // most of a picture is empty
  const float half_chord = sqrt(max(1.f - dot(across, across), 1e-4f));
  const float3 light = 1.f - saturate(opacity.x * alpha) * saturate((edges + half_chord) / (2.f * half_chord));
  return light.yz / max(light.xy, 1.f / 65535.f);
}
