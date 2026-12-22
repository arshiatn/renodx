/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray tracing's values versions (rt_material_inputs.hpp, the table of every word): a capture version that includes this
// first also streams out 8 words a vertex beside its position, what the game's pixel shaders read of its vertex shader. The
// words are integers all the way (a packed colour or a pair of 16-bit numbers can be a NaN's bits, which a float path may
// change).
#ifndef SRC_GAMES_TWATTILA_RT_CAPTURE_VALUES_HLSLI_
#define SRC_GAMES_TWATTILA_RT_CAPTURE_VALUES_HLSLI_

#define RT_CAPTURE_VALUES

struct RtValues
{
  uint4 low : RT_VALUES0;
  uint4 high : RT_VALUES1;
};

// An instance's 16 words (the *_values rows versions).
struct RtInstanceValues
{
  uint4 words0 : RT_VALUES0;
  uint4 words4 : RT_VALUES1;
  uint4 words8 : RT_VALUES2;
  uint4 words12 : RT_VALUES3;
};

// A direction as an octahedral pair of signed 16-bit numbers (Cigolle et al. 2014, "A Survey of Efficient Representations for
// Independent Unit Vectors"; the bits of the helper's OctahedralEncode, dlaa_helper/rt_scene.hlsli): at most 0.0037 degrees
// off.
uint RtDirectionBits(float3 v)
{
  const float2 p = v.xy / max(abs(v.x) + abs(v.y) + abs(v.z), 1e-30f);
  const float2 folded = (1.f - abs(p.yx)) * float2(p.x >= 0.f ? 1.f : -1.f, p.y >= 0.f ? 1.f : -1.f);
  const int2 codes = int2(round((v.z >= 0.f ? p : folded) * 32767.f));
  return (uint(codes.x) & 0xFFFF) | (uint(codes.y) << 16);
}

// A length in 21 bits: a float without its sign and its lowest 10 bits, rounded (2^-14 of it at most).
uint RtLengthBits(float3 v)
{
  return (asuint(length(v)) + 0x200) >> 10;
}

// Four 8-bit codes the input assembler made floats of.
uint RtColourBits(float4 colour)
{
  const uint4 codes = uint4(saturate(colour) * 255.f + 0.5f);
  return codes.x | (codes.y << 8) | (codes.z << 16) | (codes.w << 24);
}

// Two UV sets, the vertex colour and the three vectors in the mesh's own 8-bit codes: the instance's own rows turn them at the
// hit (rt_material_inputs.hpp, Turn::ROWS_BESIDE and OWN_ROWS).
RtValues RtCodesFrameValues(float2 uv, float2 second_uv, float4 colour, float4 x, float4 y, float4 z)
{
  RtValues values;
  values.low = uint4(asuint(uv), asuint(second_uv));
  values.high = uint4(RtColourBits(colour), RtColourBits(x), RtColourBits(y), RtColourBits(z));
  return values;
}

// A UV, two numbers of the family's own and its one vector, whole.
RtValues RtVectorValues(float2 uv, float number, float second_number, float3 v)
{
  RtValues values;
  values.low = uint4(asuint(uv), asuint(number), 0);
  values.high = asuint(float4(second_number, v));
  return values;
}

// Two UV sets, a word of the family's own and the three vectors the game's vertex shader normalized.
RtValues RtUnitFrameValues(float2 uv, float2 second_uv, uint word, float3 x, float3 y, float3 z)
{
  RtValues values;
  values.low = uint4(asuint(uv), asuint(second_uv));
  values.high = uint4(word, RtDirectionBits(x), RtDirectionBits(y), RtDirectionBits(z));
  return values;
}

// A UV, a word of the family's own and three vectors with their lengths (the game's pixel shader normalizes them after the
// interpolation).
RtValues RtFrameValues(float2 uv, uint word, float3 x, float3 y, float3 z)
{
  const uint3 lengths = uint3(RtLengthBits(x), RtLengthBits(y), RtLengthBits(z));
  RtValues values;
  values.low = uint4(asuint(uv), lengths.x | (lengths.y << 21), (lengths.y >> 11) | (lengths.z << 10));
  values.high = uint4(word, RtDirectionBits(x), RtDirectionBits(y), RtDirectionBits(z));
  return values;
}

// Two 16-bit floats the input assembler made 32-bit ones of, their own bits again (f32tof16 needs shader model 5).
uint RtHalfBits(float2 v)
{
  const uint2 bits = asuint(v);
  // Under 2^-14 a 16-bit float counts in steps of 2^-24.
  const uint2 codes = (abs(v) < 6.103515625e-5f ? uint2(abs(v) * 16777216.f) : ((bits & 0x7FFFFFFF) >> 13) - 0x1C000) | ((bits >> 16) & 0x8000);
  return codes.x | (codes.y << 16);
}

// A tree's UV, a number of its own and its three vectors with their fourth numbers, all exactly as its mesh of 16-bit floats has
// them: the instance's own rows turn them at the hit (rt_rows_tree_values).
RtValues RtMeshFrameValues(float2 uv, float number, float4 x, float4 y, float4 z)
{
  RtValues values;
  values.low = uint4(RtHalfBits(uv), RtHalfBits(x.xy), RtHalfBits(x.zw), RtHalfBits(y.xy));
  values.high = uint4(RtHalfBits(y.zw), RtHalfBits(z.xy), RtHalfBits(z.zw), RtHalfBits(float2(number, 0.f)));
  return values;
}

#endif  // SRC_GAMES_TWATTILA_RT_CAPTURE_VALUES_HLSLI_
