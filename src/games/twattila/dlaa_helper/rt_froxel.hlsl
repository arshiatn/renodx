/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch Light in Fog and Smoke's light volume passes (U6f, d_u6f_1216_v3.md section 4; rt_froxel.hlsli), in the trace
// request before rt_fog, one build each (FROXEL_PASS):
//   1 FROXEL_INITIAL      a thread a light cell: 32 candidates, RTXDI's streaming RIS, the initial visibility ray
//   2 FROXEL_TEMPORAL     a thread a light cell: last frame's final reservoir at the reprojected centre, RTXDI's combine
//   6 FROXEL_PAIR         arm PAIR, a thread a light cell: its sample's targets at its paired cells ([P26 §3]'s pre-pass)
//   3 FROXEL_SPATIAL      a thread a light cell: 8 draws in a 0.8-cell ball, RTXDI's combine (arm PAIR: the paired cells,
//                         RTXDI's pairwise MIS)
//   7 FROXEL_DUPLICATION  arm DUP, a thread a light cell: [P26 §5]'s duplication map of the final reservoirs
//   4 FROXEL_INTEGRATE    a thread a cache froxel: one jittered point, its cell's pick shaded through one shadow ray, the
//                         running average
//   5 FROXEL_COLUMN       a thread a cache column: the radial integral of the cache's light, front to back
// RTXDI-Library 3.2's DI reservoir functions (NVIDIA RTX SDKs License, compiled from the unmodified copy build.ps1 finds:
// not part of this file; this software contains source code provided by NVIDIA Corporation) on a 3D neighbourhood, as
// RTXDI ships them [NV: RTXDI; ATN 12-16]: Remix's own resampling kernels are not public (design 1 M1).
// Build (build.ps1, with its RTXDI copy): dxc -T cs_6_5 -D PATH_REGIR -D FROXEL_PASS=<n> -I <RTXDI>\Include; with
// -T cs_6_9 -D OPACITY_MICROMAPS the _omm twins.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"  // LIGHT_PREVIOUS_WORDS / _BYTE, NO_LIGHT
#include "./rt_rtxdi_bridge.hlsli"
#include "./rt_froxel.hlsli"

// The light grid's reservoirs, two buffers of a cell each (rt_d3d12.hpp froxel_reservoirs_): 0 this frame's initial and
// temporal, 1 the final (the spatial pass's; the cache reads it, the next frame's temporal pass too). RTXDI's storage
// header for its pack and unpack (its own buffer functions, unused here, name buffer 0).
RWStructuredBuffer<RTXDI_PackedDIReservoir> froxel_reservoirs[2] : register(u90);
#define RTXDI_LIGHT_RESERVOIR_BUFFER froxel_reservoirs[0]
#include "Rtxdi/DI/ReservoirStorage.hlsli"
// The radiance cache, two sets (FROXEL_PARITY's is written; the other holds the history, read filtered through
// rt_froxel.hlsli's views, then the integral): Remix's storage [NV: rtx_global_volumetrics.cpp:840-845]: luma as L1 SH
// (RGBA16F), CoCg (RG16F), age (R8_UNORM, frames / 255).
RWTexture3D<float4> froxel_y[2] : register(u92);
RWTexture3D<float2> froxel_cocg[2] : register(u94);
RWTexture3D<unorm float> froxel_age[2] : register(u96);
RWTexture2DArray<float3> froxel_array : register(u98);  // the addon's particle array (FROXEL_ARRAY): L0 RGB a froxel
RWStructuredBuffer<float> froxel_pairs : register(u99);  // arm PAIR: a cell's own target, then its sample's at each partner
RWStructuredBuffer<uint> froxel_origins : register(u100);  // arm DUP: each reservoir's sample's first cell and frame, two arrays
RWStructuredBuffer<float> froxel_duplication : register(u101);  // arm DUP: last frame's duplication score a cell
RWTexture3D<float> froxel_sun[2] : register(u102);  // arm F2: the sun's visibility, two sets as the luma's
// Arm PAIR's paired-neighbour cubes (rt_d3d12.hpp FroxelPairing): words 0-7 each cube's first delta, 8-15 its side, then a
// word a cell (dx, dy, dz + 128 in bytes 0-2).
StructuredBuffer<uint> froxel_pairing : register(t24);

static const uint FROXEL_CANDIDATES = 32u;    // [NV: h:110] the initial pass's RIS candidates
static const float FROXEL_HISTORY_CAP = 2.f;  // [NV: h:127] the temporal M cap, in RTXDI's maxHistoryLength x M (AS31)
static const uint FROXEL_NEIGHBOURS = 8u;     // [NV: h:129] the spatial pass's draws (arm PAIR: its cubes)
static const float FROXEL_SPATIAL_RADIUS = 0.8f;  // [NV: h:131] cells
static const float FROXEL_FIREFLY = 1000.f;   // [NV: h:108] the integrate's luminance clamp, in fireflyFiltering's form (common.slangh:37-46)
// [P26 §5] the duplication map's cap: lerp(the default cap, 1, D^0.1) (cminCap 1, alpha 0.1, the paper's).
static const float FROXEL_DUPLICATION_MIN_CAP = 1.f;
static const float FROXEL_DUPLICATION_ALPHA = 0.1f;
static const uint FROXEL_NO_ORIGIN = 0xFFFFFFFFu;
// [NV: spherical_harmonics.slangh:5-6] Remix's SH constants.
static const float SH_C0 = 0.28209479f;
static const float SH_C1 = 0.48860251f;

