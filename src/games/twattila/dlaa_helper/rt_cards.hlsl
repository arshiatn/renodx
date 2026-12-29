/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The flat far soldiers' instances (dlaa_helper/rt_d3d12.hpp, behind rt_tlas_instances' in the same list): a box a card, whose shader test
// turns the card in it to each ray (rt_scene.hlsli CardMet) [NV: RTX Remix's upright billboards as procedural boxes, the method alone:
// rtx_instance_manager.cpp, rtx_accel_manager.cpp]. One dispatch a capture that dlaa_bridge.h RT_STANDING_CARDS marks: six corners a card,
// A (-, -), B (-, +), C (+, +), A, C, D (+, -), which the capture turned to the sun; bit 0 of a corner's x: a fallen man; D's fourth number:
// how he stands to the sun and how deep he is (RT_STANDING_CARDS). The box's z is where he looks, so that a ray's own side of him picks its picture;
// it is as large as his widest one needs.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_cards.h -Vn RT_CARDS.

#include "../rt_capture_imposter_picture.hlsli"

// D3D12_RAYTRACING_INSTANCE_DESC, as bits.
struct Instance {
  uint4 rows[3];
  uint4 rest;
};
ByteAddressBuffer vertex_positions : register(t7);  // 16 bytes a corner
RWStructuredBuffer<Instance> instances : register(u0, space1);

cbuffer Dispatch : register(b1) {
  uint first_vertex;
  uint card_count;
  uint record;
  uint first_instance;
  uint2 box;  // the box's BLAS address
};
cbuffer Places : register(b2) {
  float3 eye;  // what the level's places are taken from (0: the map's origin)
};

static const uint SOLID_INSTANCE = 0x01u;  // rt_scene.hlsli SOLIDS
// Why a card has no box: in InstanceID's place, for who reads the list. The level takes no instance without a BLAS [REF: DXR spec,
// D3D12_RAYTRACING_INSTANCE_DESC, AccelerationStructure 0].
static const uint NOT_FINITE = 1u;  // rt_scene_data.hlsli's left-out triangles
static const uint NO_SIZE = 2u;
static const uint FALLEN = 3u;  // he lies beside his place: he keeps the sun's card alone
static const uint NOT_LEVEL = 4u;

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= card_count) return;
  const uint first = first_vertex + id.x * 6u;
  const float3 a = asfloat(vertex_positions.Load3(first * 16u));
  const float3 b = asfloat(vertex_positions.Load3((first + 1u) * 16u));
  const float3 c = asfloat(vertex_positions.Load3((first + 2u) * 16u));
  const float width = distance(b, c);
  const float height = distance(a, b);
  uint left_out = 0u;
  if (!all(isfinite(a)) || !all(isfinite(b)) || !all(isfinite(c))) {
    left_out = NOT_FINITE;
  } else if (!(width > 0.f) || !(height > 0.f)) {
    left_out = NO_SIZE;
#if !defined(CONTROL_CARDS_FALLEN_TOO)  // tests only
  } else if ((asuint(a.x) & 1u) != 0u) {
    left_out = FALLEN;
#endif
  } else if (abs(c.y - b.y) > 0.01f * width) {
    left_out = NOT_LEVEL;
  }
  Instance instance = (Instance)0;
  if (left_out != 0u) {
    instance.rest = uint4(left_out, id.x, 0u, 0u);
    instances[first_instance + id.x] = instance;
    return;
  }
  const float3 middle = 0.5f * (a + c);
  // [REF: the game's own vertex shader: side = (-w.z, 0, w.x), w the way to who sees the card], here the sun; from there back by the turn between
  // the two (its first picture begins an eighth of a circle's half before where he looks).
  const float2 toward_sun = normalize(float2(c.z - b.z, b.x - c.x));
  const uint card_word = vertex_positions.Load(((first + 5u) * 16u) + 12u);
  const float angle = ((float((card_word >> 16) & 0x1FFFu) + 0.5f) / 8192.f - 0.0625f) * 6.28318531f;
  const float2 ahead = float2(toward_sun.x * cos(angle) - toward_sun.y * sin(angle), toward_sun.y * cos(angle) + toward_sun.x * sin(angle));
  const float deeper = f16tof32(card_word);
  const float half_width = 0.5f * width / RtSpriteWidth((card_word >> 26) & 7u, deeper) * RtSpriteBox(deeper);
  const float half_height = 0.5f * height;
#if defined(MUTANT_CARDS_EYE_TWICE)
  const float3 place = middle - 2.f * eye;  // tests only
#else
  const float3 place = middle - eye;
#endif
  const float2 right = float2(ahead.y, -ahead.x) * half_width;
  instance.rows[0] = asuint(float4(right.x, 0.f, -right.y, place.x));
  instance.rows[1] = asuint(float4(0.f, half_height, 0.f, place.y));
  instance.rows[2] = asuint(float4(right.y, 0.f, right.x, place.z));
  instance.rest = uint4(record | (SOLID_INSTANCE << 24), id.x, box);  // no flags: its picture is asked
  instances[first_instance + id.x] = instance;
}
