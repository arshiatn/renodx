#ifndef SRC_TWATTILA_SWAP_CHAIN_PROXY_HLSLI_
#define SRC_TWATTILA_SWAP_CHAIN_PROXY_HLSLI_

#include "./output_dither.hlsli"

// The whole swap chain proxy pass of the games whose frame has frame_gamma.hlsli's gamma. Include after the game's
// shared.h (SI, HDR, renodx.hlsl, frame_gamma.hlsli): a game's swap_chain_proxy_pixel_shader is those two includes.

Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

// The SDR output's signal. TW_SDR_LINEAR_OUTPUT (a game's shared.h) not 0: the chain is scRGB, and Windows takes its
// linear light to the SDR signal with the sRGB curve (DXGI_COLOR_SPACE_TYPE), so that curve's inverse here keeps the
// signal as it is on a 10-bit chain. TW_SDR_DITHER (a game's shared.h) not 0: the display takes 8 bits a colour, so the signal gets
// NVIDIA's dither, over the whole picture and the UI [NV: vk_forest_ray_tracing compositing.comp.glsl:1067-1075, in the encoded
// signal, SDR only].
float4 SdrOutput(float3 signal, float2 position) {
#ifdef TW_SDR_DITHER
  // NVIDIA's shader stores into an 8-bit image right behind its dither. Our chain has 10 bits or float: the store's rounding is done here,
  // so that the display's cut finds whole 8-bit codes (two roundings in a row would move the mean by up to 1/8 of a code).
  if (TW_SDR_DITHER != 0.f) signal = round(saturate(signal + OutputDither(uint2(position), signal) * (1.f / 255.f)) * 255.f) / 255.f;
#endif
#ifdef TW_SDR_LINEAR_OUTPUT
  if (TW_SDR_LINEAR_OUTPUT != 0.f) return float4(renodx::color::srgb::Decode(signal), 1.f);
#endif
  return float4(signal, 1.f);
}

float4 main(float4 vpos: SV_POSITION, float2 uv: TEXCOORD0)
    : SV_TARGET {
  float3 x = t0.Sample(s0, uv).xyz;

  // Decoded with the frame's gamma (frame_gamma.hlsli): Gamma Correction shows the game's gamma 2.0 picture as a 2.2
  // display does, in every Rendering Mode (ATN 2026-11-16; Rendering Mode SDR since 2026-11-01). An SDR display decodes a
  // 2.2 frame itself, so Gamma Correction on sends the frame as it is, in every Rendering Mode; off decodes 2.0 and
  // encodes 2.2 below (fa8_ B1: Rendering Mode SDR used to swap the two, ATN 2026-11-26 'fix A').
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
  float peak = ((HDR >= 0.5f) ? SI.peak_white_nits : max(SI.diffuse_white_nits, SI.graphics_white_nits))
               / SI.graphics_white_nits;
  float mx = max(x_bt2020.r, max(x_bt2020.g, x_bt2020.b));

  if (mx > peak) {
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

#endif  // SRC_TWATTILA_SWAP_CHAIN_PROXY_HLSLI_
