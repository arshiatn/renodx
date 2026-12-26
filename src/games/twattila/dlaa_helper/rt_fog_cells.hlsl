/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The four passes of the fog's light cells (rt_fog_cells.hlsli), a thread a cell, in this order:
//   FOG_CELLS_PICK        one torch of up to 32 candidates by its light at the cell's random point, and a ray to it
//   FOG_CELLS_WALK        a pick the cell does not see: the first cell on the way from the torch that sees the same one speaks for it
//   FOG_CELLS_LAST        last frame's final pick joins
//   FOG_CELLS_NEIGHBOURS  eight neighbours' picks join
// Without last frame's picks (a cut, the first frame, a new size) the last two are left out and set 0 is copied into set 1
// [NV: dxvk-remix a437ee8 rtx_global_volumetrics.cpp:604-605].
// Build (build.ps1, as rt_fog_march): dxc -T cs_6_5 -D PATH_REGIR -D FOG_CELLS_<pass>; with -T cs_6_9 -D OPACITY_MICROMAPS its _omm twin.
// Tests: FOG_CELLS_FAIR: no ray in the cell; FOG_CELLS_TRACED: what joins is weighed by who could have picked it, a ray for each.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_fog_cells.hlsli"

static const uint FOG_CANDIDATES = 32u;
static const uint FOG_NEIGHBOURS = 8u;
static const float FOG_NEIGHBOUR_REACH = 0.8f;
static const uint FOG_LAST_COUNT = 2u;  // last frame's pick counts at most so many times this one's

uint2 CellSeed(uint3 cell) { return uint2(cell.x, cell.y + cell.z * fog_cells.y); }

// The random point of `cell` in a frame whose camera has these rows; every pass of the frame has the same one.
float3 CellPoint(uint3 cell, uint of_frame, float3 camera, float4 row_x, float4 row_y, float4 row_w, float near_plane) {
  float4 right, up;
  FogCellRows(row_x, row_y, row_w, right, up);
  const uint2 seed = CellSeed(cell);
  const float3 inside = float3(Random(uint4(seed, of_frame, DIM_FOG_CELL)), Random(uint4(seed, of_frame, DIM_FOG_CELL + 1u)), Random(uint4(seed, of_frame, DIM_FOG_CELL + 2u)));
  return SmokeCellPlace((float3(cell) + inside) / float3(FogCells()), camera, right, up, row_w, near_plane, FOG_CELL_RANGE);
}
float3 CellPointNow(uint3 cell) {
  return CellPoint(cell, frame, sun[uint2(1, 0)].xyz, view_projection[0], view_projection[1], view_projection[3], fog_cells_near);
}

bool SeesLamp(float3 at, float3 lamp) {
  const float3 way = lamp - at;
  const float lamp_distance = length(way);
  return lamp_distance <= LIGHT_RAY_FLOOR || !OCCLUDED_KIND_A(at, way / lamp_distance, VisibilityReach(lamp_distance, SHADE_RAY_OFFSET), NO_GRASS_SMOKE);
}

