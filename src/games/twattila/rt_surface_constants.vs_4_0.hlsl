// A placed draw's constants for the ray hits (rt_material_table.hpp): one point a register, streamed out of the pixel shader's own
// constant buffers, which this pass has bound to b0 to b7. The CPU reads nothing and no copy stands between two draws.
cbuffer rt_constants0 : register(b0) { uint4 rt_registers0[4096]; }
cbuffer rt_constants1 : register(b1) { uint4 rt_registers1[4096]; }
cbuffer rt_constants2 : register(b2) { uint4 rt_registers2[4096]; }
cbuffer rt_constants3 : register(b3) { uint4 rt_registers3[4096]; }
cbuffer rt_constants4 : register(b4) { uint4 rt_registers4[4096]; }
cbuffer rt_constants5 : register(b5) { uint4 rt_registers5[4096]; }
cbuffer rt_constants6 : register(b6) { uint4 rt_registers6[4096]; }
cbuffer rt_constants7 : register(b7) { uint4 rt_registers7[4096]; }
cbuffer rt_constant_points : register(b8) { uint4 rt_points[32]; }  // x: which of b0 to b7, y: its register

uint4 main(uint index : SV_VertexID) : RT_CONSTANT
{
  const uint2 at = rt_points[index].xy;
  switch (at.x) {
    case 0:  return rt_registers0[at.y];
    case 1:  return rt_registers1[at.y];
    case 2:  return rt_registers2[at.y];
    case 3:  return rt_registers3[at.y];
    case 4:  return rt_registers4[at.y];
    case 5:  return rt_registers5[at.y];
    case 6:  return rt_registers6[at.y];
    default: return rt_registers7[at.y];
  }
}
