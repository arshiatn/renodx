/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The truth of the real torches in the march, for tests.cpp: every torch of the list on every step of a ray, without the light cells, rays,
// the clamp or the history [NV: RTX Remix's reference mode adds up every light], on the steps of rt_fog_march.hlsl, written once more from
// the design. A thread: one texel's ray and a block of the list; frames `truth_first` on, which differ in the pixel and the steps' offset.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_fog_cells.hlsli"

cbuffer TruthNumbers : register(b0, space9) {
  uint2 truth_texels;  // the march's, across and down
  uint truth_first;
  uint truth_frames;
};
RWStructuredBuffer<float4> truth : register(u0, space9);  // a row of texels for each block of torches: rgb; w the frames that had fog

static const uint TRUTH_BLOCK = 64u;  // tests.cpp

// The mean of 1 / distance^2 between two places of the ray, `off` from the lamp and `middle` along: by Simpson's rule where the lamp is far,
// for the digits, else the integral.
float MeanFalloff(float from, float to, float middle, float off) {
  const float half_step = 0.5f * (to - from);
  const float at = from + half_step - middle;
  const float centre = 1.f / (at * at + off * off);
  if ((half_step * half_step) * centre < 1.f / 1600.f) {
    const float left = at - half_step;
    const float right = at + half_step;
    return (1.f / (left * left + off * off) + 4.f * centre + 1.f / (right * right + off * off)) / 6.f;
  }
  return (atan((to - middle) / off) - atan((from - middle) / off)) / (off * (to - from));
}

float Along(float share) { return (exp(3.f * share) - 1.f) / 19.0855369f; }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint texels = truth_texels.x * truth_texels.y;
  const uint first = id.y * TRUTH_BLOCK;
  if (id.x >= texels || first >= listed_lights) return;
  const uint2 texel = uint2(id.x % truth_texels.x, id.x / truth_texels.x);
  const float4 a = sun[uint2(BATTLE_FOG_TEXEL, 0)];
  const float4 b = sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)];
  const float4 c = sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  const float eye_height = GlobalPlace(0.f).y;
  const uint2 PLACES[4] = {uint2(0u, 0u), uint2(1u, 1u), uint2(1u, 0u), uint2(0u, 1u)};
  float4 sum = 0.f;
  for (uint count = 0u; count < truth_frames; ++count) {
    const uint now = truth_first + count;
    const uint2 pixel = min(texel * 2u + PLACES[now & 3u], uint2(width, height) - 1u);
    const float4 position = positions[pixel];
    float3 direction = position.xyz;
    float way = length(direction);
    if (position.w > 0.f) {
      direction /= way;
    } else {
      const float2 ndc = (float2(pixel) + 0.5f) / float2(width, height) * float2(2.f, -2.f) + float2(-1.f, 1.f);
      direction = normalize(cross(view_projection[0].xyz - ndc.x * view_projection[3].xyz, view_projection[1].xyz - ndc.y * view_projection[3].xyz));
      if (dot(direction, view_projection[3].xyz) < 0.f) direction = -direction;
      way = march_far / dot(direction, view_projection[3].xyz);
    }
    const float level = length(direction.xz);
    const float2 stretch = BattleFogStretch(a, b, c, way, level, eye_height, direction.y);
    if (!(stretch.x < stretch.y)) continue;
    const uint steps = (uint)clamp(ceil((stretch.y - stretch.x) / 30.f), 32.f, 96.f);
    const float noise = frac(frac(dot(float2(pixel), float2(0.06711056f, 0.00583715f))) * 52.9829189f + (float)(now & 1023u) * 0.61803398875f);
    float covered = 0.f;
    float weights = 0.f;
    float3 light = 0.f;
    for (uint step = 0u; step < steps && covered <= 0.999f; ++step) {
      const float place = lerp(stretch.x, stretch.y, Along(((float)step + noise) / (float)steps));
      if (place >= stretch.y) break;
      const float from = (step == 0u) ? stretch.x : place;
      const float to = lerp(stretch.x, stretch.y, Along(min(((float)step + 1.f + noise) / (float)steps, 1.f)));
      const float cover = max(covered, BattleFogOf(a, b, c, to, to * level, eye_height + direction.y * to).x);
      const float weight = cover - covered;
      if (weight < 1e-7f) continue;
      covered = cover;
      weights += weight;
      const float3 middle_of_step = direction * (0.5f * (from + to));
      float3 step_light = 0.f;
      for (uint index = first; index < min(first + TRUTH_BLOCK, listed_lights); ++index) {
        const ListedLight torch = ListedLightOf(index, false);
        const float middle = dot(torch.place.xyz, direction);
        const float off = max(length(torch.place.xyz - direction * middle), max(light_size, 0.5f));
        step_light += FogTorchPower(torch) * (MeanFalloff(from, to, middle, off) * TorchFogLeft(true, torch.place.xyz, middle_of_step));
      }
      light += step_light * weight;
    }
    if (weights > 0.f) sum += float4(light / weights, 1.f);
  }
  truth[id.y * texels + id.x] = sum;
}