uint3 LightGridSize() { return uint3(light_width, light_height, light_slices); }
uint CellIndex(uint3 cell) { return (cell.z * light_height + cell.y) * light_width + cell.x; }
RTXDI_DIReservoir LoadReservoir(uint3 cell, uint array) { return RTXDI_UnpackDIReservoir(froxel_reservoirs[array][CellIndex(cell)]); }
void StoreReservoir(uint3 cell, uint array, RTXDI_DIReservoir reservoir) { froxel_reservoirs[array][CellIndex(cell)] = RTXDI_PackDIReservoir(reservoir); }
// Arm DUP's origins: two arrays of a cell each in one buffer, as the reservoirs'.
uint ArrayOffset(uint array) { return array * (light_width * light_height * light_slices); }
// Arm DUP: a reservoir's origin (its sample's initial cell and frame), stored beside it when the arm runs.
uint LoadOrigin(uint3 cell, uint array) { return froxel_origins[CellIndex(cell) + ArrayOffset(array)]; }
void StoreOrigin(uint3 cell, uint array, uint origin) {
  if ((froxel_flags & FROXEL_DUPLICATION) != 0u) froxel_origins[CellIndex(cell) + ArrayOffset(array)] = origin;
}

// A light cell's centre and radius (the largest centre-to-corner distance of its 8 corners, design M2), in the grid camera
// of rows r0, r1, r3 with near face `near`: RTXDI's cell target needs a sphere that bounds the cell. The camera is the
// rows' own, where the clip's x, y and w are 0 (Cramer's rule, as rt_d3d12.hpp PresampleRegir solves the onion's centre),
// so last frame's rows place last frame's cell where last frame's camera saw it [NV: RTXDI evaluates the selected sample
// at the previous surface's own position, TemporalResampling.hlsli:205-211].
void LightCell(uint3 cell, float4 r0, float4 r1, float4 r3, float near, out float3 centre, out float radius) {
  const float3 r1_r3 = cross(r1.xyz, r3.xyz);
  const float3 camera = -((r0.w * r1_r3) + (r1.w * cross(r3.xyz, r0.xyz)) + (r3.w * cross(r0.xyz, r1.xyz))) / dot(r0.xyz, r1_r3);
  const float2 size = float2(light_width, light_height);
  const float2 lo = (float2(cell.xy) / size * float2(2.f, -2.f) + float2(-1.f, 1.f)) * FROXEL_GUARD_BAND;
  const float2 hi = (float2(cell.xy + 1u) / size * float2(2.f, -2.f) + float2(-1.f, 1.f)) * FROXEL_GUARD_BAND;
  const float z0 = SliceZ((float)cell.z, light_slices, near, froxel_range);
  const float z1 = SliceZ((float)cell.z + 1.f, light_slices, near, froxel_range);
  centre = GridPoint(0.5f * (lo + hi), SliceZ((float)cell.z + 0.5f, light_slices, near, froxel_range), camera, r0, r1, r3);
  radius = 0.f;
  [unroll]
  for (uint corner = 0u; corner < 8u; ++corner) {
    const float2 ndc = float2(((corner & 1u) != 0u) ? hi.x : lo.x, ((corner & 2u) != 0u) ? hi.y : lo.y);
    radius = max(radius, distance(GridPoint(ndc, ((corner & 4u) != 0u) ? z1 : z0, camera, r0, r1, r3), centre));
  }
}
// RTXDI's cell target [NV: PresamplingFunctions.hlsli:223, the one RTXDI's ReGIR build uses] for a reservoir's light at a
// cell (0 for an empty reservoir).
float CellTarget(RTXDI_DIReservoir reservoir, float3 centre, float radius) {
  return RTXDI_IsValidDIReservoir(reservoir)
             ? RAB_GetLightTargetPdfForVolume((RAB_LightInfo)RTXDI_GetDIReservoirLightIndex(reservoir), centre, radius)
             : 0.f;
}
// Whether light `light`'s centre is visible from `origin` (kind A, opaque, stopping LIGHT_CLEARANCE before it: the
// initial visibility ray [NV: InitialSampling.hlsli:661-667] and RAY_TRACED's conservative ray).
bool LightVisible(float3 origin, uint light) {
  const float3 to_light = lights[light].xyz - origin;
  const float light_distance = length(to_light);
  if (light_distance <= LIGHT_RAY_FLOOR) return true;
  return !OCCLUDED_KIND_A(origin, to_light / light_distance, light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance), NO_GRASS_SMOKE);
}