// The first cell whose pick is the same torch and sees it, from `cell` on the line away from the torch, up to where that line leaves the
// cells' camera.
bool SeenFurtherOn(uint3 cell, uint torch, float3 lamp, uint set) {
  const float3 camera = sun[uint2(1, 0)].xyz;
  const float4 row_w = view_projection[3];
  float4 right, up;
  FogCellRows(view_projection[0], view_projection[1], row_w, right, up);
  const float3 middle = SmokeCellPlace((float3(cell) + 0.5f) / float3(FogCells()), camera, right, up, row_w, fog_cells_near, FOG_CELL_RANGE);
  const float3 away = middle - lamp;
  // Each side as `room + rate x way >= 0`: left, right, bottom, top, near, far.
  const float4 start = float4(middle, 1.f);
  const float3 at = float3(dot(start, right), dot(start, up), dot(start, row_w));
  const float3 rate = float3(dot(away, right.xyz), dot(away, up.xyz), dot(away, row_w.xyz));
  const float far_plane = min(fog_cells_near + FOG_CELL_RANGE, march_far);
  const float rooms[6] = {at.z + at.x, at.z - at.x, at.z + at.y, at.z - at.y, at.z - fog_cells_near, far_plane - at.z};
  const float rates[6] = {rate.z + rate.x, rate.z - rate.x, rate.z + rate.y, rate.z - rate.y, rate.z, -rate.z};
  float way = 1e30f;
  [unroll]
  for (uint side = 0u; side < 6u; ++side) {
    if (rates[side] < 0.f) way = min(way, max(rooms[side], 0.f) / -rates[side]);
  }
  if (way >= 1e30f) return false;
  const int3 size = int3(FogCells());
  const float3 leaves = SmokeCellOf(middle + away * way, right, up, row_w, fog_cells_near, FOG_CELL_RANGE);
  const int3 end = int3(saturate(leaves) * float3(size - 1));
  int3 now = int3(cell);
  const int3 delta = abs(end - now);
  const int3 turn = sign(end - now);
  const int longest = max(delta.x, max(delta.y, delta.z));
  if (longest == 0) return false;
  int3 error = longest / 2;
  [loop]
  for (int look = 0; look <= longest; ++look) {
    if (any(now < 0) || any(now >= size)) return false;
    if (fog_keys[set][FogCellIndex(uint3(now))] == ((torch << 1u) | 1u)) return true;
    error -= delta;
    const bool3 on = error < 0;
    now += select(on, turn, 0);
    error += select(on, longest, 0);
  }
  return false;
}

FogPick NoPick() {
  FogPick pick;
  pick.torch = FOG_NO_TORCH;
  pick.count = 1u;
  pick.seen = false;
  pick.uv = 0.f;
  pick.weight = 0.f;
  pick.target = 0.f;
  return pick;
}

// `other` joins `kept` at the point `at`, both with their counts; `sum`: the weights so far. Returns whether it was taken.
bool Join(inout FogPick kept, inout float sum, FogPick other, float3 at, float random) {
  kept.count = min(kept.count + other.count, 32767u);
  if (other.torch == FOG_NO_TORCH || !(other.weight > 0.f)) return false;
  const float target = Luminance(FogLightOn(ListedLightOf(other.torch, false), at, other.uv));
  const float weight = target * other.weight * (float)other.count;
  if (!(weight > 0.f)) return false;
  sum += weight;
  if (!(sum * random < weight)) return false;
  kept.torch = other.torch;
  kept.seen = other.seen;
  kept.uv = other.uv;
  kept.target = target;
  return true;
}
// Divided by all the counts, whoever could have picked it.
void FinishPick(inout FogPick pick, float sum) {
  pick.weight = (pick.target > 0.f) ? sum / (pick.target * (float)pick.count) : 0.f;
}

#if defined(FOG_CELLS_TRACED)
// What another cell's way of picking gives the torch of `pick` at its point `at`, a hidden one nothing. The cell's own pick needs no ray
// [NV: ResamplingFunctions.slangh:1894-1895, :1986-1987].
float TargetSeen(FogPick pick, float3 at) {
  const ListedLight torch = ListedLightOf(pick.torch, false);
  const float target = Luminance(FogLightOn(torch, at, pick.uv));
  return (target > 0.f && SeesLamp(at, FogLampPoint(torch, at, pick.uv))) ? target : 0.f;
}
#endif

[numthreads(8, 8, 4)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= FogCells())) return;
  const uint index = FogCellIndex(id);
  const uint2 seed = CellSeed(id);
  // A column of cells has the one number, as in RTX Remix [NV: dxvk-remix a437ee8 volume_restir.comp.slang:58-70, noise.slangh:210-215].
  fade_pixel = id.xy;

