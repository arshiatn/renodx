// PPDownSampleLog2 (EngineShaders.pak, the only PS of its file; R1 level A: the auto exposure's first downsample, the
// scene to 512^2, then 9 x PPDefault to 1x1 and PPLuminanceAccum), written from the game's source and its bytes.
// The scene is already exposed by the last frame's exposure (the lighting's PreExpose, Exposure.shdh), so the meter's
// steady state is one exposed level: PPLuminanceAccum sets the exposure to 1 / (9.6 x the metered luminance), metered as
// half the scene below 2 (here), so the exposed scene's average settles at 1 / 4.8. Above 2 the game already compresses
// (log2 where every channel is), still a fire or the sun counts tens of times the picture.
// Modded Auto Exposure (Experimental, off; the Total War games' rows and keys): each sample's luminance (the meter's own
// weights) counts at most 2^Sensitivity x that average, its colour kept; the last frame's exposure is in the scene, so
// the cap follows it as Attila's does. The picture itself is untouched. Off: the game's bytes.
#include "../shared.h"

SamplerState LinearSampler_s : register(s0);
Texture2D<float4> Base : register(t0);

void main(float4 v0 : SV_Position0, float2 v1 : TexCoord0, out float4 o0 : SV_Target0) {
  float4 color = Base.Sample(LinearSampler_s, v1.xy);
  if (SI.auto_exposure_highlight_protection != 0.f) {
    const float luminance_cap = exp2(clamp(SI.auto_exposure_highlight_headroom_stops, 1.f, 8.f)) / 4.8f;
    const float luminance = dot(float3(0.3f, 0.59f, 0.11f), color.rgb);
    if (luminance > luminance_cap) {
      color.rgb *= luminance_cap / luminance;
    }
  }
  color.rgb = any(color.rgb <= 2.f) ? (color.rgb * 0.5f) : log2(color.rgb);
  // The game's guard (any NaN in rgb, any infinity in rgba: black), on the bits so no compiler folds it.
  const uint4 magnitude_bits = asuint(color) & 0x7fffffffu;
  const bool not_finite = any(magnitude_bits == 0x7f800000u) || any(magnitude_bits.rgb > 0x7f800000u);
  o0 = not_finite ? float4(0.f, 0.f, 0.f, 1.f) : color;
}
