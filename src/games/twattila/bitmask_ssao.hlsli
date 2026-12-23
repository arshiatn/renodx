/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Visibility bitmask ambient occlusion for Attila's, Thrones of Britannia's and Rome II's AO pass (ssao.hlsl
// ps_pixel_resolve, the game's HBAO replaced): GT-VBAO (bitmask.hlsli: Therrien, Levesque and Gilet's visibility bitmask
// with Mirko Salm's ground-truth weighting): each slice's occlusion kept as 32 sectors and every depth sample taken as
// a surface of constant thickness, so light passes behind thin objects (soldiers, spears, poles, trunks) instead of the
// dark halos a height field gives them. Radius in metres, Strength an exponent (1: GT-VBAO's result, without the
// game's strength and minimum). Depth Levels (depth_levels.hlsli): samples far from the pixel read the depth at a lower
// resolution, so they stay in the texture cache.
// The denoise is NVIDIA's RTXPT sample's (GTAO's; ao_denoise.hlsli), chosen against the path-traced truth (NR11, ruling
// N*): its noise (noise.hlsli: the 4 x 4 tile, 6 turns, each sample at its even step's end), the 4 x 4 filter, then the
// history at the AO's size and the upsample in one body, its motion without the jitter. SI.ssao_frame says which noise
// (ao_pass.hpp Update): 0 the tile standing still, n > 0 the tile at turn n - 1 (Temporal Smoothing), n < 0 white noise of
// frame -n, Ray Reconstruction's at Full resolution (raw, straight into the game's target: RR guide 3.5). Below full
// resolution, with Temporal Smoothing or the Denoiser, it draws into the addon's target (its result and distance; each AO
// texel at the pixel AoPixelOf gives), then the pass's other builds: AO_DENOISE (BitmaskDenoise: the filter), AO_RESOLVE
// (BitmaskResolve: the next history at each texel's pixel), AO_UPSAMPLE (BitmaskUpsample: the same body at every pixel into
// the game's target). The includer declares first (its shared.h, then the pass's camera_VS_PS at b0 with camera_position,
// inv_projection, inv_view_projection, g_screen_size, g_vpos_texel_offset, g_viewport_dimensions; ssao_resolve_PS with
// g_AOResolution and g_VerticalFieldOfView; gbuffer_channel_4_sampler and its sampler); the camera's view_projection at c9
// in every one of them. AO_TEST_NOISE_OFFSET (test builds alone): b9 moves the noise's pixel (the comparison's replicates).
// AO_NVIDIA_NORMAL (Attila's builds, R-2784): the surface's direction as NVIDIA's ambient occlusion finds it (depth_normal.hlsli), not
// from the nearer neighbour, which Rome II's and Thrones of Britannia's still take until their next round. The same numbers as NVIDIA's own
// text: tw_gtvbao_variants --direction.
#include "./bitmask.hlsli"
#include "./depth_levels.hlsli"
#include "./noise.hlsli"
#if defined(GTVB_UNIFIED)
#include "./gtvb_unified.hlsli"
#if BITMASK_VARIANT != 0
#error "The one pass with GT-VBAO is built on V0 alone (d_gtvb_unified_build_1204.md S12)."
#endif
// What the one pass records for the Light Bounce (gtvb_unified.hlsli; ao_pass.hpp binds them beside the target).
RWBuffer<uint> u_gtvb_records : register(u1);
RWStructuredBuffer<GtvbSlice> u_gtvb_slices : register(u2);
RWStructuredBuffer<GtvbReceiver> u_gtvb_receivers : register(u3);
#endif
#if defined(AO_SKY)
#if BITMASK_VARIANT >= 3
#error "Sky Light Through Openings reads the sectors as equal in cosine-weighted share (V0-V2)."
#endif
// Sky Light Through Openings (d_gtvb_unified_build_1204.md sec. 3.14): the game's ambient cube, its sun draws'
// lighting_VS_PS c2-c7 (+x, -x, +y, -y, +z, -z in world space, y up), the last frame's (ao_pass.hpp copies it).
cbuffer ao_sky_lighting : register(b12)
{
  float3 ao_sky_cube[6] : packoffset(c2);
}

// The cube's luminance toward view-space direction `direction` (unit): to world by the transpose of the camera's view
// rotation (BounceViewNormal's inverse, light_bounce.hlsli; here, as `view` is the view vector inside
// BitmaskAmbientOcclusion), the faces by its squares as the paths' sky (dlaa_helper/rt_path.hlsli AmbientCube, OURS D4:
// the game keeps no sky radiance), without the game's (1, 4, 1) normal stretch. [OURS (D2): its luminance only: the AO
// texture holds one value.]
float AoSkyLuminance(float3 direction)
{
  const float3 world = mul((float3x3)view, direction);
  // Over its length: the slice's direction is unit only to ~1e-3 (BitmaskSliceAt's approximations), which would weigh
  // the sub-arcs of a one-colour cube unevenly.
  const float3 weights = world * world / dot(world, world);
  const float3 cube = weights.x * ao_sky_cube[(world.x < 0.f) ? 1 : 0]
                      + weights.y * ao_sky_cube[(world.y < 0.f) ? 3 : 2]
                      + weights.z * ao_sky_cube[(world.z < 0.f) ? 5 : 4];
  return dot(cube, float3(0.2126f, 0.7152f, 0.0722f));
}
#endif

