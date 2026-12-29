/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's water for the rays' scene (rt_water.hpp), behind the game's own vertex shader: each corner's world place as that shader writes it, to
// the bit. Its input is the head of the vertex shaders' output in their registers, as in late_surface.gs_5_0.hlsl:
//   the river's: SV_Position, TEXCOORD0 (xyz the world position);
//   WATER_PLANE, the battle planes' and the campaign's seas' and lakes': SV_Position, TEXCOORD0, TEXCOORD1, TEXCOORD3 (xyz the world position);
//   WATER_SEA, the battle sea's: SV_Position, COLOR0, TEXCOORD1 (xyz the world position).
// CMake's shader rule takes no gs_ target: after a change run from the repository's root
// bin\fxc.exe src\games\twattila\rt_water.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /Vn __rt_water_river_gs /Fh src\games\twattila\rt_water_river_gs.h
// bin\fxc.exe src\games\twattila\rt_water.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /D WATER_PLANE=1 /Vn __rt_water_plane_gs /Fh src\games\twattila\rt_water_plane_gs.h
// bin\fxc.exe src\games\twattila\rt_water.gs_5_0.hlsl -T gs_5_0 -E main /O3 /Qstrip_reflect /nologo /D WATER_SEA=1 /Vn __rt_water_sea_gs /Fh src\games\twattila\rt_water_sea_gs.h
struct Drawn {
  float4 position : SV_Position;
#if defined(WATER_PLANE)
  float4 wave_0 : TEXCOORD0;
  float4 wave_1 : TEXCOORD1;
  float4 world : TEXCOORD3;
#elif defined(WATER_SEA)
  float3 colour : COLOR0;
  float4 world : TEXCOORD1;
#else
  float4 world : TEXCOORD0;
#endif
};

struct Corner {
  float4 world : RT_WORLD;
};

[maxvertexcount(3)]
void main(triangle Drawn drawn[3], inout TriangleStream<Corner> stream)
{
  for (uint index = 0; index < 3; ++index) {
    Corner corner;
    corner.world = float4(drawn[index].world.xyz, 1.f);
    stream.Append(corner);
  }
}
