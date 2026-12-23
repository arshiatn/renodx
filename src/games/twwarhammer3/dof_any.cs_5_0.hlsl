// Is any disc so wide that it is read off the table? The group count of disc_table's indirect dispatch (the pattern of Microsoft's
// MiniEngine, DoFTilePassCS.hlsl / FixupCS: no work where nothing is blurred).
#include "./dof_radius.hlsli"

RWByteAddressBuffer u_arguments : register(u0);

cbuffer DiscAny : register(b1) {
  float2 g_output_size;
  uint g_table_groups_x;
}

groupshared uint gs_any;

[numthreads(32, 32, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  if (index == 0u) gs_any = 0u;
  GroupMemoryBarrierWithGroupSync();
  const float2 uv = (id.xy + 0.5f) / g_output_size;
  if (all(uv < RenderScale()) && DiscRadius(uv, g_output_size, g_output_size) >= DISC_TABLE_RADIUS) InterlockedOr(gs_any, 1u);
  GroupMemoryBarrierWithGroupSync();
  if (index == 0u && gs_any != 0u) u_arguments.InterlockedMax(0u, g_table_groups_x);
}
