/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A late surface's own triangle normal (late_light.hpp's surface draw), behind the game's vertex shader: the cross product of the
// triangle's edges, as NVIDIA's rasterised first surface takes it (RTXDI FullSample RasterizedGBuffer.hlsl:141, by
// SV_PrimitiveID; SceneGeometry.hlsli:131-135) and her rays at their hit (Remix surface_interaction.slangh:410-426, turned to the
// viewer there too). [OURS] the corners come from the geometry stage: they stand in the game's own vertex buffers, before its own
// vertex shader. Not by ddx / ddy, NVIDIA's workaround for Vulkan (RasterizedGBuffer.hlsl:39, :146-148): float32 positions 1500 m
// from the origin step by 0.12 mm, and 37.6 % of the pixels nearer than 15 m were over 0.1 degree off.
// Its input is the head of the game's vertex shaders' output, in their registers:
//   the river's (07E1944B, BD34B0B5): SV_Position, TEXCOORD0 (xyz the world position);
//   LATE_PLANE, the plane's (AFFFF9EC, 50CBD3EA): SV_Position, TEXCOORD0, TEXCOORD1, TEXCOORD3 (xyz the world position);
//   LATE_SEA, the battle sea's (AB20418F, The Dawnless Days' F80C6EEE): SV_Position, COLOR0, TEXCOORD1 (xyz the world position).
// CMake's shader rule takes no gs_ target: after a change run from the repository's root
// bin\fxc.exe src\games\twattila\late_surface.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /Vn __late_surface_river_gs /Fh src\games\twattila\late_surface_river_gs.h
// bin\fxc.exe src\games\twattila\late_surface.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /D LATE_PLANE=1 /Vn __late_surface_plane_gs /Fh src\games\twattila\late_surface_plane_gs.h
// bin\fxc.exe src\games\twattila\late_surface.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /D LATE_SEA=1 /Vn __late_surface_sea_gs /Fh src\games\twattila\late_surface_sea_gs.h
struct Drawn {
  float4 position : SV_Position;
#if defined(LATE_PLANE)
  float4 wave_0 : TEXCOORD0;
  float4 wave_1 : TEXCOORD1;
  float4 world : TEXCOORD3;
#elif defined(LATE_SEA)
  float3 colour : COLOR0;
  float4 world : TEXCOORD1;
#else
  float4 world : TEXCOORD0;
#endif
};

struct Surface {
  float4 position : SV_Position;  // untouched: the depth test asks for the game's own depth
  nointerpolation float3 normal : NORMAL;
  nointerpolation float3 vertex : TEXCOORD0;  // the triangle's first, world
};

[maxvertexcount(3)]
void main(triangle Drawn drawn[3], inout TriangleStream<Surface> stream)
{
  const float3 across = cross(drawn[1].world.xyz - drawn[0].world.xyz, drawn[2].world.xyz - drawn[0].world.xyz);
  const float area = length(across);
  if (area == 0.f) return;
  for (uint index = 0; index < 3; ++index) {
    Surface surface;
    surface.position = drawn[index].position;
    surface.normal = across / area;
    surface.vertex = drawn[0].world.xyz;
    stream.Append(surface);
  }
}
