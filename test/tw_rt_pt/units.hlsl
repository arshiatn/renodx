// The ReSTIR PT module's shared functions (rt_pt_common.hlsli) over the test's inputs, one unit a build (tests.cpp).
#if defined(UNIT_OWN_MOTION)
#define FADE_NUMBER_KEPT  // as rt_rtxdi_pt_bridge.hlsli, which comes behind the scene here
#endif
#include "../../src/games/twattila/dlaa_helper/rt_pt_common.hlsli"
#if defined(UNIT_IDENTITY) || defined(UNIT_ERROR_SCALE)
#include "../../src/games/twattila/dlaa_helper/rt_pt_identity.hlsli"
#endif
#if defined(UNIT_OWN_MOTION)
#define PT_LAST_NUMBERS
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#endif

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
  const float reverse = float(255u - id.x) / 255.f;
  material.specular_f0 = PtLinearF0(float3(reverse, value, reverse));  // the guide's own codes
  material.roughness = value;
  const RAB_Material copy = PtUnpackMaterial(PtPackMaterial(material));
  result.x = (all(asuint(copy.diffuse_albedo) == asuint(float3(value, reverse, value)))
              && all(asuint(copy.specular_f0) == asuint(PtLinearF0(float3(reverse, value, reverse)))) && asuint(copy.roughness) == asuint(value))
                 ? 1u
                 : 0u;
#elif defined(UNIT_MOTION)
  const float3 position = unit_inputs[id.x].xyz;
  const uint2 pixel = uint2(unit_inputs[id.x + 4096u].xy);
  result = asuint(float4(PtMotion(pixel, position, ClipOf(position, view_projection).w), 0.f));
#elif defined(UNIT_OWN_MOTION)
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = unit_inputs[id.x].xyz;
  const uint2 pixel = uint2(unit_inputs[id.x + 4096u].xy);
  result = asuint(float4(PtMotion(pixel, surface.position, ClipOf(surface.position, view_projection).w), SurfaceMoved(pixel, surface) ? 1.f : 0.f));
#elif defined(UNIT_IDENTITY)
  // Three rows a case (tests.cpp IdentityCase): the path; the footprint tests; the geometry.
  const float4 path = unit_inputs[id.x * 3u];       // 0 plain, 1 a segment, 2 the sky, 3 a bound of 1e-4 for both, 4 of (1e-4, 2e-4); the Jacobian; hard
  const float4 tests = unit_inputs[id.x * 3u + 1u];  // the ratios; 1, 2, 4 for V1, V2, V4 live
  const float4 at = unit_inputs[id.x * 3u + 2u];     // the segment, the receiver's and the vertex's cosine; the error scale
  IdentityBound bound = {IDENTITY_PLAIN, IDENTITY_PLAIN};
  if (path.x == 1.f) bound = IdentitySegmentBound(at.x, at.y, at.z, at.w, at.w);
  if (path.x == 2.f) bound = IdentitySkyBound(at.y);
  if (path.x >= 3.f) {
    bound.target = 1.0e-4f;
    bound.jacobian = (path.x == 4.f) ? 2.0e-4f : 1.0e-4f;
  }
  const uint live = (uint)tests.w;
  result = asuint(float4(bound.target, bound.jacobian,
                         IdentityZeroReason(path.y, tests.xyz, bool3((live & 1u) != 0u, (live & 2u) != 0u, (live & 4u) != 0u), path.z != 0.f, at.y, at.z, bound), 0.f));
#elif defined(UNIT_ERROR_SCALE)
  // Seven rows a case: the point, the three corners, the instance's 3 x 3 part.
  const uint row = id.x * 7u;
  result.x = asuint(IdentityErrorScale(unit_inputs[row].xyz, unit_inputs[row + 1u].xyz, unit_inputs[row + 2u].xyz, unit_inputs[row + 3u].xyz,
                                       float3x3(unit_inputs[row + 4u].xyz, unit_inputs[row + 5u].xyz, unit_inputs[row + 6u].xyz)));
#endif
  unit_outputs[id.x] = result;
}
