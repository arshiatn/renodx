/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The temporal pass with what it works out kept beside its store (last_scene.hpp T-1, T-2, T-2c): the light of last frame's path as it
// was stored and traced anew, and with -D LAB_KEPT_WAY_TRACED that path's way back in last frame's scene beside its stored target, and this
// frame's new path taken there and back again (T-2n). Rows, six a pixel:
//   [0] age, surfaces the light meets past the point (-1: the light is the point, or no triangle), light (0 a lamp, 1 the sun, 2 the
//       sky, 3 the sky picked by its map), 1 there is such a path | 2 its light is traced anew | 4 through a leaf | 8 chosen, its way back
//       known | 16 on a cluster
//   [1] the light: the farthest channel's |anew / stored - 1|, what is allowed for the stored point's place; the target: |traced /
//       stored - 1|, and what is allowed for that place there
//   [2] |the two ways' factors' product - 1|, the stored light, the pixel's rays into today's scene, into last frame's
//   [3] the way back's receiver: its cosine toward the point, the point's vertex number; what [1].y would be with every hit met head on;
//       the light anew over the stored one, by luminance. With the hits' materials (last_water.hpp) [1].y is how far the stored point may lie off, metres, and
//       [3].z 1 the way from the point to the next surface or the sky goes through the sheet | 2 a place in the world with surfaces behind it
//   [4] the new path: 1 there is one | 2 last frame's scene has it too | 4 it comes back from there | 8 [5].zw are known; surfaces, light
//       and vertex number as above
//   [5] the new path: its target after both ways against the one it has where it is, |after / before - 1|, and so its move's factor; its
//       point's density by the library's vertex against its drawn ray's, |one / the other - 1|, and what is allowed for the stored
//       point's place

static uint pt_note_rays_today = 0u;
static uint pt_note_rays_last = 0u;
static bool pt_note_forward = true;
static bool pt_note_anew = false;
static float3 pt_note_light;
static float3 pt_note_way;
static float3 pt_note_normal;
static float pt_note_leaving_way = 0.f;
static float pt_note_slopes = 1.f;
static float pt_note_back_jacobian = 0.f;
static float pt_note_numerator = 0.f;

#define PT_NOTE(what, value)      PT_NOTE_##what(value)
#define PT_NOTE_rays_today(value) pt_note_rays_today += value;
#define PT_NOTE_rays_last(value)  pt_note_rays_last += value;
#define PT_NOTE_path(value)       if (!pt_asks_last) PtNotePath(value);
// With the hits' materials a kept path stores what arrives at its point (PT_POINT_VALUES), and one whose way there is closed is not walked.
#if defined(RT_HIT_MATERIALS)
#define PT_NOTE_light_anew(value)       \
  if (!pt_asks_last && jacobian > 0.f && any(target > 0.f)) { \
    pt_note_light = path.arrives;       \
    pt_note_anew = true;                \
  }
#else
#define PT_NOTE_light_anew(value) \
  if (!pt_asks_last) {            \
    pt_note_light = value;        \
    pt_note_anew = true;          \
  }
#endif
#define PT_NOTE_last_way(value)    if (!pt_asks_last) pt_note_way = value;
#define PT_NOTE_last_normal(value) if (!pt_asks_last) pt_note_normal = value;
#define PT_NOTE_leaving_way(value) if (!pt_asks_last) pt_note_leaving_way = value;
#define PT_NOTE_met_cosine(value)  if (!pt_asks_last) pt_note_slopes /= max(value, 1.0e-3f);
#define PT_NOTE_last_receiver(value)     pt_note_receiver = value;
#define PT_NOTE_way_back_jacobian(value) pt_note_back_jacobian = value;
#define PT_NOTE_way_back(value)          pt_note_numerator = value;
// The loader takes the path the test kept, not the slot's.
static bool pt_note_again = false;
static uint4 pt_note_packed[4];
#define PT_NOTE_packed(value)         \
  if (pt_note_again) {                \
    value.Data0 = pt_note_packed[0];  \
    value.Data1 = pt_note_packed[1];  \
    value.Data2 = pt_note_packed[2];  \
    value.Data3 = pt_note_packed[3];  \
  }

#define PT_LAST_NUMBERS
#define PT_LAST_SCENE_BUILD
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"