// Arm PAIR: light cell `id`'s partner in paired cube `cube` this frame, [P26 §3] in 3D [OURS: P26's reuse textures are
// 2D; rt_d3d12.hpp FroxelPairing makes 2 x 2 x 2-shuffled cubes]: the cell moved into the cube by this frame's offset,
// flips and axis order, its delta moved back (the inverse order: the axes, then the flips), as Falcor's 2D transform
// (PairedNeighborTransform.slang :37-91; rt_path.hlsli ReuseNeighbourTexel). The pairing is mutual: a cell is its
// partner's partner. A partner past the grid's edge is dropped by the caller (Falcor's bounds test, :143).
int3 PairedCell(uint3 id, uint cube) {
  const uint4 transform = Pcg4d(uint4(0u, 0u, frame, DIM_FROXEL_PAIR));
  const uint size = froxel_pairing[8u + cube];
  uint3 at = (id + uint3(transform.x & 0x3FFu, (transform.x >> 10) & 0x3FFu, (transform.x >> 20) & 0x3FFu)) % size;
  const bool3 flip = bool3((transform.y & 1u) != 0u, (transform.y & 2u) != 0u, (transform.y & 4u) != 0u);
  at = select(flip, size - 1u - at, at);
  // The axis order (one of 6): the cube's axis i is the cell's axis order[i].
  const uint permutation = transform.z % 6u;
  const uint3 order = (permutation == 0u) ? uint3(0u, 1u, 2u) : (permutation == 1u) ? uint3(0u, 2u, 1u) : (permutation == 2u) ? uint3(1u, 0u, 2u)
                    : (permutation == 3u) ? uint3(1u, 2u, 0u) : (permutation == 4u) ? uint3(2u, 0u, 1u) : uint3(2u, 1u, 0u);
  const uint3 in_cube = uint3(at[order.x], at[order.y], at[order.z]);
  const uint packed = froxel_pairing[froxel_pairing[cube] + (in_cube.z * size + in_cube.y) * size + in_cube.x];
  const int3 cube_delta = int3(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu) - 128;
  int3 delta = 0;
  delta[order.x] = cube_delta.x;
  delta[order.y] = cube_delta.y;
  delta[order.z] = cube_delta.z;
  return int3(id) + select(flip, -delta, delta);
}
bool InGrid(int3 cell) { return all(cell >= 0) && all(cell < int3(LightGridSize())); }

#if FROXEL_PASS == 1
// [NV: InitialSampling.hlsli RTXDI_SampleLocalLights / RTXDI_SampleLightsForSurface] a cell's 32 candidates by RTXDI's
// cell target; from its ReGIR cell [NV: RTXDI ReGIR_RIS, the onion rt_d3d12.hpp presamples at this request] or, in the
// pool arm, uniform over every light [NV: ReSTIRDI.cpp:45 Uniform; Remix h:111's pool]; M 1; the pick's visibility from
// the cell's centre (enableInitialVisibility, ReSTIRDI.cpp:43; off in arm IV0): occluded, the sample dropped, M kept.
[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= LightGridSize())) return;
  float3 centre;
  float radius;
  LightCell(id, FroxelRow(0u), FroxelRow(1u), FroxelRow(3u), froxel_near, centre, radius);
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.x, id.y + id.z * light_height, frame, DIM_FROXEL_INITIAL));
  const uint count = min(light_count, 128u);
  RTXDI_DIReservoir state = RTXDI_EmptyDIReservoir();
  if (count != 0u) {
    if ((froxel_flags & FROXEL_POOL) == 0u) {
      const RAB_Surface at = {centre, float3(0.f, 1.f, 0.f)};
      const RTXDI_LocalLightSelectionContext cell =
          RTXDI_InitializeLocalLightSelectionContextReGIRRIS(rng, RegirLights(), (RTXDI_RISBufferSegmentParameters)0, regir, at);
      [loop]
      for (uint candidate = 0u; candidate < FROXEL_CANDIDATES; ++candidate) {
        RAB_LightInfo light;
        uint index;
        float inverse_pdf;
        RTXDI_SelectNextLocalLight(cell, RTXDI_GetNextRandom(rng), light, index, inverse_pdf);
        const float target = (inverse_pdf > 0.f) ? RAB_GetLightTargetPdfForVolume(light, centre, radius) : 0.f;
        RTXDI_StreamSample(state, index, 0.f, RTXDI_GetNextRandom(rng), target, inverse_pdf);
      }
    } else {
      [loop]
      for (uint candidate = 0u; candidate < FROXEL_CANDIDATES; ++candidate) {
        const uint index = min((uint)(RTXDI_GetNextRandom(rng) * (float)count), count - 1u);
        RTXDI_StreamSample(state, index, 0.f, RTXDI_GetNextRandom(rng), RAB_GetLightTargetPdfForVolume((RAB_LightInfo)index, centre, radius),
                           (float)count);
      }
    }
    RTXDI_FinalizeResampling(state, 1.f, (float)FROXEL_CANDIDATES);
    state.M = 1.f;
    if ((froxel_flags & FROXEL_NO_INITIAL_VISIBILITY) == 0u && RTXDI_IsValidDIReservoir(state)
        && !LightVisible(centre, RTXDI_GetDIReservoirLightIndex(state))) {
      RTXDI_StoreVisibilityInDIReservoir(state, 0.f, true);
    }
  }
  StoreReservoir(id, 0u, state);
  // Arm DUP: a new sample's origin, this cell and frame (9 bits: a sample lives a few frames under cap 2).
  StoreOrigin(id, 0u, RTXDI_IsValidDIReservoir(state) ? (CellIndex(id) | ((frame & 0x1FFu) << 23)) : FROXEL_NO_ORIGIN);
}
#endif

#if FROXEL_PASS == 2
// The last trace's light `previous`'s index in this trace's list (0xFFFFFFFF: gone): the group's map from b4's
// light_previous, as rt_di_surface.hlsli DiCurrentLight's [NV: RtxdiApplicationBridge.md:139 RAB_TranslateLightIndex].
groupshared uint froxel_current_of[128];

