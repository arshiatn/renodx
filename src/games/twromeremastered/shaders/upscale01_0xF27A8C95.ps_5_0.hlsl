// UpscalerPS, CAS without scaling (../cas.hlsli): the picture at its own size, sharpened.
//   b
// d e f
//   h
#include "../cas.hlsli"

float4 main(float4 position : SV_Position) : SV_Target0 {
  const float peak = CasPeak();
  const float rcp_peak = 1.f / peak;
  const int2 texel = int2(uint2(position.xy));

  const float4 b = CasLoad(texel + int2(0, -1), rcp_peak);
  const float4 d = CasLoad(texel + int2(-1, 0), rcp_peak);
  const float4 e = CasLoad(texel, rcp_peak);
  const float4 f = CasLoad(texel + int2(1, 0), rcp_peak);
  const float4 h = CasLoad(texel + int2(0, 1), rcp_peak);

  const float ring = CasRing(min(min(min(d.w, e.w), b.w), min(f.w, h.w)), max(max(max(d.w, e.w), b.w), max(f.w, h.w)));
  return CasOutput((b.rgb * ring + d.rgb * ring + f.rgb * ring + h.rgb * ring) + e.rgb, 1.f + 4.f * ring, peak);
}