static RTXDI_PTReservoir pt_note_kept;
static bool pt_note_there = false;
static RAB_Surface pt_note_receiver;
void PtNotePath(RTXDI_PTReservoir path) {
  pt_note_kept = path;
  pt_note_there = path.weightSum > 0.f;
}

// The helper's form of the pass, a ray generation shader, here a function of this file's. As a compute shader this file took driver 595.79's compiler
// 4 minutes, and with the hits' materials over 20 and 16 GB (12-30).
#if defined(PT_RAYGEN)
#define shader(stage) no_entry  // an attribute that dxc does not know and leaves out
#define RayGen TemporalMain
#else
#define main TemporalMain
#endif
#include "../../src/games/twattila/dlaa_helper/rt_pt_temporal.hlsl"
#undef shader
#undef RayGen
#undef main

RWStructuredBuffer<float4> picture_rows : register(u204);

float PtNoteLight(RTXDI_PTReservoir path) {
  if (path.body.w == 0u) return 2.f;
  return (path.light < PT_SUN_LIGHT) ? 0.f : (path.light == PT_SUN_LIGHT) ? 1.f : (path.light == PT_PICKED_SKY) ? 3.f : 2.f;
}

// The kept place of `path`'s point is off by as much as half a step of its barycentrics along both edges: the longest edge's whole step.
float PtNoteStep(RTXDI_PTReservoir path) {
  float3x4 to_world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  uint record = body_map.Load(BODY_MAP_FIRST_CLUSTER_RECORD) + (path.body.x & ~BODY_CLUSTER);
  if ((path.body.x & BODY_CLUSTER) == 0u) {
    const uint set = body_map.Load(BODY_MAP_PLACED_LAST) & 1u;
    to_world = float3x4(asfloat(scene_instances[set].Load4(path.body.x * 64u)), asfloat(scene_instances[set].Load4(path.body.x * 64u + 16u)),
                        asfloat(scene_instances[set].Load4(path.body.x * 64u + 32u)));
    record = scene_instances[set].Load(path.body.x * 64u + 48u) & 0xFFFFFFu;
  }
  float3 v0;
  float3 v1;
  float3 v2;
  TriangleCorners(record, path.body.y, v0, v1, v2);  // a cluster's are streamed, not in the pool of what stands still
  return max(length(mul((float3x3)to_world, v1 - v0)), max(length(mul((float3x3)to_world, v2 - v1)), length(mul((float3x3)to_world, v0 - v2)))) / 65535.f;
}

// `path`'s target at `surface` of today or last frame, by the pass's own functions, and its move's factor.
float PtNoteMove(RAB_Surface surface, inout RTXDI_PTReservoir path, bool from_last, bool to_last, out float jacobian) {
  RTXDI_PTTemporalResamplingRuntimeParameters parameters = RTXDI_EmptyPTTemporalResamplingRuntimeParameters();
  PT_SET_EYES(parameters)
  RTXDI_PTHybridShiftRuntimeParameters frames = BuildHSRShiftParams(parameters);
  frames.isBasePathInPrevFrame = from_last;
  frames.isPrevFrame = to_last;
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  RAB_PathTracerUserDataSetPathType(user_data, to_last ? RTXDI_PTPathTraceInvocationType_TemporalInverse : RTXDI_PTPathTraceInvocationType_Temporal);
  const bool joined = ShouldEvaluateTemporalReconnection(path);
  float3 target = 1.f;
  jacobian = 1.f;
#if defined(RT_HIT_MATERIALS)
  PtShift(surface, path, g_Const.restirPT.hybridShift, frames, g_Const.restirPT.reconnection, target, jacobian, user_data, true);
#else
  PtShift(surface, path, g_Const.restirPT.hybridShift, frames, g_Const.restirPT.reconnection, target, jacobian, user_data);
#endif
  if (joined) EvaluateReconnection(g_Const.restirPT.hybridShift, target, surface, path, true);
  return (jacobian > 0.f) ? RTXDI_Luminance(target) : 0.f;
}