// [NV: TemporalResampling.hlsli RTXDI_DITemporalResampling] the cell's centre in last frame's grid (Remix: the froxel
// centre reprojected with the previous camera, valid inside (0, 1)^3, froxel.slangh:207-255), its final reservoir
// there, M capped at 2 x M (h:127; tp:42), the light translated through light_previous, combined; RTXDI's Basic
// normalization (ReSTIRDI.cpp:57), RAY_TRACED in arm RT (tp:213-221); off without history (a cut). Arm DUP: the cap
// lerp(2, 1, D^0.1) with D last frame's duplication score at the previous cell [P26 §5 (2), (3)].
[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  froxel_current_of[index] = 0xFFFFFFFFu;
  froxel_current_of[index + 64u] = 0xFFFFFFFFu;
  GroupMemoryBarrierWithGroupSync();
  const uint count = min(light_count, 128u);
  [unroll]
  for (uint pair = 0u; pair < 2u; ++pair) {
    const uint light = index + (pair * 64u);
    if (light >= count) continue;
    LIGHT_PREVIOUS_WORDS(light, words, lane)
    const uint previous = LIGHT_PREVIOUS_BYTE(light, words, lane);
    if (previous != NO_LIGHT) InterlockedMin(froxel_current_of[previous], light);
  }
  GroupMemoryBarrierWithGroupSync();
  if (any(id >= LightGridSize()) || (froxel_flags & FROXEL_HISTORY) == 0u) return;
  float3 centre;
  float radius;
  LightCell(id, FroxelRow(0u), FroxelRow(1u), FroxelRow(3u), froxel_near, centre, radius);
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.x, id.y + id.z * light_height, frame, DIM_FROXEL_TEMPORAL));
  const RTXDI_DIReservoir current = LoadReservoir(id, 0u);
  int selected_previous_id = -1;
  if (RTXDI_IsValidDIReservoir(current)) {
    const uint light = RTXDI_GetDIReservoirLightIndex(current);
    LIGHT_PREVIOUS_WORDS(light, words, lane)
    const uint previous = LIGHT_PREVIOUS_BYTE(light, words, lane);
    selected_previous_id = (previous != NO_LIGHT) ? (int)previous : -1;
  }
  RTXDI_DIReservoir state = RTXDI_EmptyDIReservoir();
  RTXDI_CombineDIReservoirs(state, current, 0.5f, current.targetPdf);
  uint origin = LoadOrigin(id, 0u);
  // The centre in last frame's light grid (its camera, its near face; the same slices and range: an arm or size change
  // resets).
  const float4 clip = float4(dot(float4(centre, 1.f), froxel_previous[0]), dot(float4(centre, 1.f), froxel_previous[1]),
                             dot(float4(centre, 1.f), froxel_previous[2]), dot(float4(centre, 1.f), froxel_previous[3]));
  const float2 ndc = clip.xy / clip.w / FROXEL_GUARD_BAND;
  const float3 uvw = float3(ndc * float2(0.5f, -0.5f) + 0.5f,
                            SliceOf(clip.w, light_slices, froxel_previous_near, froxel_range) / (float)light_slices);
  const bool found = clip.w > 0.f && all(uvw > 0.f) && all(uvw < 1.f) && clip.w >= froxel_previous_near;
  bool selected_previous = false;
  float previous_m = 0.f;
  uint3 previous_cell = 0u;
  if (found) {
    previous_cell = min(uint3(uvw * float3(LightGridSize())), LightGridSize() - 1u);
    // RTXDI's history limit (tp:42, min(MaxM, maxHistoryLength x M)); arm DUP's cap in its place [P26 §5 (3)].
    const float cap = ((froxel_flags & FROXEL_DUPLICATION) != 0u)
                          ? lerp(FROXEL_HISTORY_CAP, FROXEL_DUPLICATION_MIN_CAP, pow(saturate(froxel_duplication[CellIndex(previous_cell)]), FROXEL_DUPLICATION_ALPHA))
                          : FROXEL_HISTORY_CAP;
    RTXDI_DIReservoir previous = LoadReservoir(previous_cell, 1u);
    previous.M = min(previous.M, min((float)RTXDI_PackedDIReservoir_MaxM, cap * current.M));
    // RTXDI's history metadata (tp:139-144): the reprojected cell itself (no neighbour search, so spatialDistance gains no
    // offset) and no fallback, so the age goes up by one; RTXDI_CombineDIReservoirs carries it into the state.
    previous.age += 1u;
    const uint original_previous_light = RTXDI_GetDIReservoirLightIndex(previous);
    if (RTXDI_IsValidDIReservoir(previous)) {
      const uint mapped = (original_previous_light < 128u) ? froxel_current_of[original_previous_light] : 0xFFFFFFFFu;
      if (mapped == 0xFFFFFFFFu) {
        previous.weightSum = 0.f;
        previous.lightData = 0u;
      } else {
        previous.lightData = mapped | RTXDI_DIReservoir_LightValidBit;
      }
    }
    previous_m = previous.M;
    if (RTXDI_CombineDIReservoirs(state, previous, RTXDI_GetNextRandom(rng), CellTarget(previous, centre, radius))) {
      selected_previous = true;
      selected_previous_id = (int)original_previous_light;
      origin = LoadOrigin(previous_cell, 1u);
    }
  }
  // Basic (RTXDI's default): the selected light's target at the previous cell (its light this trace's, the same position
  // and reach: DiCurrentLight's rule), not 1 / M.
  float pi = state.targetPdf;
  float pi_sum = state.targetPdf * current.M;
  if (RTXDI_IsValidDIReservoir(state) && selected_previous_id >= 0 && previous_m > 0.f) {
    float3 previous_centre;
    float previous_radius;
    LightCell(previous_cell, froxel_previous[0], froxel_previous[1], froxel_previous[3], froxel_previous_near, previous_centre, previous_radius);
    float temporal_p = CellTarget(state, previous_centre, previous_radius);
    if ((froxel_flags & FROXEL_RAY_TRACED) != 0u && temporal_p > 0.f && !LightVisible(previous_centre, RTXDI_GetDIReservoirLightIndex(state))) {
      temporal_p = 0.f;
    }
    pi = selected_previous ? temporal_p : pi;
    pi_sum += temporal_p * previous_m;
  }
  RTXDI_FinalizeResampling(state, pi, pi_sum);
  StoreReservoir(id, 0u, state);
  StoreOrigin(id, 0u, RTXDI_IsValidDIReservoir(state) ? origin : FROXEL_NO_ORIGIN);
}
#endif

