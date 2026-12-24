#ifndef SRC_GAMES_DIVINITYORIGINALSINENHANCED_TONE_MAPPER_HLSLI_
#define SRC_GAMES_DIVINITYORIGINALSINENHANCED_TONE_MAPPER_HLSLI_

// The HDR modes of the game's tone mapper (shaders/tonemap00_0x30A1D40D.ps_5_0.hlsl). Include after its cbuffer: Params
// (Hable's A, B, D of the level; w the game's fade), ColorMatrix, SourceColor and TargetColor (the level's grade).
// Linear BT.709, 1 = Paper White.
#include "../rysesonofrome/uncharted2extended.hlsli"
#include "../twattila/limit_to_peak.hlsli"
// PsychoV35's contrasts: the rows times the level's fit (ToneMapPsychoV35 writes it); the hue's published form, no sky case.
static float level_highlight_contrast = 1.f;
static float level_shadow_contrast = 1.f;
#define TW_V35_HIGHLIGHT_CONTRAST (SI.v35_highlight_contrast * level_highlight_contrast)
#define TW_V35_SHADOW_CONTRAST    (SI.v35_shadow_contrast * level_shadow_contrast)
#define TW_HUE_SKY_SCALE          1.f
#include "../twattila/psycho35.hlsli"
#include "../twattila/psycho_test31.hlsli"

// The game's Hable constants in the shader itself, and its white.
static const float HABLE_C = 0.1f;
static const float HABLE_E = 0.01f;
static const float HABLE_F = 0.3f;
static const float HABLE_WHITE = 11.2f;
static const float MID_GRAY = 0.18f;

float HableScale() {
  return 1.f / renodx::tonemap::ApplyCurve(HABLE_WHITE, Params.x, Params.y, HABLE_C, Params.z, HABLE_E, HABLE_F);
}

// The game's curve without its cut at 1.
float3 Hable(float3 scene) {
  return max(renodx::tonemap::ApplyCurve(scene, Params.x, Params.y, HABLE_C, Params.z, HABLE_E, HABLE_F), 0.f) * HableScale();
}

// UC2 Extended (Musa / Jon / DabVeed): the game's curve to its knee, its tangent from there. `hable`: Hable(scene).
float3 ExtendedHable(float3 scene, float3 hable) {
  float coefficients[6] = {Params.x, Params.y, HABLE_C, Params.z, HABLE_E, HABLE_F};
  return max(Uncharted2::ApplyExtended(scene, hable, Uncharted2::Config::CreateUncharted2ExtendedConfig(coefficients, HableScale())), 0.f);
}

// Hue Clip Emulation and Highlight Saturation Shift (ShortFuse's pair): the hue the game's per-channel curve gives a bright
// colour, and part of its paling, from mid gray (none) to white (all; the weight is Ryse's ShiftHighlightHue's).
// [OURS OP-360: the hue's reference stays above 1; the published cut at 1 makes the hue jump where all channels reach the curve's white]
float3 HueSaturation(float3 color, float3 hable) {
  color = renodx::tonemap::psychov::HueTransfer(color, hable, SI.hue_clip);
  const float weight = smoothstep(0.f, 1.f, log2(max(renodx::color::y::from::BT709(color), 0.000001f) / MID_GRAY) / log2(1.f / MID_GRAY));
  return renodx::tonemap::psychov::ShiftSaturationToward(color, min(hable, 1.f), SI.highlight_saturation_shift * weight);
}

// The level's grade in the game's encoding: its matrix, then its pull of colours near SourceColor toward TargetColor.
float3 GradeEncoded(float3 encoded) {
  const float3 graded = mul(ColorMatrix, float4(encoded, 1.f)).rgb;
  const float distance_weight = max(1.f - length(graded - SourceColor), 0.f);
  return graded + ((clamp(graded + TargetColor, -1.f, 1.f) - graded) * (distance_weight * distance_weight));
}

// The game's grade is made for 0 to 1: read on a copy scaled into it (the SDR LUT bridge of the HDR rules with the C-infinity
// roll-off by the largest channel: the colour itself up to mid gray), the same scale undone after it.
float3 Grade(float3 color) {
  const float scale = renodx::tonemap::c_infinity_rolloff::ComputeMaxChannelScale(color, 1.f, MID_GRAY, 1.5f);
  return pow(max(GradeEncoded(pow(max(color, 0.f) * scale, 1.f / 2.2f)), 0.f), 2.2f) / scale;
}

// HDR (Extended): the game's curve carried on above white, a Neutwo shoulder per channel from 1 to `peak`.
float3 ToneMapExtended(float3 scene, float peak) {
  const float3 hable = Hable(scene);
  const float3 color = Grade(HueSaturation(ExtendedHable(scene, hable), hable));
  const float3 over = max(color - 1.f, 0.f);
  const float room = max(peak, 1.0001f) - 1.f;
  return min(color, 1.f)
         + float3(renodx::tonemap::Neutwo(over.r, room), renodx::tonemap::Neutwo(over.g, room), renodx::tonemap::Neutwo(over.b, room));
}

// HDR (PsychoV35): Musa's PsychoV35 on the level's own curve: mid gray and the slope there as the game's, then
// [OURS OP-358: Shadow Contrast from the game's value 3 stops under mid gray, Highlight Contrast from Extended's at scene 1]
float3 ToneMapPsychoV35(float3 scene, float peak) {
  const float mid_gray = Hable(MID_GRAY).x;
  const float slope = MID_GRAY * Uncharted2::Derivative(MID_GRAY, Params.x, Params.y, HABLE_C, Params.z, HABLE_E, HABLE_F) * HableScale() / mid_gray;

  // PsychoV35's own contrast formulas (psychov/test35.hlsl) at the two scene values, solved for the contrast that gives the
  // wanted output.
  static const float SHADOW_STOPS = 3.f;
  const float shadow = exp2(-SHADOW_STOPS * slope);
  const float shadow_distance = 1.f - shadow;
  const float shadow_flat = shadow_distance * shadow_distance * shadow_distance * exp2(1.f - 1.f / (shadow_distance * shadow_distance));
  const float shadow_wanted = max(Hable(MID_GRAY * exp2(-SHADOW_STOPS)).x, 0.0000001f);
  level_shadow_contrast = clamp(1.f - log2(shadow_wanted / (mid_gray * shadow)) / log2(1.f + shadow_flat), 0.f, 2.f);

  const float white_wanted = ExtendedHable(1.f, Hable(1.f)).x / mid_gray;
  const float white_stops = log2(1.f / MID_GRAY);
  const float white_shift = (slope - 1.f) * white_stops;
  const float shift_size = max(abs(white_shift), 0.0001f);
  const float white_distance = exp2(white_stops + white_shift / (1.f + shift_size * exp2(-1.f / shift_size))) - 1.f;
  const float white_squared = white_distance * white_distance;
  level_highlight_contrast = clamp(
      1.f + 2.f * log2(max(white_wanted - 1.f, 0.0001f) / white_distance) / log2(1.f + (1.f + white_squared) * exp2(-1.f / white_squared)), 0.f, 2.f);

  const float3 color = HueSaturation(scene, Hable(scene));
  return Grade(ApplyPsychoV35(color, peak, DIVINITY_SDR_OUTPUT, mid_gray, slope));
}

#endif  // SRC_GAMES_DIVINITYORIGINALSINENHANCED_TONE_MAPPER_HLSLI_
