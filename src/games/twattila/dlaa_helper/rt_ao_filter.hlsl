/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RT AO at Half Resolution (NVIDIA)'s filters (rt_ao_half.hlsli; R-1994 4.3), after rt_ao_half:
//   AO_SPATIAL, one thread per half texel: the 4 x 4 texels from h - 1 to h + 2 (clamped to the half grid) whose view z is
//     within 5% of the centre's, averaged (none: the texel's own); the sky 1 [NV: AOSpatialPass.hlsl:36-81, Jimenez et al.
//     2016 4.3].
//   AO_TEMPORAL, one thread per trace pixel: the 2 x 2 bilinear upscale of the filtered texels whose view z is within 5%
//     of the pixel's (none: the texel under it) [NV: AOTemporalUpscale.hlsl:51-89]; the half history at the pixel's last
//     place, each texel kept if its last view z is within 10% of the one expected there, on screen only, blended
//     lerp(now, history, 0.9) [NV: :91-162; AORenderer.cpp:45 kDefaultTemporalAlpha]; `ambient` and, from the pixel each
//     texel stands for, the new history [NV: :164, :174-185]. The sky's `ambient` is 1 (RTXPT leaves its G-buffer's 1
//     there, :44-49; ours is not written anew each frame) with no history.
// Ours: the last place by the bridge's motion where the request has it [NV], else by the camera alone, the registers
// without the jitter's shear (C', 4.3) [OURS-9b: no object motion until R-1022]; the expected z the static world's
// through the last registers [OURS-9a: the bridge's motion has no z]; history only when AO_HISTORY_VALID [OURS-10].
// Controls (RENODX_TW_CONTROL_DEFINES, tests only): CONTROL_AO_HALF_NO_HISTORY (alpha 0), CONTROL_AO_HALF_NO_REPROJECT
// (the last place the pixel's own).
// Build (build.ps1): dxc -T cs_6_5 -D AO_SPATIAL -Vn RT_AO_SPATIAL, -D AO_TEMPORAL -Vn RT_AO_TEMPORAL. A plain .hlsl (the
// add-on's CMake glob builds every *.cs_6_5.hlsl here, without these defines).
#include "./rt_ao_half.hlsli"

#if defined(AO_SPATIAL) == defined(AO_TEMPORAL)
#error rt_ao_filter.hlsl: build it with -D AO_SPATIAL or -D AO_TEMPORAL
#endif

// Where `world` lies on the trace's pixels (continuous) through `registers` without the jitter's shear: rows 0 and 1 less
// their part along row 3 (nrd_d3d12.hpp Run's decomposition), which holds under C' 's rigid, symmetric view (4.3).
float2 UnshearedScreen(float3 world, float4 registers[4]) {
  const float4 position = float4(world, 1.f);
  const float3 forward = registers[3].xyz;
  const float4 right = registers[0] - (dot(registers[0].xyz, forward) / dot(forward, forward)) * registers[3];
  const float4 up = registers[1] - (dot(registers[1].xyz, forward) / dot(forward, forward)) * registers[3];
  return (float2(dot(position, right), dot(position, up)) / dot(position, registers[3]) * float2(0.5f, -0.5f) + 0.5f) * float2(width, height);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint now = AoNow();
  const int2 half_last = int2(half_width, half_height) - 1;
#if defined(AO_SPATIAL)
  if (id.x >= half_width || id.y >= half_height) return;
  const float centre = ao_view_z[now][id.xy];
  if (centre <= 0.f) {
    ao_filtered[id.xy] = 1.f;
    return;
  }
  float sum = 0.f;
  float weight = 0.f;
  [unroll]
  for (int y = -1; y <= 2; ++y) {
    [unroll]
    for (int x = -1; x <= 2; ++x) {
      const uint2 tap = uint2(clamp(int2(id.xy) + int2(x, y), 0, half_last));
      const float z = ao_view_z[now][tap];
      if (z > 0.f && abs(z - centre) < 0.05f * z) {
        sum += ao_raw[tap];
        weight += 1.f;
      }
    }
  }
  ao_filtered[id.xy] = (weight > 0.f) ? sum / weight : ao_raw[id.xy];
#else
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id.xy];
  if (position.w <= 0.f) {
    ambient[id.xy] = 1.f;
    return;
  }
  const float z = ViewZ(position.xyz);
  const float2 texel = (float2(id.xy) + 0.5f) * 0.5f - 0.5f;
  const int2 base = int2(floor(texel));
  const float2 along = texel - float2(base);
  float current = 0.f;
  float current_weight = 0.f;
  [unroll]
  for (uint tap = 0u; tap < 4u; ++tap) {
    const int2 offset = int2(tap & 1u, tap >> 1);
    const uint2 sample_texel = uint2(clamp(base + offset, 0, half_last));
    const float sample_z = ao_view_z[now][sample_texel];
    const float bilinear = ((offset.x == 0) ? 1.f - along.x : along.x) * ((offset.y == 0) ? 1.f - along.y : along.y);
    const float w = (sample_z > 0.f && abs(sample_z - z) < 0.05f * sample_z) ? bilinear : 0.f;
    current += ao_filtered[sample_texel] * w;
    current_weight += w;
  }
  current = (current_weight > 0.f) ? current / current_weight : ao_filtered[uint2(clamp(base, 0, half_last))];
#if defined(CONTROL_AO_HALF_NO_REPROJECT)
  const float2 motion = 0.f;
#else
  const float2 motion = ((ao_form & AO_MOTION) != 0u)
                            ? render_motion[id.xy]
                            : UnshearedScreen(position.xyz, ao_previous_view_projection) - UnshearedScreen(position.xyz, view_projection);
#endif
  const float2 last_pixel = float2(id.xy) + 0.5f + motion;
  const float expected = ClipOf(position.xyz, ao_previous_view_projection).w;
  float history = 0.f;
  float history_weight = 0.f;
  if ((ao_form & AO_HISTORY_VALID) != 0u && all(last_pixel >= 0.f) && all(last_pixel < float2(width, height))) {
    const float2 last_place = last_pixel * 0.5f - 0.5f;
    const int2 last_base = int2(floor(last_place));
    const float2 last_along = last_place - float2(last_base);
    [unroll]
    for (uint tap = 0u; tap < 4u; ++tap) {
      const int2 offset = int2(tap & 1u, tap >> 1);
      const uint2 sample_texel = uint2(clamp(last_base + offset, 0, half_last));
      const float last_z = ao_view_z[1u - now][sample_texel];
      const float bilinear = ((offset.x == 0) ? 1.f - last_along.x : last_along.x) * ((offset.y == 0) ? 1.f - last_along.y : last_along.y);
      const float w = (last_z > 0.f && abs(expected - last_z) / max(abs(expected), 1e-4f) < 0.1f) ? bilinear : 0.f;
      history += ao_history[1u - now][sample_texel] * w;
      history_weight += w;
    }
  }
#if defined(CONTROL_AO_HALF_NO_HISTORY)
  const float alpha = 0.f;
#else
  const float alpha = 0.9f;
#endif
  const float value = saturate((history_weight > 0.f) ? lerp(current, history / history_weight, alpha) : current);
  ambient[id.xy] = value;
  if (all(id.xy == HalfToFull(id.xy / 2u))) ao_history[now][id.xy / 2u] = value;
#endif
}
