// The game's tone mapper, the only one: the exposed scene (bloom and god rays in) through Hable with the level's A, B, D,
// gamma 2.2, the level's colour matrix and its pull toward TargetColor, the game's fade. Its 8-bit target cut it at 1.
#include "../shared.h"

cbuffer Globals : register(b0) {
  float4 Params : packoffset(c0);
  row_major float4x4 ColorMatrix : packoffset(c1);
  float3 SourceColor : packoffset(c5);
  float3 TargetColor : packoffset(c6);
}

#include "../tone_mapper.hlsli"

Texture2D<float4> Base : register(t0);

float4 main(float4 position : SV_Position) : SV_Target0 {
  // Not a number: 0, infinity: the largest of a half float.
  const float3 scene = clamp(Base.Load(int3(position.xy, 0)).rgb, 0.f, 65504.f);

  // The game's own, instruction by instruction.
  const float3 curve = max((scene * (Params.x * scene + 0.1f * Params.y) + 0.01f * Params.z)
                                   / (scene * (Params.x * scene + Params.y) + 0.3f * Params.z)
                               - 0.0333333351f,
                           0.f);
  const float curve_white = max((11.2f * (11.2f * Params.x + 0.1f * Params.y) + 0.01f * Params.z)
                                        / (11.2f * (11.2f * Params.x + Params.y) + 0.3f * Params.z)
                                    - 0.0333333351f,
                                0.f);
  const float3 encoded = min(pow(curve / curve_white, 1.f / 2.2f), 1.f);
  float4 color = float4(GradeEncoded(encoded), mul(ColorMatrix, float4(encoded, 1.f)).a);

  [branch]
  if (SI.rendering_mode != RENDERING_MODE_SDR) {
    // Peak over Paper White, never under 1. Gamma Correction off shows the frame at 2.0: the peak that lands on Peak then.
    const float output_peak = (DIVINITY_SDR_OUTPUT ? 1.f : max(SI.peak_white_nits / SI.diffuse_white_nits, 1.f));
    const float peak = pow(output_peak, 2.2f / TW_FRAME_GAMMA);
    if (SI.rendering_mode == RENDERING_MODE_EXTENDED) {
      color.rgb = ToneMapExtended(scene, peak);
    } else {
      color.rgb = ToneMapPsychoV35(scene, peak);
    }
    color.rgb = renodx::color::gamma::EncodeSafe(LimitToPeak(color.rgb, peak), 2.2f);
  }
  color = lerp(color, float4(0.f, 0.f, 0.f, 1.f), saturate(Params.w));
  // The game's 8-bit target cut the picture after its fade.
  return (SI.rendering_mode == RENDERING_MODE_SDR) ? saturate(color) : float4(color.rgb, saturate(color.a));
}