#if FROXEL_PASS == 6
// Arm PAIR's pre-pass [P26 §3, §7: "a pre-pass shifts each path to all paired neighbors, and a second pass performs
// resampling"]: a cell's own target for its sample, then that sample's target at each partner (FROXEL_NEIGHBOURS cubes),
// the shifts RTXDI's pairwise MIS needs (PairwiseStreaming.hlsli:40-55) paid once a pair: its partner reads them back.
[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= LightGridSize()) || (froxel_flags & FROXEL_HISTORY) == 0u) return;
  const float4 r0 = FroxelRow(0u);
  const float4 r1 = FroxelRow(1u);
  const float4 r3 = FroxelRow(3u);
  const RTXDI_DIReservoir own = LoadReservoir(id, 0u);
  float3 centre;
  float radius;
  LightCell(id, r0, r1, r3, froxel_near, centre, radius);
  const uint base = CellIndex(id) * (FROXEL_NEIGHBOURS + 1u);
  froxel_pairs[base] = CellTarget(own, centre, radius);
  [loop]
  for (uint cube = 0u; cube < FROXEL_NEIGHBOURS; ++cube) {
    const int3 partner = PairedCell(id, cube);
    float at_partner = 0.f;
    if (InGrid(partner) && any(partner != int3(id))) {
      LightCell(uint3(partner), r0, r1, r3, froxel_near, centre, radius);
      at_partner = CellTarget(own, centre, radius);
    }
    froxel_pairs[base + 1u + cube] = at_partner;
  }
}
#endif

