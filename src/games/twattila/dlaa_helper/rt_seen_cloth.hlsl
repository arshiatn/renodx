/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which pixels show table cloth: awnings, tents and banners, whose draws leave no mark (rt_seen_cloth.hlsli). [OURS OP-684, to find the seen
// surface's material: a short ray across the drawn place, for the game draws these with the shader and the stencil reference of its houses and
// posts. RTXPT and RTX Remix have the material from the ray or draw that made their first surface (PathTracerHandleHit.hlsli:80-90).]
// Build (build.ps1): dxc -T cs_6_5, and -T cs_6_9 -D OPACITY_MICROMAPS. A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here.
#include "./rt_scene.hlsli"
#include "./rt_seen_cloth.hlsli"

RWTexture2D<uint4> light_surface : register(u78);  // rt_di_surface.hlsli's

cbuffer Dispatch : register(b1) {
  uint work;  // SEEN_CLOTH_*
};

// Whether the surface the camera's way meets at the pixel's place is table cloth, at a point where its picture says cloth (rt_sun.hlsli ShownSheet's ray).
bool ShowsTableCloth(float4 position) {
  const float offset = SurfaceOffset(position.w);
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  RayDesc shown;
  shown.Origin = position.xyz + to_camera * (2.f * offset);
  shown.Direction = -to_camera;
  shown.TMin = 0.f;
  shown.TMax = 4.f * offset;
  // Water at the rays' hits stands in the same bit, always opaque; table cloth never is [NV: RTXDI SampleScene.cpp:328-338, RAB_VisibilityTest.hlsli:37-39:
  // one mask bit, parted by the ray's cull flag; RTX Remix a437ee8 integrator_indirect.slangh:263-269].
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, TABLE_CLOTH, shown);
  while (query.Proceed()) {
    if (CANDIDATE_PASSES(query)) query.CommitNonOpaqueTriangleHit();
  }
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT
         && ClothAt(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics());
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  if (work == SEEN_CLOTH_MARK) {
    // As the draw's mark stands there (rt_light_surface.cs_5_0.hlsl), so the memory of the last frame's surfaces has it too; the game's own
    // light model alone (MaterialIsSheet).
    if (seen_cloth[id.xy] != 0.f) {
      const uint4 texel = light_surface[id.xy];
      if ((texel.w & 3u) == 1u) light_surface[id.xy] = uint4(texel.xyz, texel.w | LIGHT_SURFACE_SHEET);
    }
    return;
  }
  const float4 position = positions[id.xy];
  bool cloth = false;
  [branch] if (work == SEEN_CLOTH_FIND && position.w > 0.f) cloth = ShowsTableCloth(position);
  seen_cloth[id.xy] = cloth ? 1.f : 0.f;
}
