/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental), the trace (light_bounce.hpp): the light bouncing onto each texel from what the camera
// sees around it, as GT-VBGI (bitmask.hlsli: Therrien, Levesque and Gilet's "Screen Space Indirect Lighting with
// Visibility Bitmask" with Mirko Salm's ground-truth weighting): along slices around the view vector drawn in proportion
// to the projected normal, every sample covers sectors of a visibility bitmask (equal cosine-weighted shares), and its
// light counts for the share of the sectors it is the first to cover. Samples: the prepared light
// and geometry (light_bounce_prepare) at the trace's resolution, far ones from their levels (light_bounce_levels: in the
// texture cache). Its noise (bitmask.hlsli BitmaskNoise) moves every frame with history; light_bounce_resolve adds up
// the frames. Drawn once a frame with the addon's full-screen triangle into the raw target; alpha: the texel's distance
// from the camera (0: nothing; negative: a Checkerboard texel holding its history already). Game-neutral: the includer
// defines first (its
// light_bounce.hlsli, the camera at b11 and the last frame's at b10):
//   float3 BounceViewPositionAt(int2 texel, float depth)  the view-space position at a pixel for a depth buffer value
//   float BouncePixelsPerMetre(float distance)     pixels per metre (vertically) that far from the camera
//   float2 BounceViewportSize()                    the view's size in pixels
//   float3 BouncePrevious(float3 view_position)    that position in the last frame: its pixel (x, y), its distance (z)
// Directional Light Bounce (LB.directional): beside the bounce each fresh arc's L1 moments in luminance
// (bitmask_sh.hlsli BitmaskShArc), then the texel's stored form at its normal: SV_Target1 (g, w), SV_Target2 the zonal
// amplitude (Checkerboard texels: the history's, as the bounce).
// LIGHT_BOUNCE_SCREEN_REACH (an entry that defines it first, with BOUNCE_SKY_DEPTH, the depth buffer value where nothing is
// drawn): the reach as published, the whole radius on screen, no cut by a sample's distance, and more steps where the
// radius is wider on screen. Without it: at most a quarter of the view's height, nothing farther than the radius.
// There the texel's own normal is the prepared geometry's at t48; the samples' come with their places at t47: with LB.backface
// light_bounce_planes' output (light_bounce_levels_texel its levels), the direction of the depth buffer's own surface. The rule is
// NVIDIA's (a sample lights only what its surface faces: Mara, McGuire, Nowrouzezahrai and Luebke 2016, equation 5, the second test,
// optional there; DeepGBufferRadiosity.pix:264). NVIDIA reads that direction from the G-buffer's normal, which its own G-buffers turn to
// the side seen (Donut's gbuffer_ps.hlsl:73); Attila gives every blade of grass the ground's, whichever way it stands, so a field's own
// light would not reach its ground. So the direction is taken from the depth, as NVIDIA's ambient occlusion takes it (light_bounce_planes).
// SSRT3 has a switch for a normal from the depth too (NORMAL_APPROXIMATION, sample to sample): farther from the exact light here.
// The test arm binds the prepared geometry at both: NVIDIA's own form (light_bounce.hpp, RENODX_TW_BOUNCE_STORED_FACES).
// LIGHT_BOUNCE_PLANES (beside it; the same views, the planes always) [OURS, R-1959]: the published sample is a point with a
// thickness behind it, so sectors stay
// open between two samples on one surface: the test rooms' bounce came out 49% off, 4% with this. Here a sample is the piece
// of its surface's plane across its stretch of the slice's line (NVIDIA Research's sample is such a patch, one pixel wide,
// with nothing blocking it: Mara, McGuire, Nowrouzezahrai and Luebke 2013, NVR-2013-004 sec. 4.2). Nothing published has
// both the patch and the bitmask. Measured: test/tw_bounce_reference.
#include "./bitmask.hlsli"
#include "./bitmask_sh.hlsli"
#include "./light_bounce.h"
#include "./light_bounce_geometry.hlsli"
#include "./light_bounce_history.hlsli"

// With its levels (light_bounce_levels).
Texture2D<float4> t_prepared_light : register(t46);
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
Texture2D<uint2> t_receiver_geometry : register(t48);  // the prepared geometry: the G-buffer's normal

