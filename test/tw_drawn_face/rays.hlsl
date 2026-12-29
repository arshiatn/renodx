/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The rays a surface pixel sends, written down instead of traced: the helper's own functions (THE_FUNCTIONS: their text cut from
// rt_scene.hlsli, rt_di_surface.hlsli, rt_gi_bridge.hlsli, rt_lights.hlsli, rt_path.hlsli, rt_rtxdi_pt_bridge.hlsli and rt_positions.cs_5_0.hlsl by tests.cpp, with
// NVIDIA's offsetRay from her file)
// under a query that only keeps what it is given.
#define select(condition, yes, no) ((condition) ? (yes) : (no))
#define vec3 float3
struct RayDesc {
  float3 Origin;
  float TMin;
  float3 Direction;
  float TMax;
};
static RayDesc sent;
static bool made;
bool Kept(float3 origin, float3 direction, float t_min, float t_max) {
  sent.Origin = origin;
  sent.TMin = t_min;
  sent.Direction = direction;
  sent.TMax = t_max;
  made = true;
  return false;
}
struct KeptQuery {
  void TraceRayInline(uint scene, uint flags, uint mask, RayDesc ray) { Kept(ray.Origin, ray.Direction, ray.TMin, ray.TMax); }
  void Proceed() {}
  uint CommittedStatus() { return 0u; }
};
#define SCENE_QUERY(flags) KeptQuery
#define OCCLUDED_KIND_A_FROM(origin, direction, t_min, t_max, mask) Kept(origin, direction, t_min, t_max)
#define SURFACE_OCCLUDED_FROM(origin, direction, t_min, t_max) Kept(origin, direction, t_min, t_max)
#define NEE_OCCLUDED_FROM(origin, direction, t_min, t_max, mask) Kept(origin, direction, t_min, t_max)
// The module's vertex ray: a surface whose kept starts are its place, the first one, no sky's vertex.
#define PT_LEAVING_PLACE(surface) ((surface).position)
#define PT_SIDE_NORMAL(surface) (surface).normal
#define PT_VERTEX_DIRECTION(direction) (direction)
#define PT_REACH 1e7f
#define PT_FIRST_SKY false
#define PT_AMBIENT_SKY false
#define GiStart(surface, way) ((surface).position)  // no sheet here
#define GiToSample(surface, sample_position) (EyePlace(sample_position) - (surface).position)
#define RAB_DISTANT_LIGHT_DISTANCE 1.0e7f
#define RAB_IsSurfaceValid(surface) true
#define NO_GRASS_SMOKE 0u
#define RAY_FLAG_NONE 0u
#define COMMITTED_TRIANGLE_HIT 1u
#define DIM_LIGHT_DISK 0u
static uint start_card = 0xFFFFFFFFu;
static bool ends_on_card = false;
void EndOn(float3 place, float3 normal) {}
static const uint scene = 0u;
static const uint frame = 0u;
static const float light_size = 0.f;
static float4 lights[1];
float Random(uint4 seed) { return 0.f; }
bool LightReal(uint light) { return false; }
float3 EyePlace(float3 place) { return place; }
float FirstRange() { return 1e7f; }
bool FirstSkyOpen(float3 origin, float3 direction, float range, float t_min) { return true; }
bool GiSampleIsSky(float sample_distance) { return false; }
float3 LightPoint(float3 from, float3 place, float size, float2 random, bool real, out float chance) {
  chance = 1.f;
  return place;
}

// PixelSpot's picture: the pixel (1, 1) and the places left of, right of, above and below it.
static const uint width = 3u;
static const uint height = 3u;
static float3 beside[4];
float4 PlaceAt(int2 pixel) {
  const int across = (pixel.x > 1) ? 1 : 0;
  const int down = (pixel.y > 1) ? 3 : 2;
  return float4(beside[(pixel.x != 1) ? across : down], 1.f);
}

static const uint smooth_edges = 0u;
#include "THE_FUNCTIONS"

