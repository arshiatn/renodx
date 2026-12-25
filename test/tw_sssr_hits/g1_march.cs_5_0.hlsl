/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_sssr_hits, R-690's G1 / G2 (d9_sssr_vs_ffx.md 5.1 A2): the shipped march (twattila/ssr_march.hlsli's
// SsrTrace, as ssr_hiz.hlsli calls it) on every reflecting pixel, compiled per candidate (SSR_HIT_THICKNESS,
// FFX_SSSR_VALIDATE_AT_MIP0, SSR_NO_REFINEMENT), judged against g1_scene.cs's reference.
// G1_UNITS: the march in a world of that many units a metre (a campaign map), G1_FIELD: what SI.units_per_metre says of it;
// G1_RAY_END: where its ray ends, in units (10000 m by SI.units_per_metre, as shipped).
// G1_WHOLE: AMD's own march and hit test in its place (ffx_sssr_intersect.h, as ssr_amd_intersect.cs runs it), that many metres thick;
// G1_GROWS: and that much of the ray's length.
// main: per pixel (u0) the march's hit (view pixels), its confidence and the hit pixel's id; the counters (u1, below).
// compare: two main outputs (t0, t1): the pixels apart, those whose confidence differs, the largest hit move in texels, the
// pixels to see: something shown in one of them, and a hit over half a texel or a confidence over 1/256 away.
#include "./g1_scene.hlsli"

#ifndef G1_FIELD
#define G1_FIELD G1_UNITS
#endif
#ifndef G1_RAY_END
#define G1_RAY_END (10000.f * SI.units_per_metre)
#endif

struct TestSettings
{
  float ssr_hierarchical;
  float units_per_metre;
};
// The scale as a value the compiler does not know (the add-on reads it from a constant buffer).
static const TestSettings SI = {1.f, G1_FIELD * min(g_view_size.x, 1.f)};

Texture2D<float4> t_normal : register(t0);  // view space (g1_scene.cs main)
Texture2D<uint> t_id : register(t1);
Texture2D<float4> t_reference : register(t2);
Texture2D<uint> t_reference_id : register(t3);

float3 FFX_SSSR_LoadWorldSpaceNormal(int2 pixel)
{
  return t_normal.Load(int3(pixel, 0)).xyz;
}

#ifdef G1_WHOLE

#include "../../src/games/twattila/ffx_words.hlsli"

Texture2D<float> t_ssr_hiz : register(t10);
static uint2 own_pixel;
static float3 own_hit;  // its pixel, its confidence

uint2 RenderSize() { return uint2(g_view_size); }
float2 InverseRenderSize() { return 1.f / g_view_size; }
float RoughnessThreshold() { return 0.2f; }
uint MostDetailedMip() { return 0u; }
uint MinTraversalOccupancy() { return 0u; }
uint MaxTraversalIntersections() { return 128u; }
float DepthBufferThickness() { return G1_WHOLE; }
// The depth turned round, 1 near and 0 far, as ssr_amd.hlsli's.
float4x4 Projection() { return float4x4(1.f / g_projection.x, 0.f, 0.f, 0.f, 0.f, 1.f / g_projection.y, 0.f, 0.f, 0.f, 0.f, 1.f - g_projection.z, 1.f, 0.f, 0.f, -g_projection.w, 0.f); }
float4x4 InvProjection()
{
  return float4x4(g_projection.x, 0.f, 0.f, 0.f, 0.f, g_projection.y, 0.f, 0.f, 0.f, 0.f, 0.f, -1.f / g_projection.w, 0.f, 0.f, 1.f,
                  (1.f - g_projection.z) / g_projection.w);
}
// The scene's normals are the view's: the world is it.
static const float4x4 SAME = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
float4x4 ViewMatrix() { return SAME; }
float4x4 InvView() { return SAME; }
float4x4 InvViewProjection() { return InvProjection(); }

float FFX_SSSR_LoadDepth(int2 pixel, int mip) { return 1.f - t_ssr_hiz.Load(int3(pixel, mip)); }
float FFX_SSSR_LoadExtractedRoughness(int3 pixel) { return 0.f; }
float2 FFX_SSSR_SampleRandomVector2D(uint2 pixel) { return 0.f; }
float3 FFX_SSSR_SampleEnvironmentMap(float3 direction, float roughness) { return 0.f; }
float3 FFX_SSSR_LoadInputColor(int3 pixel)
{
  own_hit.xy = pixel.xy;
  return 0.f;
}
void FFX_SSSR_StoreRadiance(uint2 pixel, float4 value) {}
bool IsRayIndexValid(uint index) { return true; }
#include "../../src/games/twattila/ffx_sssr/ffx_sssr_common.h"
uint GetRaylist(uint index) { return PackRayCoords(own_pixel, false, false, false); }
#define FFX_SSSR_STORE_HIT(coords, length, confidence) own_hit.z = confidence
#ifdef G1_GROWS
#define FFX_SSSR_THICKNESS(ray) (G1_WHOLE + G1_GROWS * length(ray))
#endif
#include "../../src/games/twattila/ffx_sssr/ffx_sssr_intersect.h"

