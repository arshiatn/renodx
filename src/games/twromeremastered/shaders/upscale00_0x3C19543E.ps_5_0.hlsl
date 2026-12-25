// UpscalerPS, CAS with scaling (../cas.hlsli): the sharpened results of the four texels around the pixel, mixed.
//   b c
// e f g h
// i j k l
//   n o
#include "../cas.hlsli"

float4 main(float4 position : SV_Position) : SV_Target0 {
  const float peak = CasPeak();
  const float rcp_peak = 1.f / peak;

  float2 fraction = uint2(position.xy) * asfloat(casConst0.xy) + asfloat(casConst0.zw);
  const float2 corner = floor(fraction);
  fraction -= corner;
  const int2 texel = int2(corner);

  const float4 b = CasLoad(texel + int2(0, -1), rcp_peak);
  const float4 c = CasLoad(texel + int2(1, -1), rcp_peak);
  const float4 e = CasLoad(texel + int2(-1, 0), rcp_peak);
  const float4 f = CasLoad(texel, rcp_peak);
  const float4 g = CasLoad(texel + int2(1, 0), rcp_peak);
  const float4 h = CasLoad(texel + int2(2, 0), rcp_peak);
  const float4 i = CasLoad(texel + int2(-1, 1), rcp_peak);
  const float4 j = CasLoad(texel + int2(0, 1), rcp_peak);
  const float4 k = CasLoad(texel + int2(1, 1), rcp_peak);
  const float4 l = CasLoad(texel + int2(2, 1), rcp_peak);
  const float4 n = CasLoad(texel + int2(0, 2), rcp_peak);
  const float4 o = CasLoad(texel + int2(1, 2), rcp_peak);

  const float lowest_f = min(min(min(b.w, e.w), f.w), min(g.w, j.w));
  const float highest_f = max(max(max(b.w, e.w), f.w), max(g.w, j.w));
  const float lowest_g = min(min(min(c.w, f.w), g.w), min(h.w, k.w));
  const float highest_g = max(max(max(c.w, f.w), g.w), max(h.w, k.w));
  const float lowest_j = min(min(min(f.w, i.w), j.w), min(k.w, n.w));
  const float highest_j = max(max(max(f.w, i.w), j.w), max(k.w, n.w));
  const float lowest_k = min(min(min(g.w, j.w), k.w), min(l.w, o.w));
  const float highest_k = max(max(max(g.w, j.w), k.w), max(l.w, o.w));

  // The bilinear shares, smaller where the contrast is high: thinner edges.
  const float share_f = (1.f - fraction.x) * (1.f - fraction.y) * CasRcpLow((highest_f - lowest_f) + (1.f / 32.f));
  const float share_g = fraction.x * (1.f - fraction.y) * CasRcpLow((highest_g - lowest_g) + (1.f / 32.f));
  const float share_j = (1.f - fraction.x) * fraction.y * CasRcpLow((highest_j - lowest_j) + (1.f / 32.f));
  const float share_k = fraction.x * fraction.y * CasRcpLow((highest_k - lowest_k) + (1.f / 32.f));

  const float weight_be = CasRing(lowest_f, highest_f) * share_f;
  const float weight_ch = CasRing(lowest_g, highest_g) * share_g;
  const float weight_in = CasRing(lowest_j, highest_j) * share_j;
  const float weight_lo = CasRing(lowest_k, highest_k) * share_k;
  const float weight_f = weight_ch + weight_in + share_f;
  const float weight_g = weight_be + weight_lo + share_g;
  const float weight_j = weight_be + weight_lo + share_j;
  const float weight_k = weight_ch + weight_in + share_k;

  const float3 sum = b.rgb * weight_be + e.rgb * weight_be + c.rgb * weight_ch + h.rgb * weight_ch
                     + i.rgb * weight_in + n.rgb * weight_in + l.rgb * weight_lo + o.rgb * weight_lo
                     + f.rgb * weight_f + g.rgb * weight_g + j.rgb * weight_j + k.rgb * weight_k;
  const float weight = 2.f * weight_be + 2.f * weight_ch + 2.f * weight_in + 2.f * weight_lo + weight_f + weight_g + weight_j + weight_k;
  return CasOutput(sum, weight, peak);
}