#if !defined(LAB_KEPT_ALONE)  // last_water.hpp asks the kept paths alone
// T-2n: the frame's new path `fresh` moved to last frame's scene as the pass asks its way back, kept as that frame would have kept it,
// loaded and moved to today as a kept path is: again the same path.
void PtNoteThereAndBack(uint2 pixel, RTXDI_PTReservoir fresh, out float4 rows[2]) {
  rows[0] = rows[1] = 0.f;
  if (!pt_put_back || !(fresh.weightSum > 0.f)) return;
  const bool on_triangle = fresh.body.w != 0u;
  rows[0] = float4(1.f, on_triangle ? float(fresh.pathLength - fresh.rcVertexLength) - 1.f : -1.f, PtNoteLight(fresh), fresh.rcVertexLength);
  if (on_triangle && fresh.rcVertexLength == 2u) {
    // The density of the point, a solid angle's over the way: from where the ray started, drawn again, and from the library's vertex.
    RTXDI_RandomSamplerState rng = RTXDI_GetRngForShading(fresh);
    float3 drawn;
    RAB_SurfaceImportanceSampleBrdf(pt_today, rng, drawn);
    const float3 ray = EyePlace(fresh.translatedWorldPosition) - pt_today.origin;
    const float3 way = EyePlace(fresh.translatedWorldPosition) - EyePlace(RAB_GetSurfaceWorldPos(pt_today));
    const float drawn_density = RAB_SurfaceEvaluateBrdfPdf(pt_today, drawn) * abs(dot(fresh.worldNormal, drawn)) / dot(ray, ray);
    rows[0].x += 8.f;
    rows[1].z = abs(RAB_SurfaceEvaluateBrdfPdf(pt_today, normalize(way)) * abs(dot(fresh.worldNormal, normalize(way))) / dot(way, way) / drawn_density - 1.f);
    rows[1].w = 1.0e-4f + 6.f * PtNoteStep(fresh) / max(length(ray) * abs(dot(drawn, pt_today.normal)) * abs(dot(drawn, fresh.worldNormal)), 1.0e-6f);
  }
  // Where it is: from the point as it is kept, which the move there starts from too.
  pt_chosen_body = fresh.body.w;
  float here;
  RTXDI_PTReservoir path = fresh;
  const float before = PtNoteMove(pt_today, path, false, false, here);
  if (!(before > 0.f)) return;
  path = fresh;
  float there_factor = 0.f;
  float factor;
  pt_asks_last = true;
  const float there = PtToLastFrame(path) ? PtNoteMove(pt_note_receiver, path, false, true, there_factor) : 0.f;
  pt_asks_last = false;
  if (!(there > 0.f)) return;
  rows[0].x += 2.f;
  path.targetFunction = there;
  path.weightSum = 1.f;
  path.M = 1.f;
  const RTXDI_PackedPTReservoir packed = RTXDI_PackPTReservoir(path);
  pt_note_packed[0] = packed.Data0;
  pt_note_packed[1] = packed.Data1;
  pt_note_packed[2] = packed.Data2;
  pt_note_packed[3] = packed.Data3;
  pt_note_again = true;
  path = RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.temporalResamplingInputBufferIndex);
  pt_note_again = false;
  pt_chosen_body = 0u;
  const float again = PtNoteMove(pt_today, path, true, false, factor);
  if (again > 0.f) rows[0].x += 4.f;
  rows[1].x = abs(again / before - 1.f);
  rows[1].y = abs(there_factor * factor / here - 1.f);
}
#endif

