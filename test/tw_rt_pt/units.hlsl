// The ReSTIR PT module's shared functions (rt_pt_common.hlsli) over the test's inputs, one unit a build (tests.cpp).
#include "../../src/games/twattila/dlaa_helper/rt_pt_common.hlsli"

StructuredBuffer<float4> unit_inputs : register(t200);
RWStructuredBuffer<uint4> unit_outputs : register(u200);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint4 result = 0u;
#if defined(UNIT_LAYOUT)
  result = g_Const.flags;
#elif defined(UNIT_CLAMP)
  result = uint4(uint2(RAB_ClampSamplePositionIntoView(int2(asint(unit_inputs[id.x].xy)), false)), 0u, 0u);
#elif defined(UNIT_MATERIALS)
  // Four rows a pair: each material's albedo and roughness, its F0.
  RAB_Material materials[2];
  [unroll]
  for (uint side = 0u; side < 2u; ++side) {
    const float4 first = unit_inputs[id.x * 4u + side * 2u];
    materials[side].diffuse_albedo = first.rgb;
    materials[side].roughness = first.a;
    materials[side].specular_f0 = unit_inputs[id.x * 4u + side * 2u + 1u].rgb;
  }
  result.x = RAB_AreMaterialsSimilar(materials[0], materials[1]) ? 1u : 0u;
#elif defined(UNIT_COPY)
  RAB_Material material;
  const float value = float(id.x) / 255.f;
  material.diffuse_albedo = float3(value, 1.f - value, value);
  material.specular_f0 = float3(1.f - value, value, 1.f - value);
  material.roughness = value;
  const RAB_Material copy = PtUnpackMaterial(PtPackMaterial(material));
  const float reverse = float(255u - id.x) / 255.f;
  result.x = (all(asuint(copy.diffuse_albedo) == asuint(float3(value, reverse, value)))
              && all(asuint(copy.specular_f0) == asuint(float3(reverse, value, reverse))) && asuint(copy.roughness) == asuint(value))
                 ? 1u
                 : 0u;
#elif defined(UNIT_MOTION)
  const float3 position = unit_inputs[id.x].xyz;
  const uint2 pixel = uint2(unit_inputs[id.x + 4096u].xy);
  result = asuint(float4(PtMotion(pixel, position, ClipOf(position, view_projection).w), 0.f));
#endif
  unit_outputs[id.x] = result;
}