// The input of the addon's later passes (the result before them, its distance from the camera; 0: nothing there), the
// last frame's history (the same two, at the AO's size), and the kept camera of the last frame (only what is read: the
// hosts that do not watch their camera). ao_pass.hpp binds them.
Texture2D<float2> t_ao_input : register(t40);
Texture2D<float3> t_ao_history : register(t42);
cbuffer previous_camera : register(b10)
{
  float3 previous_camera_position : packoffset(c0);
  float4x4 previous_view_projection : packoffset(c9);
}

#if AO_TEST_NOISE_OFFSET
cbuffer ao_test_replicate : register(b9)
{
  uint2 ao_test_noise_offset : packoffset(c0);
}
#endif

// Both frames' cameras without the jitter (registers as camera_VS_PS c9-c12), so that a still camera moves nothing [NV:
// RTXPT AOTemporalUpscale.hlsl:91-94], and this one's inverse with it, all for places from this frame's eye (the last
// camera's place too) [NV: Streamline sl_matrix_helpers.h:135-170]; what the history is this frame; the view's part, in
// full-size pixels and in the AO's texels; whether object motion runs. ao_pass.hpp fills it.
static const uint AO_HISTORY_NONE = 0u;   // none that counts: this frame's AO alone
static const uint AO_HISTORY_KNOWN = 1u;  // the cameras here
static const uint AO_HISTORY_GAME = 2u;   // the game's own camera and the kept one (b10): no jitter in this host
cbuffer ao_history_motion : register(b11)
{
  float4x4 ao_view_projection : packoffset(c0);
  float4x4 ao_previous_view_projection : packoffset(c4);
  float3 ao_previous_camera_position : packoffset(c8);
  uint ao_history : packoffset(c8.w);
  uint2 ao_view_pixels : packoffset(c9);
  uint2 ao_view_texels : packoffset(c9.z);
  uint ao_object_motion : packoffset(c10);
  float4x4 ao_inverse_view_projection : packoffset(c11);
}

#define AO_LOAD(texel) t_ao_input.Load(int3(texel, 0))
#define AO_HISTORY_LOAD(texel) t_ao_history.Load(int3(texel, 0)).xy
#include "./ao_denoise.hlsli"

// A texture uv (of the screen-size textures) x this: the view's own uv, as its projection takes it. DLSS below 100%
// draws the view into their top-left corner (g_viewport_dimensions the render size); 1 otherwise.
float2 AoViewScale()
{
  return g_screen_size.xy * g_viewport_dimensions.zw;
}

// View space (x right, y up, z forward, as the game's HBAO) at texture uv `uv`: z from `depth` through inv_projection.
float3 AoViewPositionOf(float2 uv, float depth, float2 tan_half_fov)
{
  const float4 ndc = float4(uv * AoViewScale() * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f);
#if BITMASK_VARIANT >= 2
  // A perspective projection's inverse (jittered too) has 0 at x / y in its z and w columns: z from the depth alone.
  const float z = (depth * inv_projection._m22 + inv_projection._m32) / (depth * inv_projection._m23 + inv_projection._m33);
#else
  const float z = dot(ndc, inv_projection._m02_m12_m22_m32) / dot(ndc, inv_projection._m03_m13_m23_m33);
#endif
  return float3(ndc.xy * tan_half_fov * z, z);
}

// The game's depth at `uv`.
float3 AoViewPosition(float2 uv, float2 tan_half_fov)
{
  const float depth = gbuffer_channel_4_sampler.SampleLevel(gbuffer_channel_4_sampler_s, uv, 0).x;
  return AoViewPositionOf(uv, depth, tan_half_fov);
}

float2 AoTanHalfFov()
{
  const float tan_half_y = tan(0.5f * g_VerticalFieldOfView);
  return float2(tan_half_y * g_AOResolution.x / g_AOResolution.y, tan_half_y);
}

// The game's size over the ambient occlusion's (1 full, 2 Half; the addon sets it): an AO pixel stands for the pixel at
// its texel x this.
float AoScale()
{
  return max(SI.ssao_scale, 1.f);
}

// The full-size point an AO texel stands for (a pixel's centre) [NV: RTXPT IntroSampleCommon.hlsli:124-134, ao_denoise.hlsli
// AoPixelOf]; the one pass with the Light Bounce (GTVB_UNIFIED) too, so that its AO stays the shipped pass's (tw_gtvb_unified
// G-1). Its records' lattice (gtvb_unified.hlsli: a = round(g x r)) is of AO texel indices, not of this point.
float2 AoPointOf(uint2 texel)
{
  return AoPixelOf(texel, AoScale(), ao_view_pixels) + 0.5f;
}

