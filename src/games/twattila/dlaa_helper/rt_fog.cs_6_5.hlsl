/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray-traced fog shadows (dlaa_helper/rt_d3d12.hpp, bridge v11): per fog texel (a quarter of the render
// pixels each way) the sun's visibility along the camera's ray to the texel's surface: FOG_SAMPLES points, closer
// together near the camera (where shafts show; each weighted by the stretch it stands for), each one ray toward the
// sun (dimmed by the smoke it meets). The games' fog pass (twattila/rt_fog.hlsli) dims the sun's share of its colour by
// it: light shafts through gaps, the fog in shadow darker. A sky texel marches its camera ray FOG_RANGE far, as a
// surface beyond it does. Frames without a sun: 1. Noise moves every frame (DLAA / DLSS settle it). With FOG_LIGHTS (v18)
// the local lights' light along the same ray into fog_lights (rgb): torches and fires glowing in the fog, their shafts
// and shadows too (rt_fog.hlsli adds it to the fog's colour). It has samples of its own (R-970, d_r970_glow): lights
// picked, stratified with one coin, by their exact unshadowed glow along the ray [OURS, derived: Volumetric ReSTIR's
// target summed over the chord], and each sample's distance drawn from its light's own falloff on its chord [OURS,
// derived: Kulla and Fajardo 2012's rule for the game's falloff], each weighted back as one light [PBRT-v3 14.3.1].
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_fog.h -Vn RT_FOG; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_FOG_OMM.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

RWTexture2D<unorm float> fog : register(u27);
RWTexture2D<float4> fog_lights : register(u34);

#if defined(FOG_GLOW_TESTS)
// The glow's test hook (d_r970_glow 3.9 [OURS: unit hooks, in REUSE_TESTS's form]): compiled by
// test/tw_rt_open_sky/tests.cpp only, never by build.ps1 (a helper's root signature binds none of it). A forced field
// below 0 keeps the shipped value; else forced_xi / forced_eta replace Random's output (before xi's clamp, so the clamp is
// tested too), forced_cap X's Newton cap (only a forced cap runs the at-cap point), and forced_ray replaces every texel's
// camera ray, sky and wall alike, by the sky's expression right after the ray branch (range, last, glowing and everything
// after stay the branch's own: rule T).
cbuffer FogGlowTests : register(b6) {
  float forced_xi;
  float forced_eta;
  float forced_cap;
  float forced_ray;
};
// Per texel and sample i, two rows at (texel x N + i) x 2: (k, t, ta, tb) and (n_k, C_(k-1), C_k, u_i). k 32: a dropped
// sample (must never appear); k 33: a texel with no light in reach (u_i written, the rest 0). The pick arms only.
RWStructuredBuffer<float4> fog_glow_samples : register(u96);
// Per texel: the ray branch's own (direction, range), before forced_ray (rule R).
RWStructuredBuffer<float4> fog_glow_ray : register(u97);
#define FOG_GLOW_FORCED(value, forced) (((forced) >= 0.f) ? (forced) : (value))
#else
#define FOG_GLOW_FORCED(value, forced) (value)
#endif

static const uint FOG_SAMPLES = 8u;
static const float FOG_RANGE = 400.f;      // metres along the camera's ray at most
static const float FOG_SUN_RANGE = 1000.f;  // metres toward the sun
// The glow's samples a texel: one shadow ray and one smoke ray each (a CONTROL build may set 16, d_r970_glow 6.8).
#ifndef FOG_GLOW_SAMPLES
static const uint FOG_GLOW_SAMPLES = 8u;
#endif
static const float3 FOG_GLOW_LUMINANCE = float3(0.2126f, 0.7152f, 0.0722f);  // BT.709's, the pick weights' brightness
// The glow's test arms (CONTROL builds through RENODX_TW_CONTROL_DEFINES, never a player's; d_r970_glow 3.3): without one
// the build is X. FOG_GLOW_ARM_M: the official distance pdfs mixed (the arm X must beat, ATN Q3 = b); FOG_GLOW_ARM_PX: X
// with the bright lights' own mean (ATN Q1 = a); FOG_GLOW_REFERENCE: the integral itself, for the tests' bars. One at a
// time: a build with two would silently be one of them.
#if defined(FOG_GLOW_ARM_O)
#error "rt_fog: there is no glow arm O (ATN Q3 = b: not built)"
#endif
#if defined(FOG_GLOW_ARM_M) + defined(FOG_GLOW_ARM_PX) + defined(FOG_GLOW_REFERENCE) > 1
#error "rt_fog: at most one glow arm define"
#endif
#if defined(FOG_GLOW_ARM_M)
static const uint FOG_GLOW_COIN_MIX = 18u;  // M's coin: kind 26's index (DIM_FOG_JITTER + 18)
#endif
#if defined(FOG_GLOW_ARM_PX)
// PX's "big" light: N p_k >= 1 is exactly a sample for every xi (an interval of length >= 1 / N always holds one of the
// points (i + xi) / N); the 2^-16 keeps it so in floats, and a light at the margin takes the one-light weight.
static const float FOG_GLOW_BIG_MARGIN = 1.f + 1.5258789e-5f;
#endif

// The integral of one light's falloff along the camera's ray, F_k(x) (x metres past the ray's closest point to the light,
// `h` metres from it; d_r970_glow 3.2 step 1): with d = sqrt(h^2 + x^2) and A(x) = (x d + h^2 asinh(x / h)) / 2, linear
// 1 - d / w integrates to x - A / w, smooth (1 - d / w)^2 to x - 2 A / w + (h^2 x + x^3 / 3) / w^2. asinh as
// sign(x) log((|x| + d) / h); under h 1e-6 m the h^2 asinh term is below 1e-11 m and dropped.
float GlowFalloffIntegral(float x, float h, float reach, bool linear_falloff) {
  const float d = sqrt(h * h + x * x);
  const float asinh_term = (h >= 1e-6f) ? (h * h * ((x < 0.f) ? -1.f : 1.f) * log((abs(x) + d) / h)) : 0.f;
  const float area = 0.5f * (x * d + asinh_term);
  if (linear_falloff) return x - area / reach;
  return x - 2.f * area / reach + (h * h * x + x * x * x / 3.f) / (reach * reach);
}

// One light's chord on a texel's camera ray [0, range] (d_r970_glow 3.2 step 1): where its reach crosses the ray, the
// falloff's exact integral J_k there and the pick weight q_k = its colour's brightness x J_k [OURS, derived: the marginal on
// the light of Lin, Wyman and Yuksel 2021's (Volumetric ReSTIR) unshadowed target, summed exactly over the chord; no tuned
// constant]. One function for the sum of the weights, the picks and the weights (no second copy of the chord or of J).
struct GlowChordOf {
  float h;              // the ray's closest distance to the light (metres): length(v - s0 dir), not sqrt(|v|^2 - s0^2)
  float s0;             // that point's distance along the ray
  float reach;          // max(w, 1e-3), for the chord, the weight and the value alike
  bool linear_falloff;  // LightLinear
  float ta;             // the chord, [max(s0 - L, 0), min(s0 + L, range)]
  float tb;
  float start;          // F_k(ta - s0)
  float integral;       // J_k, at least 2^-24 (tb - ta): rounding may erase it on a chord, which must keep q > 0
  float q;              // the pick weight; 0: no chord (or a colour of no brightness)
};
GlowChordOf GlowChord(uint light, float3 camera, float3 direction, float range) {
  GlowChordOf chord = (GlowChordOf)0;
  const float3 to_light = lights[light].xyz - camera;
  chord.s0 = dot(to_light, direction);
  chord.h = length(to_light - chord.s0 * direction);
  chord.reach = max(lights[light].w, 1e-3f);
  chord.linear_falloff = LightLinear(light);
  // Written so a NaN or infinite light position takes it too: no chord, as FogLightAt's saturate gave such a light (a NaN
  // h is false in `h >= reach`, and FMax / FMin would then make [0, range] its chord with q > 0).
  if (!(chord.h < chord.reach)) return chord;
  const float half_chord = sqrt((chord.reach - chord.h) * (chord.reach + chord.h));
  chord.ta = max(chord.s0 - half_chord, 0.f);
  chord.tb = min(chord.s0 + half_chord, range);
  if (chord.tb <= chord.ta) return chord;
  chord.start = GlowFalloffIntegral(chord.ta - chord.s0, chord.h, chord.reach, chord.linear_falloff);
  chord.integral = max(GlowFalloffIntegral(chord.tb - chord.s0, chord.h, chord.reach, chord.linear_falloff) - chord.start,
                       5.9604645e-8f * (chord.tb - chord.ta));
  chord.q = dot(light_colours[light].rgb, FOG_GLOW_LUMINANCE) * chord.integral;
  return chord;
}

// The distance whose share of the chord's falloff integral is y: F_k(t - s0) - F_k(ta - s0) = y J_k on [ta, tb], so t is
// drawn by the light's own falloff on its chord [OURS, derived: Kulla and Fajardo 2012's rule (the pdf follows the light's
// falloff along the ray; their equiangular pdf is that rule for 1 / d^2) applied to the game's falloff; no tuned constant;
// d_r970_glow 2.2, ATN Q3]. Inverted by NewtonBisection [pbrt-v4 util/math.h:661-694, as SampleSmoothStep
// util/sampling.h:294-303]: from pbrt's linear start, stop at |F - y J| < 1e-5 J or a bracket under 1e-4 m [OURS: float
// rules; pbrt's are 1e-6 absolute on both]. Float rules
// (3.2 step 3): a falloff of 0 or less at a point bisects as an explicit test (pbrt relies on a NaN compare after a
// division by 0; rt_fog builds -O3 without -Gis); at most `cap` evaluations, then the next point the iteration would
// evaluate (the Newton point strictly inside the bracket, else the midpoint): never outside [ta, tb].
float GlowFalloffInverse(GlowChordOf chord, float y, uint cap) {
  const float target = y * chord.integral;
  float low = chord.ta;
  float high = chord.tb;
  float t = chord.ta + y * (chord.tb - chord.ta);
  [loop]
  for (uint evaluation = 1u;; ++evaluation) {
    if (!(low < t && t < high)) t = 0.5f * (low + high);
    const float x = t - chord.s0;
    const float error = GlowFalloffIntegral(x, chord.h, chord.reach, chord.linear_falloff) - chord.start - target;
    const float near = saturate(1.f - sqrt(chord.h * chord.h + x * x) / chord.reach);
    const float slope = chord.linear_falloff ? near : (near * near);
    if (error < 0.f) {
      low = t;
    } else {
      high = t;
    }
    if (high - low < 1e-4f || abs(error) < 1e-5f * chord.integral) return t;
    const float newton = (slope > 0.f) ? (t - error / slope) : (0.5f * (low + high));
    if (evaluation >= cap) return (low < newton && newton < high) ? newton : (0.5f * (low + high));
    t = newton;
  }
}

#if defined(FOG_GLOW_ARM_M)
// Kulla and Fajardo 2012's equiangular sampling of a chord: (h', theta_a, theta_b), the angles of the chord's ends seen
// from the light, theta = atan2(t - s0, h'). h' = max(h, 1e-4 m) (a float rule: a ray through the light).
float3 GlowEquiangular(GlowChordOf chord) {
  const float h = max(chord.h, 1e-4f);
  return float3(h, atan2(chord.ta - chord.s0, h), atan2(chord.tb - chord.s0, h));
}

// M's balance heuristic [Veach and Guibas 1995; Veach 1997 9.2.4; pbrt-v4 util/sampling.h:68]: 1 / (a p_e + (1 - a) p_u)
// at t, a the equiangular samples' share of the light's (1/2 in the one-sample model), p_e = h' / ((theta_b - theta_a)
// (h'^2 + x^2)) and p_u = 1 / (tb - ta). Written as one fraction, so a chord whose angles round equal gives 0, not
// inf x 0.
float GlowMixWeight(GlowChordOf chord, float3 equiangular, float equiangular_share, float t) {
  const float x = t - chord.s0;
  const float spread = (equiangular.z - equiangular.y) * (equiangular.x * equiangular.x + x * x);
  const float chord_length = chord.tb - chord.ta;
  return spread * chord_length / (equiangular_share * equiangular.x * chord_length + (1.f - equiangular_share) * spread);
}
#endif

// The sky's camera ray through a pixel: the line through the camera where its clip planes (x = ndc.x w, y = ndc.y w) meet,
// toward w > 0; .w its unnormalised length (0: no ray). The sky branch's, and the test hook's forced_ray.
float4 SkyRay(uint2 pixel) {
  const float2 ndc = (float2(pixel) + 0.5f) / float2(width, height) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 along = cross(view_projection[0].xyz - ndc.x * view_projection[3].xyz, view_projection[1].xyz - ndc.y * view_projection[3].xyz);
  const float along_length = length(along);
  return float4(along / max(along_length, 1e-30f) * ((dot(along, view_projection[3].xyz) < 0.f) ? -1.f : 1.f), along_length);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= (width + 3u) / 4u || id.y >= (height + 3u) / 4u) return;
  const uint2 pixel = min(id.xy * 4u + 2u, uint2(width, height) - 1u);
  const float4 position = positions[pixel];
  const float4 toward_sun = sun[uint2(0, 0)];
  const float3 camera = sun[uint2(1, 0)].xyz;
  float3 direction;
  float range;
  // The farthest a point may sit along the camera's ray (metres). The points stand for the fog in front of the
  // surface ([OFFICIAL: Hillaire 2015, "Physically Based and Unified Volumetric Rendering in Frostbite", SIGGRAPH
  // Advances: the scattering integral runs over the view ray's segment up to the opaque depth]), but point 7 at
  // ((7 + j) / 8)^2 of the range is the surface itself at j -> 1: its sun ray started on (or, by the depth's rounding,
  // under) the ground and was blocked (R-594, u0f_ 12-01: 1 - j < 3.6e-6, the texel 57 / 255 dark that frame). A ray's
  // origin on a surface needs an offset ([OFFICIAL: Waechter and Binder 2019, "A Fast and Robust Method for Avoiding
  // Self-Intersection", Ray Tracing Gems ch. 6: along the geometric normal, 6.2.2.4, by integer ULPs of a hit point
  // from barycentrics; they reject the old ray's direction, 6.2.2.3]). [OURS: back along the camera's ray (the old
  // ray) by the pixel's SurfaceOffset, as RayOrigin off a non-planar surface, LeavingOrigin and rt_camera.hlsli. A
  // point must stay on its own camera ray, the integral's segment; the error here is the depth's, which lies along
  // that ray, not a hit's ULPs; and the ray crossed its segment with nothing on it, so backing up along it leaves
  // every surface near the end without crossing one. At most half the way; a nearer point keeps its place (bit for
  // bit), and its weight stays the stretch it stands for.]
  float last = FOG_RANGE;
  if (position.w > 0.f) {
    const float surface_distance = distance(position.xyz, camera);
    direction = (position.xyz - camera) / max(surface_distance, 1.0003276e-3f);
    range = min(surface_distance, FOG_RANGE);
    last = surface_distance - min(SurfaceOffset(surface_distance), 0.5f * surface_distance);
  } else {
    // The sky's camera ray through the texel's pixel. Sky texels got no glow and no shafts while the hills a km away
    // beside them got the first FOG_RANGE's (the horizon lighter than the sky, DEBUG44 (d)). No camera registers: the sky
    // as before (sun 1).
    const float4 sky_ray = SkyRay(pixel);
    direction = sky_ray.xyz;
    range = (sky_ray.w > 0.f) ? FOG_RANGE : 0.f;
  }
#if defined(FOG_GLOW_TESTS)
  const uint texel = id.y * ((width + 3u) / 4u) + id.x;
  fog_glow_ray[texel] = float4(direction, range);
  if (forced_ray >= 0.f) direction = SkyRay(pixel).xyz;
#endif
  const bool glowing = (flags & FOG_LIGHTS) != 0u && light_count != 0u && range > 0.f;
  if (!glowing && (flags & FOG_LIGHTS) != 0u) fog_lights[id.xy] = 0.f;
  if (range <= 0.f || (toward_sun.w == 0.f && !glowing)) {
    fog[id.xy] = 1.f;
    return;
  }
  const float jitter = Random(uint4(id.xy, frame, DIM_FOG_JITTER));
  float lit = 0.f;
  float weights = 0.f;
  [loop]
  for (uint index = 0u; index < FOG_SAMPLES; ++index) {
    // Squared spacing: a point at `along` stands for a stretch in proportion to it.
    const float along = (index + jitter) / FOG_SAMPLES;
    const float3 at = camera + direction * min(along * along * range, last);
    if (toward_sun.w != 0.f && !OCCLUDED_KIND_A(at, toward_sun.xyz, FOG_SUN_RANGE, NO_GRASS_SMOKE)) {
      lit += along * SmokeTransmittance(at, toward_sun.xyz, FOG_SUN_RANGE, 2u);
    }
    weights += along;
  }
  fog[id.xy] = (weights > 0.f && toward_sun.w != 0.f) ? lit / weights : 1.f;
  if (!glowing) return;
  // The glow: (1 / range) x the sum over the lights of the integral over the ray of colour x falloff at t x shadow and
  // smoke from camera + direction x min(t, last) (d_r970_glow 3.1: the falloff at a sample's own distance; its rays leave
  // from the clamped point [Hillaire 2015, above]). FOG_GLOW_SAMPLES samples, one shadow ray and one smoke ray each.
  float3 glow = 0.f;
#if defined(FOG_GLOW_REFERENCE)
  // The tests' reference of that integral [Veach 1997 2.7.1; PBRT-v3 14.3.1, all lights]: 64 jittered uniform points on
  // [0, range], every light at every point, the falloff from the distance at t (no chord, F, J or inversion code: a
  // fault there cannot pass the arms' energy line at once).
  [loop]
  for (uint point_index = 0u; point_index < 64u; ++point_index) {
    const float t = (point_index + Random(uint4(id.xy, frame, DIM_FOG_JITTER + 64u + point_index))) / 64.f * range;
    const float3 on_ray = camera + direction * t;
    const float3 at = camera + direction * min(t, last);
    [loop]
    for (uint light = 0u; light < min(light_count, 32u); ++light) {
      const float near = saturate(1.f - (distance(lights[light].xyz, on_ray) / max(lights[light].w, 1e-3f)));
      if (near <= 0.f) continue;
      const float3 to_light = lights[light].xyz - at;
      const float light_distance = length(to_light);
      const float3 toward_light = to_light / light_distance;
      const float ray_reach = light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance);
      if (light_distance <= 1e-3f || OCCLUDED_KIND_A(at, toward_light, ray_reach, NO_GRASS_SMOKE)) continue;
      const float falloff = LightLinear(light) ? near : (near * near);
      glow += light_colours[light].rgb * (falloff * SmokeTransmittance(at, toward_light, ray_reach, 2u));
    }
  }
  fog_lights[id.xy] = float4(glow / 64.f, 0.f);
