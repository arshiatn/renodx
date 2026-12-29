// Attila's PsychoV30 / V31 / V35 on one colour per pixel, for attila.cpp: twattila/hdr_to_screen.hlsli as the game's last
// pass has it, compiled by run.ps1 as ps_4_0 and ps_5_0 (t01-t04, t05-t08) with the build's flags, once from this tree and
// once from the base (/I the root of its headers). curve: the tone mapper alone; screen: the whole pass.
cbuffer hdr_to_screen_PS : register(b3) {
  float4x4 colour_matrix : packoffset(c2);
}
cbuffer colorimetry_VS_PS : register(b2) {
  float g_gamma_output : packoffset(c0.x);
}
Texture2D<float4> colours : register(t0);

#include "src/games/twattila/hdr_to_screen.hlsli"

float4 curve(float4 position : SV_Position) : SV_Target {
  const float3 color = colours.Load(int3(position.xy, 0)).rgb;
  if (HDR >= 3.f) return float4(ApplyPsychoV35(color, TW_TONE_MAP_PEAK, ATTILA_SDR_OUTPUT), 1.f);
  if (HDR >= 2.f) return float4(ApplyPsychoV31(color), 1.f);
  return float4(ApplyAttilaPsychoV30(color), 1.f);
}

float4 screen(float4 position : SV_Position) : SV_Target {
  return float4(HdrToScreenOutput(colours.Load(int3(position.xy, 0)).rgb).rgb, 1.f);  // attila.cpp knows a drawn pixel by its 1
}

float4 triangle_vs(uint id : SV_VertexID) : SV_Position {
  return float4(id == 2u ? 3.f : -1.f, id == 1u ? 3.f : -1.f, 0.f, 1.f);
}