#if FROXEL_PASS == 3
// [NV: SpatialResampling.hlsli RTXDI_DISpatialResampling] the centre's reservoir and FROXEL_NEIGHBOURS draws uniform in a
// ball of FROXEL_SPATIAL_RADIUS cells around it, rounded to cells, the cell itself, cells outside the grid and repeats
// skipped [OURS: Remix's offsets are not public and RTXDI's buffer is 2D (sp:51); re-drawn each cell and frame], each
// neighbour's reservoir by its light's target at this cell; RTXDI's Basic normalization over the used neighbours
// (ReSTIRDI.cpp:80, sp:279-335), RAY_TRACED in arm RT (sp:306-313); without history the final is the temporal's.
// Arm PAIR: [P26 §3]'s paired neighbours (one partner a cube) with RTXDI's pairwise MIS
// (RTXDI_DISpatialResamplingWithPairwiseMIS, sp:80-157; RTXDI_StreamNeighborWithPairwiseMIS, PairwiseStreaming.hlsli:40-75),
// the four targets from the pre-pass (P26 pairs its shifts with pairwise MIS; Basic's second walk needs the selected
// sample's target at every neighbour, which no pre-pass knows).
[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= LightGridSize())) return;
  const RTXDI_DIReservoir centre_sample = LoadReservoir(id, 0u);
  const uint centre_origin = LoadOrigin(id, 0u);
  if ((froxel_flags & FROXEL_HISTORY) == 0u) {
    StoreReservoir(id, 1u, centre_sample);
    StoreOrigin(id, 1u, centre_origin);
    return;
  }
  uint origin = centre_origin;
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.x, id.y + id.z * light_height, frame, DIM_FROXEL_SPATIAL));
  RTXDI_DIReservoir state = RTXDI_EmptyDIReservoir();
  if ((froxel_flags & FROXEL_PAIRED) != 0u) {
    state.canonicalWeight = 0.f;
    const uint base = CellIndex(id) * (FROXEL_NEIGHBOURS + 1u);
    const float canonical_at_canonical = froxel_pairs[base];
    uint valid = 0u;
    [loop]
    for (uint cube = 0u; cube < FROXEL_NEIGHBOURS; ++cube) {
      const int3 partner = PairedCell(id, cube);
      if (!InGrid(partner) || all(partner == int3(id))) continue;
      const RTXDI_DIReservoir neighbour = LoadReservoir(uint3(partner), 0u);
      ++valid;
      if (neighbour.M <= 0.f) continue;
      const uint partner_base = CellIndex(uint3(partner)) * (FROXEL_NEIGHBOURS + 1u);
      // The partner's sample here (its pre-pass, the same cube: this cell is its partner), this cell's there, each at
      // its own cell.
      const float neighbour_at_canonical = froxel_pairs[partner_base + 1u + cube];
      const float canonical_at_neighbour = froxel_pairs[base + 1u + cube];
      const float neighbour_at_neighbour = froxel_pairs[partner_base];
      const float w0 = RTXDI_PairwiseMisWeight(neighbour_at_neighbour, neighbour_at_canonical, neighbour.M * FROXEL_NEIGHBOURS, centre_sample.M);
      const float w1 = RTXDI_PairwiseMisWeight(canonical_at_neighbour, canonical_at_canonical, neighbour.M * FROXEL_NEIGHBOURS, centre_sample.M);
      const float m = neighbour.M * min(RTXDI_MFactor(neighbour_at_neighbour, neighbour_at_canonical), RTXDI_MFactor(canonical_at_neighbour, canonical_at_canonical));
      state.canonicalWeight += 1.f - w1;
      if (RTXDI_InternalSimpleResample(state, neighbour, RTXDI_GetNextRandom(rng), neighbour_at_canonical, neighbour.weightSum * w0, m)) {
        origin = LoadOrigin(uint3(partner), 0u);
      }
    }
    state.canonicalWeight = (valid == 0u) ? 1.f : state.canonicalWeight;
    // The canonical sample's step (PairwiseStreaming.hlsli:83-91): its stream weight renormalised by canonicalWeight.
    if (RTXDI_InternalSimpleResample(state, centre_sample, RTXDI_GetNextRandom(rng), centre_sample.targetPdf,
                                     centre_sample.weightSum * state.canonicalWeight, centre_sample.M)) {
      origin = centre_origin;
    }
    RTXDI_FinalizeResampling(state, 1.f, (float)max(1u, valid));
  } else {
    float3 centre;
    float radius;
    const float4 r0 = FroxelRow(0u);
    const float4 r1 = FroxelRow(1u);
    const float4 r3 = FroxelRow(3u);
    LightCell(id, r0, r1, r3, froxel_near, centre, radius);
    RTXDI_CombineDIReservoirs(state, centre_sample, 0.5f, centre_sample.targetPdf);
    int3 offsets[FROXEL_NEIGHBOURS];
    uint used = 0u;
    int selected = -1;
    [loop]
    for (uint draw = 0u; draw < FROXEL_NEIGHBOURS; ++draw) {
      // A point uniform in the ball: its radius by the cube root, its direction uniform on the sphere.
      const float reach = FROXEL_SPATIAL_RADIUS * pow(RTXDI_GetNextRandom(rng), 1.f / 3.f);
      const float cos_theta = 1.f - 2.f * RTXDI_GetNextRandom(rng);
      const float phi = 6.2831853f * RTXDI_GetNextRandom(rng);
      const float sin_theta = sqrt(saturate(1.f - cos_theta * cos_theta));
      const int3 offset = int3(round(reach * float3(sin_theta * cos(phi), sin_theta * sin(phi), cos_theta)));
      const int3 neighbour = int3(id) + offset;
      if (all(offset == 0) || !InGrid(neighbour)) continue;
      bool repeat = false;
      for (uint before = 0u; before < used; ++before) repeat = repeat || all(offsets[before] == offset);
      if (repeat) continue;
      offsets[used] = offset;
      const RTXDI_DIReservoir neighbour_sample = LoadReservoir(uint3(neighbour), 0u);
      if (RTXDI_CombineDIReservoirs(state, neighbour_sample, RTXDI_GetNextRandom(rng), CellTarget(neighbour_sample, centre, radius))) {
        selected = (int)used;
        origin = LoadOrigin(uint3(neighbour), 0u);
      }
      ++used;
    }
    if (RTXDI_IsValidDIReservoir(state)) {
      // Basic: the selected light's target at each used neighbour, a second walk (RTXDI loads the neighbour twice, N9).
      float pi = state.targetPdf;
      float pi_sum = state.targetPdf * centre_sample.M;
      [loop]
      for (uint walked = 0u; walked < used; ++walked) {
        const uint3 neighbour = uint3(int3(id) + offsets[walked]);
        float3 neighbour_centre;
        float neighbour_radius;
        LightCell(neighbour, r0, r1, r3, froxel_near, neighbour_centre, neighbour_radius);
        float ps = CellTarget(state, neighbour_centre, neighbour_radius);
        if ((froxel_flags & FROXEL_RAY_TRACED) != 0u && ps > 0.f && !LightVisible(neighbour_centre, RTXDI_GetDIReservoirLightIndex(state))) ps = 0.f;
        pi = (selected == (int)walked) ? ps : pi;
        pi_sum += ps * LoadReservoir(neighbour, 0u).M;
      }
      RTXDI_FinalizeResampling(state, pi, pi_sum);
    }
  }
  StoreReservoir(id, 1u, state);
  StoreOrigin(id, 1u, RTXDI_IsValidDIReservoir(state) ? origin : FROXEL_NO_ORIGIN);
}
#endif

#if FROXEL_PASS == 7
// Arm DUP's map [P26 §5 (1)]: after the frame's final reservoirs, the share of a cell's neighbourhood holding the same
// sample (the same initial candidate: its origin), D in [0, 1]; the next frame's temporal pass reads it at its previous
// cell. [OURS: the neighbourhood: P26 counts its 17 x 17 pixels (/ 288) around a 30-pixel reuse radius; our reuse reaches
// the 26 cells around (0.8 cells), so the 3 x 3 x 3 block (/ 26)]
[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= LightGridSize())) return;
  const uint origin = LoadOrigin(id, 1u);
  uint shared_samples = 0u;
  if (origin != FROXEL_NO_ORIGIN) {
    [loop]
    for (uint other = 0u; other < 27u; ++other) {
      const int3 cell = int3(id) + int3(other % 3u, (other / 3u) % 3u, other / 9u) - 1;
      if (other != 13u && InGrid(cell) && LoadOrigin(uint3(cell), 1u) == origin) ++shared_samples;
    }
  }
  froxel_duplication[CellIndex(id)] = (float)shared_samples / 26.f;
}
#endif

