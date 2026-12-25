// Batched Unit Capture (rt_core.hpp, SceneShader::batch_rows_shader): a unit draw's instances streamed out as points, one an
// instance (as the placed draws' rows): what rt_capture_unit_sm3 / sm41's world position reads per instance, its rows
// (TEXCOORD0-2) and its bone base (TEXCOORD3.x), with the animation texture's width the draw had (b2) and where the soldier is cut
// (TEXCOORD5.xy: his list's place, 0 without one, and its limit) beside it.
cbuffer variant_animation_size : register(b2)
{
  float2 g_animation_texture_height : packoffset(c0);
  float2 g_animation_texture_width : packoffset(c0.z);
}

// The game's inputs in its order, as far as TEXCOORD5: D3D11 feeds a vertex shader's inputs by register, as the input layout
// was made for the game's shader.
void main(float4 v0 : POSITION0, float4 v1 : POSITION1, float4 v2 : POSITION2, float2 v3 : POSITION3, float4 v4 : POSITION4,
          float4 v5 : POSITION5, float4 v6 : TEXCOORD0, float4 v7 : TEXCOORD1, float4 v8 : TEXCOORD2, float4 v9 : TEXCOORD3,
          float4 v10 : TEXCOORD4, float4 v11 : TEXCOORD5,
          out float4 o0 : TEXCOORD0, out float4 o1 : TEXCOORD1, out float4 o2 : TEXCOORD2, out float4 o3 : TEXCOORD3)
{
  o0 = v6;
  o1 = v7;
  o2 = v8;
  o3 = float4(v9.x, g_animation_texture_width.x, v11.xy);
}
