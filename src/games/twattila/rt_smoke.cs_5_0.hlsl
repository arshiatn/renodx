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
// its shadow ended in a straight line). Only particles with a finite centre and opacity over area enough to show take a
// quad, its disk as large as the particle (an arrow's thin trail took a disk as wide as it was long: big overlapping
// shadows under volleys, the sun's and fog's rays up to 46 ms with 6 x 480 archers, ATN 2026-11-01); a second dispatch
// (y 0) empties those left (a NaN x, which DXR skips). rt_smoke_least: past the room the smallest shadows give way (rt_core.hpp),
// fading in up to twice that so that one crossing it does not pop.
Buffer<float4> particles : register(t0);  // three a particle: centre (w its age), colour (w its opacity), size (xy)
Texture2D<float4> sun : register(t1);     // texel 0: toward the sun (w 0: none yet)
RWTexture2D<float4> vertices : register(u0);
RWBuffer<uint> quads_taken : register(u1);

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
  vertices[uint2(texel % rt_smoke.z, texel / rt_smoke.z)] = vertex;
}

#if defined(RT_SMOKE_CENSUS)
// rt_smoke_census (rt_core.hpp, RENODX_TW_SMOKE_CENSUS, tests only): the weather among the particles rt_smoke would give a
// quad, counted (no vertex written, no quad taken). Its counters (rt_core.hpp SmokeCensusCounts): from CENSUS_STREAMED
// every particle, from CENSUS_ELIGIBLE those with a quad's eligibility, each all, snow, haze, emitters past the behaviours'
// table; from CENSUS_WEIGHT the eligible ones' rt_smoke weight in 2^-12 m^2, all, snow, haze, two words each.
#include "./smoke_weather.hlsli"
RWBuffer<uint> census : register(u2);

static const uint CENSUS_STREAMED = 0u;
static const uint CENSUS_ELIGIBLE = 4u;
static const uint CENSUS_WEIGHT = 8u;

// A particle into the counts from `first` on: all, its weather's (`weather` 1 snow, 2 haze, 0 none), past the table.
void CensusCount(uint first, uint weather, bool past_table)
{
  InterlockedAdd(census[first], 1u);
  if (weather != 0u) {
    InterlockedAdd(census[first + weather], 1u);
  }
  if (past_table) {
    InterlockedAdd(census[first + 3u], 1u);
  }
}

// `units` into the two words at `first`: the low word's wrap carries into the high one (design §2.3's two-word carry), so
// 2^21 particles of up to 2^32 units each stay exact.
void CensusWeigh(uint first, uint units)
{
  uint low = 0u;
  InterlockedAdd(census[first], units, low);
  if (low + units < low) {
    InterlockedAdd(census[first + 1u], 1u);
  }
}
#endif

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
  const float2 size = particles[id.x * 3u + 2u].xy;  // the particle's width and height
  const float radius = 0.5f * sqrt(max(size.x * size.y, 0.f));
  const float4 toward_sun = sun.Load(int3(0, 0, 0));
  // The quad's plane faces the sun: two directions across it.
  const float3 normal = normalize(toward_sun.xyz);
  const float weight = opacity * radius * radius * 4.f;
#if defined(RT_SMOKE_CENSUS)
  const float emitter = particles[id.x * 3u + 2u].w;
  uint weather_slice;
  const uint weather = SmokeWeather(emitter, weather_slice) ? ((weather_slice == 1u) ? 1u : 2u) : 0u;
  const bool past_table = (uint)emitter >= 512u;
  CensusCount(CENSUS_STREAMED, weather, past_table);
#endif
  // Less than 0.05 m^2 of full opacity (a 0.25 m square, or 1 m^2 at 5%): no shadow anyone sees.
  if (toward_sun.w == 0.f || !(weight >= rt_smoke_least) || !all(isfinite(centre)) || !all(isfinite(normal))) return;
#if defined(RT_SMOKE_CENSUS)
  CensusCount(CENSUS_ELIGIBLE, weather, past_table);
  // The largest float under 2^32 at most (a weight past 2^20 m^2 counts as that).
  const uint units = (uint)min(weight * 4096.f + 0.5f, 4294967040.f);
  CensusWeigh(CENSUS_WEIGHT, units);
  if (weather != 0u) {
    CensusWeigh(CENSUS_WEIGHT + (weather * 2u), units);
  }
  return;
#endif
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
