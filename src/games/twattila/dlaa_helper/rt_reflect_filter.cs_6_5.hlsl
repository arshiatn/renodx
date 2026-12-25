/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's reflections and specular occlusion after their samples (rt_path.hlsli ReflectPixel; Tales of Arise's
// 0x7A1E0D1E in metres): the accumulation kept for the next frame, then filtered across the surface as far as the lobe
// is wide (none for mirrors, up to 5 x 5 for the roughest traced; 5 x 5 at every roughness for the occlusion's
// rays round the normal; weighted by how near each neighbour lies to this pixel's plane and how alike the
// normals are) into the shared outputs: the reflection (rgb, the share of samples that
// met a surface) and the specular occlusion. Steadier Water Reflections (PATH_REFLECT_STEADY): a mirror's (one ray, no
// history: calm water) within the range of its 5 x 5 neighbours on its surface that met one too, a little past it (what it
// shows of a surface the screen doesn't is a few paths' guess each frame: lone dots jumping about). Not run for a request
// whose outputs are its samples as they come (PATH_REFLECT_WHOLE: ReflectPixel writes both outputs).
// STEADY_OWN_LAST (R-1535 test switch, build.ps1 RENODX_TW_CONTROL_DEFINES; unset: today's): the pixel's own value of
// the frame before (specular_history, this pass's last write there, where PATH_SPECULAR_HISTORY says it is last
// frame's) joins the range. Why: the clamp's bias on water1 (gq1's paired dumps, w9fix_1208 steady_bias.py) sits in
// 0.2 % of the pixels, the true picture's own one-pixel peaks and dips (a reflected thin edge, noise-free there: cut
// every frame), 96 % of it; its noise cut comes from the pixels inside the true range (92 %). A feature that is there
// frame after frame is no outlier; a lone dot is rarely there twice. [REF: NRD 5a28bc77 RELAX_AntiFirefly.cs.hlsl: the
// centre clamped to its 3 x 3 ring's luminance range, the same family; OURS: the pixel's own last value as one more
// member of the window, which only widens the range (no history blended in: the output stays this frame's value).]
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_reflect_filter.h -Vn RT_REFLECT_FILTER.
#include "./rt_path.hlsli"

static const int STEADY_RADIUS = 2;
static const float STEADY_MARGIN = 0.1f;  // of the neighbours' range, each way

// The group's pixels and as far around them as the widest filter reaches (its radius at roughness 1, STEADY_RADIUS):
// each one's position, normal, accumulation and occlusion loaded (its normal found) once a group, not by every pixel that
// filters with it (up to 25 of them: Nsight GPU Trace at 4K, L2 87%). Past the screen's edge the edge's, as the clamped
// neighbours were.
static const int TILE_REACH = 2;
static const int TILE_SIZE = 8 + 2 * TILE_REACH;
groupshared float4 tile_position[TILE_SIZE * TILE_SIZE];
groupshared float3 tile_normal[TILE_SIZE * TILE_SIZE];  // PixelNormal's (0: the sky, or no guides)
groupshared float4 tile_accumulated[TILE_SIZE * TILE_SIZE];
groupshared float tile_open[TILE_SIZE * TILE_SIZE];