#if FROXEL_PASS == 4
// [NV: volume_integrate.slangh:55-139] a thread a froxel: a point jittered uniformly in froxel coordinates (:95-107), the
// final reservoir of the light cell that holds it, shaded as today's FogLightAt (rt_fog.cs_6_5.hlsl: colour x its
// shader's falloff from the light's centre, one kind A shadow ray stopping LIGHT_CLEARANCE before the light, the smoke's
// SmokeTransmittance with the fog rays' cap 2) times the reservoir's weight, the luminance clamped at FROXEL_FIREFLY;
// Remix's SH storage (spherical_harmonics.slangh addRadiance: luma along the direction toward the light [OURS: Remix's
// integrator is not public; the L1 direction is unread by our readers, AS26], CoCg) blended into the froxel centre's
// history (the previous grid camera, read trilinear and clamped, :80-90) with weight 1 / min(age, N) [OURS: a plain
// capped running mean, ATN 12-16 Q11; Remix's newest weight is not public] (age the history's at the clamped previous
// index [OURS: Remix passes both the filtered uvw and that index to its unpublished integrator]); age 0 on a cut.
// Arm F2 (information): the sun's visibility at the same point (rt_fog's sun ray), averaged the same way.
[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= uint3(froxel_width, froxel_height, froxel_slices))) return;
  const uint parity = ((froxel_flags & FROXEL_PARITY) != 0u) ? 1u : 0u;
  const float3 camera = sun[uint2(1, 0)].xyz;
  const float4 r0 = FroxelRow(0u);
  const float4 r1 = FroxelRow(1u);
  const float4 r3 = FroxelRow(3u);
  const float3 size = float3(froxel_width, froxel_height, froxel_slices);
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.x, id.y + id.z * froxel_height, frame, DIM_FROXEL_SHADE));
  const float3 jitter = float3(RTXDI_GetNextRandom(rng), RTXDI_GetNextRandom(rng), RTXDI_GetNextRandom(rng)) - 0.5f;
  const float3 coordinate = float3(id) + 0.5f + jitter;
  const float2 ndc = coordinate.xy / size.xy * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float z = SliceZ(coordinate.z, froxel_slices, froxel_near, froxel_range);
  const float3 at = GridPoint(ndc, z, camera, r0, r1, r3);
  // The light cell holding the point (the light grid's camera: the guard band; the same slices' rule).
  const float2 cell_ndc = ndc / FROXEL_GUARD_BAND;
  const uint3 cell = min(uint3(float3(cell_ndc * float2(0.5f, -0.5f) + 0.5f, SliceOf(z, light_slices, froxel_near, froxel_range) / (float)light_slices)
                               * float3(LightGridSize())),
                         LightGridSize() - 1u);
  const RTXDI_DIReservoir reservoir = LoadReservoir(cell, 1u);
  float3 radiance = 0.f;
  float3 toward = 0.f;
  if (RTXDI_IsValidDIReservoir(reservoir)) {
    const uint light = RTXDI_GetDIReservoirLightIndex(reservoir);
    const float3 to_light = lights[light].xyz - at;
    const float light_distance = length(to_light);
    toward = to_light / max(light_distance, 1e-6f);
    const float reach = light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance);
    if (light_distance > 1e-3f && light_distance < lights[light].w && !OCCLUDED_KIND_A(at, toward, reach, NO_GRASS_SMOKE)) {
      const float falloff = 1.f - light_distance / max(lights[light].w, 1e-3f);
      radiance = light_colours[light].rgb * ((LightLinear(light) ? falloff : (falloff * falloff)) * RTXDI_GetDIReservoirInvPdf(reservoir)
                                             * SmokeTransmittance(at, toward, reach, 2u));
      const float luminance = Luminance(radiance);
      if (luminance > FROXEL_FIREFLY) radiance *= FROXEL_FIREFLY / luminance;
    }
  }
  // [NV: color.slangh:137-157 rgbToYCoCg; spherical_harmonics.slangh:44-50 evalShBasis, :65-74 addRadiance].
  const float3 ycocg = float3(dot(radiance, float3(0.25f, 0.5f, 0.25f)), dot(radiance, float3(0.5f, 0.f, -0.5f)),
                              dot(radiance, float3(-0.25f, 0.5f, -0.25f)));
  const float4 sample_y = float4(SH_C1 * toward.x, SH_C1 * toward.y, SH_C1 * toward.z, SH_C0) * ycocg.x;
  float sample_sun = 0.f;
  if ((froxel_flags & FROXEL_SUN) != 0u) {
    const float4 toward_sun = sun[uint2(0, 0)];
    sample_sun = (toward_sun.w == 0.f) ? 1.f
                 : (OCCLUDED_KIND_A(at, toward_sun.xyz, FOG_SUN_RANGE, NO_GRASS_SMOKE) ? 0.f : SmokeTransmittance(at, toward_sun.xyz, FOG_SUN_RANGE, 2u));
  }
  // The froxel centre in last frame's grid.
  const float2 centre_ndc = (float2(id.xy) + 0.5f) / size.xy * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 centre = GridPoint(centre_ndc, SliceZ((float)id.z + 0.5f, froxel_slices, froxel_near, froxel_range), camera, r0, r1, r3);
  const float4 clip = float4(dot(float4(centre, 1.f), froxel_previous[0]), dot(float4(centre, 1.f), froxel_previous[1]),
                             dot(float4(centre, 1.f), froxel_previous[2]), dot(float4(centre, 1.f), froxel_previous[3]));
  const float3 uvw = float3((clip.xy / clip.w) * float2(0.5f, -0.5f) + 0.5f,
                            SliceOf(clip.w, froxel_slices, froxel_previous_near, froxel_range) / (float)froxel_slices);
  const bool history = (froxel_flags & FROXEL_HISTORY) != 0u && clip.w > 0.f && all(uvw > 0.f) && all(uvw < 1.f)
                       && clip.w >= froxel_previous_near;
  float4 y = sample_y;
  float2 cocg = ycocg.yz;
  float sun_visibility = sample_sun;
  float age = 1.f;
  if (history) {
    const uint3 previous_index = min(uint3(uvw * size), uint3(size) - 1u);
    age = min(round(froxel_age_read[1u - parity].Load(int4(previous_index, 0)) * 255.f) + 1.f,
              ((froxel_flags & FROXEL_FRAMES_32) != 0u) ? 32.f : 128.f);
    const float weight = 1.f / age;
    y = lerp(froxel_y_read[1u - parity].SampleLevel(froxel_sampler, uvw, 0.f), sample_y, weight);
    cocg = lerp(froxel_cocg_read[1u - parity].SampleLevel(froxel_sampler, uvw, 0.f), ycocg.yz, weight);
    if ((froxel_flags & FROXEL_SUN) != 0u) sun_visibility = lerp(froxel_sun_read[1u - parity].SampleLevel(froxel_sampler, uvw, 0.f), sample_sun, weight);
  }
  // The running means kept at the nearest half [OURS, ATN 12-17 (b) and Q1 (B): rt_scene.hlsli StoredHalf,
  // d_u6f_rtn_1217.md; Remix and SHaRC store plainly]: a typed store rounds toward zero (D3D11.3 3.2.2), and the 1 / 128
  // blend held the mean ~4 % low (rc4). The column's and rt_fog's one-frame stores the same way. The age is a UNORM
  // store: nearest (3.2.3.6).
  froxel_y[parity][id] = StoredHalf(y);
  froxel_cocg[parity][id] = StoredHalf(float4(cocg, 0.f, 0.f)).xy;
  froxel_age[parity][id] = age / 255.f;
  if ((froxel_flags & FROXEL_SUN) != 0u) froxel_sun[parity][id] = StoredHalf(float4(sun_visibility, 0.f, 0.f, 0.f)).x;
  if ((froxel_flags & FROXEL_ARRAY) != 0u) {
    // The L0 decode [NV: spherical_harmonics.slangh:52-63, AS26: yCoCgToRGB(shY.w / SH_C0, CoCg)].
    const float luma = y.w / SH_C0;
    froxel_array[id] = max(float3(luma + cocg.x - cocg.y, luma + cocg.y, luma - cocg.x - cocg.y), 0.f);
  }
}
#endif

