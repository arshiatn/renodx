/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The surface a solid forward draw wrote (surface_export.hpp's two targets), read back [NV: Donut packing.hlsli:28-110, utils.hlsli:109-124
// octToNdirUnorm32].
#ifndef SRC_GAMES_TWATTILA_FORWARD_SURFACE_HLSLI_
#define SRC_GAMES_TWATTILA_FORWARD_SURFACE_HLSLI_

static const uint FORWARD_FACE_MARKS = 0xFFFF0000u;  // dxbc.hpp FACE_MARKS: from here on no normal

struct ForwardSurface {
  float depth;            // the draw's own; 0: nothing drawn here
  float3 normal;          // world
  float3 triangle_normal;  // toward the camera; 0: not known (no view rows at its draw), or a card turned to the camera
  float3 albedo;          // diffuse colour
  float3 specular;        // specular colour
  float roughness;        // the game's, 1 - gloss
  float reflectance;
  float fog_share;        // of the light, what the fog in front lets through
  float alpha;            // how far the game lays it over the scene
};

float3 ForwardOctahedron(uint packed) {
  const float2 folded = float2(packed & 0xFFFFu, packed >> 16) * (2.f / 65534.f) - 1.f;
  float3 normal = float3(folded, 1.f - abs(folded.x) - abs(folded.y));
  const float below = saturate(-normal.z);
  normal.xy += float2((normal.x >= 0.f) ? -below : below, (normal.y >= 0.f) ? -below : below);  // dxc takes no vector here
  return normalize(normal);
}

ForwardSurface UnpackForwardSurface(uint4 material, uint2 drawn) {
  ForwardSurface surface;
  surface.depth = asfloat(drawn.x);
  surface.normal = ForwardOctahedron(material.x);
  surface.triangle_normal = (material.y != 0u && material.y < FORWARD_FACE_MARKS) ? ForwardOctahedron(material.y) : 0.f;
  surface.albedo = float3(uint3(material.z, material.z >> 11, material.z >> 22) & uint3(2047u, 2047u, 1023u)) / float3(2047.f, 2047.f, 1023.f);
  const float4 specular = pow(float4(uint4(material.w, material.w >> 8, material.w >> 16, material.w >> 24) & 255u) / 255.f, 2.2f);
  surface.specular = specular.rgb;
  surface.roughness = specular.a;
  surface.fog_share = float(drawn.y & 0xFFFFu) / 65535.f;
  surface.reflectance = float((drawn.y >> 16) & 255u) / 255.f;
  surface.alpha = float(drawn.y >> 24) / 255.f;
  return surface;
}

#endif  // SRC_GAMES_TWATTILA_FORWARD_SURFACE_HLSLI_