#if defined(PT_RAYGEN)
[shader("raygeneration")]
void RayGen() {
  const uint2 pixel = DispatchRaysIndex().xy;
#else
[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
#endif
  // The pass stores where the new path lies.
  const RTXDI_PTReservoir fresh = RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
#if defined(PT_RAYGEN)
  TemporalMain();
#else
  TemporalMain(pixel, local_index);
#endif
  if (any(pixel >= uint2(width, height))) return;
  float4 rows[4] = {{0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, float(pt_note_rays_today), float(pt_note_rays_last)}, {0.f, 0.f, 0.f, 0.f}};
  if (pt_note_there) {
    const RTXDI_PTReservoir kept = pt_note_kept;
    const bool on_triangle = kept.body.w != 0u;
    const bool behind = on_triangle && dot(OctahedralDecode(kept.arriving), kept.worldNormal) < 0.f;
    const float coarse = on_triangle ? PtNoteStep(kept) : 0.f;
    const int past = on_triangle ? int(kept.pathLength - kept.rcVertexLength) - 1 : -1;
    const float light = PtNoteLight(kept);
    const bool lamp = light == 0.f;
    // What the formats allow. The kept point stands up to `coarse` off the hit (half a step along two edges), the kept direction up to 6.5e-5
    // (two octahedral words of 16 bits, half a step each: sqrt(18) / 65535 at the most), so the ray from there passes the first hit by up
    // to coarse + 6.5e-5 x its length. A hit on the same plane lies off by that over the hit's cosine; from there the direction is drawn
    // again from the same numbers about the same normal, the same bits, so the next ray is only moved by that much, and its hit is off by
    // it over its own cosine: every hit divides by its cosine. A lamp's light goes as cosine / distance^2, whose slope is
    // sqrt(1 + 3 cosine^2) / (distance x cosine), at most 2 / (distance x cosine): 3, for the lamp's own falloff. The sun's and the sky's
    // light do not ask the place. Under a map the sky a kept point's own ray left to is asked in the kept direction, which may lie in the
    // importance map's texel beside: 0.0035 radians on, so 1.2 % on a sky that changes by at most three times itself a radian.
    float head_on = 1.0e-4f;
    float allowed = 1.0e-4f;
    if (lamp) {
      const float at_last = 3.f * (coarse + 6.5e-5f * pt_note_leaving_way) / max(length(pt_note_way) * abs(dot(normalize(pt_note_way), pt_note_normal)), 1.0e-6f);
      head_on += at_last;
      allowed += at_last * pt_note_slopes;
    }
    if (light == 2.f && past == 0 && PT_SKY_PICKED) allowed = 0.012f;
    rows[0] = float4(kept.age, past, light,
                     1.f + (pt_note_anew ? 2.f : 0.f) + (behind ? 4.f : 0.f) + (((kept.body.x & BODY_CLUSTER) != 0u && on_triangle) ? 16.f : 0.f));
    if (pt_note_anew) {
      const float3 off = abs(pt_note_light - kept.radiance) / max(kept.radiance, 1.0e-20f);
      rows[1].x = max(off.x, max(off.y, off.z));
      rows[2].y = RTXDI_Luminance(kept.radiance);
      rows[3].w = RTXDI_Luminance(pt_note_light) / max(rows[2].y, 1.0e-20f);
    }
    rows[1].y = allowed;
    rows[3].z = head_on;
#if defined(RT_HIT_MATERIALS)
    rows[1].y = coarse;
    const float sheet = WaterHeight(hit_frame[0].water_heights.y);
    const float point_height = kept.translatedWorldPosition.y;
    const float next_height = (pt_note_leaving_way > 0.f) ? point_height + OctahedralDecode(kept.arriving).y * pt_note_leaving_way : 1.0e4f;
    rows[3].z = on_triangle ? float((point_height < sheet) != (next_height < sheet)) : (kept.rcVertexLength < kept.pathLength) ? 2.f : 0.f;
#endif
    if (pt_chosen_kept && (g_Const.flags & PT_LAST_SCENE) != 0u && RTXDI_Luminance(pt_kept_target) > 0.f) {
      rows[0].w += 8.f;
      const float traced = (pt_note_back_jacobian > 0.f) ? pt_note_numerator / pt_note_back_jacobian : 0.f;
      rows[1].z = abs(traced / RTXDI_Luminance(pt_kept_target) - 1.f);
      // The receiver sees the point the same way: by its distance and its cosine there.
      const float3 way = EyePlace(kept.translatedWorldPosition) - pt_today.position;
      rows[1].w = allowed + 3.f * coarse / max(length(way) * abs(dot(normalize(way), pt_today.normal)), 1.0e-6f);
      const float3 back = EyePlace(kept.translatedWorldPosition) - pt_note_receiver.position;
      rows[3].xy = float2(abs(dot(normalize(back), pt_note_receiver.normal)), kept.rcVertexLength);
      rows[2].x = abs(pt_note_back_jacobian * pt_kept_jacobian - 1.f);
    }
  }
  [unroll]
  for (uint row = 0u; row < 4u; ++row) picture_rows[(pixel.y * width + pixel.x) * 6u + row] = rows[row];
  float4 fresh_rows[2] = {{0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}};
#if !defined(LAB_KEPT_ALONE)
  PtNoteThereAndBack(pixel, fresh, fresh_rows);
#endif
  picture_rows[(pixel.y * width + pixel.x) * 6u + 4u] = fresh_rows[0];
  picture_rows[(pixel.y * width + pixel.x) * 6u + 5u] = fresh_rows[1];
}
