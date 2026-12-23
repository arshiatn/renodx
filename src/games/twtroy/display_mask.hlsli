#ifndef SRC_TWTROY_DISPLAY_MASK_HLSLI_
#define SRC_TWTROY_DISPLAY_MASK_HLSLI_

// The god rays' and the glow's mask: they fade out where the game's picture is bright. The game reads it from its
// tone-mapped frame; the HDR modes' frame is brighter than that, so the game's value is made from it again.
#include "./shared.h"
#include "./tone_curve.hlsli"

// t00's constants, kept by the add-on at t00's draw (addon.cpp, tone_mapping_constants).
cbuffer troy_tone_mapping : register(b11)
{
  float troy_tone_mapping_brightness;
  float troy_tone_mapping_burn;
  float troy_tone_mapping_adaptation;
  float troy_tone_mapping_average_luminance;
}

float TroyDisplayMask(float3 frame)
{
  float3 display = frame;
  [branch]
  if (HDR >= 0.5f) {
    const float lift = 0.25f * troy_tone_mapping_burn;
    const float black_offset = saturate(TroyAcesFit(lift));
    float3 exposed;
    [branch]
    if (HDR < 1.5f) {
      // HDR (Extended) undone: the brightest channel's input from its output, then every channel by the same scale. Twelve
      // steps from the straight line: within 0.002 of the game's display value (slowest with Highlight Expansion off, where
      // the curve is nearly flat at the white point).
      const float white = TroyExtendedWhite(lift);
      const float peak = max(frame.r, max(frame.g, frame.b));
      float input_peak = max(peak / (TroyAcesFit(white + lift) - black_offset), 1.f);
      [unroll]
      for (uint step = 0; step < 12; ++step) {
        const float curve_input = TroyExtendedInput(input_peak);
        input_peak = max(peak * curve_input / (TroyAcesFit(curve_input * white + lift) - black_offset), 1.f);
      }
      const float scale = TroyExtendedInput(input_peak) / input_peak;
      exposed = (TroyAcesFitInverse(frame * scale + black_offset) - lift) / scale;
    } else {
      // The PsychoV modes' linear handoff (PsychoV35's Hue Clip Emulation, already in the frame, stays in the mask).
      exposed = frame / TroyHandoffScale(lift, black_offset);
    }
    display = saturate(saturate(TroyAcesFit(max(exposed, 0.f) + lift)) - black_offset);
  }
  return saturate(1.f - dot(display, float3(0.330000013f, 0.560000002f, 0.109999999f)));
}

#endif  // SRC_TWTROY_DISPLAY_MASK_HLSLI_
