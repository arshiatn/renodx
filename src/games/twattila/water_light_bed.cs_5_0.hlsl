/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Water Caustics, step 3: for each pixel of the game's picture of the bed, how the waves change the bed's light there: the water shaders
// take that picture's colour x (1 + this). The game lit the bed as if the water were not there, so the sun's share of its light is
// replaced: share x (caustics - 1), none lost or added on the whole.
#include "./water_light.hlsli"

Texture2D<float> scene_depth : register(t0);           // before the water
Texture2D<float4> scene_normal : register(t1);         // the G-buffer's, the bed's until the water is drawn
Texture2DArray<float4> wave_map : register(t2);
Texture2DArray<float> wave_depth : register(t3);
Texture2DArray<float> light_slices : register(t4);     // level x 8 + slice, with mips
Texture2D<float> sun_occlusion : register(t5);         // sun_visibility's bit 1: the rays' occlusion, or the sun draw's mask
Texture2D<float> game_shadow_map : register(t6);       // its bit 2: the game's sun map
SamplerState anisotropic_clamp : register(s0);
SamplerComparisonState game_shadow_sampler : register(s1);
cbuffer shadowmap_PS : register(b2) {
  float4 game_shadow[45];
};
#ifdef WATER_LIGHT_MARKS
RWTexture2DArray<uint> marks : register(u0);  // a texel a tile of a slice (level x 8 + slice), cleared to 0 each frame; 1: read below
#else
RWTexture2D<float4> bed_light : register(u0);
#endif

// A half-size picture's pixel has its middle on a border of texels: a little over it, or its rounding picks a side by the pixel.
int2 SceneTexel(int2 pixel) {
  return int2(min((float2(pixel) + 0.5f) * inverse_bed_size * view_texels + 0.01f, view_texels - 1.f));
}

// xyz: the bed's place from the eye; w: its depth along the view (0: the sky).
float4 BedAt(int2 pixel) {
  const int2 texel = SceneTexel(clamp(pixel, 0, int2(1.f / inverse_bed_size + 0.5f) - 1));
  const float depth = scene_depth[texel];
  const float4 clip = float4((float2(texel) + 0.5f) / view_texels * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f);
  const float4 place = float4(dot(clip, clip_to_eye[0]), dot(clip, clip_to_eye[1]), dot(clip, clip_to_eye[2]), dot(clip, clip_to_eye[3]));
  return (depth < 1.f) ? float4(place.xyz / place.w, 1.f / place.w) : (float4)0.f;
}

// The water's height over the eye at a place of the finest level that holds it; false: no water drawn there.
bool WaterHeight(float2 place, out float height) {
  height = 0.f;
  [loop] for (uint level = 0u; level < WATER_LIGHT_LEVELS; ++level) {
    const float2 uv = (place - levels[level].xy) / levels[level].z;
    if (levels[level].w == 0.f || any(uv < 0.f) || any(uv >= 1.f)) continue;
    const float drawn = wave_depth.Load(int4(uv * float(WATER_LIGHT_POINTS), level, 0));
    height = height_base + (drawn - 0.5f) * WATER_LIGHT_HEIGHTS;
    return drawn > 0.f;
  }
  return false;
}

// The step to the next pixel, of the two neighbours' the shorter: none across an edge.
float3 Step(float3 before, float3 here, float3 after) {
  const float3 back = here - before;
  const float3 ahead = after - here;
  return (dot(back, back) < dot(ahead, ahead)) ? back : ahead;
}

