/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_GTVB_TAIL_HLSLI_
#define SRC_GAMES_TWATTILA_GTVB_TAIL_HLSLI_

// The one pass's tail (R-745, d_gtvb_unified_build_1204.md sec. 3.5; OURS): the Light Bounce's steps past the AO's
// screen reach, on the AO slice's frame and sector jitter, going on from the GI's mask and both occluders as the AO's
// march left them (gtvb_unified.hlsli GtvbSlice; Ottosson's auto thickness carried across the two passes). The steps,
// noise, thickness and radius are light_bounce_trace.hlsli's at the GI texel `pixel` (v0.xy), the receiver its own
// position (`position`, BounceViewPositionAt: S16). Back-Face and Directional keep two passes (sec. 3.3), so neither is
// here. Two users: light_bounce_trace.hlsli (GTVB_UNIFIED) and the AO's reference build (GTVB_UNIFIED 2, test only).
// The includer defines the light_bounce.hlsli functions, light_bounce_geometry.hlsli and t_prepared_light first.
float3 GtvbTail(GtvbSlice state, uint slice, float reach, float2 pixel, float3 position) {
  // light_bounce_trace.hlsli's values (the same expressions: the reference build has no trace around it).
  const float distance = length(position);
  const float2 viewport = BounceViewportSize() / LB.scale;
  const float radius_texels = min(LB.radius * BouncePixelsPerMetre(distance) / LB.scale, 0.25f * viewport.y);
  const float3 view_direction = -position / distance;
  const float thickness = LB.thickness * (1.f + 0.02f * distance);
  const float3 noises = BitmaskNoise(uint2(pixel), (uint)LB.frame);
  const uint steps = min(max((uint)LB.steps, 1u), max(4u, (uint)radius_texels));
  uint2 prepared_size;
  uint prepared_levels;
  t_prepared_geometry.GetDimensions(0, prepared_size.x, prepared_size.y, prepared_levels);

  // BitmaskSectors reads the slice's angles alone (its direction stays unset).
  BitmaskSlice slice_info;
  slice_info.direction = 0.f;
  slice_info.normal_angle = state.normal_angle;
  slice_info.cos_normal = state.cos_normal;
  slice_info.screen_direction = state.screen_direction;
  const float2 step_texels = state.screen_direction * radius_texels;
  BitmaskOccluder occluder_minus = {state.occluder_minus_start, state.occluder_minus_previous};
  BitmaskOccluder occluder_plus = {state.occluder_plus_start, state.occluder_plus_previous};
  // The occluders' random scale from the GI texel's noise (the tail's noise is the GI's: sec. 3.3).
  const float occluder_scale = exp2(2.f * frac(noises.z + 0.5f + 0.754877666f * slice) - 1.f);
  uint occluded = state.gi_occluded;
  float3 bounce = 0.f;
  [loop]
  for (uint step = 0; step < steps && occluded != 0xFFFFFFFFu; ++step) {
    float t = (step + frac(noises.y + 0.618034f * (step + slice * steps))) / steps;
    t = max(t * t, 1.f / radius_texels);
    const float2 offset = step_texels * t;
    // Inside the AO's reach the records hold it.
    if (length(offset) <= reach) continue;
    const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);
    const uint2 level_last = BounceRegionLast(level, max(prepared_size >> level, 1u));
    [unroll]
    for (int side = -1; side <= 1; side += 2) {
      const float2 sample_point = pixel + side * offset;
      if (any(sample_point < 0.f) || any(sample_point >= viewport)) continue;
      const int2 sample_texel = int2(min(uint2(sample_point) >> level, level_last));
      const BounceGeometry source = LoadGeometry(sample_texel, level, prepared_size);
      float sample_thickness = thickness;
      BitmaskOccluder occluder = occluder_minus;
      if (side > 0) occluder = occluder_plus;
      [branch]
      if (LB.auto_thickness > 0.f) {
        sample_thickness = BitmaskOccluderThickness(occluder, source.position, view_direction, thickness, occluder_scale);
        if (side > 0) {
          occluder_plus = occluder;
        } else {
          occluder_minus = occluder;
        }
      }
      const float3 delta = source.position - position;
      const float delta_length = length(delta);
      if (!(delta_length > 1e-4f) || delta_length > LB.radius) continue;
      const float3 front = delta / delta_length;
      float3 back;
      [branch]
      if (LB.auto_thickness > 0.f) {
        back = BitmaskOccluderBack(occluder, delta, position, view_direction, sample_thickness);
      } else {
        back = normalize(delta + normalize(source.position) * thickness);
      }
      const uint covered = BitmaskSectors(front, back, view_direction, side, slice_info, state.jitter);
      const uint fresh = covered & ~occluded;
      if (fresh != 0u) bounce += t_prepared_light.Load(int3(sample_texel, level)).rgb * (countbits(fresh) / (float)BITMASK_SECTORS);
      occluded |= covered;
    }
  }
  return bounce;
}

#endif  // SRC_GAMES_TWATTILA_GTVB_TAIL_HLSLI_
