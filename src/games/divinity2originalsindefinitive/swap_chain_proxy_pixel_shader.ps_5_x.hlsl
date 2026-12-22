#include "./shared.h"

Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

float4 main(float4 vpos: SV_POSITION, float2 uv: TEXCOORD0)
    : SV_TARGET {
  float3 x = t0.Sample(s0, uv).xyz;

  // The game's own output as it is (HDR10 with Windows HDR on, else sRGB).
  if (SI.swap_chain_encoding == 0) { return float4(x, 1.0);}

  // scRGB, not offered: the game writes BT.2020 absolute PQ, decoded to nits; BT.709, 1.0 = 80 nits.
  x = max(0, x);
  x = renodx::color::pq::DecodeSafe(x, 1.f);
  x = renodx::color::bt709::from::BT2020(x) / 80.f;

  return float4(x, 1.0);
}