#else
  // The sum of the pick weights over the first 32 lights; the last light with a weight takes the samples past the
  // others' (its running sum may round below 1: no sample is dropped).
  float total = 0.f;
  uint last_light = 0u;
  [loop]
  for (uint light = 0u; light < min(light_count, 32u); ++light) {
    const float q = GlowChord(light, camera, direction, range).q;
    if (q <= 0.f) continue;
    total += q;
    last_light = light;
  }
#if defined(FOG_GLOW_TESTS)
  if (total <= 0.f) {
    const float xi = min(FOG_GLOW_FORCED(Random(uint4(id.xy, frame, DIM_FOG_JITTER + 1u)), forced_xi), 1.f - 9.5367432e-7f);
    for (uint sample_index = 0u; sample_index < FOG_GLOW_SAMPLES; ++sample_index) {
      fog_glow_samples[(texel * FOG_GLOW_SAMPLES + sample_index) * 2u] = float4(33.f, 0.f, 0.f, 0.f);
      fog_glow_samples[(texel * FOG_GLOW_SAMPLES + sample_index) * 2u + 1u] = float4(0.f, 0.f, 0.f, (sample_index + xi) / FOG_GLOW_SAMPLES);
    }
  }
#endif
  if (total > 0.f) {
    // Stratified (systematic) picks with one coin a texel [Veach 1997 2.7.1; PBRT-v4 8.5]: sample i at
    // u_i = (i + xi) / N takes the light whose running share brackets it, C_(k-1) <= u_i < C_k, so light k gets
    // floor or ceil of N p_k consecutive samples. The clamp keeps i + xi below i + 1 in floats (Random's largest,
    // 1 - 2^-24, would round 7 + xi to 8).
    const float xi = min(FOG_GLOW_FORCED(Random(uint4(id.xy, frame, DIM_FOG_JITTER + 1u)), forced_xi), 1.f - 9.5367432e-7f);
    float share = 0.f;  // C_k, the running share
    uint next = 0u;     // the first sample not yet placed
#if defined(FOG_GLOW_ARM_M)
    // M's one coin a texel, shared by every light with an odd count, draws the odd sample's technique [OURS: an odd count
    // cannot split in half; the coin gives each technique n_k / 2 samples on average, the design's "half the samples
    // each"; any fixed split is unbiased too (Veach 1997 9.2), so the coin is the only own part]: each light's estimate is
    // unbiased given it.
    const float mix_coin = Random(uint4(id.xy, frame, DIM_FOG_JITTER + FOG_GLOW_COIN_MIX));
#endif
    [loop]
    for (uint light = 0u; light <= last_light && next < FOG_GLOW_SAMPLES; ++light) {
      const GlowChordOf chord = GlowChord(light, camera, direction, range);
      if (chord.q <= 0.f) continue;
      const float share_before = share;
      share += chord.q / total;
      const uint first = next;
      while (next < FOG_GLOW_SAMPLES && (light == last_light || (next + xi) / FOG_GLOW_SAMPLES < share)) ++next;
      const uint count = next - first;
      const float luminance = dot(light_colours[light].rgb, FOG_GLOW_LUMINANCE);
#if defined(FOG_GLOW_ARM_M)
      // M: floor(n_k / 2) samples equiangular [Kulla and Fajardo 2012], the rest uniform on [ta, tb] (free-flight
      // sampling's no-extinction limit [Falcor HomogeneousVolumeSampler.slang:110; pbrt-v4 media.h:768]); an odd count's
      // extra sample by the coin [OURS, above]; one sample alone: the one-sample model, 1/2 each [Veach 1997 9.2.4].
      const uint equiangular_count = count / 2u + ((((count & 1u) != 0u) && mix_coin < 0.5f) ? 1u : 0u);
      const float equiangular_share = (count == 1u) ? 0.5f : (float(equiangular_count) / count);
      const float3 equiangular = GlowEquiangular(chord);
#elif defined(FOG_GLOW_ARM_PX)
      // PX [OURS: a light with N p_k >= 1 gets a sample for every coin, so its own mean needs no pick weight; ATN Q1]:
      // (c_k / lum_k)(q_k / range) x the mean of V T over its samples. p_k from the floats the picks used.
      const bool big = FOG_GLOW_SAMPLES * (share - share_before) >= FOG_GLOW_BIG_MARGIN;
#endif
      [loop]
      for (uint sample_index = first; sample_index < next; ++sample_index) {
        // The light's samples re-stratified in its own CDF [OURS: a combination of the two textbook stratifications,
        // Veach 1997 2.7.1]; each sample's coin of its own (eta and xi: other dimensions).
        const float eta = FOG_GLOW_FORCED(Random(uint4(id.xy, frame, DIM_FOG_JITTER + 2u + sample_index)), forced_eta);
#if defined(FOG_GLOW_ARM_M)
        const uint stratum = sample_index - first;
        float t;
        if (stratum < equiangular_count) {
          const float y = (stratum + eta) / equiangular_count;
          // Clamped: tan's rounding may step past the chord's end [a float rule, as X's "never outside [ta, tb]": exact
          // maths keeps t inside; in float32 it misses only at y = 1 or an end angle, up to 0.66 m on a ray through the
          // light (h' 1e-4, w 40), under 1e-7 of samples (Fable rrg-4r ruling a)].
          t = clamp(chord.s0 + equiangular.x * tan(equiangular.y + y * (equiangular.z - equiangular.y)), chord.ta, chord.tb);
        } else {
          t = chord.ta + (stratum - equiangular_count + eta) / (count - equiangular_count) * (chord.tb - chord.ta);
        }
#else
        const float t = GlowFalloffInverse(chord, (sample_index - first + eta) / count, (uint)FOG_GLOW_FORCED(24.f, forced_cap));
#endif
#if defined(FOG_GLOW_TESTS)
        fog_glow_samples[(texel * FOG_GLOW_SAMPLES + sample_index) * 2u] = float4(light, t, chord.ta, chord.tb);
        fog_glow_samples[(texel * FOG_GLOW_SAMPLES + sample_index) * 2u + 1u] =
            float4(count, share_before, share, (sample_index + xi) / FOG_GLOW_SAMPLES);
#endif
        const float3 at = camera + direction * min(t, last);
        const float3 to_light = lights[light].xyz - at;
        const float light_distance = length(to_light);
        const float3 toward_light = to_light / light_distance;
        const float ray_reach = light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance);
        if (light_distance <= 1e-3f || OCCLUDED_KIND_A(at, toward_light, ray_reach, NO_GRASS_SMOKE)) continue;
        // One-light weight c f V T / (N p_k pdf) [PBRT-v3 14.3.1; pbrt-v4 lightsamplers.h:26-63] with p_k = q_k / Q; X's
        // pdf = f / J_k: (Q / lum_k) c V T, bounded and exact in luminance where nothing is shadowed or smoked. The smoke
        // apart (rt_scene.hlsli SmokeTransmittance): 2 counted that dim it, 4 met at most, as the sun's rays.
#if defined(FOG_GLOW_ARM_M)
        const float x = t - chord.s0;
        const float near = saturate(1.f - sqrt(chord.h * chord.h + x * x) / chord.reach);
        const float falloff = chord.linear_falloff ? near : (near * near);
        const float weight = falloff * GlowMixWeight(chord, equiangular, equiangular_share, t) * total / chord.q;
#elif defined(FOG_GLOW_ARM_PX)
        const float weight = big ? (FOG_GLOW_SAMPLES * chord.q / (luminance * count)) : (total / luminance);
#else
        const float weight = total / luminance;
#endif
        glow += light_colours[light].rgb * (weight * SmokeTransmittance(at, toward_light, ray_reach, 2u));
      }
    }
#if defined(FOG_GLOW_TESTS)
    for (uint dropped = next; dropped < FOG_GLOW_SAMPLES; ++dropped) {
      fog_glow_samples[(texel * FOG_GLOW_SAMPLES + dropped) * 2u] = float4(32.f, 0.f, 0.f, 0.f);
      fog_glow_samples[(texel * FOG_GLOW_SAMPLES + dropped) * 2u + 1u] = float4(0.f, 0.f, 0.f, (dropped + xi) / FOG_GLOW_SAMPLES);
    }
#endif
  }
  fog_lights[id.xy] = float4(glow / (FOG_GLOW_SAMPLES * range), 0.f);
#endif
}
