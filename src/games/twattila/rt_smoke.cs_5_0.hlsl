/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila ray tracing (rt_core.hpp, Smoke Shadows): the lit particles streamed out since the last trace (the particle
// vertex shader's outputs: centre, colour and opacity, size) as quads facing the sun after the frame's captures, two
// triangles (six texels) a quad: a smoke capture (RT_SMOKE) whose particles dim the helper's sun rays
// (dlaa_helper/rt_scene.hlsli). A corner's w: its UV (+-1 at the quad's corners) times (1 + the particle's opacity, its
// radius), as two halves (the helper finds them). The quad lies one radius toward the sun of the centre: all a soft sphere
// can shadow is behind it (through the centre the ground on its sun side took no shadow, and where the plane met the ground
// its shadow ended in a straight line). Only particles with a finite centre and opacity over area enough to show, and
// not of diffuse slice 1 (sparks / rain / snow) or 7 (blood / desert storm / fog), take a quad, its disk as large as
// the particle (an arrow's thin trail took a disk as wide as it was long: big overlapping shadows under volleys, the
// sun's and fog's rays up to 46 ms with 6 x 480 archers, ATN 2026-11-01); a second dispatch (y 0) empties those left
// (a NaN x, which DXR skips). rt_smoke_least: past the room the smallest shadows give way (rt_core.hpp), fading in up to
// twice that so that one crossing it does not pop.
// With RT_SMOKE_PIECE (rt_smoke_piece.cs_5_0.hlsl): into a shared buffer that the helper copies them out of (rt_pieces.hpp).
Buffer<float4> particles : register(t0);  // three a particle: centre (w its age), colour (w its opacity), size (xy; w emitter)
Texture2D<float4> sun : register(t1);     // texel 0: toward the sun (w 0: none yet)
#if defined(RT_SMOKE_PIECE)
RWByteAddressBuffer vertices : register(u0);
#else
RWTexture2D<float4> vertices : register(u0);
#endif
RWBuffer<uint> quads_taken : register(u1);
#include "./smoke_slices.hlsli"

cbuffer rt_smoke : register(b0)
{
  uint4 rt_smoke;  // x the first vertex, y the particles (0: the second dispatch), z the texture's width, w the quads
  float rt_smoke_least;  // the opacity over area a particle needs for a quad
}

static const float2 CORNERS[6] = {float2(-1.f, -1.f), float2(1.f, -1.f), float2(1.f, 1.f),
                                  float2(-1.f, -1.f), float2(1.f, 1.f), float2(-1.f, 1.f)};

void WriteCorner(uint quad, uint corner, float4 vertex)
{
  const uint texel = rt_smoke.x + quad * 6u + corner;
#if defined(RT_SMOKE_PIECE)
  vertices.Store4(texel * 16u, asuint(vertex));
#else
  vertices[uint2(texel % rt_smoke.z, texel / rt_smoke.z)] = vertex;
#endif
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (rt_smoke.y == 0u) {
    if (id.x >= rt_smoke.w || id.x < quads_taken[0]) return;
    [unroll]
    for (uint corner = 0u; corner < 6u; ++corner) {
      WriteCorner(id.x, corner, asfloat(0x7FC00000u).xxxx);
    }
    return;
  }
  if (id.x >= rt_smoke.y) return;
  const float3 centre = particles[id.x * 3u].xyz;
  const float opacity = saturate(particles[id.x * 3u + 1u].w);
  const float4 size = particles[id.x * 3u + 2u];  // the particle's width and height, w its emitter
  const float radius = 0.5f * sqrt(max(size.x * size.y, 0.f));
  const float4 toward_sun = sun.Load(int3(0, 0, 0));
  // The quad's plane faces the sun: two directions across it.
  const float3 normal = normalize(toward_sun.xyz);
  const float weight = opacity * radius * radius * 4.f;
  // Less than 0.05 m^2 of full opacity (a 0.25 m square, or 1 m^2 at 5%): no shadow anyone sees.
  if (toward_sun.w == 0.f || !(weight >= rt_smoke_least) || !all(isfinite(centre)) || !all(isfinite(normal))) return;
  // Diffuse slices 1 and 7 cast none, as in smoke_map_list.
  if (DiffuseSlice1Or7(size.w)) return;
  uint quad = 0u;
  InterlockedAdd(quads_taken[0], 1u, quad);
  if (quad >= rt_smoke.w) return;
  const float3 across = normalize(cross((abs(normal.y) < 0.9901112f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), normal));
  const float3 up = cross(normal, across);
  [unroll]
  for (uint corner = 0u; corner < 6u; ++corner) {
    const float2 at = CORNERS[corner];
    const uint uv = f32tof16(at.x * (1.f + opacity * saturate(weight / rt_smoke_least - 1.f))) | (f32tof16(at.y * radius) << 16);
    WriteCorner(quad, corner, float4(centre + normal * radius + ((across * at.x) + (up * at.y)) * radius, asfloat(uv)));
  }
}
