// The self-check of NVIDIA's fast geometry shader (fast_geometry_shader.hpp): 64 triangles over a 64 x 64 target, 8 instances of 8, neighbours
// sharing their corners as a mesh's do. The outputs are the soldiers' vertex shaders' (weighted_skin 0x5F9CD405 and the seven others: names, types,
// registers), so that dxbc.hpp makes the same geometry shader behind it as behind theirs.
struct Output {
  float4 position : SV_Position;
  float4 texcoord0 : TEXCOORD0;
  float4 texcoord1 : TEXCOORD1;
  float4 texcoord2 : TEXCOORD2;
  float4 texcoord3 : TEXCOORD3;
  float3 texcoord4 : TEXCOORD4;
  float4 texcoord5 : TEXCOORD5;
  float4 texcoord6 : TEXCOORD6;
  float4 texcoord7 : TEXCOORD7;
  float3 texcoord8 : TEXCOORD8;
  nointerpolation float2 texcoord9 : TEXCOORD9;  // so that fxc puts the uint beside it into register 10, as in the game's
  uint position2 : POSITION2;
  float4 position1 : POSITION1;
};

Output main(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
  // Vertices 0 to 4: the upper edge of the instance's band; 5 to 9: the lower one.
  uint lower = vertex / 5;
  uint column = vertex % 5;
  float4 value = float4(vertex, instance, column, lower);
  Output output;
  output.position = float4(column * 0.5 - 1.0, 1.0 - (instance + lower) * 0.25, 0.5, 1.0);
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
