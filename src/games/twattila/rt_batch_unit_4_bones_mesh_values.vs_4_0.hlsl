// Batched Unit Capture's mesh (rt_batch_unit_4_bones_mesh) with what rt_capture_unit_4_bones_*'s values (rt_capture_values.hlsli)
// read of each vertex beside it: the UV and the three vectors, as the input assembler gave them, 3 texels a vertex.
void main(
  float4 v0 : POSITION0,
  float4 v1 : POSITION1,
  float4 v2 : POSITION2,
  float4 v3 : POSITION3,
  float2 v4 : POSITION4,
  float4 v5 : POSITION5,
  float4 v6 : POSITION6,
  out float4 o0 : TEXCOORD0,
  out float4 o1 : TEXCOORD1,
  out float4 o2 : TEXCOORD2,
  out float4 rt_mesh0 : RT_MESH0,
  out float4 rt_mesh1 : RT_MESH1,
  out float4 rt_mesh2 : RT_MESH2)
{
  o0 = v0;
  o1 = v1;
  o2 = v2;
  rt_mesh0 = float4(v4.xy, v3.xy);
  rt_mesh1 = float4(v3.z, v5.xyz);
  rt_mesh2 = float4(v6.xyz, 0.f);
}
