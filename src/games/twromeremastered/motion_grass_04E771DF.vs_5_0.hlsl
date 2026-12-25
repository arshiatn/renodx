/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of the game's grass depth shader 0x04E771DF (unit_motion.hpp). The blade in the game's own steps, once; the wind's part of
// them twice, with this frame's wind and with last frame's [NV: Godot scene_forward_clustered.glsl:792-827, the vertex program again
// with last frame's time and wind]. The steps are written from the shader's listing by a script: registers r0-r8.
// Without `precise`, as in the game: its colour pass meets this depth with EQUAL from another program too.
#define MOTION_PRECISE
#include "./motion_common.hlsli"
#include "./motion_grass.hlsli"

float3 Swayed(uint4 r0, uint4 r1, uint4 r2, uint4 r3, uint4 r4, uint4 r5, uint4 r6, uint4 r7, uint4 r8, float4 wind[5])
{
  r1.xy = asuint(wind[1].xy * float2(0.100000f, 0.100000f));
  r2.zw = (float2(0.000000f, 0.000000f) != wind[3].zw) ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(0u, 0u);
  r3.w = asuint(dot(asfloat(r6.xz), float2(25.9796009f, 156.466003f)));
  r3.w = asuint(sin(asfloat(r3.w)));
  r3.w = asuint(asfloat(r3.w) * 43758.546875f);
  r3.w = asuint(frac(asfloat(r3.w)));
  r3.w = asuint(asfloat(r3.w) + wind[3].x);
  r3.w = asuint(asfloat(r3.w) * 6.28318548f);
  { const float angle = asfloat(r3.w); r4.x = asuint(sin(angle)); r8.x = asuint(cos(angle)); }
  r4.x = asuint(asfloat(r4.x) * wind[3].z);
  r4.z = asuint(asfloat(r8.x) * wind[3].z);
  r4.xy = asuint(asfloat(r4.xz) * float2(0.500000f, 0.500000f));
  r4.xy = r2.zz & r4.xy;
  r4.zw = asuint(asfloat(r6.xz) * wind[4].yy);
  r4.zw = asuint(asfloat(r4.zw) * float2(0.100000f, 0.100000f) + -wind[1].zw);
  r4.zw = asuint(asfloat(r4.zw) * float2(6.28318548f, 6.28318548f));
  r4.zw = asuint(sin(asfloat(r4.zw)));
  r2.z = asuint(asfloat(r4.w) + asfloat(r4.z));
  r3.w = asuint(asfloat(r2.z) * asfloat(r2.z));
  r2.z = asuint(asfloat(r2.z) * asfloat(r3.w));
  r2.z = asuint(asfloat(r2.z) * 0.125000f);
  r4.zw = asuint(asfloat(r1.xy) * asfloat(r2.zz));
  r4.zw = asuint(asfloat(r4.zw) * wind[3].ww);
  r2.zw = r2.ww & r4.zw;
  r1.xy = asuint(asfloat(r1.xy) * wind[4].xx + asfloat(r4.xy));
  r4.xz = asuint(asfloat(r2.zw) + asfloat(r1.xy));
  r4.y = asuint(1.000000f);
  r1.x = asuint(dot(asfloat(r4.xyz), asfloat(r4.xyz)));
  r1.x = asuint(rsqrt(asfloat(r1.x)));
  r4.xyz = asuint(asfloat(r1.xxx) * asfloat(r4.xyz));
  r1.x = asuint(asfloat(r0.w) * asfloat(r4.y));
  r1.y = (r1.z != 2u) ? 0xFFFFFFFFu : 0u;
  r2.z = asuint(-asfloat(r0.z) * 0.700000f + 0.900000f);
  r2.w = asuint(asfloat(r1.x) * asfloat(r2.z));
  r0.z = asuint(asfloat(r0.z) * 0.700000f + 0.100000f);
  r0.z = asuint(asfloat(r1.x) * asfloat(r0.z));
  r7.xyz = asuint(asfloat(r7.xyz) * asfloat(r0.zzz));
  r5.xyz = asuint(asfloat(r2.www) * asfloat(r5.xyz) + asfloat(r7.xyz));
  r0.z = asuint(asfloat(r0.w) * asfloat(r2.z));
  r4.xz = asuint(asfloat(r4.xz) * asfloat(r0.zz));
  r4.y = 0u;
  r4.xyz = asuint(asfloat(r4.xyz) + asfloat(r5.xyz));
  r4.xyz = (r1.yyy != 0u) ? uint3(0u, 0u, 0u) : r4.xyz;
  r4.xyz = asuint(asfloat(r4.xyz) + asfloat(r6.xyz));
  return asfloat(r4.xyz);
}

