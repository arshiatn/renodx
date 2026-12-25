#include "./shared.h"
#include "../twattila/output_dither.hlsli"

Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

// rect is top left (x,y), bottom right (x,y)
float3 DrawRect(float2 uv, float4 rect, float3 color, float3 rectColor) {
	float r = step(rect.x, uv.x) * step(uv.x, rect.z) * step(rect.y, uv.y) * step(uv.y, rect.w);
  return r == 0 ? color : rectColor;
}

// SDR Dithering, over the whole picture and the UI: the chain has 10 bits, so this is the only cut to the display's 8.
float4 SdrOutput(float3 signal, float2 position) {
  if (SI.sdr_dither * SI.sdr_display_8_bit != 0.f) signal = DitheredStore8Bit(uint2(position), signal);
  return float4(signal, 1.f);
}

float4 main(float4 vpos: SV_POSITION, float2 uv: TEXCOORD0)
    : SV_TARGET {
  float3 x = t0.Sample(s0, uv).xyz;

  // Decoded with the frame's gamma (twattila/frame_gamma.hlsli, as Attila): Gamma Correction shows the game's gamma 2.0
  // picture as a 2.2 display does, in every Rendering Mode. An SDR display decodes a 2.2 frame itself, so Gamma
  // Correction on sends the frame as it is, in every Rendering Mode; off decodes 2.0 and encodes 2.2 below (fa8_ B1:
  // Rendering Mode SDR used to swap the two, ATN 2026-11-26 'fix A').
  if (SI.swap_chain_encoding == 2.f && TW_FRAME_GAMMA == 2.2f) return SdrOutput(saturate(x), vpos.xy);

  // intermediate encode inv
  //  x = max(0, x); // Do not clamp here: PsychoV uses signed BT.709 to represent BT.2020.
  x = DecodeFrame(x);

  // SDR output: gamma 2.2, white = the display's.
  if (SI.swap_chain_encoding == 2.f) return SdrOutput(renodx::color::gamma::EncodeSafe(saturate(x)), vpos.xy);

  // get rid of "negative" nits of UI:
  // Clamp in the TARGET gamut, not in signed BT.709 representation.
  float3 x_bt2020 = renodx::color::bt2020::from::BT709(x);
  x_bt2020 = max(x_bt2020, 0.f);

  // Clamp Peak
  float peak = ((HDR >= 0.5f) ? SI.peak_white_nits: max(SI.diffuse_white_nits, SI.graphics_white_nits))
               / SI.graphics_white_nits;
  float mx = max(x_bt2020.r, max(x_bt2020.g, x_bt2020.b));

  if (mx > peak)
{
    x_bt2020 *= peak / mx;
  }

  // HDR10
  if (SI.swap_chain_encoding == 0) {
    x = x_bt2020 * (SI.graphics_white_nits / 10000.f);
    x = renodx::color::pq::EncodeSafe(x);
  }
  // scRGB
  else {
    x = renodx::color::bt709::from::BT2020(x_bt2020);
    x *= SI.graphics_white_nits / 80.f;
  }

  return float4(x, 1.0);
}