#else

float3 FFX_SSSR_ScreenSpaceToViewSpace(float3 screen_position)
{
  const float z = (g_projection.w * G1_UNITS) / (screen_position.z - g_projection.z);
  return ViewRay(screen_position.xy) * z;
}

#define SSR_VIEW_SIZE g_view_size
// The candidate's thickness, G1_FORM = n for Tn (tests.cpp's Candidates; none: T0, the shipped default). Here, not in
// tests.cpp: a D3D_SHADER_MACRO cannot define a function-like macro (the 12-04 WARP smoke ran T4 / T5 as T0).
#if G1_FORM == 1
#define SSR_HIT_THICKNESS(d, s) (0.25f)
#elif G1_FORM == 2
#define SSR_HIT_THICKNESS(d, s) (0.02f * (d))
#elif G1_FORM == 3
#define SSR_HIT_THICKNESS(d, s) (0.005f * (d))
#elif G1_FORM == 4
#define SSR_HIT_THICKNESS(d, s) (0.015f)
#elif G1_FORM == 5
#define SSR_HIT_THICKNESS(d, s) (1e6f)
#elif G1_FORM == 6
#define SSR_HIT_THICKNESS(d, s) (0.25f + 2.f * (s))
#elif G1_FORM == 7
#define SSR_HIT_THICKNESS(d, s) (0.01f * (d))
#elif G1_FORM == 8
#define SSR_HIT_THICKNESS(d, s) (0.5f * SI.units_per_metre)
#elif G1_FORM == 9 || G1_FORM == 10
float DepthShareConfidence(float3 hit, float3 origin, float3 direction, float3 direction_view, float along, float2 screen_size);
#define SSR_HIT_CONFIDENCE DepthShareConfidence
#endif
#include "../../src/games/twattila/ssr_march.hlsli"

#ifdef SSR_HIT_CONFIDENCE
// T9, the rule of NVIDIA's sample (RTXPT IntroSample SSRPasses.hlsl, SSRCS; its method, not its text): how far the ray has gone
// behind the surface where it leaves the texel it hits, as a share of the surface's own depth: full confidence at 0, falling in a
// straight line to none at 2 %; and rays that come back toward the eye fade out over a tenth of their unit length. No length in
// metres: the same at every scale. T9R (G1_FORM 10): the share alone, at our refined hit against its own texel (as the D0 arms),
// without the fade toward the eye [OURS, for information]. What the
// march rejects (off the screen, beside the start, the sky, back faces) stays AMD's: a thickness without end keeps only that.
float DepthShareConfidence(float3 hit, float3 origin, float3 direction, float3 direction_view, float along, float2 screen_size)
{
  if (FFX_SSSR_ValidateHit(hit, origin.xy, direction_view, screen_size, 1e30f) <= 0.f) return 0.f;
#if G1_FORM == 9
  const float2 start = (origin.xy + direction.xy * along) * screen_size;
  const float2 texel = min(floor(start), screen_size - 1.f);
  const float2 speed = direction.xy * screen_size;
  const float2 edges = texel + (speed > 0.f ? 1.f : 0.f);
  const float2 leaving = (abs(speed) > 1e-12f) ? (edges - start) / speed : 1e30f;
  const float3 ray = origin + direction * (along + max(min(leaving.x, leaving.y), 0.f));
#else
  const float2 texel = min(floor(hit.xy * screen_size), screen_size - 1.f);
  const float3 ray = hit;
#endif
  const float surface_z = FFX_SSSR_ScreenSpaceToViewSpace(float3(ray.xy, FFX_SSSR_LoadDepth(int2(texel), 0))).z;
  const float ray_z = FFX_SSSR_ScreenSpaceToViewSpace(ray).z;
  const float share = saturate(1.f - (ray_z - surface_z) / (0.02f * surface_z));
#if G1_FORM == 9
  return share * saturate(10.f * direction_view.z);
#else
  return share;
#endif
}
#endif

#endif  // G1_WHOLE

// Counters (u1), uint each, masses in 1/256: [band 4][truth class 6][quantity 7]. Band by the truth's distance from the
// camera (0-30, 30-100, 100-300, 300+ m; a sky truth: the march hit's, else the water point's). Truth class: ground
// / hill, building, soldier, pole, ship, sky. Quantities: pixels, visible truths, correct, found mass (c), hole mass,
// hole mass on even truth rows (A3's row-parity split), streak mass.
// correct = visible truth, c > 0, the march's hit pixel within 2 texels of the truth's, the same id: found += c,
// hole += 1 - c. A visible truth otherwise: hole += 1 (and streak += c when c > 0). A hidden truth or the sky:
// streak += c.
static const uint QUANTITIES = 7;
static const uint CLASSES = 6;
RWStructuredBuffer<float4> u_out : register(u0);
RWByteAddressBuffer u_counters : register(u1);

