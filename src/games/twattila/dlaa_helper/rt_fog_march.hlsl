/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
/*
 * Parts of this file come from NVIDIA's forest ray tracing sample (dx12_forest_ray_tracing 86e32b7, fog_raymarch.comp.hlsl and
 * fog_common.h), changed: the game's own fog curve in place of the sample's density, places from the eye, the game's units.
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

// NVIDIA's fog march (rt_d3d12.hpp Record, bridge v81): a texel for each 2 x 2 render pixels, one of its four pixels a frame in turn. The
// camera's ray through the stretch that holds fog, in 32 to 96 steps, each weighed by how much more of the picture the game's own fog
// covers behind it: rays toward the sun on every few steps, then the mean with the last frames. The game's fog draw reads it
// (../rt_fog.hlsli FogMarchAt).
// Build (build.ps1, as rt_smoke_light): dxc -T cs_6_5 -D PATH_REGIR -Fh rt_fog_march.h -Vn RT_FOG_MARCH; with -T cs_6_9 -D OPACITY_MICROMAPS
// RT_FOG_MARCH_OMM. A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here, without RTXDI's include path.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_smoke_map.hlsli"

cbuffer FogMarchPass : register(b1) {  // rt_d3d12.hpp Record's, 8 words
  uint2 march_size;        // texels across and down: (render size + 1) / 2
  uint march_bits;         // 1 the history holds, 2 torches asked, 4 they are real ones
  float units_per_metre;
  float2 torch_grid_eye;   // the eye from the torch grid's first corner (free: nothing reads it yet)
  float march_far;         // view depth where a sky ray ends
  uint march_unused;
};
cbuffer FogMarchLast : register(b2) {
  float4 march_last_rows[3];  // rows 0, 1 and 3 of the last march's camera, for places from this frame's eye
};
Texture2D<float4> march_last : register(t8, space4);  // last frame's march
RWTexture2D<float4> march : register(u6, space4);     // rgb the torches' mean light in the fog, a the sun's share of it; a < 0: no fog seen yet

static const float MARCH_SKIP = 2.f;           // metres a shadow ray leaves out at its start [NV: fog_raymarch.comp.hlsl:103]
static const float MARCH_SUN_RANGE = 10000.f;  // metres toward the sun [NV: fog_common.h:335]
static const float MARCH_NO_FOG = 1e-4f;       // the most fog a ray may hold and still count as one without
static const float MARCH_NO_DATA = -1.f;        // the sun's share of a texel without a value
static const float MARCH_KEEPS = 0.92f;        // of the last frame [NV: renderer.hpp:1003]
static const float3 MARCH_LUMINANCE = float3(0.2126f, 0.7152f, 0.0722f);

struct FogRay {
  float4 a, b, c;  // rt_battle_fog.hlsli
  float level;
  float climb;
  float eye_height;
};
// How much of the picture the game's fog covers on the first `way` of the ray.
float FogTo(FogRay ray, float way) { return BattleFogOf(ray.a, ray.b, ray.c, way, way * ray.level, ray.eye_height + ray.climb * way).x; }

// Closer steps near the camera [NV: fog_common.h:231-250].
float StepPlace(float share) { return (exp(3.f * share) - 1.f) / (exp(3.f) - 1.f); }

// The last frame's value is held to 0.5 to 2 times this one's brightness [NV: fog_raymarch.comp.hlsl:366-369].
float KeptShare(float last, float now) { return clamp(last, 0.5f * now, 2.f * now) / max(last, 1e-12f); }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= march_size)) return;
  const uint2 render = uint2(width, height);
  const uint turn = frame & 3u;  // [NV: renderer.cpp:2430-2440]
  const uint2 pixel = min(id.xy * 2u + uint2(((turn + 1u) >> 1u) & 1u, turn & 1u), render - 1u);
  const float4 toward_sun = sun[uint2(0, 0)];
  const float3 camera = sun[uint2(1, 0)].xyz;  // about 0 (places are from the eye); GlobalPlace gives the world's
  const float4 position = positions[pixel];
  float3 direction;
  float way;
  if (position.w > 0.f) {
    way = distance(position.xyz, camera);
    direction = (position.xyz - camera) / max(way, 1.0003276e-3f);
  } else {
    // The pixel's ray as rt_fog.cs_6_5.hlsl has it (no camera rows: way 0).
    const float2 ndc = (float2(pixel) + 0.5f) / float2(render) * float2(2.f, -2.f) + float2(-1.f, 1.f);
    const float3 along = cross(view_projection[0].xyz - ndc.x * view_projection[3].xyz, view_projection[1].xyz - ndc.y * view_projection[3].xyz);
    const float along_length = length(along);
    direction = along / max(along_length, 1e-30f) * ((dot(along, view_projection[3].xyz) < 0.f) ? -1.f : 1.f);
    way = (along_length > 0.f) ? march_far / max(dot(direction, view_projection[3].xyz), 1e-3f) : 0.f;
  }
  const bool sun_there = toward_sun.w != 0.f;
  const bool torches = (march_bits & 2u) != 0u;
  FogRay ray;
  ray.a = sun[uint2(BATTLE_FOG_TEXEL, 0)];
  ray.b = sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)];
  ray.c = sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  ray.level = length(direction.xz);
  ray.climb = direction.y;
  ray.eye_height = GlobalPlace(camera).y;
  const bool by_metres = ray.c.w != BATTLE_FOG_MARK;  // the game's fog is not known yet
  float2 stretch = float2(0.f, way);
  float most = 1.f;
  if (!by_metres) {
    stretch = BattleFogStretch(ray.a, ray.b, ray.c, way, ray.level, ray.eye_height, ray.climb);
    most = (stretch.x < stretch.y) ? max(FogTo(ray, 0.5f * (stretch.x + stretch.y)), FogTo(ray, stretch.y)) : 0.f;
  }
  const bool no_fog = most < MARCH_NO_FOG || way <= 0.f;

  // Without a value until a frame has seen fog here, for the next frames and for the tent (../rt_fog.hlsli) [NV: NRD
  // REBLUR_HitDistReconstruction.cs.hlsl:131-133, a sample without data has no weight].
  float4 now = float4(0.f, 0.f, 0.f, MARCH_NO_DATA);
  float half_way = no_fog ? way : 0.5f * way;  // where the history is looked up
  if (!no_fog && (sun_there || torches)) {
    const float from = stretch.x;
    const float to = stretch.y;
    const uint steps = (uint)clamp(ceil((to - from) / (30.f * units_per_metre)), 32.f, 96.f);
    const float noise = frac(frac(dot(float2(pixel), float2(0.06711056f, 0.00583715f))) * 52.9829189f + (float)(frame & 1023u) * 0.61803398875f);
    const uint hash = Pcg4d(uint4(pixel, frame, DIM_FOG_JITTER)).x;
    const uint sun_each = max((steps + 11u) / 12u, 1u);
    uint slices;
    const bool smoke_map = SmokeMapSent(slices);
    float sun_seen = 1.f;
    bool looked = false;
    float covered = 0.f;   // the fog behind which the step stands: the curve can fall along a climbing ray, its most counts
    float weights = 0.f;
    float sun_sum = 0.f;
    bool half_found = by_metres;
    [loop]
    for (uint index = 0u; index < steps && covered <= 0.999f; ++index) {
      const float place = from + (to - from) * StepPlace(((float)index + noise) / (float)steps);
      if (place >= to) continue;
      const float start = (index == 0u) ? from : place;
      const float end = min(from + (to - from) * StepPlace(min(((float)index + noise + 1.f) / (float)steps, 1.f)), to);
      const float cover = by_metres ? 0.f : max(covered, FogTo(ray, end));
      const float weight = by_metres ? max(end - start, 0.f) : cover - covered;
      if (weight < 1e-7f) continue;
      if (!half_found && cover >= 0.5f * most) {
        half_way = lerp(start, end, saturate((0.5f * most - covered) / weight));
        half_found = true;
      }
      covered = cover;
      weights += weight;
      const float3 at = camera + direction * place;
      if (sun_there) {
        if (!looked || (index + hash % sun_each) % sun_each == 0u) {
          float seen = 1.f;
          if (toward_sun.y > -0.05f) {
            const float3 origin = at + toward_sun.xyz * (MARCH_SKIP * units_per_metre);
            const float range = (MARCH_SUN_RANGE - MARCH_SKIP) * units_per_metre;
            if (OCCLUDED_KIND_A(origin, toward_sun.xyz, range, NO_GRASS_SMOKE)) {
              seen = 0.f;
            } else if ((flags & FOG_SMOKE_RAYS) == FOG_SMOKE_RAYS) {
              seen = SmokeTransmittance(origin, toward_sun.xyz, range, 1.f, Random(uint4(pixel, frame, DIM_FOG_LIGHT + index * 16u + 8u)));
            } else {
              seen = SunCardsBlock(origin, toward_sun.xyz, range) ? 0.f : 1.f;
            }
          }
          sun_seen = looked ? lerp(sun_seen, seen, 0.35f) : seen;
          looked = true;
        }
        const bool by_map = smoke_map && (flags & FOG_SMOKE_RAYS) != FOG_SMOKE_RAYS;
        sun_sum += weight * sun_seen * (by_map ? SmokeMapLightAt(at, slices) : 1.f);
      }
    }
    if (weights > 0.f) {
      now = float4(0.f, 0.f, 0.f, sun_there ? saturate(sun_sum / weights) : 1.f);
    }
    if (any(isnan(now)) || any(isinf(now))) now = float4(0.f, 0.f, 0.f, MARCH_NO_DATA);
  }

  if ((march_bits & 1u) != 0u) {
    const float3 seen_at = camera + direction * clamp(half_way, units_per_metre, 5000.f * units_per_metre);
    const float4 last_rows[4] = {march_last_rows[0], march_last_rows[1], (float4)0.f, march_last_rows[2]};
    if (dot(float4(seen_at, 1.f), march_last_rows[2]) > 1e-4f) {
      const float2 moved = UnshearedScreen(seen_at, last_rows) - UnshearedScreen(seen_at, view_projection);
      const float2 there = float2(pixel) + 0.5f + moved;
      if (all(there >= 0.f) && all(there <= float2(render))) {
        const float2 texel = there * 0.5f - 0.5f;
        const int2 base = int2(floor(texel));
        const float2 blend = texel - float2(base);
        float4 last = 0.f;
        float held = 0.f;
        [unroll]
        for (uint corner = 0u; corner < 4u; ++corner) {
          const int2 side = int2(corner & 1u, corner >> 1u);
          const float4 tap = march_last[clamp(base + side, 0, int2(march_size) - 1)];
          if (any(isnan(tap)) || any(isinf(tap)) || tap.a < 0.f) continue;
          const float2 share = lerp(1.f - blend, blend, float2(side));
          last += tap * (share.x * share.y);
          held += share.x * share.y;
        }
        if (held > 1e-4f) {
          last /= held;
          if (now.a < 0.f) {
            // A mean over the fog gets nothing from a frame that has none on the ray: the value stays [NV: SHaRC SharcCommon.h:849-868, an
            // entry without a sample this frame]. The forest sample's fog has no near end, so the case never comes there: this texel
            // marches a near edge in one frame, the hill behind it in the next.
            now = last;
          } else {
            // The bound, where this frame has little noise: the sun on what the fog shows of it, which never falls under 0.2, and the
            // game's own torches, a sum without chance; real ones are picked by chance (no bound) [NV: RTX Remix averages its picks without one].
            const float shown_now = 0.2f + 0.8f * now.a;
            const float shown_last = 0.2f + 0.8f * last.a;
            last.a = (shown_last * KeptShare(shown_last, shown_now) - 0.2f) / 0.8f;
            if ((march_bits & 4u) == 0u) last.rgb *= KeptShare(dot(last.rgb, MARCH_LUMINANCE), dot(now.rgb, MARCH_LUMINANCE));
            now = lerp(now, last, MARCH_KEEPS * (1.f - 0.75f * saturate(length(moved) * 0.5f / 8.f)));
          }
        }
      }
    }
  }
  if (now.a >= 0.f && !sun_there) now.a = 1.f;
  if (!torches) now.rgb = 0.f;
  // Neither light sent: the history ends, and the tent reads the fog as the game has it.
  if (!sun_there && !torches) now.a = MARCH_NO_DATA;
  march[id.xy] = StoredHalf(now);
}
