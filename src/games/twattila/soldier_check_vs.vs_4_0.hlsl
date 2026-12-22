// The self-check of NVIDIA's fast geometry shader (fast_geometry_shader.hpp): 1,024 triangles over a 64 x 64 target, 8 instances of 128, neighbours
// sharing their corners as a mesh's do.
#include "./soldier_check.hlsli"

static const uint COLUMNS = 65;  // CHECK_TRIANGLES / 2 + 1

SoldierCheck main(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
  // Vertices 0 to 64: the upper edge of the instance's band; 65 to 129: the lower one.
  uint lower = vertex / COLUMNS;
  uint column = vertex % COLUMNS;
  float4 value = float4(vertex, instance, column, lower);
  SoldierCheck output;
  output.position = float4(column / 32.0 - 1.0, 1.0 - (instance + lower) * 0.25, 0.5, 1.0);
  output.texcoord0 = value + 1.0;
  output.texcoord1 = value + 2.0;
  output.texcoord2 = value + 3.0;
  output.texcoord3 = value + 4.0;
  output.texcoord4 = value.xyz + 5.0;
  output.texcoord5 = value + 6.0;
  output.texcoord6 = value + 7.0;
  output.texcoord7 = value + 8.0;
  output.texcoord8 = value.xyz + 9.0;
  output.texcoord9 = value.xy + 10.0;
  output.position2 = vertex + instance;
  output.position1 = value + 11.0;
  return output;
}