#if defined(AO_NVIDIA_NORMAL)
// The texture uv of a full-size pixel's centre.
float2 AoPixelUv(int2 pixel)
{
  return g_screen_size.zw * (pixel + 0.5f + g_vpos_texel_offset);
}

// The depth buffer is cleared to 1 (standard z).
#define DEPTH_NORMAL_DEPTH(texel) gbuffer_channel_4_sampler.SampleLevel(gbuffer_channel_4_sampler_s, AoPixelUv(texel), 0).x
#define DEPTH_NORMAL_POSITION(texel, depth) AoViewPositionOf(AoPixelUv(texel), depth, AoTanHalfFov())
#define DEPTH_NORMAL_SIZE int2(ao_view_pixels)
#define DEPTH_NORMAL_SKY 1.f
#include "./depth_normal.hlsli"
#endif

// The pass's noise (BitmaskNoise's three numbers) as SI.ssao_frame asks (ao_pass.hpp Update): n < 0 white, of frame -n, for
// Ray Reconstruction [NV: DLSS-RR Integration Guide 3.5 Sampling and Noise: white noise or a high-quality hash, no sampling
// pattern shared across the screen]; 0 the tile, still; n > 0 the tile at turn n - 1 [NV: RTXPT IntroSampleCommon.hlsli:158-174,
// GTAOPass.hlsl:28, :86].
float3 AmbientNoise(uint2 pixel, float frame)
{
  if (frame < 0.f) return WhiteNoise(pixel, (uint)-frame);
  const uint turn = (uint)max(frame - 1.f, 0.f);
  float3 noise = TileNoise(pixel, turn);
  return noise;
}

// Where sample `step` of `steps` lies on the radius (0-1), `offset` (AmbientNoise's y) the part of its step before it. The
// tile's: at its even step's end, k / n [NV: RTXPT GTAOPass.hlsl:83-96], chosen against the path-traced truth (NR11 W1e,
// arm N-L). White noise's (Ray Reconstruction): XeGTAO's, its offset moved from step to step by 0.618034 (XeGTAO.hlsli:420
// stepBaseNoise, the R1 sequence) and the steps spaced t x t (XeGTAO.hlsli:427; the visibility bitmask's paper, Therrien
// et al. 2023 sec. 4: "exponential sample distribution"), as NR11's arm W that won under Ray Reconstruction (W2).
float AmbientStepAt(uint step, uint steps, uint slice, float offset)
{
  if (SI.ssao_frame < 0.f) {
    const float along = (step + frac(offset + 0.618034f * (step + slice * steps))) / steps;
    return along * along;
  }
  return (step + offset) / steps;
}