// LoadGeometry's decode (shared with it, the other passes' and add-ons' compiled code moved).
float3 ReceiverNormal(int2 texel) {
  const uint packed = t_receiver_geometry.Load(int3(texel, 0)).y;
  const float2 octahedron = float2(packed & 0xFFFFu, packed >> 16) / 65535.f * 2.f - 1.f;
  float3 normal = float3(octahedron, 1.f - abs(octahedron.x) - abs(octahedron.y));
  normal.xy += (normal.xy >= 0.f) ? -saturate(-normal.z) : saturate(-normal.z);
  return normalize(normal);
}
#endif

void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
          , out float4 o1 : SV_Target1, out float o2 : SV_Target2) {
#else
          ) {
  float4 o1;
  float o2;
#endif
  o0 = 0.f;
  o1 = 0.f;
  o2 = 0.f;
  const bool directional = BOUNCE_DIRECTIONAL;
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
  BounceGeometry center = LoadGeometry(int2(v0.xy), 0u, 0u);
#if defined(LIGHT_BOUNCE_PLANES)
  // Its hemisphere is the G-buffer normal's, its own surface's plane hides what lies behind it. Where the depth buffer gave no
  // plane (light_bounce_planes: facing the camera) the G-buffer's normal alone does both (the paper's own code knows no other:
  // SSRT3's SSRTCS.compute:276-280, where a sample below it gives no light but still covers its sectors).
  float3 center_plane = center.normal;
#endif
  center.normal = ReceiverNormal(int2(v0.xy));
#if defined(LIGHT_BOUNCE_PLANES)
  if (abs(dot(center_plane, center.position)) > 0.999999f * length(center.position)) center_plane = center.normal;
  if (dot(center_plane, center.position) > 0.f) center_plane = -center_plane;
#endif
#else
  const BounceGeometry center = LoadGeometry(int2(v0.xy), 0u, 0u);
#endif
  const float distance = length(center.position);
  // The sky (also a reversed infinite far plane): nothing.
  if (!(distance > 1e-3f && distance < 1e5f)) return;
  o0.a = distance;

  // Checkerboard: every other 16 x 16 block of texels each frame (whole GPU waves skip the trace), the others keeping
  // the last frames' bounce where it held the same surface (else traced).
  [branch]
  if (LB.checkerboard > 0.f && ((uint(v0.x) / 16u + uint(v0.y) / 16u + uint(LB.frame)) & 1u) != 0u) {
    float4 history_sh;
    float history_zonal;
    const float4 history = BounceHistory(center.position, directional, history_sh, history_zonal);
    [branch]
    if (history.a > 0.5f) {
      o0 = float4(history.rgb, -distance);
      o1 = history_sh;
      o2 = history_zonal;
      return;
    }
  }

  const float2 viewport = BounceViewportSize() / LB.scale;
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
  // The radius on screen in texels at the texel's view depth (Therrien, Levesque and Gilet 2023, Algorithm 1 line 5: no cap; SSRT3's
  // SSRTCS.compute:239; NVIDIA's DeepGBufferRadiosity.pix:384).
  const float radius_texels = LB.radius * BouncePixelsPerMetre(abs(center.position.z)) / LB.scale;
#else
  // The radius on screen in texels, at most a quarter of its height (the samples' cache misses).
  const float radius_texels = min(LB.radius * BouncePixelsPerMetre(distance) / LB.scale, 0.25f * viewport.y);
#endif
  float3 bounce = 0.f;
  [branch]
  if (radius_texels >= 1.f) {
    const float3 view_direction = -center.position / distance;
    // The G-buffer's normal as it is, also where it leans away from the camera (a normal map on a surface seen at a flat angle): as
    // Therrien, Levesque and Gilet 2023, Algorithm 1, SSRT3's SSRTCS.compute:328 and NVIDIA's DeepGBufferRadiosity.pix:379. Turned round
    // it points into the surface, whose own pixels then light it: about 9 times the right light there.
    const float3 normal = center.normal;
    // A constant thickness behind each sample, growing with distance [OURS: the ambient occlusion's 0.02 per metre
    // (bitmask_ssao.hlsli), so a surface is about as thick in both passes: there per metre of depth (position.z), here of
    // distance from the camera (length(position)): the same in the view's middle, thicker here towards its corners]. The
    // metres in the view's units: t x units_per_metre x (1 + 0.02 x metres away), as bitmask_ssao.hlsli's.
    const float thickness = LB.thickness * (LB.units_per_metre + 0.02f * distance);
    // The slices' rotation, the steps' offsets and the sectors' edges (jittered per slice), moved every frame with
    // history.
    const float3 noises = BitmaskNoise(uint2(v0.xy), (uint)LB.frame);
    const float noise = noises.x;
    // At most one step per texel of the radius (more would read the same texels).
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
    // More steps for a wider reach, to keep the samples' density on screen: "it's typical to increase sample count for a
    // wider radius" (Therrien, Levesque and Gilet 2023, sec. 4.1, no formula). [OURS: the density kept is LB.steps' at a
    // quarter of the view's height; with the t x t spacing below it goes with steps / sqrt(radius_texels); at most 256, the
    // setting's own largest: without an end the highest settings near the ground take about four times as long in one draw, and Windows
    // resets a card whose draw takes 2 s.]
    const uint steps = min(clamp((uint)ceil(LB.steps * sqrt(max(1.f, radius_texels / (0.25f * viewport.y)))), 1u, 256u), max(4u, (uint)radius_texels));
#else
    const uint steps = min(max((uint)LB.steps, 1u), max(4u, (uint)radius_texels));
#endif
    const uint slices = max((uint)LB.slices, 1u);
    const float jitter = noises.z;
#if defined(LIGHT_BOUNCE_PLANES)
    // The camera ray through a place on the trace's grid at view depth 1 (affine in the place): this texel's, and its change
    // a texel along x and y (over 1024 pixels: less rounding).
    const int2 center_pixel = int2(v0.xy) * (int)LB.scale;
    const float center_depth = asfloat(t_prepared_geometry.Load(int3(v0.xy, 0)).x);
    const float3 center_ray = center.position / center.position.z;
    const float3 ray_x =
        (BounceViewPositionAt(center_pixel + int2(1024, 0), center_depth) / center.position.z - center_ray) * (LB.scale / 1024.f);
    const float3 ray_y =
        (BounceViewPositionAt(center_pixel + int2(0, 1024), center_depth) / center.position.z - center_ray) * (LB.scale / 1024.f);
#endif
    uint2 prepared_size;
    uint prepared_levels;
    t_prepared_geometry.GetDimensions(0, prepared_size.x, prepared_size.y, prepared_levels);
    // Directional: c1 (xyz) and c0 (w), summed over the slices.
    float4 moments = 0.f;

    [loop]
    for (uint slice = 0; slice < slices; ++slice) {
      const BitmaskSlice slice_info = BitmaskSliceAt((slice + noise) / slices, normal, view_direction, center.position);
      const float slice_jitter = frac(jitter + 0.618034f * slice);
      const float2 step_texels = slice_info.screen_direction * radius_texels;
      // Back-face rejection: the slice's plane and the projected normal (GT-VBGI's frame).
      const float3 slice_axis = cross(view_direction, slice_info.direction);
      const float3 projected_normal = normal - slice_axis * dot(normal, slice_axis);
      const float3 slice_tangent = cross(slice_axis, projected_normal);
      // Auto thickness: each side's occluder, the slice's random scale.
      BitmaskOccluder occluder_minus = {center.position, center.position};
      BitmaskOccluder occluder_plus = {center.position, center.position};
      const float occluder_scale = exp2(2.f * frac(jitter + 0.5f + 0.754877666f * slice) - 1.f);
      uint occluded = 0u;
      // Directional: this slice's arcs (BitmaskShArc), x their light's luminance and fresh share.
      float3 slice_moments = 0.f;
      // Until every sector is covered (nothing farther can be seen).
      [loop]
      for (uint step = 0; step < steps && occluded != 0xFFFFFFFFu; ++step) {
        float t = (step + frac(noises.y + 0.618034f * (step + slice * steps))) / steps;
        // Denser near the texel (t x t: XeGTAO.hlsli:427 and the bitmask's paper); at least one texel away (the texel
        // itself is no source).
        t = max(t * t, 1.f / radius_texels);
        const float2 offset = step_texels * t;
        const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);
        const uint2 level_last = BounceRegionLast(level, max(prepared_size >> level, 1u));
        [unroll]
        for (int side = -1; side <= 1; side += 2) {
          const float2 sample_point = v0.xy + side * offset;
          if (any(sample_point < 0.f) || any(sample_point >= viewport)) continue;
          const int2 sample_texel = int2(min(uint2(sample_point) >> level, level_last));
          const BounceGeometry source = LoadGeometry(sample_texel, level, prepared_size);
          float sample_thickness = thickness;
          BitmaskOccluder occluder = occluder_minus;
          if (side > 0) occluder = occluder_plus;
          [branch]
          if (LB.auto_thickness > 0.f) {
            sample_thickness =
                BitmaskOccluderThickness(occluder, source.position, view_direction, thickness, occluder_scale);
            if (side > 0) {
              occluder_plus = occluder;
            } else {
              occluder_minus = occluder;
            }
          }
          const float3 delta = source.position - center.position;
          const float delta_length = length(delta);
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
          // Every surface in the radius on screen counts, however far behind or before the texel (the paper's hemisphere
          // aligned to the screen; SSRT3's SSRTCS.compute tests no distance either). Not the sky, which the light buffer
          // holds too: the paper's samples are the G-buffer's direct light (Algorithm 1 lines 20-23), its ambient light
          // comes through the sectors left open (3.2), as the game's own ambient does.
          if (!(delta_length > 1e-4f) || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == BOUNCE_SKY_DEPTH) continue;
#else
          if (!(delta_length > 1e-4f) || delta_length > LB.radius) continue;
#endif
#if defined(LIGHT_BOUNCE_PLANES)
          // The sample's stretch of the slice's line (from halfway to one texel to the first step's end, so no step's
          // is empty), and the change of the camera ray a texel along it.
          const float2 places = float2(step, step + 1u) / (float)steps;
          float2 stretch = max(radius_texels * places * places, float2(0.5f, 1.5f));
          const float3 ray_step = slice_info.screen_direction.x * ray_x + slice_info.screen_direction.y * ray_y;
          // Its body: the thickness, at least as thick as the piece is wide, and as the texel it was read from (2^level of the
          // first level's): that texel's plane stands for all of it, and where it lies across a ridge the next surface starts
          // up to that far beside the piece (narrower, the gaps made a wall beside rough ground 13% too dark).
          const float body = max(sample_thickness,
                                 max(stretch.y - stretch.x, (float)(1u << level)) * length(ray_step) * abs(source.position.z));
          // A piece whose plane faces away from the texel starts at its sample: drawn on nearer it passes a ridge and rises above what the
          // camera sees there. [OURS, R-1959]
          if (dot(source.normal, delta) > 0.f) stretch.x = clamp(length(offset), stretch.x, stretch.y);
          // Its two ends on its plane, held within half to twice its depth (a plane seen edge-on runs to infinity), each
          // with its back: it covers what lies between the outermost of the four.
          const float plane = dot(source.normal, source.position);
          float3 front = 0.f;
          float3 back = 0.f;
          float front_cosine = -2.f;
          float back_cosine = 2.f;
          float height = -1.f;
          float2 heights = 0.f;  // the two ends' above the texel's own plane, metres
          [unroll]
          for (int end = 0; end < 2; ++end) {
            const float3 ray = center_ray + (side * ((end == 0) ? stretch.x : stretch.y)) * ray_step;
            const float depth_ratio = plane / (dot(source.normal, ray) * source.position.z);
            const float3 place = ray * (source.position.z * ((depth_ratio > 0.f) ? clamp(depth_ratio, 0.5f, 2.f) : 1.f));
            const float3 to_end = place - center.position;
            const float3 end_front = normalize(to_end);
            float3 end_back;
            [branch]
            if (LB.auto_thickness > 0.f) {
              end_back = BitmaskOccluderBack(occluder, to_end, center.position, view_direction, body);
            } else {
              end_back = normalize(to_end + normalize(place) * body);
            }
            const float2 cosines = float2(dot(end_front, view_direction), dot(end_back, view_direction));
            [flatten]
            if (cosines.x > front_cosine) { front_cosine = cosines.x; front = end_front; }
            [flatten]
            if (cosines.y > front_cosine) { front_cosine = cosines.y; front = end_back; }
            [flatten]
            if (cosines.x < back_cosine) { back_cosine = cosines.x; back = end_front; }
            [flatten]
            if (cosines.y < back_cosine) { back_cosine = cosines.y; back = end_back; }
            height = max(height, dot(end_front, center_plane));
            heights[end] = dot(to_end, center_plane);
          }
          // Nothing of it above the texel's own surface: it covers nothing (0.001 m: the number is SSRT3's floor for a sample at the
          // receiver's plane, SSRTCS.compute:280; there it drops the light alone, the sectors stay covered). [OURS]
          if (!(height > 0.001f * LB.units_per_metre)) continue;
          // A sample below the texel's own surface on a plane that falls away from it: a ridge lies between them. What rises above
          // that surface is the plane drawn on past the ridge, where the camera sees the texel's surface and nothing before it
          // (it drew a dark line along every ridge). [OURS, R-1959: the pieces are ours, so is their end.]
          if (dot(delta, center_plane) <= 0.f && heights.x > heights.y) continue;
#else
          const float3 front = delta / delta_length;
          // Its thickness along its own camera ray (auto thickness: its occluder's).
          float3 back;
          [branch]
          if (LB.auto_thickness > 0.f) {
            back = BitmaskOccluderBack(occluder, delta, center.position, view_direction, sample_thickness);
          } else {
            back = normalize(delta + normalize(source.position) * thickness);
          }
#endif
          const uint covered = BitmaskSectors(front, back, view_direction, side, slice_info, slice_jitter);
          uint fresh = covered & ~occluded;
          // Back-face rejection: only the sectors from which the sample's front side faces this texel.
          [branch]
          if (fresh != 0u && LB.backface > 0.f) {
            const float3 source_projected = source.normal - slice_axis * dot(source.normal, slice_axis);
            const float lengths = length(projected_normal) * length(source_projected);
            if (lengths > 0.f) {
              const bool flip = dot(slice_tangent, source.normal) < 0.f;
              float edge = BitmaskAcos(dot(projected_normal, source_projected) / lengths) / BITMASK_PI;
              if (flip) edge = 1.f - edge;
              edge = BitmaskCosineShare(edge, slice_info.normal_angle, slice_info.cos_normal,
                                        edge * BITMASK_PI - 0.5f * BITMASK_PI > -slice_info.normal_angle);
              const uint first = (uint)floor(saturate(edge + slice_jitter / BITMASK_SECTORS) * BITMASK_SECTORS);
              const uint facing = (first < BITMASK_SECTORS) ? (0xFFFFFFFFu << first) : 0u;
              fresh &= flip ? facing : ~facing;
            }
          }
          if (fresh != 0u) {
            const float share = countbits(fresh) / (float)BITMASK_SECTORS;
            const float3 light = t_prepared_light.Load(int3(sample_texel, level)).rgb;
            bounce += light * share;
            // Its whole arc, x the share of its sectors still fresh (shg_ S0 11.2: within 3.4% where half the samples
            // are partly fresh).
            [branch]
            if (directional) {
              slice_moments += BitmaskShArc(front, back, view_direction, side, slice_info.normal_angle)
                               * (dot(light, BITMASK_SH_LUMINANCE) * countbits(fresh) / countbits(covered));
            }
          }
          occluded |= covered;
        }
      }
      // The slice drawn with pdf W / pi (BitmaskSampleSliceDirection; W = |n_p| (cos g + g sin g), its cosine-weighted
      // width): c1 = sum of the arcs / 2W, c0 half that of the third integral.
      [branch]
      if (directional) {
        const float width = length(projected_normal) * (slice_info.cos_normal + slice_info.normal_angle * sin(slice_info.normal_angle));
        const float slice_scale = 0.5f / max(width, 1e-4f);
        moments += float4(slice_moments.x * view_direction + slice_moments.y * slice_info.direction, 0.5f * slice_moments.z) * slice_scale;
      }
    }
    // The sectors are equal cosine-weighted shares: a surface seeing only light L in every sector gets L.
    bounce /= slices;
    [branch]
    if (directional) {
      moments /= slices;
      const BitmaskShLight stored =
          BitmaskShFromMoments(dot(bounce, BITMASK_SH_LUMINANCE), moments.w, moments.xyz, normal, LB.directional_form == 0.f);
      o1 = float4(stored.g, stored.w);
      o2 = stored.zonal;
    }
  }
  o0.rgb = bounce;
}
