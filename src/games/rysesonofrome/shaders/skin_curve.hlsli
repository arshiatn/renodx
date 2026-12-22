// Softer Skin Light: Burley's diffusion profile. Christensen and Burley, "Approximate Reflectance Profiles for Efficient
// Subsurface Scattering", Pixar Technical Memo 15-04, 2015:
//   R(r) = (exp(-r / d) + exp(-r / 3d)) / (8 pi d r), its share of the light past r: exp(-r / d) / 4 + 3 exp(-r / 3d) / 4.
// Written from the paper's formulas; the form (a disc on the surface, points drawn from the curve, screen space) is NVIDIA's
// RTX Character Rendering guide's (RtxcrSssGuide.md, Diffusion Profile and step 3).
#ifndef SRC_RYSESONOFROME_SKIN_CURVE_HLSLI_
#define SRC_RYSESONOFROME_SKIN_CURVE_HLSLI_

#include "../shared.h"

// R(r) x 8 pi r (finite at 0) for each colour's scatter distance.
float3 SkinCurve(float radius, float3 scatter_distance) {
  return (exp(-radius / scatter_distance) + exp(-radius / (3.f * scatter_distance))) / scatter_distance;
}

// The radius, in scatter distances, past which `share` (0 excluded, to 1) of the curve's light falls: with y = exp(-r / 3d)
// y^3 + 3 y = 4 share, whose one real root is y = 2 sinh(asinh(2 share) / 3).
float SkinCurveRadius(float share) {
  float root = log(2.f * share + sqrt(4.f * share * share + 1.f)) / 3.f;
  return -3.f * log(2.f * sinh(root));
}

// The game's mark (the colour buffer's w): the kind of skin in its whole part, the strength in the rest; kind 3 has none.
static const uint SKIN_NONE = 3u;

float SkinStrength(float mark) {
  float steps = mark * 3.99900007f;
  return (steps < 3.f) ? frac(steps) : 0.f;
}

uint SkinKind(float mark) {
  return (SkinStrength(mark) < 0.00999999978f) ? SKIN_NONE : uint(mark * 3.99900007f);
}

#endif  // SRC_RYSESONOFROME_SKIN_CURVE_HLSLI_
