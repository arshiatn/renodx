// The self-check of NVIDIA's fast geometry shader (fast_geometry_shader.hpp): every register the vertex shader hands on, a sum each, so that a part that
// is lost or swapped on the way shows.
#include "./soldier_check.hlsli"

float Sum(float4 value) {
  return dot(value, float4(1.0, 1.618034, 2.718282, 3.141593));
}

void main(SoldierCheck input, out float4 first : SV_Target0, out float4 second : SV_Target1, out float4 third : SV_Target2) {
  first = float4(Sum(input.texcoord0), Sum(input.texcoord1), Sum(input.texcoord2), Sum(input.texcoord3));
  second = float4(Sum(float4(input.texcoord4, 0.0)), Sum(input.texcoord5), Sum(input.texcoord6), Sum(input.texcoord7));
  third = float4(Sum(float4(input.texcoord8, 0.0)), Sum(float4(input.texcoord9, input.position.xy)), input.position2 + input.position.z, Sum(input.position1));
}