#if FROXEL_PASS == 5
// The radial integral a column (design 4.4 step 6) [REF: Hillaire 2015, "Physically Based and Unified Volumetric Rendering
// in Frostbite", SIGGRAPH Advances: the froxels' light integrated front to back once, read with one fetch; OURS: Remix's
// composite is a random march, cmp:442-490, and its core is not public]: texel s of the dead set's luma texture holds
// the integral from the camera to slice s's far face along the column centre's ray, I(s) = I(s - 1) + L0(s) x (its
// slice's view-z length / the ray's cosine to the view axis); the camera-to-near stretch takes slice 0's light [OURS:
// Remix's grid starts at the near plane, fx:92-94; today's integral at the camera, rt_fog.cs_6_5.hlsl:118]. Arm F2: the
// sun's visibility the same way into the dead sun set.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= uint2(froxel_width, froxel_height))) return;
  const uint parity = ((froxel_flags & FROXEL_PARITY) != 0u) ? 1u : 0u;
  const bool sun_volume = (froxel_flags & FROXEL_SUN) != 0u;
  const float3 camera = sun[uint2(1, 0)].xyz;
  const float4 r3 = FroxelRow(3u);
  const float2 ndc = (float2(id.xy) + 0.5f) / float2(froxel_width, froxel_height) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 direction = normalize(NdcDirection(ndc, FroxelRow(0u), FroxelRow(1u), r3));
  // Metres along the ray a metre of view z.
  const float stretch = 1.f / max(dot(direction, r3.xyz), 1e-6f);
  // The integrals are stored over the grid's far face (near + D), one constant for every column, so exact under rt_fog's
  // filtered fetch, which multiplies it back: the texels then stay below the brightest channel the firefly clamp lets
  // through over the ray's cosine (1000 / 0.0722 / 0.75 < 18,500), where light x metres passed RGBA16F's 65,504 at a
  // column mean of ~124 a channel in arm B (530 m at the screen's edge) [OURS: free; fp16's relative precision unchanged].
  const float integral_scale = 1.f / (froxel_near + froxel_range);
  float last = dot(camera, r3.xyz) + r3.w;
  float3 integral = 0.f;
  float sun_integral = 0.f;
  [loop]
  for (uint slice = 0u; slice < froxel_slices; ++slice) {
    const int4 texel = int4(id.xy, slice, 0);
    const float luma = froxel_y_read[parity].Load(texel).w / SH_C0;
    const float2 cocg = froxel_cocg_read[parity].Load(texel);
    const float3 light = max(float3(luma + cocg.x - cocg.y, luma + cocg.y, luma - cocg.x - cocg.y), 0.f);
    const float far = SliceZ((float)slice + 1.f, froxel_slices, froxel_near, froxel_range);
    const float metres = (far - last) * stretch;
    integral += light * metres;
    froxel_y[1u - parity][texel.xyz] = float4(StoredHalf(float4(integral * integral_scale, 0.f)).rgb, 0.f);
    if (sun_volume) {
      sun_integral += froxel_sun_read[parity].Load(texel) * metres;
      froxel_sun[1u - parity][texel.xyz] = StoredHalf(float4(sun_integral * integral_scale, 0.f, 0.f, 0.f)).x;
    }
    last = far;
  }
}
#endif
