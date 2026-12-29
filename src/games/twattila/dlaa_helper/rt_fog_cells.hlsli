/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Real torches for the fog march (rt_fog_march.hlsl) and for the smoke's store of light (rt_smoke_light.hlsl): cells of space in the camera's
// view, each with one torch picked for the air in it, its weight and whether the cell sees it, renewed each frame by four passes (rt_fog_cells.hlsl) in the form of RTX Remix's volume resampling
// [NV: dxvk-remix a437ee8 rtx_global_volumetrics.cpp:560-860 the passes and their order, :202-208 the cells' size; the picks: Ouyang et al.
// 2021, "ReSTIR GI", Lin et al. 2021, "Fast Volume Rendering with Spatiotemporal Reservoir Resampling"]. Written from the method, no
// text of hers. After rt_scene.hlsli (PATH_REGIR: the torches' whole list) and rt_camera.hlsli.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FOG_CELLS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FOG_CELLS_HLSLI_
#include "./rt_light_point.hlsli"
#include "./rt_smoke_light.hlsli"

#if !defined(FOG_CELLS_READ)  // the smoke's store reads the picks alone and has its own words, `fog_cells` among them
cbuffer FogMarchPass : register(b1) {  // rt_d3d12.hpp RecordFogMarch, 8 words, the same for the four passes and the march
  uint2 march_size;        // texels across and down: (render size + 1) / 2
  uint march_bits;         // 1 the march's history holds, 2 torches asked, 4 they are real ones, 8 the cells' last picks hold
  float units_per_metre;
  float2 torch_grid_eye;   // the eye from the torch grid's first corner (rt_torch_grid.hlsli; the game's own torches)
  float march_far;         // view depth where a sky ray ends
  uint march_unused;
};
cbuffer FogMarchLast : register(b2) {
  float4 march_last_rows[3];  // rows 0, 1 and 3 of the last march's camera, for places from this frame's eye
  uint2 fog_cells;            // cells across and down (0: none)
  float fog_cells_near;       // the camera's near plane, this frame's and the last march's
  float fog_cells_last_near;
  float3 march_last_eye;      // the last march's camera, from this frame's eye
};
#endif
// Set 0: what the frame's own passes write, set 1: its final picks, which the march and the next frame read. The keys: each cell's torch
// and whether it is seen, so that no pass reads another cell of what it writes (the same picks in every run).
RWBuffer<uint4> fog_picks[2] : register(u7, space4);
RWBuffer<uint> fog_keys[2] : register(u9, space4);

static const uint FOG_CELL_SLICES = 128u;     // [NV: rtx_global_volumetrics.h restirFroxelDepthSlices]
static const float FOG_CELL_RANGE = 2000.f;   // units behind the near plane [OURS OP-169: a town and its fog; hers is a game's setting, 20 m as it ships]
static const float FOG_CELL_GUARD = 1.1f;     // the cells' camera is so much wider than the picture's [NV: rtx_global_volumetrics.cpp:847-849]
static const uint FOG_NO_TORCH = 0xFFFFu;
static const uint FOG_NO_KEY = 0xFFFFFFFFu;
static const uint DIM_FOG_CELL = 54u << 12;        // n: 0 to 2 the cell's point, 3 the start, 4 + 3 k and 5 + 3 k candidate k's point of the lamp, 6 + 3 k its taking
static const uint DIM_FOG_CELL_REUSE = 55u << 12;  // n: 0 last frame's taking, 1 + 4 j to 3 + 4 j the neighbour j, 4 + 4 j its taking, 40 the frame's shuffle

uint3 FogCells() { return uint3(fog_cells, FOG_CELL_SLICES); }
uint FogCellIndex(uint3 cell) { return (cell.z * fog_cells.y + cell.y) * fog_cells.x + cell.x; }

// Rows 0 and 1 of the cells' camera: the picture's without its jitter (rt_camera.hlsli UnshearedScreen's), the guard band round it.
void FogCellRows(float4 row_x, float4 row_y, float4 row_w, out float4 right, out float4 up) {
  const float3 forward = row_w.xyz;
  right = (row_x - (dot(row_x.xyz, forward) / dot(forward, forward)) * row_w) / FOG_CELL_GUARD;
  up = (row_y - (dot(row_y.xyz, forward) / dot(forward, forward)) * row_w) / FOG_CELL_GUARD;
}

struct FogPick {
  uint torch;  // its number in the frame's list, FOG_NO_TORCH: none
  uint count;  // how many cells and frames stand behind it
  bool seen;
  float2 uv;      // the point of its lamp (LightPoint's two numbers)
  float weight;   // 1 over its chance; 0: gives nothing
  float target;   // the brightness of its light at the cell's point
};
uint4 PackFogPick(FogPick pick) {
  return uint4(pick.torch | (pick.count << 16u) | (pick.seen ? 0x80000000u : 0u), f32tof16(pick.uv.x) | (f32tof16(pick.uv.y) << 16u), asuint(pick.weight), asuint(pick.target));
}
FogPick UnpackFogPick(uint4 words) {
  FogPick pick;
  pick.torch = words.x & 0xFFFFu;
  pick.count = (words.x >> 16u) & 0x7FFFu;
  pick.seen = (words.x & 0x80000000u) != 0u;
  pick.uv = float2(f16tof32(words.y & 0xFFFFu), f16tof32(words.y >> 16u));
  pick.weight = asfloat(words.z);
  pick.target = asfloat(words.w);
  return pick;
}

// A real torch's light, which falls off with 1 / distance^2 without an end (../torch_falloff.hlsli); none for a lamp too dark.
float3 FogTorchPower(ListedLight torch) {
  const float unit = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  if (!TorchGivesLight(torch.colour * ((unit > 0.f) ? unit : 1.f))) return 0.f;
  return torch.colour * (((torch.kind & LIGHT_LINEAR) != 0u ? TORCH_FIT_LINEAR : TORCH_FIT_SMOOTH) * torch.place.w * torch.place.w);
}
float3 FogLampPoint(ListedLight torch, float3 at, float2 uv) {
  float chance;
  return LightPoint(at, torch.place.xyz, light_size, uv, true, chance);
}
// Its light at a place of the fog, through the fog between them; no direction counts there.
float3 FogLightOn(ListedLight torch, float3 at, float2 uv) {
  const float3 way = torch.place.xyz - at;
  return FogTorchPower(torch) * (TorchFogLeft(true, FogLampPoint(torch, at, uv), at) / max(dot(way, way), 1e-6f));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FOG_CELLS_HLSLI_
