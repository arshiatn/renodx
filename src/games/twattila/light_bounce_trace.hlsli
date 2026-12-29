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
// Directional Light Bounce (LB.directional): beside the bounce its L1 moments in luminance, over the sectors each sample's light
// lands in (bitmask_sh.hlsli BitmaskShIntegral), then the texel's stored form at its normal: SV_Target1 (g, w), SV_Target2 the zonal
// amplitude (Checkerboard texels: the history's, as the bounce).
// LIGHT_BOUNCE_SCREEN_REACH (an entry that defines it first, with BOUNCE_SKY_DEPTH, the depth buffer value where nothing is
// drawn): the reach as published, the whole radius on screen, no cut by a sample's distance, and more steps where the
// radius is wider on screen. Without it: at most a quarter of the view's height, nothing farther than the radius.
// There the texel's own normal is the prepared geometry's at t48; the samples' come with their places at t47: light_bounce_planes'
// output (light_bounce_levels_texel its levels), the direction of the depth buffer's own surface.
// There a sample is the patch of its surface that its texel shows, not a point: "the intersection of the surface plane through the
// pixel with the frustum of the pixel" (Mara, McGuire and Luebke, NVIDIA 2013, "Lighting Deep G-Buffers", NVR-2013-004, sec. 4.2).
// It covers the sectors between that patch's two ends on the slice's line, as Embark's kajiya (Stachowiak, assets/shaders/ssgi/ssgi.hlsl,
// process_sample) lets a sample light the arc its plane spans back to the previous sample. [OURS OP-097: that arc in the bitmask's
// sectors: its paper has no width; Abou Dan and Jensen, Chalmers 2025, sec. 6.2.1, propose one and built none. As points, neighbouring
// samples on a wall left sectors open between them: a plain room got 0.85 of its light, with the patches 0.98.]
// A patch ends where the depth buffer's surface does: Bend Studio's rule, a sample reaches to its neighbour only where the step in
// depth is small against the thickness, else it is a point (bend_sss_gpu.hlsli:1108-1138, Apache-2.0; W. R. Mark, UNC 1999, sec. 4.3).
// [OURS OP-221: the measure alone: how far the next texel lies off the sample's plane along its own camera ray, against the constant
// thickness the paper gives every surface. Without the test a pixel's plane between a twig and what lies behind it filled half a slice:
// bare bushes with known light got 3 to 5 times theirs, with it 0.5 to 0.7.]
// With LB.backface the rule is NVIDIA's, asked once a sample (it lights only what faces it and what its surface faces: Mara, McGuire,
// Nowrouzezahrai and Luebke 2016, equation 5; DeepGBufferRadiosity.pix:260-266). NVIDIA reads that direction from the G-buffer's
// normal, which its own G-buffers turn to the side seen (Donut's gbuffer_ps.hlsl:73); Attila gives every blade of grass the ground's,
// whichever way it stands, so a field's own light would not reach its ground. So the direction is taken from the depth, as NVIDIA's
// ambient occlusion takes it (light_bounce_planes).
// SSRT3 has a switch for a normal from the depth too (NORMAL_APPROXIMATION, sample to sample): farther from the exact light here.
// LIGHT_BOUNCE_NRD (beside it; nrd/light_bounce_nrd_trace.hlsl): NVIDIA's NRD denoises it (nrd_d3d11.hpp): SV_Target0 and 1 are
// REBLUR_DIFFUSE_SH's inputs, each sector one of its rays [NV: NRD README.md:334-373, a pack a ray, their mean]: a cosine-weighted
// share, its light, the direction to it and its distance, the last two also where a back face gives no light. Its noise is white
// and new each frame [NV: NRD-Sample Shared.hlsli:40 "limited coverage of all possible directions"].
// LIGHT_BOUNCE_OPEN (light_bounce_trace_open): the ambient occlusion from the same bitmask, SV_Target3: the share of its sectors still
// open after the last step, the mean of the slices (Therrien, Levesque and Gilet 2023, Algorithm 1 and 3.2: one loop, one mask, the
// ambient light through the sectors left open; its author's SSRT3, MIT, SSRTCS.compute:365, :417). So every direction counts once: the
// sun draws' ambient x this + the bounce. Drawn before the frame's first sun draw, by last frame's light (light_bounce_prepare_moved).
// LIGHT_BOUNCE_MASK (beside it; light_bounce_trace_mask): that share alone, no light: the same places, bodies, patches and sectors, without
// what asks which sample's light a sector takes.
#include "./bitmask.hlsli"
#include "./bitmask_sh.hlsli"
#include "./light_bounce.h"
#include "./light_bounce_geometry.hlsli"
#include "./light_bounce_history.hlsli"
#include "./stored_float.hlsli"
#include "./noise.hlsli"
#if defined(LIGHT_BOUNCE_NRD)
#include "NRD.hlsli"

