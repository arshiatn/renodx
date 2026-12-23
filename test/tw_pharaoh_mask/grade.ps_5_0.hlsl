// The game's matrix + colour table on a frame (tests.cpp part 3): how far the HDR modes' graded colour (hdr_to_screen.hlsli
// ApplyPharaohNativeGradeHDRSafe) is from Rendering Mode SDR's (t01-t04), gamma-encoded, the worst channel. x: ours;
// y: the squeezed coordinate it had before (the control).
cbuffer grade : register(b5)
{
  float4x4 colour_matrix : packoffset(c0);
  float lut_strength : packoffset(c4);
  float g_gamma_output : packoffset(c4.y);
}

SamplerState lut_sampler_s : register(s4);
Texture3D<float4> lut_texture : register(t6);
Texture2D<float4> frame : register(t0);

#include "../../src/games/twpharaohdynasties/hdr_to_screen.hlsli"

// The game's instructions (t03_0x60683951.ps_5_0.hlsl, Rendering Mode SDR).
float3 GameGrade(float3 color)
{
  const float4 encoded = float4(pow(saturate(color), 1.f / g_gamma_output), 1.f);
  const float3 graded = float3(dot(encoded, colour_matrix._m00_m10_m20_m30), dot(encoded, colour_matrix._m01_m11_m21_m31),
                               dot(encoded, colour_matrix._m02_m12_m22_m32));
  return lerp(graded, lut_texture.SampleLevel(lut_sampler_s, graded, 0).xyz, lut_strength);
}

float Worst(float3 graded_linear, float3 game)
{
  const float3 difference = abs(renodx::color::gamma::EncodeSafe(graded_linear) - game);
  return max(difference.r, max(difference.g, difference.b));
}

float4 main(float4 position : SV_Position) : SV_Target
{
  const float3 color = frame.Load(int3(position.xy, 0)).xyz;
  const float3 game = GameGrade(color);
  const float squeeze = renodx::tonemap::neutwo::ComputeMaxChannelScale(color, 1.f, TW_TONE_MAP_PEAK);
  return float4(Worst(ApplyPharaohNativeGradeHDRSafe(color), game),
                Worst(renodx::color::gamma::DecodeSafe(GameGrade(color * squeeze)) / squeeze, game), 0.f, 1.f);
}
