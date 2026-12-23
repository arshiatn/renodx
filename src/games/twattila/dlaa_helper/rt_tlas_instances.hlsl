/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The TLAS's instance descs from this frame's eye (dlaa_helper/rt_d3d12.hpp, right before the TLAS's build): each one copied, its
// translation less the camera's place, one float32 subtraction [NV: NRD-Sample's camera-relative instances, GetRelative
// (NRDSample.cpp), there on the CPU]. On the GPU [NV: descs written by a compute shader, dx12_forest_ray_tracing and dxvk-remix's
// point_instancer_culling]: most of ours are written there (rt_place.cs_6_5.hlsl), the CPU never has their rows.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_tlas_instances.h -Vn RT_TLAS_INSTANCES.

// D3D12_RAYTRACING_INSTANCE_DESC, as bits.
struct Instance {
  uint4 rows[3];
  uint4 rest;
};
StructuredBuffer<Instance> placed : register(t8);
RWStructuredBuffer<Instance> from_eye : register(u0, space1);

cbuffer Dispatch : register(b1) {
  float3 eye;
  uint instance_count;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint index = id.x + id.y * (65535u * 64u);  // rows of 65535 groups (D3D12's most along x)
  if (index >= instance_count) return;
  Instance instance = placed[index];
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) instance.rows[axis].w = asuint(asfloat(instance.rows[axis].w) - eye[axis]);
  from_eye[index] = instance;
}
