/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of the game's grass depth shader 0x1839A2B1 (unit_motion.hpp). The blade in the game's own steps, once; the wind's part of
// them twice, with this frame's wind and with last frame's [NV: Godot scene_forward_clustered.glsl:792-827, the vertex program again
// with last frame's time and wind]. The steps are written from the shader's listing by a script: registers r0-r9.
// Without `precise`, as in the game: its colour pass meets this depth with EQUAL from another program too.
#define MOTION_PRECISE
#include "./motion_common.hlsli"
#include "./motion_grass.hlsli"

float3 Swayed(uint4 r0, uint4 r1, uint4 r3, uint4 r4, uint4 r5, uint4 r6, uint4 r7, uint4 r8, float4 wind[5])
{
  r1.yz = asuint(wind[1].xy * float2(0.100000f, 0.100000f));
  r3.xy = (float2(0.000000f, 0.000000f) != wind[3].zw) ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(0u, 0u);
  r1.w = asuint(dot(asfloat(r5.xz), float2(25.9796009f, 156.466003f)));
  r1.w = asuint(sin(asfloat(r1.w)));
  r1.w = asuint(asfloat(r1.w) * 43758.546875f);
  r1.w = asuint(frac(asfloat(r1.w)));
  r1.w = asuint(asfloat(r1.w) + wind[3].x);
  r1.w = asuint(asfloat(r1.w) * 6.28318548f);
  { const float angle = asfloat(r1.w); r7.x = asuint(sin(angle)); r8.x = asuint(cos(angle)); }
  r7.x = asuint(asfloat(r7.x) * wind[3].z);
  r7.z = asuint(asfloat(r8.x) * wind[3].z);
  r3.zw = asuint(asfloat(r7.xz) * float2(0.500000f, 0.500000f));
  r3.xz = r3.zw & r3.xx;
  r7.xy = asuint(asfloat(r5.xz) * wind[4].yy);
  r7.xy = asuint(asfloat(r7.xy) * float2(0.100000f, 0.100000f) + -wind[1].zw);
  r7.xy = asuint(asfloat(r7.xy) * float2(6.28318548f, 6.28318548f));
  r7.xy = asuint(sin(asfloat(r7.xy)));
  r1.w = asuint(asfloat(r7.y) + asfloat(r7.x));
  r3.w = asuint(asfloat(r1.w) * asfloat(r1.w));
  r1.w = asuint(asfloat(r1.w) * asfloat(r3.w));
  r1.w = asuint(asfloat(r1.w) * 0.125000f);
  r7.xy = asuint(asfloat(r1.ww) * asfloat(r1.yz));
  r7.xy = asuint(asfloat(r7.xy) * wind[3].ww);
  r3.yw = r3.yy & r7.xy;
  r1.yz = asuint(asfloat(r1.yz) * wind[4].xx + asfloat(r3.xz));
  r3.xz = asuint(asfloat(r3.yw) + asfloat(r1.yz));
  r3.y = asuint(1.000000f);
  r1.y = asuint(dot(asfloat(r3.xyz), asfloat(r3.xyz)));
  r1.y = asuint(rsqrt(asfloat(r1.y)));
  r1.yzw = asuint(asfloat(r1.yyy) * asfloat(r3.xyz));
  r1.z = asuint(asfloat(r1.z) * asfloat(r1.x));
  r3.x = (r0.y != 2u) ? 0xFFFFFFFFu : 0u;
  r3.y = asuint(-asfloat(r0.z) * 0.700000f + 0.900000f);
  r3.z = asuint(asfloat(r1.z) * asfloat(r3.y));
  r0.z = asuint(asfloat(r0.z) * 0.700000f + 0.100000f);
  r0.z = asuint(asfloat(r1.z) * asfloat(r0.z));
  r6.xyz = asuint(asfloat(r6.xyz) * asfloat(r0.zzz));
  r4.xyz = asuint(asfloat(r3.zzz) * asfloat(r4.xyz) + asfloat(r6.xyz));
  r0.z = asuint(asfloat(r1.x) * asfloat(r3.y));
  r1.xz = asuint(asfloat(r1.yw) * asfloat(r0.zz));
  r1.y = 0u;
  r1.xyz = asuint(asfloat(r1.xyz) + asfloat(r4.xyz));
  r1.xyz = (r3.xxx != 0u) ? uint3(0u, 0u, 0u) : r1.xyz;
  r1.xyz = asuint(asfloat(r1.xyz) + asfloat(r5.xyz));
  return asfloat(r1.xyz);
}