// The result (as the game's: x the strength, above the minimum; in the addon's target with its distance).
float4 BitmaskAmbientOcclusion(float4 v0)
{
  const float2 uv = g_screen_size.zw * (AoPointOf(uint2(v0.xy)) + g_vpos_texel_offset);
  const float2 tan_half_fov = AoTanHalfFov();
  const float3 position = AoViewPosition(uv, tan_half_fov);
  // The radius (metres) in the world's own units [NV: RTXPT GTAOPass.hlsl:72, SampleUI.h:365: a world-space radius; nvpro
  // hbao_pass.cpp:327 radiusWorld]: a campaign map has fewer units a metre than a battle.
#if defined(AO_NVIDIA_NORMAL)
  // Past 100 metres the radius grows with the distance, so the occlusion keeps its size on screen instead of fading [NV: Donut
  // ssao_compute_cs.hlsl:119 radiusWorld x max(1, depth x invBackgroundViewDepth), SsaoPass.h:44 backgroundViewDepth 100; the
  // same line in vk_animated_clusters hbao_calc.comp.glsl:98].
  const float metre = max(SI.units_per_metre, position.z / 100.f);
#else
  const float metre = SI.units_per_metre;
#endif
  const float radius = SI.ssao_radius * metre;
  // The radius on screen (texture uv), as the game's: below one AO pixel nothing to sample.
  const float2 radius_uv = 0.5f * radius / (max(position.z, 1e-6f) * tan_half_fov) / AoViewScale();
  const float2 texel = 1.f / g_AOResolution;
  const float radius_pixels = min(radius_uv.x * g_AOResolution.x, radius_uv.y * g_AOResolution.y);
  float value = 1.f;
#if defined(GTVB_UNIFIED)
  // [OURS (sec. 3.2): the AO texel on the GI's lattice point records for that GI texel, in the GI's traced Checkerboard
  // blocks (light_bounce_trace.hlsli's parity): no source shares one march between an AO and a GI of two sizes.]
  const uint2 ao_texel = uint2(v0.xy);
  const uint2 gi_texel = uint2(round(float2(ao_texel) / SI.gtvb_ratio));
  const bool receiver_lane = SI.gtvb_ratio >= 1.f && all(uint2(round(float2(gi_texel) * SI.gtvb_ratio)) == ao_texel)
                             && all(gi_texel < uint2(SI.gtvb_gi_width, SI.gtvb_gi_height))
                             && (SI.gtvb_parity_frame < 0.f
                                 || ((gi_texel.x / 16u + gi_texel.y / 16u + (uint)SI.gtvb_parity_frame) & 1u) == 0u);
  const uint receiver_index = GtvbTexelIndex(gi_texel);
  uint receiver_bits = (uint)SI.gtvb_stamp & GTVB_STAMP_MASK;
  float receiver_reach = 0.f;
  bool record_lane = false;
#endif
#if defined(AO_NVIDIA_NORMAL)
  // The sky has no surface (its radius on screen does not shrink to nothing any more).
  const bool drawn = DEPTH_NORMAL_DEPTH(AoPixelOf(uint2(v0.xy), AoScale(), ao_view_pixels)) != DEPTH_NORMAL_SKY;
#else
  const bool drawn = true;
#endif
  [branch]
  if (drawn && position.z > 0.f && radius_pixels >= 1.f) {
#if defined(AO_NVIDIA_NORMAL)
    const float3 view = normalize(-position);
    const int2 pixel = AoPixelOf(uint2(v0.xy), AoScale(), ao_view_pixels);
    const float3 normal = NvidiaPlaneNormal(pixel, DEPTH_NORMAL_DEPTH(pixel), position);
#else
    // The normal from the nearer neighbour on each axis (no normals bound here, as the game's); at the view's edge the one
    // inside (past it the depth is no neighbour's: at 100% this pixel's again, by the sampler's clamp).
    const float2 view_before = (uv - texel) * AoViewScale();
    const float2 view_after = (uv + texel) * AoViewScale();
    const float3 right = AoViewPosition(uv + float2(texel.x, 0.f), tan_half_fov);
    const float3 left = AoViewPosition(uv - float2(texel.x, 0.f), tan_half_fov);
    const float3 down = AoViewPosition(uv + float2(0.f, texel.y), tan_half_fov);
    const float3 up = AoViewPosition(uv - float2(0.f, texel.y), tan_half_fov);
    const float3 tangent_x = (view_before.x < 0.f || (view_after.x <= 1.f && abs(right.z - position.z) < abs(position.z - left.z))) ? (right - position) : (position - left);
    const float3 tangent_y = (view_before.y < 0.f || (view_after.y <= 1.f && abs(down.z - position.z) < abs(position.z - up.z))) ? (down - position) : (position - up);
    const float3 view = normalize(-position);
    float3 normal = normalize(cross(tangent_x, tangent_y));
    if (dot(normal, view) < 0.f) normal = -normal;
#endif

#if defined(AO_NVIDIA_NORMAL)
    // Thin surfaces: a thickness behind each depth sample that grows with the radius, so past 100 metres the pass keeps one shape
    // (NVIDIA's ambient occlusion has none) [REF: Therrien et al. 2023, arXiv 2301.11376: a constant world-space thickness, or one that
    // grows linearly with the distance; their SSRT3 (github.com/unitycoder/SSRT3) has it as Linear Thickness].
    const float thickness = SI.ssao_thickness * metre;
#else
    // Thin surfaces: a constant thickness behind each depth sample, growing with distance (the paper's option against
    // occlusion fading far away) [REF: Therrien et al. 2023: one constant world-space thickness, or one that grows linearly
    // with the distance, no number; the authors' code (SSRTCS.compute:259) grows it alone: t x 100 x depth / far plane].
    // [OURS: 0.02 a metre beside the constant (twice the thickness at 50 m): not measured; it stays as players have it.] The
    // thickness (metres) in the world's units: t x units_per_metre x (1 + 0.02 x metres away).
    const float thickness = SI.ssao_thickness * (SI.units_per_metre + 0.02f * position.z);
#endif
    // The slices' rotation, the steps' offsets and the sectors' edges (jittered per slice).
#if AO_TEST_NOISE_OFFSET
    const float3 noises = AmbientNoise(uint2(v0.xy) + ao_test_noise_offset, SI.ssao_frame);
#else
    const float3 noises = AmbientNoise(uint2(v0.xy), SI.ssao_frame);
#endif
    const float noise = noises.x;
    // Directions (slices) around the view vector: 2^Directions.
    const uint slices = 1u << (uint)clamp(SI.ssao_directions, 0.f, 3.f);
    const float jitter = noises.z;
    // Samples per side of a slice: 8 x 2^Quality (8 to 256; more catch thin objects at a large radius). [OURS: at most one
    // per AO pixel of the radius, more would read the same pixels; at least 4, fewer leave a slice's sectors empty.]
    const uint steps = min(8u << (uint)clamp(SI.ssao_quality, 0.f, 5.f), max(4u, (uint)radius_pixels));
    uint2 depth_size;
    gbuffer_channel_4_sampler.GetDimensions(depth_size.x, depth_size.y);
    const DepthLevels levels = DepthLevelsBound();
#if defined(GTVB_UNIFIED)
    // The GI's screen reach here (light_bounce_trace.hlsli: its radius, at most a quarter of the view's height) and the
    // AO's, in display pixels. The AO's steps inside the GI's reach are ~steps x sqrt(their ratio) (the steps' t^2
    // spacing); fewer than SI.gtvb_near_min: no records, the GI pass traces the texel itself (sec. 3.3, M1).
    const float gi_reach = min((SI.light_bounce_radius * SI.units_per_metre) * 0.5f * g_viewport_dimensions.y * projection._m11 / length(position),
                               0.25f * g_viewport_dimensions.y);
    const float ao_reach = radius_uv.y * depth_size.y;
    const bool near_field = steps * sqrt(saturate(gi_reach / ao_reach)) < SI.gtvb_near_min;
    receiver_bits |= GTVB_MARCHED | (near_field ? GTVB_NEAR : 0u) | ((slices - 1u) << GTVB_SLICES_SHIFT);
    receiver_reach = ao_reach / SI.gtvb_gi_scale;
    record_lane = receiver_lane && !near_field;
#endif

    // The slices drawn in proportion to the projected normal: each counts the same.
    float visibility = 0.f;
#if defined(AO_SKY)
    // The closed sectors' and all sectors' sums, each sector x the sky's luminance toward it.
    float sky_closed = 0.f;
    float sky_all = 0.f;
#endif
    [loop]
    for (uint slice = 0; slice < slices; ++slice) {
      const BitmaskSlice slice_info = BitmaskSliceAt((slice + noise) / slices, normal, view, position);
      const float slice_jitter = frac(jitter + 0.618034f * slice);
      const float2 step_uv = slice_info.screen_direction * radius_uv;
      // Auto thickness: each side's occluder, the slice's random scale.
      BitmaskOccluder occluder_minus = {position, position};
      BitmaskOccluder occluder_plus = {position, position};
      const float occluder_scale = exp2(2.f * frac(jitter + 0.5f + 0.754877666f * slice) - 1.f);

      uint occluded = 0u;
#if defined(GTVB_UNIFIED)
      // The GI's mask: the AO's samples inside the GI's reach and the GI's own (12.5-20 m); records past the cap only
      // counted (the receiver's overflow: the GI pass traces the texel itself).
      uint gi_occluded = 0u;
      uint records = 0u;
      const uint record_base = (receiver_index * slices + slice) * (uint)SI.gtvb_record_cap;
#endif
#if BITMASK_VARIANT >= 1
      // Until each side's sectors are covered (bitmask.hlsli BitmaskSideSectors: x the negative side's, y the positive's).
      const uint2 reachable = BitmaskSideSectors(slice_info, slice_jitter);
#if BITMASK_VARIANT >= 2
      const BitmaskShareTerms share_terms = BitmaskShareTermsOf(slice_info);
#endif
      [loop]
      for (uint step = 0; step < steps && any((occluded & reachable) != reachable); ++step) {
#else
      // Until every sector is covered (nothing farther can change it).
      [loop]
      for (uint step = 0; step < steps && occluded != 0xFFFFFFFFu; ++step) {
#endif
        // At least one AO pixel away (the centre itself is no occluder).
        const float distance = max(AmbientStepAt(step, steps, slice, noises.y), 1.f / radius_pixels);
        const float2 offset = step_uv * distance;
        const uint level = BitmaskSampleLevel(length(offset * depth_size), levels.count);
        [unroll]
        for (int side = -1; side <= 1; side += 2) {
          const float2 sample_uv = uv + side * offset;
#if BITMASK_VARIANT >= 1
          // Its side's sectors all covered: nothing more there. One test with the view's edge below: a `continue` of
          // its own made fxc pick the side at run time and round uv + side x offset twice (R-614 key M3).
          const uint side_sectors = (side > 0) ? reachable.y : reachable.x;
          if ((occluded & side_sectors) == side_sectors || any(sample_uv < 0.f)
              || any(sample_uv * AoViewScale() >= 1.f)) continue;
#else
          // Past the view's edge (DLSS below 100%: stale texels there): nothing.
          if (any(sample_uv < 0.f) || any(sample_uv * AoViewScale() >= 1.f)) continue;
#endif
          float3 sample_position;
          [branch]
          if (level == 0u) {
            // Exact Depth Samples (SI.ssao_exact_depth): the depth at the sample's own place where the four texels
            // around it lie on one plane (bitmask.hlsli BitmaskPlaneDepth); else the sampler's, as before.
            float plane_depth = 0.f;
            bool exact = false;
            [branch]
            if (SI.ssao_exact_depth != 0.f) {
              const float2 place = sample_uv * depth_size - 0.5f;
              const int2 base = int2(floor(place));
              const int2 last = int2(depth_size) - 1;
              const float4 depths = float4(gbuffer_channel_4_sampler.Load(int3(clamp(base, 0, last), 0)).x,
                                           gbuffer_channel_4_sampler.Load(int3(clamp(base + int2(1, 0), 0, last), 0)).x,
                                           gbuffer_channel_4_sampler.Load(int3(clamp(base + int2(0, 1), 0, last), 0)).x,
                                           gbuffer_channel_4_sampler.Load(int3(clamp(base + 1, 0, last), 0)).x);
              exact = BitmaskPlaneDepth(depths, place - base, plane_depth);
            }
#if defined(AO_NVIDIA_NORMAL)
            // Else the pixel it falls on, at that pixel's centre, as NVIDIA's place of a sample and the levels' below [NV:
            // vk_animated_clusters hbao_calc.comp.glsl:119-131; RTXPT GTAOPass.hlsl:101-110]: that pixel's depth at the sample's own
            // place lies beside the surface, and white noise's first steps, one to four pixels away, darkened open ground by it.
            sample_position = exact ? AoViewPositionOf(sample_uv, plane_depth, tan_half_fov)
                                    : AoViewPosition((floor(sample_uv * depth_size) + 0.5f) / depth_size, tan_half_fov);
#else
            sample_position = exact ? AoViewPositionOf(sample_uv, plane_depth, tan_half_fov) : AoViewPosition(sample_uv, tan_half_fov);
#endif
          } else {
            // Its depth texel's own position (on the surface, not moved to the sample's).
            float depth;
            const uint2 source = DepthLevelLoad(levels, level, sample_uv * depth_size, depth);
            sample_position = AoViewPositionOf((source + 0.5f) / depth_size, depth, tan_half_fov);
          }
          float sample_thickness = thickness;
          BitmaskOccluder occluder = occluder_minus;
          if (side > 0) occluder = occluder_plus;
          [branch]
          if (SI.ssao_auto_thickness != 0.f) {
            sample_thickness = BitmaskOccluderThickness(occluder, sample_position, view, thickness, occluder_scale);
            if (side > 0) {
              occluder_plus = occluder;
            } else {
              occluder_minus = occluder;
            }
          }
          const float3 delta = sample_position - position;
          const float delta_length = length(delta);
#if defined(GTVB_UNIFIED)
          // A GI sample: within the GI's radius and its screen reach (the AO's: within the AO's radius, as below).
          const float screen = length(offset * depth_size);
          const bool ao_sample = delta_length > 1e-4f && delta_length <= radius;
          const bool gi_sample = record_lane && delta_length > 1e-4f && delta_length <= (SI.light_bounce_radius * SI.units_per_metre)
                                 && screen <= gi_reach;
          if (!ao_sample && !gi_sample) continue;
#else
          if (!(delta_length > 1e-4f) || delta_length > radius) continue;
#endif
#if BITMASK_VARIANT >= 2
          // The front's and the back's cosines to the view vector.
          float2 cosines = float2(dot(delta, view) / delta_length, 0.f);
          [branch]
          if (SI.ssao_auto_thickness != 0.f) {
            cosines.y = BitmaskOccluderBackCosine(occluder, delta, position, view, sample_thickness);
          } else {
            const float3 back = delta + normalize(sample_position) * thickness;
            cosines.y = dot(back, view) * rsqrt(dot(back, back));
          }
          occluded |= BitmaskSectorsOfCosines(cosines, side, slice_info, share_terms, slice_jitter);
#else
          const float3 front = delta / delta_length;
          // Its thickness along its own camera ray (auto thickness: its occluder's).
          float3 back;
          [branch]
          if (SI.ssao_auto_thickness != 0.f) {
            back = BitmaskOccluderBack(occluder, delta, position, view, sample_thickness);
          } else {
            back = normalize(delta + normalize(sample_position) * thickness);
          }
#if defined(GTVB_UNIFIED)
          const uint covered = BitmaskSectors(front, back, view, side, slice_info, slice_jitter);
          if (ao_sample) occluded |= covered;
          [branch]
          if (gi_sample) {
            // Salm's GT-VBGI (lfdBWn) / the paper's Algorithm 1: a sample's light counts for the sectors it is the first
            // to cover. [OURS: recorded as where its light sits (its level-0 GI texel and the GI's level for its screen
            // distance, light_bounce_trace.hlsli's read; S10), summed by the GI pass: the light exists only after this pass.]
            const uint fresh = covered & ~gi_occluded;
            gi_occluded |= covered;
            [branch]
            if (fresh != 0u) {
              [branch]
              if (records < (uint)SI.gtvb_record_cap) {
                const float2 gi_point = max(sample_uv * depth_size - g_vpos_texel_offset, 0.f) / SI.gtvb_gi_scale;
                const uint gi_level = BitmaskSampleLevel(screen / SI.gtvb_gi_scale, (uint)SI.gtvb_gi_levels);
                u_gtvb_records[record_base + records] = GtvbPackRecord(uint2(gi_point), gi_level, countbits(fresh));
              }
              ++records;
            }
          }
#else
          occluded |= BitmaskSectors(front, back, view, side, slice_info, slice_jitter);
#endif
#endif
        }
      }
#if defined(GTVB_UNIFIED)
      // [OURS: the slice's state for the GI pass's tail (its frame, the GI's mask, both occluders): Ottosson's auto
      // thickness goes on across the two passes.]
      [branch]
      if (record_lane) {
        const uint cap = (uint)SI.gtvb_record_cap;
        receiver_bits |= (records > cap) ? GTVB_OVERFLOW : 0u;
        const GtvbSlice state = {slice_info.screen_direction, slice_info.normal_angle, slice_info.cos_normal, slice_jitter,
                                 gi_occluded, min(records, cap), occluder_minus.start, occluder_minus.previous,
                                 occluder_plus.start, occluder_plus.previous};
        u_gtvb_slices[receiver_index * slices + slice] = state;
      }
#endif
#if defined(AO_SKY)
      // Sky Light Through Openings: the paper's sec. 3.2 (the ambient of each sub-region x its open share) as SSRT3's
      // SSRTCS.compute (fixed sub-arcs, one direction each). 4 sub-arcs equal in angle across the hemisphere around
      // the projected normal; a sector belongs to the one holding its centre's share ((j + 0.5 - jitter) / 32:
      // BitmaskSectors' edges), so the 4 masks split the 32 sectors. [OURS (D3): equal in angle, not SSRT3's equal
      // sector groups: its direction formula is for sectors uniform in cosine, these are equal in share with the view
      // vector as the pole.]
      const float sky_pole = saturate((-slice_info.normal_angle + 0.5f * BITMASK_PI) / BITMASK_PI);
      uint sky_below = 0u;
      // Sub-arc 0's middle, pi x (0.5 / 4 - 0.5) from the projected normal, then pi / 4 further each.
      float2 sky_arc;
      sincos(-0.375f * BITMASK_PI + slice_info.normal_angle, sky_arc.y, sky_arc.x);
      [unroll]
      for (uint sky_index = 0u; sky_index < 4u; ++sky_index) {
        uint sky_upto = 0xFFFFFFFFu;
        if (sky_index < 3u) {
          const float x = (sky_index + 1.f) * 0.25f;
          const float share = BitmaskCosineShare(x, slice_info.normal_angle, slice_info.cos_normal, x > sky_pole);
          const uint count = (uint)clamp(ceil(share * BITMASK_SECTORS + slice_jitter - 0.5f), 0.f, 32.f);
          sky_upto = (count < BITMASK_SECTORS) ? ((1u << count) - 1u) : 0xFFFFFFFFu;
        }
        const uint sectors = sky_upto & ~sky_below;
        sky_below = sky_upto;
        const float luminance = AoSkyLuminance(sky_arc.x * view + sky_arc.y * slice_info.direction);
        sky_closed += countbits(occluded & sectors) * luminance;
        sky_all += countbits(sectors) * luminance;
        sky_arc = float2(sky_arc.x - sky_arc.y, sky_arc.y + sky_arc.x) * 0.70710678f;
      }
#endif
#if BITMASK_VARIANT >= 3
      visibility += BitmaskOpenShare(occluded, slice_info, slice_jitter);
#else
      visibility += 1.f - countbits(occluded) / (float)BITMASK_SECTORS;
#endif
    }
#if defined(AO_SKY)
    // [OURS (D1, D6): the open sectors' share weighted by the sky's luminance toward each, a ratio of sums over the
    // slices in place of V: the light multiplies the game's whole ambient by it, so it must be 1 where everything is open
    // (one colour: V).] 1 - closed / all, not open / all: the same in exact arithmetic, and all open is 1 exactly (a
    // GPU's x / x need not be). A black cube: V.
    const float sky_open = (sky_all > 0.f) ? (1.f - sky_closed / sky_all) : (visibility / slices);
    value = exp2(log2(max(sky_open, 1.0001493e-4f)) * SI.ssao_strength);
#else
    value = exp2(log2(max(visibility / slices, 1e-4f)) * SI.ssao_strength);
#endif
  }
#if defined(GTVB_UNIFIED)
  // Every receiver lane, also the sky's (bits without GTVB_MARCHED: the GI pass traces it itself).
  [branch]
  if (receiver_lane) {
    const GtvbReceiver receiver = {receiver_bits, receiver_reach, position};
    u_gtvb_receivers[receiver_index] = receiver;
  }
#endif
  // The addon's target: the result and its distance from the camera (0: nothing there); else the game's. White noise is
  // Ray Reconstruction's at Full resolution: straight into the game's target, no pass after it (ao_pass.hpp Update's
  // own_targets: the same test).
  if (SI.ssao_frame < 0.f) return value;
  [branch]
  if (AoScale() > 1.f || SI.ssao_temporal != 0.f || SI.ssao_denoise != 0.f) {
    const float distance = length(position);
    return float4(value, (position.z > 0.f && distance < 6e4f) ? distance : 0.f, 0.f, 0.f);
  }
  return value;
}

#if defined(AO_RESOLVE) || defined(AO_UPSAMPLE)
#include "./motion.hlsli"
// What moved on its own (motion.hlsli ObjectMotionAt): drawn again, and the game's own draws' with their depth.
Texture2D<uint2> t_object_motion : register(t43);
Texture2D<float2> t_drawn_motion : register(t44);
Texture2D<float> t_drawn_depth : register(t45);

// The AO at the full-size point `full_point` (a pixel's centre) with the history, and the point's distance from the camera
// (0: nothing there): one body for the next history (at each AO texel's point) and for the game's target (at each pixel)
// [NV: RTXPT AOTemporalUpscale.hlsl, which writes both at once].
float2 AoAccumulateAt(float2 full_point)
{
  const float2 uv = g_screen_size.zw * (full_point + g_vpos_texel_offset);
  const float depth = gbuffer_channel_4_sampler.SampleLevel(gbuffer_channel_4_sampler_s, uv, 0).x;
  const float3 position = AoViewPositionOf(uv, depth, AoTanHalfFov());
  const float distance = length(position);
  if (!(position.z > 0.f && distance < 6e4f)) return float2(1.f, 0.f);

  // Where the point was: by its own motion, else by both frames' cameras, each without the jitter (aa_dlaa_prepare.cs_5_0.hlsl),
  // the place from this frame's eye (the game's own matrices from the map's origin where the host gives none). Behind the
  // last camera: motion 0 as NVIDIA's. `precise`: both projections rounded alike, so a still camera moves exactly 0 (without
  // it up to 5.7e-5 pixel on an RTX 5090).
  const float4 ndc = float4(uv * AoViewScale() * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f);
  const bool game = ao_history == AO_HISTORY_GAME;
  const float4 homogeneous = mul(ndc, game ? inv_view_projection : ao_inverse_view_projection);
  const float4 world = float4(homogeneous.xyz / homogeneous.w, 1.f);
  precise float4 now = mul(world, game ? view_projection : ao_view_projection);
  precise float4 before = mul(world, game ? previous_view_projection : ao_previous_view_projection);
  const float3 last_camera = game ? previous_camera_position : ao_previous_camera_position;
  precise float2 motion = 0.f;
  if (before.w > 0.f) motion = (before.xy / before.w - now.xy / now.w) * float2(0.5f, -0.5f) * ao_view_pixels;
  // Only a known motion is the point's own; "not known" (there, without a past: motion.hlsli) keeps the camera's and the
  // clamp, as where nothing moves on its own.
  bool own_motion = false;
  [branch]
  if (ao_object_motion != 0u) {
    float2 object_motion;
    own_motion = ObjectMotionAt(t_object_motion, t_drawn_motion, t_drawn_depth, int2(full_point), depth, object_motion) == MOTION_KNOWN;
    if (own_motion) motion = object_motion;
  }

  AoHistoryPoint history;
  history.valid = ao_history != AO_HISTORY_NONE && all(isfinite(motion));
  history.previous_point = full_point + motion;
  // [OURS: also for what moves on its own: the motion targets carry no change of depth, and a running soldier's is under
  // 1% a frame against a test of 10%.]
  history.expected = length(world.xyz - last_camera);
  // [OURS-2: the history held within this frame's filtered AO where nothing says how the pixel moved (variance clipping,
  // Salvi 2016; ao_denoise.hlsli AoHistoryClamp). NVIDIA's history has no clamp: its motion covers everything that moves;
  // ours does not yet (sprite soldiers, banners, ropes) nor at all under AA Off, SMAA and FXAA. NR11 W1b kept it: trails
  // 25-35 % shorter in the moving cells' pass without the walkers' motion, the still views SAME. It goes per motion kind.]
  history.clamped = !own_motion;
  return float2(AoAccumulate(full_point, distance, AoScale(), ao_view_pixels, ao_view_texels, history), distance);
}
#endif

#if defined(AO_RESOLVE)
// Temporal Smoothing: the next history, each AO texel written at the point it stands for [NV: RTXPT
// AOTemporalUpscale.hlsl:174-185, the history at the AO's size].
float4 BitmaskResolve(float4 v0)
{
  return float4(AoAccumulateAt(AoPointOf(uint2(v0.xy))), 0.f, 0.f);
}
#endif

// The Denoiser: GTAO's 4 x 4 filter, before the history [NV: RTXPT AOSpatialPass.hlsl:49-81].
float4 BitmaskDenoise(float4 v0)
{
  return float4(AoSpatialFilter(int2(v0.xy), ao_view_texels), 0.f, 0.f);
}

#if defined(AO_UPSAMPLE)
// Into the game's target: the filtered AO upsampled, with the last history.
float4 BitmaskUpsample(float4 v0)
{
  return AoAccumulateAt(v0.xy).x;
}
#endif
