// Ray tracing's capture (twattila/rt_core.hpp) of the campaign's ground meshes that take no height map (rigidterrain geometry_41_global: Troy's
// 347B13ED, its shadow pass 86308DEA; Pharaoh's 026CBC61 and 35D229C0, the same instructions): the vertex x (1, 1, 1.15476).
void main(float3 position : POSITION0, out float4 motion_position : SV_Position0, out float4 motion_world : TEXCOORD0)
{
  motion_world = float4(position * float3(1.f, 1.f, 1.15476f), 1.f);
  motion_position = 0.f;
}