MotionVertex main(uint v0 : SV_VertexID, uint v1 : TEXCOORD0, uint v2 : TEXCOORD1)
{
  uint4 r0 = 0u, r1 = 0u, r2 = 0u, r3 = 0u, r4 = 0u, r5 = 0u, r6 = 0u, r7 = 0u, r8 = 0u, r9 = 0u;
  MotionVertex vertex = (MotionVertex)0;
  r0.x = v0 / 3u;
  r0.y = v2 >> 16u;
  r0.z = (r0.x < r0.y) ? 0xFFFFFFFFu : 0u;
  if (r0.z != 0u) {
    r0.z = r0.x + v1;
    r0.z = t_t0[r0.z];
    r0.w = r0.z & 255u;
    r1.x = (r0.z >> 8u) & ((1u << 8u) - 1u);
    r2.x = asuint(float(r0.w));
    r2.y = asuint(float(r1.x));
    r1.xy = asuint(asfloat(r2.xy) * float2(0.03125f, 0.03125f));
    r0.xy = asuint(float2(r0.xy));
    r1.zw = asuint(asfloat(r2.xy) * float2(0.03125f, 0.03125f) + asfloat(r0.xx));
    r0.w = asuint(dot(asfloat(r1.zz), float2(25.9796009f, 156.466003f)));
    r0.w = asuint(sin(asfloat(r0.w)));
    r0.w = asuint(asfloat(r0.w) * 43758.546875f);
    r2.x = asuint(frac(asfloat(r0.w)));
    r0.w = asuint(dot(asfloat(r1.ww), float2(25.9796009f, 156.466003f)));
    r0.w = asuint(sin(asfloat(r0.w)));
    r0.w = asuint(asfloat(r0.w) * 43758.546875f);
    r2.y = asuint(frac(asfloat(r0.w)));
    r0.w = asuint(g_grass[2].w + g_grass[2].w);
    r1.zw = asuint(asfloat(r2.xy) * asfloat(r0.ww) + -g_grass[2].ww);
    r0.w = v2 & 255u;
    r2.x = (v2 >> 8u) & ((1u << 8u) - 1u);
    r3.x = asuint(float(r0.w));
    r3.y = asuint(float(r2.x));
    r1.xy = asuint(asfloat(r3.xy) * float2(8.000000f, 8.000000f) + asfloat(r1.xy));
    r1.xy = asuint(asfloat(r1.zw) + asfloat(r1.xy));
    r1.zw = asuint(asfloat(r1.xy) + float2(-1024.000000f, -1024.000000f));
    r0.x = asuint(asfloat(r0.x) / asfloat(r0.y));
    r0.x = asuint(min(asfloat(r0.x), 1.000000f));
    r0.yw = asuint(asfloat(r1.zw) + -g_grass[0].xz);
    r0.y = asuint(dot(asfloat(r0.yw), asfloat(r0.yw)));
    r0.y = asuint(sqrt(asfloat(r0.y)));
    r0.y = asuint(asfloat(r0.y) / g_grass[0].w);
    r0.w = (g_grass[2].y == 1.000000f) ? 0xFFFFFFFFu : 0u;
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
    r0.w = (r0.w != 0u) ? r2.y : r2.x;
    r2.x = asuint(floor(asfloat(r0.w)));
    r2.y = asuint(asfloat(r2.x) + g_grass[2].z);
    r2.y = asuint(exp2(asfloat(r2.y)));
    r2.y = asuint(1.000000f / asfloat(r2.y));
    r0.y = (1.000000f >= asfloat(r0.y)) ? 0xFFFFFFFFu : 0u;
    r2.y = (asfloat(r2.y) >= asfloat(r0.x)) ? 0xFFFFFFFFu : 0u;
    r0.y = r0.y & r2.y;
    if (r0.y != 0u) {
      r0.y = (r0.z >> 16u) & ((1u << 8u) - 1u);
      r0.z = r0.z >> 24u;
      r0.y = asuint(float(r0.y));
      r0.y = asuint(asfloat(r0.y) * 0.0245436728f);
      r2.yzw = t_t2[r0.z].rows[0].xyz;
      r3.xyz = t_t2[r0.z].rows[1].xyz;
      r1.xy = asuint(asfloat(r1.xy) * float2(0.500000f, 0.500000f) + float2(-0.500000f, -0.500000f));
      r4.xy = uint2(asfloat(r1.xy));
      r4.zw = asuint(float2(r4.xy));
      r4.xy = r4.xy + uint2(1u, 1u);
      r4.xy = asuint(float2(r4.xy));
      r0.z = asuint(asfloat(r4.w) * 1024.000000f + asfloat(r4.z));
      r0.z = uint(asfloat(r0.z));
      r0.z = t_t1[r0.z];
      r3.w = r0.z & 255u;
      r0.z = (r0.z >> 8u) & ((1u << 8u) - 1u);
      r5.x = asuint(asfloat(r4.w) * 1024.000000f + asfloat(r4.x));
      r5.x = uint(asfloat(r5.x));
      r5.x = t_t1[r5.x];
      r5.y = r5.x & 255u;
      r5.z = asuint(asfloat(r4.y) * 1024.000000f + asfloat(r4.z));
      r5.z = uint(asfloat(r5.z));
      r5.z = t_t1[r5.z];
      r5.w = r5.z & 255u;
      r5.xz = (r5.xz >> uint2(8u, 8u)) & ((1u << uint2(8u, 8u)) - 1u);
      r4.x = asuint(asfloat(r4.y) * 1024.000000f + asfloat(r4.x));
      r4.x = uint(asfloat(r4.x));
      r4.x = t_t1[r4.x];
      r4.y = r4.x & 255u;
      r4.x = (r4.x >> 8u) & ((1u << 8u) - 1u);
      r1.xy = asuint(asfloat(r1.xy) + -asfloat(r4.zw));
      r3.w = asuint(float(r3.w));
      r3.w = asuint(asfloat(r3.w) * 0.125000f);
      r4.zw = asuint(-asfloat(r1.xy) + float2(1.000000f, 1.000000f));
      r3.w = asuint(asfloat(r3.w) * asfloat(r4.z));
      r5.y = asuint(float(r5.y));
      r5.y = asuint(asfloat(r1.x) * asfloat(r5.y));
      r5.y = asuint(asfloat(r4.w) * asfloat(r5.y));
      r5.y = asuint(asfloat(r5.y) * 0.125000f);
      r3.w = asuint(asfloat(r3.w) * asfloat(r4.w) + asfloat(r5.y));
      r5.y = asuint(float(r5.w));
      r5.y = asuint(asfloat(r4.z) * asfloat(r5.y));
      r5.y = asuint(asfloat(r1.y) * asfloat(r5.y));
      r3.w = asuint(asfloat(r5.y) * 0.125000f + asfloat(r3.w));
      r4.xy = asuint(float2(r4.xy));
      r4.y = asuint(asfloat(r1.x) * asfloat(r4.y));
      r4.y = asuint(asfloat(r1.y) * asfloat(r4.y));
      r3.w = asuint(asfloat(r4.y) * 0.125000f + asfloat(r3.w));
      r0.z = asuint(float(r0.z));
      r0.z = asuint(asfloat(r4.z) * asfloat(r0.z));
      r4.y = asuint(float(r5.x));
      r4.y = asuint(asfloat(r1.x) * asfloat(r4.y));
      r4.y = asuint(asfloat(r4.w) * asfloat(r4.y));
      r0.z = asuint(asfloat(r0.z) * asfloat(r4.w) + asfloat(r4.y));
      r4.y = asuint(float(r5.z));
      r4.y = asuint(asfloat(r4.z) * asfloat(r4.y));
      r0.z = asuint(asfloat(r4.y) * asfloat(r1.y) + asfloat(r0.z));
      r1.x = asuint(asfloat(r1.x) * asfloat(r4.x));
      r0.z = asuint(asfloat(r1.x) * asfloat(r1.y) + asfloat(r0.z));
      r1.x = asuint(asfloat(r3.w) * g_grass[3].y);
      r1.y = Width(t_t5);
      r1.y = asuint(float(r1.y));
      r1.y = asuint(asfloat(r1.y) + asfloat(r1.y));
      r1.y = asuint(1.000000f / asfloat(r1.y));
      r1.y = asuint(asfloat(r1.y) + 0.500000f);
      r4.xy = asuint(asfloat(r1.zw) * float2(0.00048828125f, 0.00048828125f) + asfloat(r1.yy));
      r4.xz = asuint(t_t5.SampleLevel(s1, asfloat(r4.xy), 0.000000f).xy);
      r1.y = asuint(dot(asfloat(r4.xz), asfloat(r4.xz)));
      r1.y = asuint(min(asfloat(r1.y), 1.000000f));
      r1.y = asuint(-asfloat(r1.y) + 1.000000f);
      r4.y = asuint(sqrt(asfloat(r1.y)));
      // The blade's axes as products, not step by step: so the compiler keeps the order of the lengths' sums, on which the depth's
      // last bit hangs (the listing's position is the game's in every step: test/tw_romer_motion/position_sums.py).
      float2 turn;
      sincos(asfloat(r0.y), turn.x, turn.y);
      const float3 across = normalize(cross(asfloat(r4.xyz), normalize(float3(turn.y, 0.f, turn.x))));
      r6.xyz = asuint(normalize(cross(asfloat(r4.xyz), across)));
      r0.y = v0 % 3u;
      r5.xyzw = asuint(asfloat(r3.yyzz) * across.xzxz);
      r3.zw = asuint(-asfloat(r5.xy) * asfloat(r1.xx) + asfloat(r1.zw));
      r1.y = (r0.y == 1u) ? 0xFFFFFFFFu : 0u;
      r1.zw = asuint(asfloat(r5.xy) * asfloat(r1.xx) + asfloat(r1.zw));
      r5.xy = asuint(asfloat(r3.yy) * asfloat(r5.zw));
      r5.xy = asuint(asfloat(r1.xx) * asfloat(r5.xy));
      r5.xy = asuint(asfloat(r5.xy) * float2(2.000000f, 2.000000f) + asfloat(r3.zw));
      r1.yz = (r1.yy != 0u) ? r1.zw : r5.xy;
      r5.xz = (r0.yy != 0u) ? r1.yz : r3.zw;
      r1.y = Width(t_t6);
      r1.zw = asuint(asfloat(r5.xz) + float2(1024.000000f, 1024.000000f));
      r1.zw = asuint(asfloat(r1.zw) * float2(0.00048828125f, 0.00048828125f));
      r1.y = asuint(float(r1.y));
      r1.yz = asuint(asfloat(r1.yy) * asfloat(r1.zw));
      r1.yz = asuint(floor(asfloat(r1.yz)));
      r7.xy = asuint(int2(asfloat(r1.yz)));
      r7.zw = uint2(0u, 0u);
      r8.z = asuint(t_t6.Load(int3(r7.xyw), int2(0, 1)).x);
      r8.x = asuint(t_t6.Load(int3(r7.xyw), int2(1, 1)).x);
      r9.z = asuint(t_t6.Load(int3(r7.xyw), int2(1, 0)).x);
      r8.y = asuint(t_t6.Load(int3(r7.xyw)).x);
      r1.yz = asuint(asfloat(r5.xz) * float2(0.015625f, 0.015625f));
      r3.yz = (asfloat(r1.yz) >= -asfloat(r1.yz)) ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(0u, 0u);
      r1.yz = asuint(frac(abs(asfloat(r1.yz))));
      r1.yz = (r3.yz != 0u) ? r1.yz : asuint(-asfloat(r1.yz));
      r1.yz = asuint(asfloat(r1.yz) * float2(2.000000f, 2.000000f) + float2(2.000000f, 2.000000f));
      r1.yz = asuint(asfloat(r1.yz) * float2(0.500000f, 0.500000f));
      r3.yz = (asfloat(r1.yz) >= -asfloat(r1.yz)) ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(0u, 0u);
      r1.yz = asuint(frac(asfloat(r1.yz)));
      r1.yz = (r3.yz != 0u) ? r1.yz : asuint(-asfloat(r1.yz));
      r1.yz = asuint(asfloat(r1.yz) * float2(2.000000f, 2.000000f) + float2(-1.000000f, -1.000000f));
      r3.yz = (float2(0.000000f, 0.000000f) < asfloat(r1.yz)) ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(0u, 0u);
      r1.w = r3.z & r3.y;
      r1.yz = (asfloat(r1.yz) < float2(0.000000f, 0.000000f)) ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(0u, 0u);
      r1.y = r1.z & r1.y;
      r1.y = r1.y | r1.w;
      r1.zw = asuint(asfloat(r5.zx) * float2(0.125000f, 0.125000f) + float2(128.000000f, 128.000000f));
      r3.yz = asuint(trunc(asfloat(r1.zw)));
      r1.zw = asuint(asfloat(r1.zw) + -asfloat(r3.yz));
      r3.y = (asfloat(r1.w) < asfloat(r1.z)) ? 0xFFFFFFFFu : 0u;
      r3.zw = asuint(-asfloat(r1.zw) + float2(1.000000f, 1.000000f));
      r8.w = r1.w;
      r9.xy = r8.yx;
      r9.w = r3.w;
      r7.xyzw = (r3.yyyy != 0u) ? r8.xzyw : r9.xzyw;
      r3.y = (r3.y != 0u) ? r3.z : r1.z;
      r1.w = asuint(asfloat(r1.z) + asfloat(r1.w));
      r1.w = (asfloat(r1.w) < 1.000000f) ? 0xFFFFFFFFu : 0u;
      r8.xy = r9.zx;
      r9.xz = r8.zx;
      r8.xyzw = (r1.wwww != 0u) ? r8.xyzw : r9.xyzw;
      r1.z = (r1.w != 0u) ? r1.z : r3.z;
      r7.xyzw = (r1.yyyy != 0u) ? r7.xyzw : r8.xyzw;
      r1.y = (r1.y != 0u) ? r3.y : r1.z;
      r1.z = asuint(-asfloat(r7.w) + 1.000000f);
      r1.z = asuint(-asfloat(r1.y) + asfloat(r1.z));
      r1.w = asuint(asfloat(r7.w) * asfloat(r7.x));
      r1.z = asuint(asfloat(r7.y) * asfloat(r1.z) + asfloat(r1.w));
      r5.y = asuint(asfloat(r7.z) * asfloat(r1.y) + asfloat(r1.z));
      r1.x = asuint(asfloat(r1.x) * asfloat(r3.x));
      float3 last_place = Swayed(r0, r1, r3, r4, r5, r6, r7, r8, g_last_grass);
      r1.xyz = asuint(Swayed(r0, r1, r3, r4, r5, r6, r7, r8, g_grass));
      const float3 place = asfloat(r1.xyz);
      if (SameWind()) last_place = place;
      r3.xyzw = asuint(asfloat(r1.yyyy) * g_camera_rows[9].xyzw);
      r3.xyzw = asuint(g_camera_rows[8].xyzw * asfloat(r1.xxxx) + asfloat(r3.xyzw));
      r1.xyzw = asuint(g_camera_rows[10].xyzw * asfloat(r1.zzzz) + asfloat(r3.xyzw));
      r3.xyzw = asuint(asfloat(r1.xyzw) + g_camera_rows[11].xyzw);
      vertex = MotionOut(asfloat(r3), float4(place, 1.f), float4(last_place, 1.f));
    }
  }
  return vertex;
}