static const float3 NRD_LUMINANCE = float3(0.25f, 0.5f, 0.25f);  // NRD.hlsli _NRD_LinearToYCoCg's Y
#endif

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

#if defined(LIGHT_BOUNCE_OPEN)
Texture2D<float> t_history_open : register(t65);  // the last history's open share
#endif

void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0
#if defined(LIGHT_BOUNCE_OPEN)
          , out float o3 : SV_Target3
#endif
#if defined(LIGHT_BOUNCE_DIRECTIONAL)
          , out float4 o1 : SV_Target1, out float o2 : SV_Target2) {
#elif defined(LIGHT_BOUNCE_NRD)
          , out float4 o1 : SV_Target1) {
  float o2;
#else
          ) {
  float4 o1;
  float o2;
#endif
  o0 = 0.f;
  o1 = 0.f;
  o2 = 0.f;
#if defined(LIGHT_BOUNCE_OPEN)
  o3 = 1.f;
#endif
  const bool directional = BOUNCE_DIRECTIONAL;
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
  BounceGeometry center = LoadGeometry(int2(v0.xy), 0u, 0u);
  const float3 center_face = center.normal;  // the depth buffer's own surface
  center.normal = ReceiverNormal(int2(v0.xy));
#else
  const BounceGeometry center = LoadGeometry(int2(v0.xy), 0u, 0u);
#endif
  const float distance = length(center.position);
  // The sky (also a reversed infinite far plane): nothing.
  if (!(distance > 1e-3f && distance < 1e5f)) return;
#if defined(LIGHT_BOUNCE_NRD)
  // Metres in the view's units, as NrdRadianceSettings has them (nrd_settings.hpp).
  const float3 hit_parameters = float3(3.f * LB.units_per_metre, 0.1f, 20.f);
  const float view_z = abs(center.position.z);
  const float miss = REBLUR_FrontEnd_CompressHitDist(NRD_FP16_MAX, view_z, hit_parameters, 1.f);
  float hit = miss;
  float3 direction = 0.f;  // x its light's luminance
#else
  o0.a = distance;

#if !defined(LIGHT_BOUNCE_MASK)
  // Checkerboard: every other 16 x 16 block of texels each frame (whole GPU waves skip the trace), the others keeping
  // the last frames' bounce where it held the same surface (else traced). [OURS OP-495: NRD's checkerboard is one pixel wide and NRD
  // fills its gaps (NRDSettings.h:52, README.md:671); here none stands behind it. The cheaper choice: NVIDIA's ambient occlusion marches
  // every texel each frame.]
  [branch]
  if (LB.checkerboard > 0.f && ((uint(v0.x) / 16u + uint(v0.y) / 16u + uint(LB.frame)) & 1u) != 0u) {
    float4 history_sh;
    float history_zonal;
#if defined(BOUNCE_OWN_MOTION)
    const int2 texel = int2(v0.xy);
    const BounceTaps taps = BounceTapsAt(texel * (int)LB.scale, asfloat(t_receiver_geometry.Load(int3(texel, 0)).x), center.position,
                                         center.normal, BOUNCE_MEAN_NORMAL(ReceiverNormal, texel));
    const float4 history = BounceHistory(taps, directional, history_sh, history_zonal);
#else
    const float4 history = BounceHistory(center.position, directional, history_sh, history_zonal);
#endif
    [branch]
    if (history.a > 0.5f) {
      o0 = float4(NearestHalf(float4(history.rgb, 0.f)).rgb, -distance);
      o1 = NearestHalf(history_sh);
      o2 = NearestHalf(float4(history_zonal, 0.f, 0.f, 0.f)).x;
#if defined(LIGHT_BOUNCE_OPEN)
      o3 = 0.f;
      [unroll]
      for (uint tap = 0u; tap < 4u; ++tap) {
        o3 += t_history_open.Load(int3(taps.base + int2(tap & 1u, tap >> 1), 0)) * taps.weights[tap] / taps.sum;
      }
#endif
      return;
    }
  }
#endif
#endif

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
#if defined(LIGHT_BOUNCE_OPEN)
  float covered_sectors = 0.f;
#endif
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
#if defined(LIGHT_BOUNCE_NRD)
    const float3 noises = WhiteNoise(uint2(v0.xy), (uint)LB.frame);
    hit = 0.f;
#else
    // Ray Reconstruction (LB.frame below 0): white noise of frame -LB.frame, no pattern shared across the screen [NV: DLSS-RR Integration
    // Guide 3.5]; else the filter's own sequence.
    const float3 noises = (LB.frame < 0.f) ? WhiteNoise(uint2(v0.xy), (uint)-LB.frame) : BitmaskNoise(uint2(v0.xy), (uint)LB.frame);
#endif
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
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
    // The camera's rays at view depth 1, straight lines on screen: the texel's own and its change over one texel to the right and down.
    const int2 center_pixel = int2(v0.xy) * (int)LB.scale;
    const float center_depth = asfloat(t_receiver_geometry.Load(int3(v0.xy, 0)).x);
    const float3 right = BounceViewPositionAt(center_pixel + int2(1024, 0), center_depth);
    const float3 below = BounceViewPositionAt(center_pixel + int2(0, 1024), center_depth);
    const float3 center_ray = center.position / center.position.z;
    const float3 ray_right = (right / right.z - center_ray) * (LB.scale / 1024.f);
    const float3 ray_below = (below / below.z - center_ray) * (LB.scale / 1024.f);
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
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
      const float3 surface_edge = normalize(cross(slice_axis, center_face));  // the texel's own surface where the slice cuts it, to side 1
#endif
      // Auto thickness: each side's occluder, the slice's random scale.
      BitmaskOccluder occluder_minus = {center.position, center.position};
      BitmaskOccluder occluder_plus = {center.position, center.position};
      const float occluder_scale = exp2(2.f * frac(jitter + 0.5f + 0.754877666f * slice) - 1.f);
      uint occluded = 0u;
      // Directional: this slice's lit sectors' integrals (BitmaskShIntegral) x their light's luminance.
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
          BounceGeometry source = LoadGeometry(sample_texel, level, prepared_size);
          float body = thickness;
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
          // Foliage is thin: as deep as the rest, a clump of blades reads as a solid block and blacks out what lies behind it, and the
          // body of a leaf seen from behind lies toward the texel. 0.17 of a solid's: mgsv-phantom-fx' ssgi_gather.cs.hlsl:107-111, :177 (MIT).
#if defined(LIGHT_BOUNCE_OPEN)
          // Whatever Back-Face Rejection says: where a ray starts and how deep a leaf is are no question of its light, and here the mask
          // rules the ambient light too (else near grass lost half of it with that row off).
          const bool leaf = source.lit_alike;
#else
          const bool leaf = LB.backface > 0.f && source.lit_alike;
#endif
          if (leaf) body *= 0.17f;
#endif
          float sample_thickness = body;
          BitmaskOccluder occluder = occluder_minus;
          if (side > 0) occluder = occluder_plus;
          [branch]
          if (LB.auto_thickness > 0.f) {
            sample_thickness =
                BitmaskOccluderThickness(occluder, source.position, view_direction, body, occluder_scale);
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
          const float3 front = delta / delta_length;
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
          // Leaves and grass send the same light from both sides: the game draws their two sides with one normal and one light. They follow
          // NVIDIA's forest sample: a leaf's normal turns to the ray that meets it and the ray takes its whole light
          // (raytrace_forest_utils.h:498-503; which material: raytrace_beauty_gi.rgen.hlsl:512-524). Foliage alone: of a solid the camera
          // sees one side only, and what the other sends is unknown.
          [branch]
          if (leaf) {
            // NVIDIA's ray starts off its own leaf and can't meet it (safeOffsetRay, raytrace_beauty_gi.rgen.hlsl:1491). Here that leaf fills
            // the pixels around the texel, and `normal` doesn't leave it out: grass has the ground's. Without this line 0.45 of the light on
            // real grass came from the texel's own blade. 0.1: the bias of NVIDIA's ambient occlusion against a surface's own plane from
            // depth (vk_animated_clusters hbao_calc.comp.glsl:66, hbao_pass.hpp:95) [OURS OP-316: as a yes or no, on both sides, in a bounce].
            if (center.lit_alike && abs(dot(front, center_face)) < 0.1f) continue;
            if (dot(front, source.normal) > 0.f) source.normal = -source.normal;
          }
#endif
          // The arc it covers, from its front to its back: its thickness along its own camera ray (auto thickness: its occluder's).
          float3 arc_front = front;
          float3 arc_back;
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
          // The patch: where the slice's line enters and leaves the texel read, in texels from this one (a texel the line misses, at the
          // view's edge where a level has no texel of its own: no patch).
          const float2 way = side * slice_info.screen_direction;
          const float2 low_edge = float2(sample_texel << level) - v0.xy;
          const float2 to_low = low_edge / way;
          const float2 to_high = (low_edge + float(1u << level)) / way;
          const float2 ends = float2(max(min(to_low.x, to_high.x), min(to_low.y, to_high.y)), min(max(to_low.x, to_high.x), max(to_low.y, to_high.y)));
          const float plane = dot(source.normal, source.position);
          arc_back = front;
          [unroll]
          for (uint end = 0; end < 2; ++end) {
            // Each end on the sample's plane where the surface goes on that way: the level's next texel lies on the plane, along its own
            // camera ray, within the constant thickness a surface has here. Else the sample's own place, as published.
            const float2 beyond = v0.xy + (ends[end] + ((end == 0u) ? -0.5f : 0.5f)) * way;
            const float3 next = LoadGeometry(int2(min(uint2(clamp(beyond, 0.f, viewport - 1.f)) >> level, level_last)), level, prepared_size).position;
            const float next_ratio = plane / dot(source.normal, next);
            const float3 ray = center_ray + ends[end] * (way.x * ray_right + way.y * ray_below);
            const float place_depth = plane / dot(source.normal, ray);
            const bool goes_on = ends.x < ends.y && next_ratio > 0.f && abs(next_ratio - 1.f) * length(next) <= thickness
                                 && place_depth * source.position.z > 0.f;
            const float3 place = goes_on ? (ray * place_depth) : source.position;
            const float3 to_end = place - center.position;
            const float3 end_front = normalize(to_end);
            float3 end_back;
            [branch]
            if (LB.auto_thickness > 0.f) {
              end_back = BitmaskOccluderBack(occluder, to_end, center.position, view_direction, sample_thickness);
            } else {
              end_back = normalize(to_end + normalize(place) * sample_thickness);
            }
            if (end == 0u || dot(end_front, view_direction) > dot(arc_front, view_direction)) arc_front = end_front;
            if (end == 0u || dot(end_back, view_direction) < dot(arc_back, view_direction)) arc_back = end_back;
          }
#else
          [branch]
          if (LB.auto_thickness > 0.f) {
            arc_back = BitmaskOccluderBack(occluder, delta, center.position, view_direction, sample_thickness);
          } else {
            arc_back = normalize(delta + normalize(source.position) * thickness);
          }
#endif
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
          // A sample that stands no higher than 0.1 over the texel's own surface hides nothing over it: the bias of NVIDIA's ambient
          // occlusion (vk_animated_clusters hbao_calc.comp.glsl:66, hbao_pass.hpp:95). A texel read lies up to half a texel beside the
          // slice's line, on far ground many metres: there the ground's own texels stood over the horizon: single texels went dark,
          // or were lit by their own ground.
          // [OURS OP-316: that a bounce has it: NVIDIA's own takes a sample's light from 0 up (DeepGBufferRadiosity.pix:260-266) and closes
          // nothing by it; Godot's lights by the sine less 0.05 (ssil.glsl:182, :214, MIT). Here one mask does both, and a direction left open
          // for the ambient light must not bring light too. And its arc ends at
          // that surface, it is not dropped: what lies under the surface a leaning normal still has covered.]
          if (dot(center_face, front) < 0.1f) {
            if (dot(arc_front, view_direction) > dot(side * surface_edge, view_direction)) arc_front = side * surface_edge;
            if (dot(arc_back, view_direction) > dot(side * surface_edge, view_direction)) arc_back = side * surface_edge;
          }
#endif
#if defined(LIGHT_BOUNCE_OPEN)
          // precise: the same sectors from both shaders of this march (light_bounce_trace_open and _mask, light_bounce.hpp Form).
          precise const uint covered = BitmaskSectors(arc_front, arc_back, view_direction, side, slice_info, slice_jitter);
#else
          const uint covered = BitmaskSectors(arc_front, arc_back, view_direction, side, slice_info, slice_jitter);
#endif
#if !defined(LIGHT_BOUNCE_MASK)
          uint fresh = covered & ~occluded;
#if defined(LIGHT_BOUNCE_NRD)
          hit += countbits(fresh) * REBLUR_FrontEnd_CompressHitDist(delta_length, view_z, hit_parameters, 1.f);
#endif
#if defined(LIGHT_BOUNCE_SCREEN_REACH)
          // Back-face rejection, NVIDIA's "backface check" (DeepGBufferRadiosity.pix:262-266, its 0.01): one question a sample, at the
          // direction to it. Asked of each sector instead, a surface lit itself: the sectors of a sample's body under their common
          // surface counted as its front (nine tenths of the light on a blade of grass). A refused sample still covers its sectors
          // (Therrien, Levesque and Gilet 2023, Algorithm 1: what a sample hides doesn't depend on its light).
#if !defined(LIGHT_BOUNCE_TEST_REFUSED_SENDS)  // tw_one_mask alone: then open + bounce is 1 on the way of the plants too
          if (LB.backface > 0.f && !(dot(front, normal) > 0.f && dot(-front, source.normal) > 0.01f)) fresh = 0u;
#endif
#else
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
#endif
          if (fresh != 0u) {
            const float share = countbits(fresh) / (float)BITMASK_SECTORS;
            const float3 light = t_prepared_light.Load(int3(sample_texel, level)).rgb;
            bounce += light * share;
#if defined(LIGHT_BOUNCE_NRD)
            direction += dot(light, NRD_LUMINANCE) * share * front;
#endif
            // The very sectors that take its light (Therrien, Levesque and Gilet 2023, Algorithm 1 line 23), run by run: the L1 moments
            // (Ramamoorthi and Hanrahan 2001) integrated exactly over each run of newly covered sectors (bitmask_sh.hlsli
            // BitmaskShIntegral). [A direction summed over the newly covered sectors too, for NRD, each at its middle and weighted by the
            // normal's cosine: Skyrim Community Shaders' pull request 2573, diffuseGI.cs.hlsl IntegrateBitfield; GPL-3.0-or-later, the
            // place alone is named, none of its text is here.] Not the sample's whole arc x the share still fresh: with Auto
            // Thickness an arc reaches back over what its occluder covers already, and the light came out 14 degrees off in a plain room.
            // An edge that BitmaskSectors rounds down to sector k lies anywhere from (k - jitter) / 32 to (k + 1 - jitter) / 32: its middle
            // (the lower end turned the light by half a sector, 2 degrees, away from the normal's side); the first from 0, the last to 1.
            [branch]
            if (directional) {
              const float luminance = dot(light, BITMASK_SH_LUMINANCE);
              uint left = fresh;
              [loop]
              while (left != 0u) {
                const uint first = firstbitlow(left);
                const uint open = ~left & (0xFFFFFFFFu << first);
                const uint next = (open != 0u) ? firstbitlow(open) : BITMASK_SECTORS;
                const float low = BitmaskShEdgeAngle((first != 0u) ? ((first + 0.5f - slice_jitter) / BITMASK_SECTORS) : 0.f, slice_info.normal_angle);
                const float high = BitmaskShEdgeAngle((next < BITMASK_SECTORS) ? ((next + 0.5f - slice_jitter) / BITMASK_SECTORS) : 1.f, slice_info.normal_angle);
                slice_moments += (BitmaskShIntegral(high) - BitmaskShIntegral(low)) * luminance;
                left &= (next < BITMASK_SECTORS) ? (0xFFFFFFFFu << next) : 0u;
              }
            }
          }
#endif
          occluded |= covered;
        }
      }
