// Batched Unit Capture's rows (rt_batch_unit_4_bones_rows) with what a hit's material needs of each soldier beside them
// (rt_capture_values.hlsli), one point an instance through stream output; a captured unit draw's soldiers too.
#include "./rt_capture_values.hlsli"

cbuffer variant_animation_size : register(b2)
{
  float2 g_animation_texture_height : packoffset(c0);
  float2 g_animation_texture_width : packoffset(c0.z);
}

void main(
  float4 v0 : POSITION0,
  float4 v1 : POSITION1,
  float4 v2 : POSITION2,
  float4 v3 : POSITION3,
  float2 v4 : POSITION4,
  float4 v5 : POSITION5,
  float4 v6 : POSITION6,
  float4 rows0 : TEXCOORD0,
  float4 rows1 : TEXCOORD1,
  float4 rows2 : TEXCOORD2,
  float4 first : TEXCOORD3,
  float4 second : TEXCOORD4,
  float4 third : TEXCOORD5,
  float4 colour : TEXCOORD6,
  float2 last : TEXCOORD7,
  out float4 o0 : TEXCOORD0,
  out float4 o1 : TEXCOORD1,
  out float4 o2 : TEXCOORD2,
  out float4 o3 : TEXCOORD3,
  out RtInstanceValues rt_values)
{
  o0 = rows0;
  o1 = rows1;
  o2 = rows2;
  // z, w: the place of the soldier's list of cut limbs and its limit, what the dismemberment builds make TEXCOORD8.xz of.
  o3 = float4(first.x, g_animation_texture_width.x, third.xy);
  rt_values.words0 = asuint(float4(first.zw, second.x, 0.f));
  rt_values.words4 = asuint(float4(second.zw, last.x, first.y));
  rt_values.words8 = asuint(float4(third.yzw, 0.f));
  rt_values.words12 = asuint(colour);
}
