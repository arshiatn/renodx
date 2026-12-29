/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// dlaa_helper/rt_lobe_normal.hlsli LobeNormal in doubles, from NVIDIA's own steps.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace tw_test {

using Vector = std::array<double, 3>;

inline double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

// a + b x scale
inline Vector Sum(const Vector& a, const Vector& b, double scale) {
  return {a[0] + (b[0] * scale), a[1] + (b[1] * scale), a[2] + (b[2] * scale)};
}

inline Vector Unit(const Vector& a) { return Sum({}, a, 1.0 / std::sqrt(Dot(a, a))); }

// HLSL's reflect.
inline Vector Reflected(const Vector& direction, const Vector& normal) { return Sum(direction, normal, -2.0 * Dot(direction, normal)); }

// NVIDIA's own steps and names, dxvk-remix a437ee8 math.slangh:528-599, Copyright (c) 2023-2024 NVIDIA CORPORATION, MIT License
// (docs/licenses/RTX_REMIX_DONUT_LICENSE.txt); `bent`: whether the normal had to turn.
inline Vector RemixBentNormal(const Vector& geometry_normal, const Vector& shading_normal, const Vector& view_direction, bool* bent) {
  const Vector incident = Sum({}, view_direction, -1.0);
  const double geometry_dot_incident = std::max(0.0, Dot(geometry_normal, incident));
  const double least_geometry_dot_reflection = std::min(0.98 * geometry_dot_incident, 0.01);
  *bent = !(Dot(geometry_normal, Reflected(view_direction, shading_normal)) >= least_geometry_dot_reflection);
  if (!*bent) return shading_normal;
  const Vector tangent_vector = Sum(shading_normal, geometry_normal, -Dot(shading_normal, geometry_normal));
  const double tangent_length = std::sqrt(Dot(tangent_vector, tangent_vector));
  if (tangent_length <= 1e-8) return geometry_normal;
  const Vector tangent = Sum({}, tangent_vector, 1.0 / tangent_length);
  const double tangent_dot_incident = Dot(tangent, incident);
  const double root = std::sqrt(std::max(0.0, (tangent_dot_incident * tangent_dot_incident) + (geometry_dot_incident * geometry_dot_incident)
                                                  - (least_geometry_dot_reflection * least_geometry_dot_reflection)));
  double slope = 0.0;
  if (tangent_dot_incident >= 0.0) {
    const double denominator = geometry_dot_incident + least_geometry_dot_reflection;
    if (denominator <= 1e-8) return geometry_normal;
    slope = (tangent_dot_incident + root) / denominator;
  } else {
    const double denominator = root - tangent_dot_incident;
    if (denominator <= 1e-8) return geometry_normal;
    slope = (geometry_dot_incident - least_geometry_dot_reflection) / denominator;
  }
  const Vector corrected = Unit(Sum(geometry_normal, tangent, slope));
  if (Dot(corrected, incident) <= 0.0 || Dot(geometry_normal, Reflected(view_direction, corrected)) < 0.0) return geometry_normal;
  return corrected;
}

struct Expected {
  Vector normal;
  bool bent;
};

// `plane`: 0 where it is not known.
inline Expected ExpectedNormal(const Vector& plane, const Vector& normal, const Vector& view) {
  Expected expected = {.normal = normal, .bent = false};
  if (Dot(plane, plane) > 0.0) {
    if (Dot(expected.normal, plane) < -0.5 && Dot(expected.normal, view) < 0.0) {
      expected.normal = Sum({}, expected.normal, -1.0);
    }
    // Falcor 2's step for a normal past the plane as what it does: its part along the plane, and 0.001 of the plane's
    // [NV: surface_material_common.slang:71-86]
    if (Dot(expected.normal, plane) < 0.0) {
      expected.normal = Unit(Sum(expected.normal, plane, 0.001 - Dot(expected.normal, plane)));
    }
    expected.normal = RemixBentNormal(plane, expected.normal, Sum({}, view, -1.0), &expected.bent);
    return expected;
  }
  // RTXPT's pull as what it does, not its text: from n.v 0.0501 down, 1 / 1.05 of what is missing [NV: ShadingData.hlsli:223-225]
  const double facing = Dot(view, expected.normal);
  if (facing < 0.0501) {
    expected.normal = Sum(expected.normal, view, (0.0501 - facing) / 1.05);
  }
  expected.normal = Unit(expected.normal);
  return expected;
}

}  // namespace tw_test
