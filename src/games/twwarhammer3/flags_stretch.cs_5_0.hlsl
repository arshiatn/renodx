/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The G-buffer's flags of a picture that is whole at the display's size (taa_dlss.hpp WholePicture): theirs lie in the texture's
// top-left at the render size, here stretched, nearest [NV: DLSS Programming Guide 310.9.16 3.1.1, "nearest upsampling of gbuffer data
// for post processing shaders that require it"].
Texture2D<float4> t_flags : register(t0);
RWTexture2D<unorm float4> u_flags : register(u0);
cbuffer stretch : register(b0) {
  float2 g_share;  // the render size over the display's
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  u_flags[id.xy] = t_flags[int2((float2(id.xy) + 0.5f) * g_share)];
}
