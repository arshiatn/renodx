#ifndef SRC_TWTROY_HIGHLIGHTS_HLSLI_
#define SRC_TWTROY_HIGHLIGHTS_HLSLI_

#include "./shared.h"

// Above 1 each channel rolls off to `ceiling` on its own, as SDR clips each channel: bright fire turns yellow / white at
// its core (as Ryse). (The brightest-channel roll-off kept fire's full orange saturation up to Peak: flat, salmon.)
float3 RollOffAboveWhite(float3 color, float ceiling)
{
  const float headroom = max(ceiling, 1.0001f) - 1.f;
  const float3 over = max(color - 1.f, 0.f);
  return min(color, 1.f)
         + float3(renodx::tonemap::Neutwo(over.r, headroom), renodx::tonemap::Neutwo(over.g, headroom),
                  renodx::tonemap::Neutwo(over.b, headroom));
}

// The scene behind a UI panel (ui01-05), encoded with the game's gamma 2.0. HDR: decoded with the frame's gamma (the swap
// chain proxy's: exact up to UI white, 1 here), rolled off to the display's Peak. SDR: the game's 8-bit clip.
float3 UiBackdrop(float3 stock)
{
  if (HDR < 0.5f) return saturate(stock);
  return EncodeFrame(RollOffAboveWhite(DecodeFrame(max(stock, 0.f)), SI.peak_white_nits / max(SI.graphics_white_nits, 0.0001f)));
}

// A lens flare, drawn over the finished frame: clipped as the game's 8-bit target did, then x Lensflare and Paper White, in
// linear, as the scene under it in every Rendering Mode.
float4 LensFlare(float4 stock)
{
  const float4 flare = saturate(stock);
  return float4(EncodeFrame(DecodeFrame(flare.rgb) * (SI.lensflare * SDR_PAPER_WHITE)), flare.a);
}

#endif  // SRC_TWTROY_HIGHLIGHTS_HLSLI_