#if defined(FOG_CELLS_PICK)
  FogPick pick = NoPick();
  const float3 at = CellPointNow(id);
  const uint candidates = min(FOG_CANDIDATES, listed_lights);
  if (candidates != 0u) {
    // Even steps over the whole list, the start and the step with their fractions [NV: ResamplingFunctions.slangh:2059-2093].
    const float first = Random(uint4(seed, frame, DIM_FOG_CELL + 3u)) * (float)listed_lights;
    const float stride = (float)listed_lights / (float)candidates;
    float sum = 0.f;
    [loop]
    for (uint candidate = 0u; candidate < candidates; ++candidate) {
      const uint torch = (uint)(first + (float)candidate * stride) % listed_lights;
      const float2 uv = float2(Random(uint4(seed, frame, DIM_FOG_CELL + 4u + candidate * 3u)), Random(uint4(seed, frame, DIM_FOG_CELL + 5u + candidate * 3u)));
      const float target = Luminance(FogLightOn(ListedLightOf(torch, false), at, uv));
      const float weight = target * (float)listed_lights;
      if (!(weight > 0.f)) continue;
      sum += weight;
      if (sum * Random(uint4(seed, frame, DIM_FOG_CELL + 6u + candidate * 3u)) < weight) {
        pick.torch = torch;
        pick.uv = uv;
        pick.target = target;
      }
    }
    if (pick.torch != FOG_NO_TORCH) {
      pick.weight = sum / (pick.target * (float)candidates);
#if defined(FOG_CELLS_FAIR)
      pick.seen = true;
#else
      pick.seen = SeesLamp(at, FogLampPoint(ListedLightOf(pick.torch, false), at, pick.uv));
#endif
    }
  }
  fog_picks[0][index] = PackFogPick(pick);
  fog_keys[0][index] = (pick.torch == FOG_NO_TORCH) ? FOG_NO_KEY : ((pick.torch << 1u) | (pick.seen ? 1u : 0u));

#elif defined(FOG_CELLS_WALK)
  uint key = fog_keys[0][index];
  if (key != FOG_NO_KEY && (key & 1u) == 0u) {
    FogPick pick = UnpackFogPick(fog_picks[0][index]);
    if (SeenFurtherOn(id, pick.torch, FogLampPoint(ListedLightOf(pick.torch, false), CellPointNow(id), pick.uv), 0u)) {
      pick.seen = true;
      fog_picks[0][index] = PackFogPick(pick);
      key |= 1u;
    }
  }
  fog_keys[1][index] = key;

