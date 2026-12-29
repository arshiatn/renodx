#ifndef SRC_TWATTILA_SWAP_CHAIN_PROXY_HLSLI_
#define SRC_TWATTILA_SWAP_CHAIN_PROXY_HLSLI_

// The whole swap chain proxy pass of the games whose frame has frame_gamma.hlsli's gamma. Include after the game's
// shared.h (SI, HDR, renodx.hlsl, frame_gamma.hlsli): a game's swap_chain_proxy_pixel_shader is those two includes.
// SWAP_CHAIN_COLOR_ONLY: its colours as a function, for a pass that works out what the swap chain will show.

// The nits of the frame's 1: UI, or what the game's shared.h names.
#ifndef TW_FRAME_WHITE_NITS
#define TW_FRAME_WHITE_NITS SI.graphics_white_nits
#endif

// The SDR output's signal. TW_SDR_LINEAR_OUTPUT (a game's shared.h) not 0: the chain is scRGB, and Windows takes its
// linear light to the SDR signal with the sRGB curve (DXGI_COLOR_SPACE_TYPE), so that curve's inverse here keeps the
// signal as it is on a 10-bit chain.
float4 SdrOutput(float3 signal) {
#ifdef TW_SDR_LINEAR_OUTPUT
  if (TW_SDR_LINEAR_OUTPUT != 0.f) return float4(renodx::color::srgb::Decode(signal), 1.f);
#endif
  return float4(signal, 1.f);
}

// One body for both: a main that called the function would compile to other bytes (fxc turns a function's early returns into one).
#ifdef SWAP_CHAIN_COLOR_ONLY
// The frame's colour as the swap chain holds it; `encoding`: SI.swap_chain_encoding's numbers.
float4 SwapChainColor(float3 x, float encoding) {
#else
Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

float4 main(float4 vpos: SV_POSITION, float2 uv: TEXCOORD0)
    : SV_TARGET {
  const float encoding = SI.swap_chain_encoding;
  float3 x = t0.Sample(s0, uv).xyz;
#endif

  // Decoded with the frame's gamma (frame_gamma.hlsli): Gamma Correction shows the game's gamma 2.0 picture as a 2.2
  // display does, in every Rendering Mode (ATN 2026-11-16; Rendering Mode SDR since 2026-11-01). An SDR display decodes a
  // 2.2 frame itself, so Gamma Correction on sends the frame as it is, in every Rendering Mode; off decodes 2.0 and
  // encodes 2.2 below (fa8_ B1: Rendering Mode SDR used to swap the two, ATN 2026-11-26 'fix A').
  if (encoding == 2.f && TW_FRAME_GAMMA == 2.2f) return SdrOutput(saturate(x));

  // intermediate encode inv
  //  x = max(0, x); // Do not clamp here: PsychoV uses signed BT.709 to represent BT.2020.
  x = DecodeFrame(x);

  // SDR output: gamma 2.2, white = the display's.
  if (encoding == 2.f) return SdrOutput(renodx::color::gamma::EncodeSafe(saturate(x)));

  // get rid of "negative" nits of UI:
  // Clamp in the TARGET gamut, not in signed BT.709 representation.
  float3 x_bt2020 = renodx::color::bt2020::from::BT709(x);
  x_bt2020 = max(x_bt2020, 0.f);

  // Clamp Peak
  float peak = ((HDR >= 0.5f) ? SI.peak_white_nits : max(SI.diffuse_white_nits, SI.graphics_white_nits))
               / TW_FRAME_WHITE_NITS;
  float mx = max(x_bt2020.r, max(x_bt2020.g, x_bt2020.b));

  if (mx > peak) {
    x_bt2020 *= peak / mx;
  }

  // HDR10
  if (encoding == 0) {
    x = x_bt2020 * (TW_FRAME_WHITE_NITS / 10000.f);
    x = renodx::color::pq::EncodeSafe(x);
  }
  // scRGB
  else {
    x = renodx::color::bt709::from::BT2020(x_bt2020);
    x *= TW_FRAME_WHITE_NITS / 80.f;
  }

  return float4(x, 1.0);
}

#endif  // SRC_TWATTILA_SWAP_CHAIN_PROXY_HLSLI_
