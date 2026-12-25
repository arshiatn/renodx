/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a mirror shows over the mirror's own guides, for Ray Reconstruction: on each pixel with this frame's record (rt_pt_psr.hlsli) the
// motion, the normal, the roughness and the two colours of the surface seen in it. The depth stays the mirror's.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/App/SceneRenderer.cpp:1645-1668 (which inputs), Shaders/DLSSRRInputFormattingPass.hlsl
// :19-20 (the two colours, unpacked, linear).
// A pixel's mark, the add-on's normals' alpha: -2 what was drawn over the surface since (glass, smoke, ropes), -1 water, 0 and above a
// surface of the game's G-buffer. Only the last shows the paths' record.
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
  if (seen_motion.w != stamp || mark < 0.f) return;
  const float4 seen_normal = psr_normal[pixel];
  motion[pixel] = seen_motion.xy;
  normals[pixel] = float4(seen_normal.xyz, mark);
  roughness[pixel] = seen_normal.w;
  diffuse_albedo[pixel] = Colour(psr_albedo[pixel]);
  specular_albedo[pixel] = Colour(psr_specular[pixel]);
}
