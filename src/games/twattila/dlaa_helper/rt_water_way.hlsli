/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water between two places of a light's way (R-2386): the way goes straight through and loses what the sheets mirror and what the water under them
// takes [NV: RTX Remix a437ee8 integrator_indirect.slangh:236, rtx_options.cpp:434, :492, :514: its bounce rays at Low, Medium and High; RTXDI
// fdbd9b3 FullSample RAB_PathTracer.hlsli:175-223, no vertex at a sheet]. RT_HIT_MATERIALS builds alone, behind rt_material_hits.hlsli.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_WATER_WAY_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_WATER_WAY_HLSLI_

struct Water {
  float3 loss;     // HIT_CONSTANT_WATER_LOSS, _LOSS_WAY
  float loss_way;
};

// What the water leaves of the light that a place `height` under its sheet gets on the last `way` metres. The game's numbers mean the way there and
// back, so a way takes it once, going down, and the way up takes none [FORCED by the game's two laws, aa_rr_guides.cs_5_0.hlsl BedShare; RTXPT's
// sigma means one way and is taken on each, PathTracerHandleHit.hlsli:239-247].
float3 WaterLoss(Water water, float height, float way) {
  return (water.loss_way < 0.f) ? exp(-water.loss * way) : exp(-water.loss * height - water.loss_way * way);
}

// What a sheet lets through at `cosine` between the way and its normal.
float WaterThrough(float f0, float cosine) { return (1.f - f0) * (1.f - pow(1.f - saturate(cosine), 5.f)); }

// The next sheet on a way.
struct Sheet {
  bool met;
  bool from_above;
  float at;      // metres from the way's start
  float cosine;  // between the way and the sheet's normal
  float f0;
  Water water;
};
Sheet NextSheet(float3 start, float3 direction, float from, float to) {
  RayDesc ray;
  ray.Origin = start;
  ray.Direction = direction;
  ray.TMin = from;
  ray.TMax = to;
  // Water is always opaque there; cloth, which shares its bit, never is (rt_d3d12.hpp WATER_INSTANCE).
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, WATER_AT_HITS, ray);
  query.Proceed();
  Sheet sheet = (Sheet)0;
  sheet.met = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
  [branch] if (sheet.met) {
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const float3 normal = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), direction).face_normal;
    const HitSurface surface = hit_surfaces[hit_words[record_index].x];
    sheet.from_above = normal.y > 0.f;  // it faces the ray
    sheet.at = query.CommittedRayT();
    sheet.cosine = -dot(direction, normal);
    sheet.f0 = asfloat(surface.constants[HIT_CONSTANT_WATER_F0]);
    sheet.water.loss = asfloat(uint3(surface.constants[HIT_CONSTANT_WATER_LOSS], surface.constants[HIT_CONSTANT_WATER_LOSS + 1u], surface.constants[HIT_CONSTANT_WATER_LOSS + 2u]));
    sheet.water.loss_way = asfloat(surface.constants[HIT_CONSTANT_WATER_LOSS_WAY]);
  }
  return sheet;
}

// What the water on the straight way of `length` metres from `start` leaves of the light that comes from its end. `crossed`: a sheet lies between.
// A second sheet close behind the first (a river over a plane) is no second water [NV: RTXPT 303b408 PathTracerHandleHit.hlsli:252-269, false hits].
float3 WaterOnWay(float3 start, float3 direction, float length, out bool crossed) {
  crossed = false;
  const uint2 heights = hit_frame[0].water_heights;
  [branch] if (heights.y == 0u || !HitSceneIsNow()) return 1.f;  // no water in the scene, or another frame's
  const float highest = WaterHeight(heights.y);
  const float start_height = GlobalPlace(start).y;
  const float end_height = start_height + direction.y * length;
  [branch] if (min(start_height, end_height) > highest) return 1.f;
  float3 left = 1.f;
  Water water = (Water)0;
  bool inside = false;  // under water, come from above it
  bool risen = false;
  float entered = 0.f;
  float top = 0.f;
  float at = PATH_RAY_TMIN;
  [loop] for (uint count = 0u; count < 3u; ++count) {
    const Sheet sheet = NextSheet(start, direction, at, length);
    if (!sheet.met) break;
    crossed = true;
    if (sheet.from_above && !inside) {
      left *= WaterThrough(sheet.f0, sheet.cosine);
      // The campaign's fog of war dims all of the game's sea (05A111E1). By the join's numbers, as at a hit (ReadHitMaterial).
      [branch] if (hit_ground[GROUND_FRAME].x != 0u) {
        const Shroud shroud = ReadShroud((GroundInputs)0);
        const float2 uv = ShroudPlace(shroud, GlobalPlace(start + direction * sheet.at).xz);
        [branch] if (shroud.enabled) left *= ShroudColour(uv, HitShroud(uv), 1.f);
      }
      inside = true;
      water = sheet.water;
      entered = sheet.at;
      top = start_height + direction.y * sheet.at;
    } else if (!sheet.from_above) {
      if (!risen) left *= WaterThrough(sheet.f0, sheet.cosine);
      inside = false;
      risen = true;
    }
    at = sheet.at + max(1e-3f, 1e-4f * sheet.at);
    if (at >= length) break;
  }
  // From one place under water to another: a sheet over the start says so [NV: vk_gltf_renderer ec55fd4 gltf_pathtrace.slang:735-743, a probe ray].
  [branch] if (!crossed && max(start_height, end_height) < highest) {
    const Sheet over = NextSheet(start, float3(0.f, 1.f, 0.f), 0.f, highest - start_height + 1.f);
    inside = over.met && !over.from_above;
    water = over.water;
    top = start_height + over.at;
  }
  if (inside) left *= WaterLoss(water, max(top - end_height, 0.f), length - entered);
  return left;
}

// The same of a path's part, `first`: its first. One that starts at the water's own pixel meets none: the sheet in the scene may be a frame old, and
// seen flat it would stand before the ray's start here and there [NV: RTXDI FullSample GlassPass.hlsl:128-130, the glass' own ray meets solid things alone].
static bool water_dry_start = false;
float3 PathWaterLeft(bool first, float3 start, float3 direction, float length) {
  bool crossed = false;
  const float3 left = (first && water_dry_start) ? 1.f : WaterOnWay(start, direction, length, crossed);
  way_crossed_water = crossed || (!first && way_crossed_water);
  return left;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_WATER_WAY_HLSLI_