#if defined(LIGHT_BOUNCE_NRD)
      hit += countbits(~occluded) * miss;
#endif
#if defined(LIGHT_BOUNCE_OPEN)
      covered_sectors += countbits(occluded);
#endif
      // The slice drawn with pdf W / pi (BitmaskSampleSliceDirection; W = |n_p| (cos g + g sin g), its cosine-weighted
      // width): c1 = sum of the arcs / 2W, c0 half that of the third integral.
      [branch]
      if (directional) {
        const float width = length(projected_normal) * (slice_info.cos_normal + slice_info.normal_angle * sin(slice_info.normal_angle));
        const float slice_scale = 0.5f / max(width, 1e-4f);
        moments += float4(slice_moments.x * view_direction + slice_moments.y * slice_info.direction, 0.5f * slice_moments.z) * slice_scale;
      }
    }
#if defined(LIGHT_BOUNCE_OPEN)
    o3 = 1.f - covered_sectors / (slices * (float)BITMASK_SECTORS);
#endif
    // The sectors are equal cosine-weighted shares: a surface seeing only light L in every sector gets L.
    bounce /= slices;
#if defined(LIGHT_BOUNCE_NRD)
    direction /= slices;
    hit /= BITMASK_SECTORS * slices;
#endif
    [branch]
    if (directional) {
      moments /= slices;
      const BitmaskShLight stored =
          BitmaskShFromMoments(dot(bounce, BITMASK_SH_LUMINANCE), moments.w, moments.xyz, normal, LB.directional_form == 0.f);
      o1 = float4(stored.g, stored.w);
      o2 = stored.zonal;
    }
  }
#if defined(LIGHT_BOUNCE_NRD)
  const float luminance = dot(bounce, NRD_LUMINANCE);
  direction = (luminance > 0.f) ? mul(direction / luminance, (float3x3)inv_view) : 0.f;
  o0 = REBLUR_FrontEnd_PackSh(bounce, hit, direction, o1, true);
#else
  o0.rgb = bounce;
#endif
}
