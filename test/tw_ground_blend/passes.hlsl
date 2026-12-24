// The test's own shaders: a triangle over the target with the box's constants, and one picture of a layer at one of the blend's levels,
// read by the game's sampler for the colour or for the normal.
cbuffer camera_VS_PS : register(b0) {
  float4x4 inv_view_projection : packoffset(c21);
  float4 g_screen_size : packoffset(c27);
}

cbuffer Box : register(b5) {
  float4 corners;
  float4 box;
  float4 layer_indices;
}

cbuffer Read : register(b6) {
  float read_scale;  // of the place's derivatives; 0: the game's own read
  float read_size;
  float read_slice;
}

SamplerState color_sampler : register(s6);
SamplerState normal_sampler : register(s7);
Texture2DArray<float4> pictures : register(t7);

void vs_main(uint id : SV_VertexID, out float4 position : SV_Position0, out float2 unused : TEXCOORD0, out nointerpolation float4 out_corners : TEXCOORD1,
             out nointerpolation float2 out_box : TEXCOORD2, out nointerpolation float4 out_layers : TEXCOORD3) {
  position = float4(id == 1u ? 3.f : -1.f, id == 2u ? -3.f : 1.f, 0.f, 1.f);
  unused = position.xy;
  out_corners = corners;
  out_box = box.xy;
  out_layers = layer_indices;
}

float3 Place(float4 position) {
  const float4 homogeneous = mul(float4(position.xy * g_screen_size.zw * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), inv_view_projection);
  return float3(homogeneous.xz / homogeneous.w / read_size, read_slice);
}

float4 AtLevel(SamplerState picture_sampler, float3 place, float4 first) {
  const float4 coarser = pictures.SampleGrad(picture_sampler, place, ddx(place.xy) * read_scale, ddy(place.xy) * read_scale);
  return (read_scale > 0.f ? coarser : first);
}

float4 read_color_main(float4 position : SV_Position0) : SV_Target0 {
  const float3 place = Place(position);
  return AtLevel(color_sampler, place, pictures.SampleBias(color_sampler, place, -0.66f));
}

float4 read_normal_main(float4 position : SV_Position0) : SV_Target0 {
  const float3 place = Place(position);
  return AtLevel(normal_sampler, place, pictures.Sample(normal_sampler, place));
}