struct Ask {
  float3 place;
  uint texel;
  float3 direction;  // the ray's, or the point's it goes to
  uint kind;
};
struct Answer {
  float3 origin;
  float t_min;
  float3 direction;
  float t_max;
  float3 hers;
  uint made;
};
StructuredBuffer<Ask> asks : register(t0);
RWStructuredBuffer<Answer> answers : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const Ask ask = asks[id.x];
  Answer answer = (Answer)0;
  made = false;
  sent = (RayDesc)0;
  const DrawnFace face = DrawnFaceOf(ask.texel);
  if (ask.kind == 0u) {  // P1: the start alone, by an unpacked normal
    answer.origin = OffsetRay(ask.place, face.normal, ask.direction);
    answer.hers = offsetRay(ask.place, ask.direction, face.normal);
    answer.t_min = dot(ask.direction, face.normal);
  } else if (ask.kind == 1u) {  // P2: the texel with the plant's bit, read back
    const uint marked = Marked(ask.texel, ask.place.x != 0.f);
    const DrawnFace read = DrawnFaceOf(marked);
    answer.origin = read.normal;
    answer.t_min = read.plant ? 1.f : 0.f;
    answer.hers = face.normal;
    answer.made = marked;
  } else {
    if (ask.kind == 2u) {  // the sun (PixelSunStart)
      Kept(LightRayStart(ask.place, face, ask.direction), ask.direction, SHADE_RAY_OFFSET, 1e7f);
    } else if (ask.kind == 3u) {  // a torch, by the DI passes
      DiVisible(ask.place, ask.direction, face);
    } else if (ask.kind == 4u) {  // the ambient
      Kept(RayStart(ask.place, face, ask.direction), ask.direction, RayBegin(face, AMBIENT_RAY_TMIN), 1e7f);
    } else if (ask.kind == 5u) {  // the short bounce
      Kept(ask.place, ask.direction, BounceRayTMin(length(ask.place)), 1e7f);
    } else if (ask.kind == 6u) {  // a torch, by rt_lights
      lights[0] = float4(ask.direction, 1.f);
      LightRayReaches(0u, ask.place, false, 0u, 0u, face);
    } else if (ask.kind == 9u) {  // a path's first ray (rt_path.hlsli PathTraceTexel)
      Kept(RayStart(ask.place, face, ask.direction), ask.direction, RayBegin(face, PATH_RAY_TMIN), 1e7f);
    } else if (ask.kind == 10u || ask.kind == 11u) {  // toward a kept sample, in the reuse or for the shading, by a way and a length from the place, as its callers give them
      const float3 to_hit = ask.direction - ask.place;
      SampleHidden(ask.place, face, ask.direction, 0.f, normalize(to_hit), VisibilityReach(length(to_hit), SHADE_RAY_OFFSET), (ask.kind == 10u) ? REUSE_RAY_OFFSET : SHADE_RAY_OFFSET);
    } else if (ask.kind == 12u) {  // toward ReSTIR GI's
      RAB_Surface surface = (RAB_Surface)0;
      surface.position = ask.place;
      surface.face = face;
      GiSampleVisible(surface, ask.direction, 0.f, REUSE_RAY_OFFSET);
    } else if (ask.kind == 13u) {  // toward a path's vertex, by the module
      RAB_Surface surface;
      surface.position = ask.place;
      surface.origin = ask.place;
      surface.behind = ask.place;
      surface.normal = face.normal;
      surface.face = face;
      PtVertexVisible(surface, ask.direction, 0.f);
    } else if (ask.kind == 14u) {  // the torch a texel of the paths picked
      TexelLampLit(ask.place, face, ask.direction);
    } else if (ask.kind == 8u) {
      // The ambient from a spot across the pixel; the pixels beside it on the triangle's plane, as far apart as its slope to the view has them at 2160 lines, but
      // the right one, which shows another triangle: 0.15 of that gap higher.
      const float gap = length(ask.place) * (2.f * tan(radians(17.5f)) / 2160.f);
      const float3 way = normalize(ask.place);
      const float cosine = max(-dot(way, face.normal), 0.05f);
      const float3 along = normalize(way + face.normal * cosine);
      const float3 across = cross(face.normal, along);
      beside[0] = ask.place - along * (gap / cosine);
      beside[1] = ask.place + (along + 0.15f * face.normal) * (gap / cosine);
      beside[2] = ask.place - across * gap;
      beside[3] = ask.place + across * gap;
      const float2 spot = frac(abs(ask.direction.xy) * 977.f) - 0.5f;
      Kept(RayStart(ask.place + PixelSpot(int2(1, 1), spot, face), face, ask.direction), ask.direction, RayBegin(face, AMBIENT_RAY_TMIN), 1e7f);
    } else {  // PLANTED: from the place itself, 1 mm on
      Kept(ask.place, ask.direction, REUSE_RAY_OFFSET, 1e7f);
    }
    answer.origin = sent.Origin;
    answer.t_min = sent.TMin;
    answer.direction = sent.Direction;
    answer.t_max = sent.TMax;
    answer.made = made ? 1u : 0u;
  }
  answers[id.x] = answer;
}