MotionVertex main(uint v0 : SV_VertexID, uint v1 : TEXCOORD0, uint v2 : TEXCOORD1)
{
  uint4 r0 = 0u, r1 = 0u, r2 = 0u, r3 = 0u, r4 = 0u, r5 = 0u, r6 = 0u, r7 = 0u, r8 = 0u;
  MotionVertex vertex = (MotionVertex)0;
  r0.x = v0 / 3u;
  r0.y = v2 >> 16u;
  r0.z = (r0.x < r0.y) ? 0xFFFFFFFFu : 0u;
  if (r0.z != 0u) {
    r0.z = r0.x + v1;
    r0.z = t_t0[r0.z];
    r0.w = r0.z & 255u;
    r1.xy = (r0.zz >> uint2(8u, 16u)) & ((1u << uint2(8u, 8u)) - 1u);
    r0.z = r0.z >> 24u;
    r2.x = asuint(float(r0.w));
    r2.yz = asuint(float2(r1.xy));
    r1.xyz = asuint(asfloat(r2.xyz) * float3(0.03125f, 0.03125f, 0.0245436728f));
    r0.xy = asuint(float2(r0.xy));
    r2.xy = asuint(asfloat(r2.xy) * float2(0.03125f, 0.03125f) + asfloat(r0.xx));
    r0.w = asuint(dot(asfloat(r2.xx), float2(25.9796009f, 156.466003f)));
    r0.w = asuint(sin(asfloat(r0.w)));
    r0.w = asuint(asfloat(r0.w) * 43758.546875f);
    r3.x = asuint(frac(asfloat(r0.w)));
    r0.w = asuint(dot(asfloat(r2.yy), float2(25.9796009f, 156.466003f)));
    r0.w = asuint(sin(asfloat(r0.w)));
    r0.w = asuint(asfloat(r0.w) * 43758.546875f);
    r3.y = asuint(frac(asfloat(r0.w)));
    r0.w = asuint(g_grass[2].w + g_grass[2].w);
    r2.xy = asuint(asfloat(r3.xy) * asfloat(r0.ww) + -g_grass[2].ww);
    r3.xyz = t_t2[r0.z].rows[0].xyz;
    r4.xyz = t_t2[r0.z].rows[1].xyz;
    r0.z = v2 & 255u;
    r0.w = (v2 >> 8u) & ((1u << 8u) - 1u);
    r5.xy = asuint(float2(r0.zw));
    r0.zw = asuint(asfloat(r5.xy) * float2(8.000000f, 8.000000f) + asfloat(r1.xy));
    r0.zw = asuint(asfloat(r2.xy) + asfloat(r0.zw));
    r1.xy = asuint(asfloat(r0.zw) + float2(-1024.000000f, -1024.000000f));
    r0.x = asuint(asfloat(r0.x) / asfloat(r0.y));
    r0.x = asuint(min(asfloat(r0.x), 1.000000f));
    r2.xy = asuint(asfloat(r1.xy) + -g_grass[0].xz);
    r0.y = asuint(dot(asfloat(r2.xy), asfloat(r2.xy)));
    r0.y = asuint(sqrt(asfloat(r0.y)));
    r0.y = asuint(asfloat(r0.y) / g_grass[0].w);
    r1.w = (g_grass[2].y == 1.000000f) ? 0xFFFFFFFFu : 0u;
    r2.x = asuint(asfloat(r0.y) * asfloat(r0.y));
    r2.y = asuint(asfloat(r2.x) * g_grass[2].x);
    r2.z = asuint(log2(g_grass[2].y));
    r2.w = asuint(asfloat(r2.z) * g_grass[2].x);
    r2.w = asuint(exp2(asfloat(r2.w)));
    r2.w = asuint(asfloat(r2.w) + -1.000000f);
    r2.x = asuint(asfloat(r2.x) * asfloat(r2.w) + 1.000000f);
    r2.x = asuint(log2(asfloat(r2.x)));
    r2.xz = asuint(asfloat(r2.xz) * float2(0.693147182f, 0.693147182f));
    r2.x = asuint(asfloat(r2.x) / asfloat(r2.z));
    r1.w = (r1.w != 0u) ? r2.y : r2.x;
    r2.x = asuint(floor(asfloat(r1.w)));
    r2.y = asuint(asfloat(r2.x) + g_grass[2].z);
    r2.y = asuint(exp2(asfloat(r2.y)));
    r2.y = asuint(1.000000f / asfloat(r2.y));
    r0.zw = asuint(asfloat(r0.zw) * float2(0.500000f, 0.500000f) + float2(-0.500000f, -0.500000f));
    r2.zw = uint2(asfloat(r0.zw));
    r5.xy = asuint(float2(r2.zw));
    r2.zw = r2.zw + uint2(1u, 1u);
    r2.zw = asuint(float2(r2.zw));
    r3.w = asuint(asfloat(r5.y) * 1024.000000f + asfloat(r5.x));
    r3.w = uint(asfloat(r3.w));
    r3.w = t_t1[r3.w];
    r4.w = r3.w & 255u;
    r3.w = (r3.w >> 8u) & ((1u << 8u) - 1u);
    r5.z = asuint(asfloat(r5.y) * 1024.000000f + asfloat(r2.z));
    r5.z = uint(asfloat(r5.z));
    r5.z = t_t1[r5.z];
    r5.w = r5.z & 255u;
    r5.z = (r5.z >> 8u) & ((1u << 8u) - 1u);
    r6.x = asuint(asfloat(r2.w) * 1024.000000f + asfloat(r5.x));
    r6.x = uint(asfloat(r6.x));
    r6.x = t_t1[r6.x];
    r6.y = r6.x & 255u;
    r6.x = (r6.x >> 8u) & ((1u << 8u) - 1u);
    r2.z = asuint(asfloat(r2.w) * 1024.000000f + asfloat(r2.z));
    r2.z = uint(asfloat(r2.z));
    r2.z = t_t1[r2.z];
    r2.w = r2.z & 255u;
    r2.z = (r2.z >> 8u) & ((1u << 8u) - 1u);
    r0.zw = asuint(asfloat(r0.zw) + -asfloat(r5.xy));
    r4.w = asuint(float(r4.w));
    r4.w = asuint(asfloat(r4.w) * 0.125000f);
    r5.xy = asuint(-asfloat(r0.zw) + float2(1.000000f, 1.000000f));
    r4.w = asuint(asfloat(r4.w) * asfloat(r5.x));
    r5.w = asuint(float(r5.w));
    r5.w = asuint(asfloat(r0.z) * asfloat(r5.w));
    r5.w = asuint(asfloat(r5.y) * asfloat(r5.w));
    r5.w = asuint(asfloat(r5.w) * 0.125000f);
    r4.w = asuint(asfloat(r4.w) * asfloat(r5.y) + asfloat(r5.w));
    r5.w = asuint(float(r6.y));
    r5.w = asuint(asfloat(r5.x) * asfloat(r5.w));
    r5.w = asuint(asfloat(r0.w) * asfloat(r5.w));
    r4.w = asuint(asfloat(r5.w) * 0.125000f + asfloat(r4.w));
    r2.zw = asuint(float2(r2.zw));
    r2.w = asuint(asfloat(r0.z) * asfloat(r2.w));
    r2.w = asuint(asfloat(r0.w) * asfloat(r2.w));
    r2.w = asuint(asfloat(r2.w) * 0.125000f + asfloat(r4.w));
    r3.w = asuint(float(r3.w));
    r3.w = asuint(asfloat(r5.x) * asfloat(r3.w));
    r4.w = asuint(float(r5.z));
    r4.w = asuint(asfloat(r0.z) * asfloat(r4.w));
    r4.w = asuint(asfloat(r5.y) * asfloat(r4.w));
    r3.w = asuint(asfloat(r3.w) * asfloat(r5.y) + asfloat(r4.w));
    r4.w = asuint(float(r6.x));
    r4.w = asuint(asfloat(r5.x) * asfloat(r4.w));
    r3.w = asuint(asfloat(r4.w) * asfloat(r0.w) + asfloat(r3.w));
    r0.z = asuint(asfloat(r0.z) * asfloat(r2.z));
    r0.z = asuint(asfloat(r0.z) * asfloat(r0.w) + asfloat(r3.w));
    r0.w = asuint(asfloat(r2.w) * g_grass[3].y);
    r2.z = Width(t_t5);
    r2.z = asuint(float(r2.z));
    r2.z = asuint(asfloat(r2.z) + asfloat(r2.z));
    r2.z = asuint(1.000000f / asfloat(r2.z));
    r2.z = asuint(asfloat(r2.z) + 0.500000f);
    r2.zw = asuint(asfloat(r1.xy) * float2(0.00048828125f, 0.00048828125f) + asfloat(r2.zz));
    r5.xz = asuint(t_t5.SampleLevel(s1, asfloat(r2.zw), 0.000000f).xy);
    r2.z = asuint(dot(asfloat(r5.xz), asfloat(r5.xz)));
    r2.z = asuint(min(asfloat(r2.z), 1.000000f));
    r2.z = asuint(-asfloat(r2.z) + 1.000000f);
    r5.y = asuint(sqrt(asfloat(r2.z)));
    // The blade's axes as products, not step by step: so the compiler keeps the order of the lengths' sums, on which the depth's
    // last bit hangs (the listing's position is the game's in every step: test/tw_romer_motion/position_sums.py).
    float2 turn;
    sincos(asfloat(r1.z), turn.x, turn.y);
    const float3 across = normalize(cross(asfloat(r5.xyz), normalize(float3(turn.y, 0.f, turn.x))));
    r7.xyz = asuint(normalize(cross(asfloat(r5.xyz), across)));
    r1.z = v0 % 3u;
    r6.xyzw = asuint(asfloat(r4.yyzz) * across.xzxz);
    r2.zw = asuint(-asfloat(r6.xy) * asfloat(r0.ww) + asfloat(r1.xy));
    r3.w = (r1.z == 1u) ? 0xFFFFFFFFu : 0u;
    r1.xy = asuint(asfloat(r6.xy) * asfloat(r0.ww) + asfloat(r1.xy));
    r4.yz = asuint(asfloat(r4.yy) * asfloat(r6.zw));
    r4.yz = asuint(asfloat(r0.ww) * asfloat(r4.yz));
    r4.yz = asuint(asfloat(r4.yz) * float2(2.000000f, 2.000000f) + asfloat(r2.zw));
    r1.xy = (r3.ww != 0u) ? r1.xy : r4.yz;
    r6.xz = (r1.zz != 0u) ? r1.xy : r2.zw;
    r1.x = Width(t_t6);
    r1.x = asuint(float(r1.x));
    r1.x = asuint(asfloat(r1.x) + asfloat(r1.x));
    r1.x = asuint(1.000000f / asfloat(r1.x));
    r1.x = asuint(asfloat(r1.x) + 0.500000f);
    r1.xy = asuint(asfloat(r6.xz) * float2(0.00048828125f, 0.00048828125f) + asfloat(r1.xx));
    r6.y = asuint(t_t6.SampleLevel(s1, asfloat(r1.xy), 0.000000f).x);
    r0.w = asuint(asfloat(r0.w) * asfloat(r4.x));
    float3 last_place = Swayed(r0, r1, r2, r3, r4, r5, r6, r7, r8, g_last_grass);
    r4.xyz = asuint(Swayed(r0, r1, r2, r3, r4, r5, r6, r7, r8, g_grass));
    const float3 place = asfloat(r4.xyz);
    if (SameWind()) last_place = place;
    r5.xyzw = asuint(asfloat(r4.yyyy) * g_camera_rows[9].xyzw);
    r5.xyzw = asuint(g_camera_rows[8].xyzw * asfloat(r4.xxxx) + asfloat(r5.xyzw));
    r4.xyzw = asuint(g_camera_rows[10].xyzw * asfloat(r4.zzzz) + asfloat(r5.xyzw));
    r3.xyzw = asuint(asfloat(r4.xyzw) + g_camera_rows[11].xyzw);
    vertex = MotionOut(asfloat(r3), float4(place, 1.f), float4(last_place, 1.f));
  }
  return vertex;
}