#elif defined(FOG_CELLS_LAST)
  FogPick pick = UnpackFogPick(fog_picks[0][index]);
  const float3 at = CellPointNow(id);
  if (pick.torch != FOG_NO_TORCH && !pick.seen) {
    if (SeenFurtherOn(id, pick.torch, FogLampPoint(ListedLightOf(pick.torch, false), at, pick.uv), 1u)) {
      pick.seen = true;
    } else {
      pick = NoPick();  // its count of 1 stays
    }
  }
  float sum = pick.target * pick.weight * (float)pick.count;
  // Where the cell's middle was in the last frame's cells, moved by the frame's shuffle of 4 x 4 cells.
  const float3 camera = sun[uint2(1, 0)].xyz;
  const int3 size = int3(FogCells());
  float4 right, up, last_right, last_up;
  FogCellRows(view_projection[0], view_projection[1], view_projection[3], right, up);
  FogCellRows(march_last_rows[0], march_last_rows[1], march_last_rows[2], last_right, last_up);
  const float3 last = SmokeCellOf(SmokeCellPlace((float3(id) + 0.5f) / float3(size), camera, right, up, view_projection[3], fog_cells_near, FOG_CELL_RANGE), last_right, last_up,
                                  march_last_rows[2], fog_cells_last_near, FOG_CELL_RANGE);
  if (all(last > 0.f) && all(last < 1.f)) {
    const uint shuffle = Pcg4d(uint4(0u, 0u, frame, DIM_FOG_CELL_REUSE + 40u)).x;
    const int2 moved = int2(shuffle & 3u, (shuffle >> 2u) & 3u);
    int3 last_cell = int3(last * float3(size));
    last_cell.xy = ((last_cell.xy + moved) ^ 3) - moved;
    last_cell = clamp(last_cell, 0, size - 1);
    FogPick other = UnpackFogPick(fog_picks[1][FogCellIndex(uint3(last_cell))]);
    const uint torch = (other.torch == FOG_NO_TORCH) ? NO_LISTED_LIGHT : OtherListed(other.torch, false);
    if (torch != NO_LISTED_LIGHT && torch < listed_lights && other.seen && other.weight > 0.f) {
      other.torch = torch;
      other.count = min(other.count, FOG_LAST_COUNT * pick.count);
#if defined(FOG_CELLS_TRACED)
      const uint own_count = pick.count;
      const bool taken = Join(pick, sum, other, at, Random(uint4(seed, frame, DIM_FOG_CELL_REUSE)));
      if (pick.torch != FOG_NO_TORCH) {
        const float own = pick.target;
        const float theirs = TargetSeen(pick, CellPoint(uint3(last_cell), frame - 1u, march_last_eye, march_last_rows[0], march_last_rows[1], march_last_rows[2], fog_cells_last_near));
        const float chances = own * (float)own_count + theirs * (float)other.count;
        pick.weight = (pick.target > 0.f && chances > 0.f) ? sum * (taken ? theirs : own) / (chances * pick.target) : 0.f;
      }
      fog_picks[0][index] = PackFogPick(pick);
      return;
#else
      Join(pick, sum, other, at, Random(uint4(seed, frame, DIM_FOG_CELL_REUSE)));
#endif
    }
  }
  FinishPick(pick, sum);
  fog_picks[0][index] = PackFogPick(pick);

#elif defined(FOG_CELLS_NEIGHBOURS)
  FogPick pick = UnpackFogPick(fog_picks[0][index]);
  const float3 at = CellPointNow(id);
  float sum = pick.target * pick.weight * (float)pick.count;
#if defined(FOG_CELLS_TRACED)
  const uint own_count = pick.count;
  uint taken = FOG_NEIGHBOURS;
#endif
  uint3 cells[FOG_NEIGHBOURS];
  [loop]
  for (uint neighbour = 0u; neighbour < FOG_NEIGHBOURS; ++neighbour) {
    const uint lane = DIM_FOG_CELL_REUSE + neighbour * 4u;
    const float3 away = float3(Random(uint4(seed, frame, lane + 1u)), Random(uint4(seed, frame, lane + 2u)), Random(uint4(seed, frame, lane + 3u))) * 2.f - 1.f;
    // Cut, not rounded: the cell itself or the one before it on each axis.
    const uint3 cell = uint3(clamp(int3(float3(id) + away * FOG_NEIGHBOUR_REACH), 0, int3(FogCells()) - 1));
    cells[neighbour] = cell;
    const bool joined = Join(pick, sum, UnpackFogPick(fog_picks[0][FogCellIndex(cell)]), at, Random(uint4(seed, frame, lane + 4u)));
#if defined(FOG_CELLS_TRACED)
    if (joined) taken = neighbour;
#endif
  }
  FinishPick(pick, sum);
#if defined(FOG_CELLS_TRACED)
  if (pick.torch != FOG_NO_TORCH) {
    const float own = pick.target;
    float picker = own;
    float chances = own * (float)own_count;
    [loop]
    for (uint asked = 0u; asked < FOG_NEIGHBOURS; ++asked) {
      const float theirs = TargetSeen(pick, CellPointNow(cells[asked]));
      if (asked == taken) picker = theirs;
      chances += theirs * (float)UnpackFogPick(fog_picks[0][FogCellIndex(cells[asked])]).count;
    }
    pick.weight = (pick.target > 0.f && chances > 0.f) ? sum * picker / (chances * pick.target) : 0.f;
  }
#endif
  fog_picks[1][index] = PackFogPick(pick);
#endif
}