void Count(uint band, uint truth_class, uint quantity, uint value)
{
  if (value != 0u) u_counters.InterlockedAdd(((band * CLASSES + truth_class) * QUANTITIES + quantity) * 4u, value);
}

uint Band(float distance)
{
  return (distance < 30.f) ? 0u : (distance < 100.f) ? 1u : (distance < 300.f) ? 2u : 3u;
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  if (any(float2(pixel) >= g_view_size)) return;
  const uint index = pixel.y * uint(g_view_size.x) + pixel.x;
  const uint truth_id = t_reference_id.Load(int3(pixel, 0));
  if ((truth_id & 0x200u) == 0u)
  {
    u_out[index] = float4(-1.f, -1.f, 0.f, 0.f);
    return;
  }
  // As ssr_hiz.hlsli's SsrHierarchical: the view-space reflection of the view ray, its end in front of the near plane.
  const float3 origin = float3((float2(pixel) + 0.5f) / g_view_size, FFX_SSSR_LoadDepth(int2(pixel), 0));
  const float3 start_view = FFX_SSSR_ScreenSpaceToViewSpace(origin);
  const float3 direction_view = reflect(normalize(start_view), t_normal.Load(int3(pixel, 0)).xyz);
#ifdef G1_WHOLE
  own_pixel = pixel;
  own_hit = 0.f;
  Intersect(0u, 0u);
  const float c = own_hit.z;
  const float3 hit = float3((own_hit.xy + 0.5f) / g_view_size, (c > 0.f) ? FFX_SSSR_LoadDepth(int2(own_hit.xy), 0) : 0.f);
#else
  float ray_length = G1_RAY_END;
  const float near_plane = -(g_projection.w * G1_UNITS) / g_projection.z;
  if (direction_view.z < 0.f) ray_length = min(ray_length, (start_view.z - near_plane * 1.01f) / -direction_view.z);
  float3 hit;
  const float c = SsrTrace(origin, ViewToScreen(start_view + direction_view * ray_length) - origin, direction_view,
                           g_cap, 0.f, hit);
#endif
  const float2 hit_pixel = hit.xy * g_view_size;
  const uint hit_id = (c > 0.f) ? t_id.Load(int3(hit_pixel, 0)) : ID_SKY;
  u_out[index] = float4(hit_pixel, c, float(hit_id));

  const float4 truth = t_reference.Load(int3(pixel, 0));
  const uint id = truth_id & 0xFFu;
  const bool visible = (truth_id & 0x100u) != 0u;
  const uint truth_class = (id == ID_SKY) ? 5u : (id == ID_GROUND) ? 0u : (id == ID_BUILDING) ? 1u
                         : (id == ID_SOLDIER) ? 2u : (id == ID_POLE) ? 3u : 4u;
  const uint band = Band((id != ID_SKY) ? truth.z
                         : (c > 0.f) ? length(FFX_SSSR_ScreenSpaceToViewSpace(hit)) / G1_UNITS : length(start_view) / G1_UNITS);
  const uint mass = uint(c * 256.f + 0.5f);
  Count(band, truth_class, 0u, 1u);
  if (visible)
  {
    const bool even = (uint(truth.y) & 1u) == 0u;
    const bool correct = c > 0.f && hit_id == id && all(abs(hit_pixel - truth.xy) <= 2.f);
    const uint hole = correct ? 256u - mass : 256u;
    Count(band, truth_class, 1u, 1u);
    Count(band, truth_class, 2u, correct ? 1u : 0u);
    Count(band, truth_class, 3u, correct ? mass : 0u);
    Count(band, truth_class, 4u, hole);
    Count(band, truth_class, 5u, even ? hole : 0u);
    Count(band, truth_class, 6u, correct ? 0u : mass);
  }
  else
  {
    Count(band, truth_class, 6u, mass);
  }
}

StructuredBuffer<float4> t_a : register(t0);
StructuredBuffer<float4> t_b : register(t1);

// u1: [0] pixels apart, [1] pixels whose confidence differs, [2] the largest hit move in texels (float bits), [3] the pixels
// to see.
[numthreads(64, 1, 1)]
void compare(uint index : SV_DispatchThreadID)
{
  if (index >= uint(g_view_size.x) * uint(g_view_size.y)) return;
  const float4 a = t_a[index];
  const float4 b = t_b[index];
  if (all(asuint(a) == asuint(b))) return;
  u_counters.InterlockedAdd(0u, 1u);
  if (asuint(a.z) != asuint(b.z)) u_counters.InterlockedAdd(4u, 1u);
  u_counters.InterlockedMax(8u, asuint(length(a.xy - b.xy)));
  if ((a.z > 0.f || b.z > 0.f) && (length(a.xy - b.xy) > 0.5f || abs(a.z - b.z) > 1.f / 256.f)) u_counters.InterlockedAdd(12u, 1u);
}
