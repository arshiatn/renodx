// ---- Created with 3Dmigoto v1.3.16 (RenoDX pack dump, 2026-10-25)

// skydome.hlsl ps30_main (sm_3_0): the sky, forward. Sky Debanding in sky.hlsli.

#include "../output_dither.hlsli"
#include "../sky.hlsli"

void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  o0.xyz = SkySample(v1.xyz - camera_position.xyz, v0.xy).xyz;
  // Clean Sky into the game's R11G11B10_FLOAT (addon.cpp OnSkyDraw: the light buffer has no RGBA16F twin): NVIDIA's noise over the
  // target's own step, so the cube's finer values keep their mean. Black stays black.
  // [OURS OP-378: NVIDIA's dither is for whole codes; a float's step doubles with each power of 2 (6 bits of mantissa, blue 5; from
  // 2^-14 down it is constant), and Direct3D cuts off where NVIDIA's target rounds: half a step more]
  if (SI.sky_float_dither != 0.f)
  {
    const float3 step_size = exp2(floor(log2(max(o0.xyz, exp2(-14.f))))) / float3(64.f, 64.f, 32.f);
    o0.xyz = (o0.xyz > 0.f) ? max(o0.xyz + step_size * (0.5f + DitherTriangle(uint2(v0.xy))), 0.f) : o0.xyz;
  }
  o0.w = 1;
}
