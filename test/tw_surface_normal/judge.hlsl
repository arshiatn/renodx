/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's last dispatch: probe.hlsl's normals against NVIDIA's own text (../nvidia_viewnormal.hlsli, in doubles on the depth buffer
// itself), counted. Where her two sides miss by the same up to the places' rounding, either side is hers.
cbuffer Judge : register(b0) {
  float4 view_axes[3];              // the world's right, up and forward
  row_major float4x4 inv_projection;  // nvidia_viewnormal.hlsli's: its w column makes 1 / view depth of a depth
  float4 lens;                      // xy 1 / the projection's scales, zw the jitter in clip units
  uint4 size;
};
Texture2D<float> depths : register(t0);
Texture2D<float4> normals : register(t1);
RWByteAddressBuffer counts : register(u0);

float3 JudgePosition(int2 texel, float depth) {
  const float2 ndc = (float2(texel) + 0.5f) / float2(size.xy) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const double view_depth = 1.0L / ((double)depth * (double)inv_projection._m23 + (double)inv_projection._m33);
  return float3((float)((double)((ndc.x - lens.z) * lens.x) * view_depth), (float)((double)((ndc.y - lens.w) * lens.y) * view_depth), (float)view_depth);
}
#define DEPTH_NORMAL_DEPTH(texel) depths[texel]
#define DEPTH_NORMAL_POSITION(texel, depth) JudgePosition(texel, depth)
#define DEPTH_NORMAL_SIZE int2(size.xy)
#define DEPTH_NORMAL_SKY 1.f
#include "../nvidia_viewnormal.hlsli"

float Degrees(float3 a, float3 b) {
  return degrees(atan2(length(cross(a, b)), dot(a, b)));
}

// The sides an axis may take: x after, y before; both where her misses are alike. z: no side has two pixels, w: no neighbour.
bool4 Sides(int2 f, double d0, int2 axis) {
  const double after_1 = inverseDepth(f + axis), after_2 = inverseDepth(f + axis * 2);
  const double before_1 = inverseDepth(f - axis), before_2 = inverseDepth(f - axis * 2);
  const bool after = after_1 > 0.0L && after_2 > 0.0L;
  const bool before = before_1 > 0.0L && before_2 > 0.0L;
  if (!after || !before) return bool4(false, false, !after && !before, after_1 <= 0.0L && before_1 <= 0.0L);
  const double miss_after = 2.0L * after_1 - after_2 - d0;
  const double miss_before = 2.0L * before_1 - before_2 - d0;
  const double gap = max(miss_after, -miss_after) - max(miss_before, -miss_before);
  const bool alike = max(gap, -gap) <= d0 * (double)9.5367432e-7f;  // 8 / 2^23 of 1 / view depth: a place's rounding, four times over
  return bool4(alike, alike, false, false);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size.xy)) return;
  const int2 f = int2(id.xy);
  const float depth = depths[f];
  if (depth == 1.f) return;
  uint unused;
  counts.InterlockedAdd(0, 1u, unused);
  const float3 position = JudgePosition(f, depth);
  const float3 world = normals[f].xyz;
  const float3 ours = float3(dot(world, view_axes[0].xyz), dot(world, view_axes[1].xyz), dot(world, view_axes[2].xyz));
  const float3 hers = NvidiaPlaneNormal(f, depth, position);
  float off = Degrees(ours, hers);
  if (!(off >= 0.f)) off = 180.f;
  const double d0 = inverseDepth(f);
  const bool4 sides_x = Sides(f, d0, int2(1, 0));
  const bool4 sides_y = Sides(f, d0, int2(0, 1));
  if (sides_x.z || sides_y.z) counts.InterlockedAdd(4, 1u, unused);
  if (sides_x.w || sides_y.w) counts.InterlockedAdd(8, 1u, unused);
  if (sides_x.x || sides_y.x) {
    counts.InterlockedAdd(12, 1u, unused);
    // The four pairs of sides; an axis whose sides are not alike keeps hers.
    const float3 along_x = tangent(f, d0, position, int2(1, 0));
    const float3 along_y = tangent(f, d0, position, int2(0, 1));
    for (uint pair = 0u; pair < 4u; ++pair) {
      const int2 step_x = int2(((pair & 1u) != 0u) ? 1 : -1, 0);
      const int2 step_y = int2(0, ((pair & 2u) != 0u) ? 1 : -1);
      const float3 x = sides_x.x ? (viewPos(f + step_x, 0.0L) - position) * (float)step_x.x : along_x;
      const float3 y = sides_y.x ? (viewPos(f + step_y, 0.0L) - position) * (float)step_y.y : along_y;
      const float3 normal = normalize(cross(x, y));
      off = min(off, Degrees(ours, (dot(normal, position) > 0.f) ? -normal : normal));
    }
  }
  if (off > 0.25f) counts.InterlockedAdd(16, 1u, unused);
  if (off > 1.f) counts.InterlockedAdd(20, 1u, unused);
  counts.InterlockedMax(24, uint(off * 10000.f), unused);
}
