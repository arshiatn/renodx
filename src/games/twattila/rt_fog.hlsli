/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
/*
 * Parts of this file come from NVIDIA's forest ray tracing sample (dx12_forest_ray_tracing 86e32b7, fog_apply.comp.hlsl), changed:
 * FogMarchAt, for the game's own fog draw.
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Ray-traced fog shadows in the games' fog pass (rt_core.hpp BindFogShadows; the helper's rt_fog traces them at a
// quarter of the render pixels each way): t43 the sun's mean visibility along each camera ray; t44 (v18) the torches'
// and fires' mean light along it (b9: rt_local_lights.hlsli's glow); t45 the positions the texels were traced from
// (rt_positions: w the distance from the camera, 0 the sky). Nothing bound: the game's fog as it was. With TWATTILA_FOG_MARCH also
// NVIDIA's fog march in their place, alone at t44, with its sizes at b10.
#ifndef SRC_GAMES_TWATTILA_RT_FOG_HLSLI_
#define SRC_GAMES_TWATTILA_RT_FOG_HLSLI_

#include "./rt_local_lights.hlsli"

Texture2D<float> t_rt_fog : register(t43);
Texture2D<float4> t_rt_fog_lights : register(t44);
Texture2D<float4> t_rt_fog_positions : register(t45);

// What the fog in full shadow keeps of its sun-lit colour (the sky's light it scatters), where that colour holds both.
// A look number (OP-164): the game's fog has one colour for both lights. NVIDIA's forest sample, which has them apart, keeps 0.2 of
// the sun's and 0.65 of the sky's [NV: dx12_forest_ray_tracing fog_common.h:369, :375]: Attila does (rt_battle_fog.hlsli FOG_KEEPS_*); this stays for the games not ported yet.
#ifndef RT_FOG_SHADE
#define RT_FOG_SHADE 0.35f
#endif

// The four fog texels around a render pixel (their centres at render pixel 4 x + 2) and their bilinear weights, each kept
// only where its centre is the pixel's kind (a surface within a factor of 2 of the pixel's distance, the sky with the sky):
// no torch glow or shade across a silhouette (DEBUG44 (d): a light rim in whole fog texels around trees against the sky
// and the far hills) [OURS: the factor: fog changes slowly with distance, so only a silhouette's step counts]. None of its kind: all four. The helper's sky texels march their camera ray as far as a far
// surface's (helpers before: sun 1, no glow, as the sky pixels took before).
void RtFogCorners(float2 render_pixel, uint width, uint height, out int2 corners[4], out float weights[4]) {
  const float2 texel = render_pixel / 4.f - 0.625f;
  const int2 base = int2(floor(texel));
  const float2 blend = texel - base;
  const int2 last = int2(width, height) - 1;
  uint positions_width, positions_height;
  t_rt_fog_positions.GetDimensions(positions_width, positions_height);
  const int2 last_position = int2(positions_width, positions_height) - 1;
  const float pixel_distance = (positions_width == 0u) ? 1.f : t_rt_fog_positions.Load(int3(int2(render_pixel), 0)).w;
  float bilinear[4];
  float kept = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    corners[corner] = clamp(base + int2(corner & 1u, corner >> 1), 0, last);
    bilinear[corner] = ((corner & 1u) != 0u ? blend.x : 1.f - blend.x) * ((corner >> 1) != 0u ? blend.y : 1.f - blend.y);
    weights[corner] = bilinear[corner];
    if (positions_width != 0u) {
      const float corner_distance = t_rt_fog_positions.Load(int3(min(corners[corner] * 4 + 2, last_position), 0)).w;
      const bool alike = (pixel_distance > 0.f) ? (corner_distance > 0.5f * pixel_distance && corner_distance < 2.f * pixel_distance)
                                                : (corner_distance <= 0.f);
      weights[corner] *= alike ? 1.f : 0.f;
    }
    kept += weights[corner];
  }
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    weights[corner] = (kept > 0.f) ? weights[corner] / kept : bilinear[corner];
  }
}

#if defined(TWATTILA_FOG_MARCH)
#include "./rt_battle_fog.hlsli"

cbuffer rt_fog_view : register(b10) {  // the smoke's own (rt_smoke_light.hlsli), one row more; nothing bound: no march
  uint4 rt_fog_state;     // x bits: 1 the march, 2 to 16 the smoke's (rt_smoke_light.hlsli); y, z the marched pixel in its block of 2 x 2; w the frame
  float4 rt_fog_grid;
  float4 rt_fog_rows[3];
  uint4 rt_fog_cells;
  uint4 rt_fog_size;      // the trace's render size, the march's texels across and down
};

// NVIDIA's march at a render pixel: its own texel and the neighbours on its side, by how near their marched pixels are; no test for
// edges: what is stored belongs to the ray, the game's own fog draw has the pixel's depth [NV: dx12_forest_ray_tracing
// fog_apply.comp.hlsl:76-133, Copyright (c) 2025-2026 NVIDIA CORPORATION & AFFILIATES, Apache License 2.0; changed: a texel without a
// value weighs nothing, one with an older frame's nothing beside one of this frame (rt_battle_fog.hlsli OldFogShare)].
float4 FogMarchAt(float2 render_pixel) {
  const int2 pixel = int2(render_pixel);
  const int2 turn = int2(rt_fog_state.yz);
  const int2 last_pixel = int2(rt_fog_size.xy) - 1;
  const int2 last_texel = int2(rt_fog_size.zw) - 1;
  const int2 own = clamp(pixel / 2, 0, last_texel);
  const int2 offset = pixel - min(own * 2 + turn, last_pixel);
  const int2 side = int2((offset.x < 0) ? -1 : 1, (offset.y < 0) ? -1 : 1);
  float4 sum = 0.f;
  float weights = 0.f;
  float4 old_sum = 0.f;
  float old_weights = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    const int2 texel = clamp(own + int2(corner & 1u, corner >> 1) * side, 0, last_texel);
    const float2 apart = abs(float2(pixel - min(texel * 2 + turn, last_pixel)));
    const float4 march = t_rt_fog_lights.Load(int3(texel, 0));
    const float weight = max(1.f - 0.5f * apart.x, 0.f) * max(1.f - 0.5f * apart.y, 0.f);
    const float4 light = float4(march.rgb, FogShareOf(march.a)) * weight;
    if (march.a >= 0.f) {
      sum += light;
      weights += weight;
    } else if (march.a > FOG_MARCH_NO_DATA) {
      old_sum += light;
      old_weights += weight;
    }
  }
  if (weights <= 0.f) {
    sum = old_sum;
    weights = old_weights;
  }
  if (weights <= 0.f) return float4(0.f, 0.f, 0.f, 1.f);
  return sum / weights;  // on a marched pixel the three others weigh 0: that texel alone, as in the sample
}
#endif

// The factor for the fog's sun-lit colour at a render pixel (RtFogCorners' texels).
float RtFogSun(float2 render_pixel) {
#if defined(TWATTILA_FOG_MARCH)
  if ((rt_fog_state.x & 1u) != 0u) return lerp(RT_FOG_SHADE, 1.f, FogMarchAt(render_pixel).a);
#endif
  uint width, height;
  t_rt_fog.GetDimensions(width, height);
  if (width == 0u) return 1.f;
  int2 corners[4];
  float weights[4];
  RtFogCorners(render_pixel, width, height, corners, weights);
  float visible = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    visible += weights[corner] * t_rt_fog.Load(int3(corners[corner], 0));
  }
  return lerp(RT_FOG_SHADE, 1.f, visible);
}

// The torches' and fires' light in the fog at a render pixel (RtFogCorners' texels), times the glow setting; 0 unbound.
float3 RtFogLights(float2 render_pixel) {
#if defined(TWATTILA_FOG_MARCH)
  if ((rt_fog_state.x & 1u) != 0u) return FogMarchAt(render_pixel).rgb * asfloat(rt_light_count.y);
#endif
  uint width, height;
  t_rt_fog_lights.GetDimensions(width, height);
  if (width == 0u) return 0.f;
  int2 corners[4];
  float weights[4];
  RtFogCorners(render_pixel, width, height, corners, weights);
  float3 light = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 4u; ++corner) {
    light += weights[corner] * t_rt_fog_lights.Load(int3(corners[corner], 0)).rgb;
  }
  return light * asfloat(rt_light_count.y);
}

#endif  // SRC_GAMES_TWATTILA_RT_FOG_HLSLI_
