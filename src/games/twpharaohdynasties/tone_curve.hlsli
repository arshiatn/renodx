#ifndef SRC_TWPHARAOHDYNASTIES_TONE_CURVE_HLSLI_
#define SRC_TWPHARAOHDYNASTIES_TONE_CURVE_HLSLI_

// The game's tone curve (t00) and what t00 hands over in the HDR modes: t00 applies it, display_mask.hlsli takes it back.
// The curve's input is the exposed scene plus the lift, 0.25 x burn; the curve at the lift is taken off again, so black
// stays 0.

// Narkowicz' fit, the game's constants.
#define PHARAOH_ACES_FIT(TYPE)                                      \
  TYPE PharaohAcesFit(TYPE x)                                       \
  {                                                                 \
    TYPE num = x * (2.50999999f * x + 0.0299999993f);               \
    TYPE den = x * (2.43000007f * x + 0.589999974f) + 0.140000001f; \
    return num / den;                                               \
  }
PHARAOH_ACES_FIT(float)
PHARAOH_ACES_FIT(float3)
#undef PHARAOH_ACES_FIT

// The input the fit gives y at (its quadratic's positive root). The fit ends at 2.51 / 2.43 = 1.0329: y stays below it.
float3 PharaohAcesFitInverse(float3 y)
{
  y = min(y, 1.02f);
  const float3 a = 2.50999999f - 2.43000007f * y;
  const float3 b = 0.0299999993f - 0.589999974f * y;
  return (-b + sqrt(max(b * b + 4.f * a * (0.140000001f * y), 0.f))) / (2.f * a);
}

// The PsychoV modes' handoff: the exposed scene x this, mid gray (0.18 on the game's display) at 0.18.
float PharaohHandoffScale(float lift, float black_offset)
{
  return 0.18f / max(PharaohAcesFitInverse(0.18f + black_offset).x - lift, 0.000001f);
}

// HDR (Extended)'s white point, in exposed scene units: up to it the picture is the game's, above it the brightest channel
// goes on into HDR. Highlight Expansion off: where the fit reaches 1 (x = (7 + sqrt(56)) / 2), so only what the game
// clips; on: 3.5 stops lower.
float PharaohExtendedWhite(float lift)
{
  return max(7.2416574f - lift, 0.000001f) * ((SI.highlight_expansion >= 0.5f) ? exp2(-3.5f) : 1.f);
}

// HDR (Extended)'s curve input for the brightest channel, both over the white point: itself up to 1, back to 1 far above.
// The picture is the curve there times peak / this: with this at 1, straight on. [OURS, not RenoDX's Extended (the curve's
// tangent above its knee, rysesonofrome/uncharted2extended.hlsli): from Pharaoh's knee it leaves the game's picture at 0.26
// of white, from this white point it halves the highlights. This one: the game's picture up to the white point, the same
// slope there, straight on above]
float PharaohExtendedInput(float peak)
{
  const float over = max(peak - 1.f, 0.f);
  return min(peak, 1.f) + over / (1.f + 16.f * over * over);
}

#endif  // SRC_TWPHARAOHDYNASTIES_TONE_CURVE_HLSLI_
