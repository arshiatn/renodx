/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila ray tracing (rt_scene.hpp): the frame's captured triangles (stream output: world positions, three per triangle;
// a leaf's w its UV as two halves) into the vertex texture the helper copies its BLAS inputs from (dlaa_bridge.h
// RT_TRANSFER_WIDTH per row). The game's own shaders' captures are clip-space positions, their foliage's UV beside them.
Buffer<float4> captured : register(t0);
Buffer<float2> captured_uv : register(t1);
RWTexture2D<float4> vertices : register(u0);
#if defined(RT_VERTICES_UV_SCALES)
// rt_core Host::mask_uv_scales: the frame's masks read at a moved UV, by first vertex (Runtime::UvScale), and each one's constants
// as its draw had them.
Buffer<uint4> uv_scale_ranges : register(t2);
Buffer<uint4> uv_scales : register(t3);
#include "./rt_steps.hlsli"
static const uint RANGE_TEXELS = 1u + MAX_STEPS / 2u;
#endif
#if defined(RT_VERTICES_WORLD_UV)
// rt_core Host::unreal: the same of the still copies of the world part whose masks are read, their UV streamed beside them.
Buffer<uint4> world_uv_ranges : register(t4);
#endif

cbuffer rt_vertices : register(b0)
{
  uint4 rt_vertices;  // x the vertices, y the texture's width, z 1: clip-space positions (the game's own shaders)
  float4 inverse_view_projection[4];  // their camera's (rows acting on column vectors)
#if defined(RT_VERTICES_WORLD_AFTER) || defined(RT_VERTICES_UV_SCALES)
  // x where the world-space part lies in the captured buffer; y the clip-space part's masks at a moved UV, w the last constants' place
  // (RT_VERTICES_UV_SCALES); z the world part's masks (RT_VERTICES_WORLD_UV)
  uint4 rt_vertices_world;
#endif
}

#if defined(RT_VERTICES_UV_SCALES)
// `uv` moved as the pixel shader of captured vertex `id`'s draw does (MaskTransform: its steps, then its matrix), by the first `count`
// of `ranges`; their constants lie in uv_scales in their order from its start, or down from the last place. False: in none of them.
bool MoveUv(Buffer<uint4> ranges, uint count, bool from_last, uint id, inout float2 uv)
{
  uint low = 0u;
  uint high = count;
  [loop]
  while (low < high) {
    const uint middle = (low + high) / 2u;
    if (ranges[middle * RANGE_TEXELS].x <= id) {
      low = middle + 1u;
    } else {
      high = middle;
    }
  }
  if (low == 0u) return false;
  const uint index = low - 1u;
  const uint first = index * RANGE_TEXELS;
  const uint4 range = ranges[first];  // first vertex, vertices, the matrix (from bit 24 on: the steps, none: the UV as it is)
  if (id - range.x >= range.y) return false;
  if ((range.z >> 24u) != 0u) {
    float values[MAX_STEPS];
    TakeSteps(ranges, first + 1u, range.z >> 24u, uv_scales, (from_last ? (rt_vertices_world.w - index) : index) * MAX_REGISTERS, values);
    const uint3 u = (range.zzz >> uint3(0u, 8u, 16u)) & 0xFFu;
    const uint3 v = (range.www >> uint3(0u, 8u, 16u)) & 0xFFu;
    uv = float2(values[u.x] * uv.x + values[u.y] * uv.y + values[u.z], values[v.x] * uv.x + values[v.y] * uv.y + values[v.z]);
  }
  return true;
}
#endif

// Captured vertex `id`'s UV (a clip-space capture's foliage); with RT_VERTICES_UV_SCALES moved as its draw's pixel shader does.
float2 CapturedUv(uint id)
{
  float2 uv = captured_uv[id];
#if defined(RT_VERTICES_UV_SCALES)
  MoveUv(uv_scale_ranges, rt_vertices_world.y, false, id, uv);
#endif
  return uv;
}

[numthreads(256, 1, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID)
{
  // Rows of 65535 groups (D3D11's most along x).
  const uint id = dispatch_id.y * 65535u * 256u + dispatch_id.x;
  if (id >= rt_vertices.x) return;
  // Instances a shader collapses (scale 0, fades) give empty triangles; DXR skips those with a NaN x.
#if defined(RT_VERTICES_WORLD_AFTER)
  float4 position = captured[id < rt_vertices.w ? id : (id - rt_vertices.w + rt_vertices_world.x)];
#else
  float4 position = captured[id];
#endif
#if defined(RT_VERTICES_WORLD_AFTER)
  // From w on: a world-space part (placed meshes and their rows).
  if (rt_vertices.z != 0u && id < rt_vertices.w) {
#else
  if (rt_vertices.z != 0u) {
#endif
#if defined(RT_VERTICES_RELATIVE)
    // rt_core Host::clip_relative: rows 0-2 the offset from the camera (row 3), no division by the w row (it cancels).
    const float3 offset = float3(dot(inverse_view_projection[0], position), dot(inverse_view_projection[1], position),
                                 dot(inverse_view_projection[2], position));
    const float2 uv = CapturedUv(id);
    position = float4(inverse_view_projection[3].xyz + offset, asfloat(f32tof16(uv.x) | (f32tof16(uv.y) << 16)));
#else
    const float4 world = float4(dot(inverse_view_projection[0], position), dot(inverse_view_projection[1], position),
                                dot(inverse_view_projection[2], position), dot(inverse_view_projection[3], position));
    const float2 uv = CapturedUv(id);
    position = float4(world.xyz / world.w, asfloat(f32tof16(uv.x) | (f32tof16(uv.y) << 16)));
#endif
  }
#if defined(RT_VERTICES_WORLD_UV)
  else if (rt_vertices.z != 0u) {
    float2 uv = captured_uv[id - rt_vertices.w + rt_vertices_world.x];
    if (MoveUv(world_uv_ranges, rt_vertices_world.z, true, id, uv)) {
      position.w = asfloat(f32tof16(uv.x) | (f32tof16(uv.y) << 16));
    }
  }
#endif
  vertices[uint2(id % rt_vertices.y, id / rt_vertices.y)] = float4(all(isfinite(position.xyz)) ? position.xyz : asfloat(0x7FC00000u).xxx, position.w);
}
