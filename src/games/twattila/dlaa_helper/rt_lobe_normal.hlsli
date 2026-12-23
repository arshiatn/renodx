/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The normal a reflection's lobe is drawn about (R-2538). BentNormal is NVIDIA's: RTX Remix's getBentNormal, Copyright (c)
// 2023-2024, and in CONTROL_REFLECT_BEND_DONUT Donut's, Copyright (c) 2014-2021, NVIDIA CORPORATION, MIT License
// (docs/licenses/RTX_REMIX_DONUT_LICENSE.txt). RTXPT's pull is written new here (its files' licence does not allow a copy).
// `view`: from the surface toward the eye; `plane`: the surface's own normal, on the eye's side as SurfaceNormalOf gives it [NV:
// dxvk-remix surface_interaction.slangh:424]; all three of unit length. Binding-free: the rays, the pass that writes the guide
// normals and the reference take the one form.
// Controls (tests; RENODX_TW_CONTROL_DEFINES): CONTROL_REFLECT_BEND_DONUT, Donut's older bend: its mirror lies exactly on the
// plane, and rounding puts a quarter to a half of them under it; CONTROL_REFLECT_TURN_001, the pull from n.v 0.001, not 0.05.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_NORMAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_NORMAL_HLSLI_

#include "rt_nrd_normal.hlsli"

#if defined(CONTROL_REFLECT_TURN_001)
static const float LOBE_TURN = 0.001f;
#else
static const float LOBE_TURN = 0.05f;  // where the pull toward the eye starts (n.v) [NV: RTXPT ShadingData.hlsli:223]
#endif

// [NV: dxvk-remix math.slangh:528-599 getBentNormal, MIT] its guards kept: tangent and denominator below 1e-8, corrected normal
// away from the eye, corrected mirror under the plane = the plane's normal. Not its safeNormalize: plane + slope * along is never
// shorter than the plane.
float3 BentNormal(float3 plane, float3 normal, float3 view) {
#if defined(CONTROL_REFLECT_BEND_DONUT)
  // [NV: Donut utils.hlsli:139-160 getBentNormal, MIT; arXiv 1705.01263 A.3]
  const float3 mirrored = reflect(-view, normal);
  const float height = dot(plane, mirrored);
  if (height >= 0.f) return normal;
  return normalize(view + normalize(mirrored - normal * (height / max(0.001f, dot(normal, plane)))));
#else
  const float plane_dot_view = max(0.f, dot(plane, view));
  // How far above the plane the mirror stays: less where the eye itself is lower, so that the plane's normal always passes.
  const float clearance = min(0.98f * plane_dot_view, 0.01f);
  if (dot(plane, reflect(-view, normal)) >= clearance) return normal;

  const float3 across = normal - plane * dot(normal, plane);
  const float across_length = length(across);
  if (across_length <= 1e-8f) return plane;
  const float3 along = across / across_length;
  const float along_dot_view = dot(along, view);

  // The bent normal is normalize(plane + slope * along), its mirror exactly `clearance` above the plane: a quadratic in slope, its
  // positive root in the form that subtracts no two nearly equal values.
  const float root = sqrt(max(0.f, along_dot_view * along_dot_view + plane_dot_view * plane_dot_view - clearance * clearance));
  const bool toward_eye = along_dot_view >= 0.f;
  const float denominator = toward_eye ? (plane_dot_view + clearance) : (root - along_dot_view);
  if (denominator <= 1e-8f) return plane;
  float slope = (toward_eye ? (along_dot_view + root) : (plane_dot_view - clearance)) / denominator;
#if defined(MUTANT_REFLECT_BEND_SIGN)
  slope = -slope;  // tests: bent the wrong way
#endif
  const float3 bent = normalize(plane + slope * along);
  // Rounding at the flattest views.
  if (dot(bent, view) <= 0.f || dot(plane, reflect(-view, bent)) < 0.f) return plane;
  return bent;
#endif
}

// The normal a lobe is drawn about. `plane`: the surface's own normal, toward the eye; 0 where it is not known.
// Which of NVIDIA's two repairs a pixel gets (OP-102) [NV: Falcor 2 surface_material_common.slang:71-86 lifts a normal past the plane
// back onto its side, then bends it]. With a known plane the bend alone, as Remix and RTXDI's FullSample: it leaves no normal away
// from the eye, and a flat surface's own normal as it is, which the pull turns by up
// to 2.7 degrees. Without one the pull alone, as RTXPT. Ends with the exact face normal (R-2381): then the bend everywhere.
float3 LobeNormal(float3 normal, float3 plane, float3 view) {
  if (any(plane != 0.f)) {
    // The other side of a sail or a leaf, its normal turned before the bend as every NVIDIA caller does [NV: Remix
    // surface_interaction.slangh:494-497; Donut utils.hlsli:141-146; RTXPT IntroPathTracer.hlsl:421]. [OURS, forced, until R-2725
    // brings the draw's own face normal: the G-buffer has no front-face bit, so by NrdNormal's rule, which AO and NRD take too.]
#if !defined(MUTANT_REFLECT_NO_TURN)
    normal = NrdNormal(normal, plane, view);
#endif
    // Still past the plane: grass, which holds the ground's normal. It comes just onto the plane's side, its direction along the
    // plane kept, and is bent from there [NV: Falcor 2 surface_material_common.slang:71-86; the formula].
#if !defined(MUTANT_REFLECT_NO_LIFT)
    const float height = dot(normal, plane);
    if (height < 0.f) {
      normal = normalize(normal + plane * (0.001f - height));
    }
#endif
    return BentNormal(plane, normal, view);
  }
  // What n.v lacks to LOBE_TURN + 1e-4, over 1 + LOBE_TURN, of the eye's direction [NV: RTXPT ShadingData.hlsli:220-227; the formula].
  return normalize(normal + view * (max(0.f, LOBE_TURN + 1e-4f - dot(normal, view)) / (1.f + LOBE_TURN)));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_NORMAL_HLSLI_