// A neighbour's weight on a pixel's surface (its `normal`, `position`): how near it lies to the pixel's plane (within
// `plane_tolerance`), how alike the normals are.
float SurfaceWeight(float3 normal, float4 position, float plane_tolerance, float4 neighbour_position, float3 neighbour_normal) {
  const float plane_distance = abs(dot(neighbour_position.xyz - position.xyz, normal));
  return saturate(1.f - plane_distance / plane_tolerance) * pow(saturate(dot(normal, neighbour_normal)), 8.f);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex) {
  const int2 tile_origin = int2(group.xy * 8u) - TILE_REACH;
  for (uint texel = index; texel < (uint)(TILE_SIZE * TILE_SIZE); texel += 64u) {
    const uint2 pixel = (uint2)clamp(tile_origin + int2(texel % TILE_SIZE, texel / TILE_SIZE), 0, int2(width, height) - 1);
    const float4 texel_position = positions[pixel];
    tile_position[texel] = texel_position;
    float3 texel_normal = 0.f;
    if (texel_position.w > 0.f && (path_flags & PATH_GUIDES) != 0u) {
      texel_normal = PixelNormal(pixel, texel_position);
#if defined(REFLECT_WHOLE_FORM)
      // Whole, a pixel whose material does not shine holds no light and no share (ReflectPixel): it weighs nothing for its
      // neighbours, or their share fell under 1 and the game's environment came in beside it.
      if ((path_flags & PATH_REFLECT_ENVIRONMENT) != 0u && GuideHas(guide_normals[pixel].a, NO_SHINE_MARK)) texel_normal = 0.f;
#endif
    }
    tile_normal[texel] = texel_normal;
    tile_accumulated[texel] = specular_accumulated[pixel];
    tile_open[texel] = specular_meta[pixel].x;
  }
  GroupMemoryBarrierWithGroupSync();
  if (id.x >= width || id.y >= height) return;
  const uint center_texel = (thread.y + TILE_REACH) * TILE_SIZE + thread.x + TILE_REACH;
  const float4 center = tile_accumulated[center_texel];
  const float2 center_meta = specular_meta[id.xy];
#if defined(STEADY_OWN_LAST)
  const float4 own_last = specular_history[id.xy];
#endif
  specular_history[id.xy] = center;
  specular_meta_history[id.xy] = center_meta;
  const float4 position = tile_position[center_texel];
  if (position.w <= 0.f || (path_flags & PATH_GUIDES) == 0u) {
    reflection[id.xy] = 0.f;
    StoreOpen(id.xy, 1.f);
    return;
  }
#if defined(REFLECT_WHOLE_FORM)
  // Such a pixel's own values, as the denoisers leave them: no light, share 1.
  if ((path_flags & PATH_REFLECT_ENVIRONMENT) != 0u && GuideHas(guide_normals[id.xy].a, NO_SHINE_MARK)) {
    reflection[id.xy] = float4(0.f, 0.f, 0.f, 1.f);
    StoreOpen(id.xy, 1.f);
    return;
  }
#endif
  const float3 normal = tile_normal[center_texel];
  const float guide = saturate(guide_roughness[id.xy]);
  const float roughness = GuideRoughness(guide);
  // ReflectPixel's `traced`. Where no ray draws the reflection and the occlusion's go round the normal, as wide at every roughness
  // [NV: RTXPT v1.9.0 AOSpatialPass.hlsl, one kernel for all]. MUTANT_REFLECT_OCCLUSION_SHORT (tests): as the lobe's.
  const bool traced = (path_flags & PATH_REFLECTIONS) != 0u
                      && ((REFLECT_WHOLE_BUILD && (path_flags & PATH_REFLECT_ENVIRONMENT) != 0u) || WaterLobeWords(id.xy).x != 0u || roughness <= ROUGH_LIMIT);
#if defined(MUTANT_REFLECT_OCCLUSION_SHORT)
  const bool one_width = false;
#else
  const bool one_width = !traced && (lights_in_bounce & LIGHTS_OCCLUSION_NORMAL) != 0u;
#endif
  const int radius = (one_width ? 2 : (int)round(saturate(TracedLobeRoughness(id.xy, guide) * 3.f) * 2.f));
  const float plane_tolerance = 0.02f + 0.020003827f * position.w;
  float3 lit = 0.f;
  float share = 0.f;
  float open = 0.f;
  float weights = 0.f;
  [loop]
  for (int y = -radius; y <= radius; ++y) {
    [loop]
    for (int x = -radius; x <= radius; ++x) {
      const uint texel = center_texel + y * TILE_SIZE + x;
      const float4 neighbour_position = tile_position[texel];
      if (neighbour_position.w <= 0.f) continue;
      const float weight = (radius + 1.f - abs(x)) * (radius + 1.f - abs(y))
                           * SurfaceWeight(normal, position, plane_tolerance, neighbour_position, tile_normal[texel]);
      const float4 neighbour = tile_accumulated[texel];
      lit += neighbour.rgb * neighbour.a * weight;
      share += neighbour.a * weight;
      open += tile_open[texel] * weight;
      weights += weight;
    }
  }
  float4 filtered = (weights > 0.f) ? float4((share > 0.f) ? lit / share : 0.f, share / weights) : center;
  if (radius == 0 && (path_flags & PATH_REFLECT_STEADY) != 0u && filtered.a > 0.f) {
    float3 low = 65504.f;
    float3 high = 0.f;
    [loop]
    for (int y = -STEADY_RADIUS; y <= STEADY_RADIUS; ++y) {
      [loop]
      for (int x = -STEADY_RADIUS; x <= STEADY_RADIUS; ++x) {
        if (x == 0 && y == 0) continue;
        const uint texel = center_texel + y * TILE_SIZE + x;
        const float4 neighbour_position = tile_position[texel];
        const float4 neighbour = tile_accumulated[texel];
        if (neighbour_position.w <= 0.f || neighbour.a <= 0.f
            || SurfaceWeight(normal, position, plane_tolerance, neighbour_position, tile_normal[texel]) <= 0.f) continue;
        low = min(low, neighbour.rgb);
        high = max(high, neighbour.rgb);
      }
    }
#if defined(STEADY_OWN_LAST)
    // Only beside neighbours that met a surface (alone, the pixel stays as it was).
    if (all(high >= low) && (path_flags & PATH_SPECULAR_HISTORY) != 0u && own_last.a > 0.f) {
      low = min(low, own_last.rgb);
      high = max(high, own_last.rgb);
    }
#endif
    if (all(high >= low)) {
      const float3 margin = STEADY_MARGIN * (high - low);
      filtered.rgb = clamp(filtered.rgb, low - margin, high + margin);
    }
  }
#if defined(REFLECT_WHOLE_FORM)
  // The material ReflectPixel divided out, by the same normal, roughness and view; the centre's own mark, never a mean of marks.
  const float4 f0_texel = specular_f0_guide[id.xy];
  if ((path_flags & (PATH_REFLECT_ENVIRONMENT | PATH_REFLECT_MATERIAL)) == (PATH_REFLECT_ENVIRONMENT | PATH_REFLECT_MATERIAL) && f0_texel.a < 0.5f) {
    filtered.rgb *= FilterFactor(LobeF0(f0_texel.rgb), ReflectAlpha(GuideRoughness(saturate(guide_roughness[id.xy]))), normal, normalize(Camera() - position.xyz));
    if (filtered.a > 0.f) filtered.a = 2.f;
  }
#endif
  reflection[id.xy] = filtered;
  StoreOpen(id.xy, (weights > 0.f) ? open / weights : center_meta.x);
}