// What the game's cascade leaves of the sun at a place: the sun draw's own filter (C64DB947's four gathers are these 3 x 3 taps, weights
// 1 2 1 / 2 3 2 / 1 2 1); 1 outside of it.
float CascadeLight(float4 place, uint cascade) {
  if (float(cascade) >= game_shadow[34].w) return 1.f;
  const float4 lit = float4(dot(place, game_shadow[2u + 4u * cascade]), dot(place, game_shadow[3u + 4u * cascade]),
                            dot(place, game_shadow[4u + 4u * cascade]), dot(place, game_shadow[5u + 4u * cascade]));
  const float3 at = lit.xyz / lit.w;
  const float4 bounds = game_shadow[41u + cascade];
  if (any(at.xy < bounds.xy) || any(at.xy > bounds.zw)) return 1.f;
  float light = 0.f;
  [unroll] for (int y = -1; y <= 1; ++y) {
    [unroll] for (int x = -1; x <= 1; ++x) {
      light += float(3 - abs(x) - abs(y)) * game_shadow_map.SampleCmpLevelZero(game_shadow_sampler, at.xy, at.z, int2(x, y));
    }
  }
  return light / 15.f;
}

// What the sun draw left of the sun on the bed: its map (the last tenth of a cascade goes over to the next, the last one's end to full
// light), times what the mask at its t49 left (contact shadows, smoke). With rays their own picture alone.
// [OURS OP-647: tested at the bed, on the game's straight line to the sun, not where the light enters the water (Ray Tracing Gems II ch. 30.3.2): our
// light replaces the one the game laid on the bed.]
float SunVisibility(int2 texel, float4 bed) {
  float visibility = 1.f;
  if ((sun_visibility & 2u) != 0u) {
    const uint cascade = uint(dot(float4(bed.w >= float4(game_shadow[37].x, game_shadow[38].x, game_shadow[39].x, game_shadow[40].x)), 1.f));
    if (float(cascade) < game_shadow[34].w) {
      const float4 place = float4(bed.xyz + eye - game_shadow[35].xyz * game_shadow[34].z, 1.f);
      const bool last = float(cascade) == game_shadow[34].w - 1.f;
      const float end = game_shadow[37u + cascade].x;
      const float fade = (end - game_shadow[36u + cascade].x) * (last ? game_shadow[34].y : game_shadow[34].x);
      const float over = saturate((bed.w - end + fade) / max(fade, 1e-6f));
      visibility = CascadeLight(place, cascade);
      if (over > 0.f) visibility = lerp(visibility, CascadeLight(place, last ? 4u : cascade + 1u), over);  // 4: over every count, so lit
    }
  }
  if ((sun_visibility & 1u) != 0u) visibility *= 1.f - sun_occlusion[texel];
  return visibility;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#ifndef WATER_LIGHT_MARKS
  bed_light[id.xy] = (float4)0.f;
#endif
  const int2 pixel = int2(id.xy);
  const float4 bed = BedAt(pixel);
  const float3 to_sun = -lighting[0].yzw;
  float surface;
  if (bed.w == 0.f || to_sun.y < 0.05f || !WaterHeight(bed.xz, surface) || surface <= bed.y) return;

  const float3 step_x = Step(BedAt(pixel - int2(1, 0)).xyz, bed.xyz, BedAt(pixel + int2(1, 0)).xyz);
  const float3 step_y = Step(BedAt(pixel - int2(0, 1)).xyz, bed.xyz, BedAt(pixel + int2(0, 1)).xyz);
  float caustics = 0.f;
  float left = 1.f;
  [loop] for (uint level = 0u; level < WATER_LIGHT_LEVELS; ++level) {
    const float4 mean = wave_map.Load(int4(0, 0, level, WATER_LIGHT_LAST_MIP));
    if (levels[level].w == 0.f || mean.w <= 0.f) continue;
    const float2 way = LightThrough(WaveNormal(mean)).xy;
    // Where the bed point's light enters level water; the wave's own height read there [NV: 30.3 step 2: her rays start at each point's own
    // height; on the game's seas and rivers the two land within 1 cm of each other for 99 of 100 points down to 1.5 m, 3 cm down to 6 m].
    float depth = surface - bed.y;
    float entry;
    if (WaterHeight(bed.xz - depth * way, entry) && entry > bed.y) depth = entry - bed.y;
    const float2 uv = (bed.xz - depth * way - levels[level].xy) / levels[level].z;
    // The level's last tenth goes over to the next one's; its rim, where light from beyond it is missing, is not read.
    const float2 inside = min(uv, 1.f - uv);
    const float share = left * saturate((min(inside.x, inside.y) - 0.02f) / 0.08f);
    if (share <= 0.f) continue;
    const float2 gradient_x = (step_x.xz + step_x.y * way) / levels[level].z;
    const float2 gradient_y = (step_y.xz + step_y.y * way) / levels[level].z;
    uint slice = 0u;
    [loop] while (slice < WATER_LIGHT_SLICES - 1u && depth > WaterDepthOf(slice)) ++slice;
#ifdef WATER_LIGHT_MARKS
    // The texels the two reads take: half the pixel's longer side to each side, and those of the coarser mip (one more: the graphics card
    // rounds its choice).
    const float2x2 sides = float2x2(gradient_x, gradient_y) * float(WATER_LIGHT_TEXELS);
    const float longer = max(length(sides[0]), length(sides[1]));
    const float shorter = max(max(abs(determinant(sides)) / max(longer, 1e-6f), longer / 16.f), 1.f);
    const float reach = 0.5f * longer + exp2(ceil(log2(shorter)) + 2.f) + 1.f;
    const int2 low = int2(clamp((uv * float(WATER_LIGHT_TEXELS) - reach) / float(WATER_LIGHT_TILE), 0.f, float(WATER_LIGHT_TILES - 1u)));
    const int2 high = int2(clamp((uv * float(WATER_LIGHT_TEXELS) + reach) / float(WATER_LIGHT_TILE), 0.f, float(WATER_LIGHT_TILES - 1u)));
    [loop] for (int y = low.y; y <= high.y; ++y) {
      [loop] for (int x = low.x; x <= high.x; ++x) {
        marks[uint3(x, y, level * WATER_LIGHT_SLICES + slice)] = 1u;
        if (slice > 0u) marks[uint3(x, y, level * WATER_LIGHT_SLICES + slice - 1u)] = 1u;
      }
    }
#else
    const float first = (slice == 0u) ? 0.f : WaterDepthOf(slice - 1u);
    const float shallow = (slice == 0u) ? 1.f : light_slices.SampleGrad(anisotropic_clamp, float3(uv, level * WATER_LIGHT_SLICES + slice - 1u), gradient_x, gradient_y);
    const float deep = light_slices.SampleGrad(anisotropic_clamp, float3(uv, level * WATER_LIGHT_SLICES + slice), gradient_x, gradient_y);
    caustics += share * lerp(shallow, deep, saturate((depth - first) / (WaterDepthOf(slice) - first)));
#endif
    left -= share;
  }
#ifndef WATER_LIGHT_MARKS
  caustics += left;  // outside every level: level water

  // The sun's share of the bed's light as the game's sun light draw has it (light_bounce.hlsli BounceDiffuseBound, without the albedo):
  // its shadow is on that light already, so what the sun keeps stands above and below the line, or the pattern pales in half shade.
  const int2 texel = SceneTexel(pixel);
  const float3 normal = normalize(scene_normal[texel].xyz * 2.f - 1.f);
  const float3 cube_normal = normalize(normal * float3(1.f, 4.f, 1.f));
  const float3 weights = cube_normal * cube_normal;
  const float2 scales = (lighting[11].x > 0.f) ? float2(0.004f, 1.44f) : float2(1.f, 1.f);
  const float3 sun = lighting[1].xyz * (max(dot(normal, to_sun), 0.f) * scales.x * SunVisibility(texel, bed));
  const float3 sky = scales.y * (weights.x * lighting[(cube_normal.x < 0.f) ? 3 : 2].xyz + weights.y * lighting[(cube_normal.y < 0.f) ? 5 : 4].xyz
                                 + weights.z * lighting[(cube_normal.z < 0.f) ? 7 : 6].xyz);
  bed_light[id.xy] = float4(max(strength * (caustics - 1.f) * sun / max(sun + sky, 1e-6f), -1.f), 0.f);
#endif
}
