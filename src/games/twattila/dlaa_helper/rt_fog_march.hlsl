/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
/*
 * Parts of this file come from NVIDIA's forest ray tracing sample (dx12_forest_ray_tracing 86e32b7, fog_raymarch.comp.hlsl,
 * fog_common.h and froxel_sampling.h), changed: the game's own fog curve in place of the sample's density, places from the eye, the game's units.
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// NVIDIA's fog march (rt_d3d12.hpp Record, bridge v90): a texel for each 2 x 2 render pixels, one of its four pixels a frame in turn. The
// camera's ray through the stretch that holds fog, in 32 to 96 steps, each weighed by how much more of the picture the game's own fog
// covers behind it: rays toward the sun on every few steps; of real torches one a step, from the light cells near it (rt_fog_cells.hlsli),
// of the game's own all that reach it, by the ground (rt_torch_grid.hlsli); a ray to a torch for each group of steps; then the mean with the
// last frames. The game's fog draw reads it (../rt_fog.hlsli FogMarchAt).
// Build (build.ps1, as rt_smoke_light): dxc -T cs_6_5 -D PATH_REGIR -Fh rt_fog_march.h -Vn RT_FOG_MARCH; with -T cs_6_9 -D OPACITY_MICROMAPS
// RT_FOG_MARCH_OMM. A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here, without RTXDI's include path.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_smoke_map.hlsli"
#include "./rt_torch_grid.hlsli"
#include "./rt_fog_cells.hlsli"

Texture2D<float4> march_last : register(t8, space4);  // last frame's march
Texture2D<float> march_whole_last : register(t9, space4);
RWTexture2D<float4> march : register(u6, space4);     // rgb the torches' mean light in the fog, a the sun's share of it (../rt_battle_fog.hlsli FogShareOf)
RWTexture2D<float> march_whole : register(u11, space4);  // the brightness of the game's own torches' light in the fog without their shadows

static const float MARCH_SKIP = 2.f;           // metres a ray toward the sun leaves out at its start [NV: fog_raymarch.comp.hlsl:103]
static const float MARCH_SUN_RANGE = 10000.f;  // metres toward the sun [NV: fog_common.h:335]
static const float MARCH_NO_FOG = 1e-4f;       // the most fog a ray may hold and still count as one without [OURS OP-537: a fortieth of an 8-bit step; hers has no near end]
static const float MARCH_KEEPS = 0.92f;        // of the last frame [NV: renderer.hpp:998]
static const float MARCH_HIGHEST = 60000.f;    // room in a half float [NV: fog_raymarch.comp.hlsl:315]
static const float3 MARCH_LUMINANCE = float3(0.2126f, 0.7152f, 0.0722f);

struct FogRay {
  float4 a, b, c;  // rt_battle_fog.hlsli
  float level;
  float climb;
  float eye_height;
};
// How much of the picture the game's fog covers on the first `way` of the ray.
float FogTo(FogRay ray, float way) { return BattleFogOf(ray.a, ray.b, ray.c, way, way * ray.level, ray.eye_height + ray.climb * way).x; }

// Closer steps near the camera [NV: fog_common.h:231-250].
float StepPlace(float share) { return (exp(3.f * share) - 1.f) / (exp(3.f) - 1.f); }

// The last frame's value is held to 0.5 to 2 times this one's brightness [NV: fog_raymarch.comp.hlsl:366-369].
float KeptShare(float last, float now) { return clamp(last, 0.5f * now, 2.f * now) / max(last, 1e-12f); }

// A step of the ray and the torch its light cell gave it, or that the light of the game's own on it kept.
struct TorchStep {
  uint torch;
  float2 uv;      // a real lamp's point
  float2 piece;   // units along the ray; of a torch of the game's own the part of the step that it reaches
  float3 light;   // on the step, times its weight: a real torch's through the fog, of the game's own all
  float share;    // that light's brightness
};

// Whether a place of the fog sees a lamp's point, from the place itself, as the light cells ask it [NV: RTX Remix a437ee8
// RtxdiApplicationBridge.slangh:1508-1527, ray.slangh:92-105, ray.h:58: a volume's ray starts at its point, TMin 0]. The forest sample leaves
// out the first 2 m here too (fog_raymarch.comp.hlsl:99-125), for lamps that reach tens of metres; of a torch of the game's own that reaches
// 4 m, a wall 0.3 m behind it would let through three quarters of what it keeps back.
bool FogSees(float3 start, float3 lamp) {
  const float3 way = lamp - start;
  const float lamp_distance = length(way);
  return lamp_distance <= LIGHT_RAY_FLOOR || !OCCLUDED_KIND_A(start, way / lamp_distance, VisibilityReach(lamp_distance, SHADE_RAY_OFFSET), SceneRays());
}

// The mean of 1 / distance^2 to a lamp over the stretch `piece` of a ray that passes it at `off`, `middle` units along
// [NV: froxel_sampling.h:126-138, :215; the two angles' difference as one, for the digits of a far lamp].
float FalloffMean(float2 piece, float middle, float off) {
  const float stretch = piece.y - piece.x;
  if (stretch < 1e-4f * units_per_metre) {
    const float along = dot(piece, 0.5f) - middle;
    return 1.f / (along * along + off * off);
  }
  return atan2(off * stretch, off * off + (piece.x - middle) * (piece.y - middle)) / (off * stretch);
}

// The torch of the light cell near a random place of the step, and its light there.
TorchStep TorchOnStep(float3 camera, float3 direction, float2 piece, float weight, uint2 pixel, uint lane) {
  TorchStep taken = (TorchStep)0;
  float4 right, up;
  FogCellRows(view_projection[0], view_projection[1], view_projection[3], right, up);
  const float3 place = camera + direction * lerp(piece.x, piece.y, Random(uint4(pixel, frame, lane)));
  const float3 around = float3(Random(uint4(pixel, frame, lane + 1u)), Random(uint4(pixel, frame, lane + 2u)), Random(uint4(pixel, frame, lane + 3u))) * 2.f - 1.f;
  const float3 size = float3(FogCells());
  const float3 found = floor(clamp(SmokeCellOf(place, right, up, view_projection[3], fog_cells_near, FOG_CELL_RANGE), -1.f, 2.f) * size + around);
  const FogPick pick = UnpackFogPick(fog_picks[1][FogCellIndex(uint3(clamp(found, 0.f, size - 1.f)))]);
  if (pick.torch == FOG_NO_TORCH || pick.torch >= listed_lights || !(pick.weight > 0.f)) return taken;
  const ListedLight torch = ListedLightOf(pick.torch, false);
  const float middle = dot(torch.place.xyz - camera, direction);
  const float off = max(length(torch.place.xyz - camera - direction * middle), max(light_size, 0.5f * units_per_metre));
  const float3 at = camera + direction * dot(piece, 0.5f);
  float3 light = FogTorchPower(torch) * (FalloffMean(piece, middle, off) * pick.weight * TorchFogLeft(true, FogLampPoint(torch, at, pick.uv), at));
  const float unit = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  light *= TorchSampleShare(light * ((unit > 0.f) ? unit : 1.f));  // [NV: dxvk-remix rtx_global_volumetrics.h:108, on the walls' light]
  taken.torch = pick.torch;
  taken.uv = pick.uv;
  taken.piece = piece;
  taken.light = light * weight;
  taken.share = dot(taken.light, MARCH_LUMINANCE);
  return taken;
}

// Whether the kept step sees its torch, from a place in one of up to 12 equal parts of it, the part drawn by its share of the light
// [NV: froxel_sampling.h:229-239].
bool StepSeesTorch(TorchStep taken, float3 camera, float3 direction, uint2 pixel, uint lane) {
  const ListedLight torch = ListedLightOf(taken.torch, false);
  const float middle = dot(torch.place.xyz - camera, direction);
  const float beside = length(torch.place.xyz - camera - direction * middle);
  const float least = max(light_size, 0.5f * units_per_metre);
  const float off = max(beside, least);
  const float nearest = length(float2(beside, middle - clamp(middle, taken.piece.x, taken.piece.y)));
  const float parts = clamp(ceil((taken.piece.y - taken.piece.x) / max(0.5f * nearest, least)), 1.f, 12.f);
  const float each = (taken.piece.y - taken.piece.x) / parts;
  float left = Random(uint4(pixel, frame, lane + 5u)) * parts * FalloffMean(taken.piece, middle, off);
  float from = taken.piece.x;
  [loop]
  for (float part = 1.f; part < parts; part += 1.f) {
    const float light = FalloffMean(float2(from, from + each), middle, off);
    if (left < light) break;
    left -= light;
    from += each;
  }
  const float3 start = camera + direction * (from + each * Random(uint4(pixel, frame, lane + 6u)));
  return FogSees(start, FogLampPoint(torch, start, taken.uv));
}

// The game's own falloff (1 - d / reach, or its square) added up along a ray, `along` units past the torch's nearest point, which lies
// `beside` units off it [OURS OP-033: the game's torches do not fall off with 1 / d^2, whose sum is NVIDIA's: froxel_sampling.h:126-138].
float GameFalloffSum(float along, float beside, float reach, bool linear_falloff) {
  const float slope = along / max(beside, 1e-3f);
  const float ways = 0.5f * (along * sqrt(along * along + beside * beside) + beside * beside * sign(slope) * log(abs(slope) + sqrt(slope * slope + 1.f)));
  return linear_falloff ? (along - ways / reach) : (along - 2.f * ways / reach + (along * along * along / 3.f + beside * beside * along) / (reach * reach));
}

// The same on `piece` of the ray (units from the torch's nearest point). Shorter than half its way to the torch: by three points
// (Gauss-Legendre), for the closed form's two ends cancel there to their last digits [NV: froxel_sampling.h:134-135, a short step by the light
// at its middle].
float GameFalloffOn(float2 piece, float beside, float reach, bool linear_falloff) {
  const float stretch = piece.y - piece.x;
  if (stretch < 0.5f * length(float2(beside, clamp(0.f, piece.x, piece.y)))) {
    const float3 along = 0.5f * (piece.x + piece.y) + 0.5f * stretch * float3(-0.7745966692f, 0.f, 0.7745966692f);
    const float3 left = max(1.f - sqrt(along * along + beside * beside) / reach, 0.f);
    return dot(linear_falloff ? left : left * left, float3(5.f, 8.f, 5.f) / 18.f) * stretch;
  }
  return max(GameFalloffSum(piece.y, beside, reach, linear_falloff) - GameFalloffSum(piece.x, beside, reach, linear_falloff), 0.f);
}

// Where the ray stands in the torches' ground grid; made once a ray, moved on by each step.
struct GroundWalk {
  int2 cell;
  float2 next;  // units along the ray to the cell's next side, x and z
  float2 each;  // from side to side
  int2 turn;
};
GroundWalk StartWalk(float3 camera, float3 direction) {
  GroundWalk walk;
  const float2 ground = (camera.xz + torch_grid_eye) / TORCH_GRID_CELL;
  walk.cell = int2(floor(ground));
  walk.turn = int2(sign(direction.xz));
  walk.each = TORCH_GRID_CELL / max(abs(direction.xz), 1e-9f);
  walk.next = select(direction.xz > 0.f, 1.f - frac(ground), frac(ground)) * walk.each;
  return walk;
}

// The light of all the game's own torches on the step `step_piece` (units along the ray), and one of them with its piece of the step, kept
// by its share of it. The step is cut where the ray crosses a cell's side and each piece adds up its own cell: every torch once a metre
// [NV: froxel_sampling.h:155-191, a step adds up every light of its ground cell; hers are 100 m wide and list a light one cell around].
TorchStep GameTorchesOnStep(inout GroundWalk walk, float3 camera, float3 direction, float2 step_piece, float weight, float u) {
  TorchStep taken = (TorchStep)0;
  float3 sum = 0.f;
  float total = 0.f;
  float from = step_piece.x;
  const float to = step_piece.y;
  [loop]
  while (from < to) {
    const float end = min(to, min(walk.next.x, walk.next.y));
    [branch]
    if (all(walk.cell >= 0) && all(walk.cell < int(TORCH_GRID_CELLS))) {
      if (end > from) {
        const uint cell = (uint)walk.cell.y * TORCH_GRID_CELLS + (uint)walk.cell.x;
        const uint last = torch_grid_starts[cell + 1u];
        [loop]
        for (uint entry = torch_grid_starts[cell]; entry < last; ++entry) {
          const uint number = torch_grid_torches[entry];
          const ListedLight torch = ListedLightOf(number, false);
          const float3 way = torch.place.xyz - camera;
          const float middle = dot(way, direction);
          const float3 off_way = way - direction * middle;
          const float off_squared = dot(off_way, off_way);  // not |way|^2 - middle^2: up to 0.43 m^2 off at 1,200 m
          const float half_squared = torch.place.w * torch.place.w - off_squared;
          if (half_squared <= 0.f) continue;
          const float2 piece = float2(max(from, middle - sqrt(half_squared)), min(end, middle + sqrt(half_squared)));
          if (piece.y <= piece.x) continue;
          const bool linear_falloff = (torch.kind & LIGHT_LINEAR) != 0u;
          const float off = sqrt(off_squared);
          const float3 light = torch.colour * GameFalloffOn(piece - middle, off, torch.place.w, linear_falloff);
          const float bright = dot(light, MARCH_LUMINANCE);
          if (bright <= 0.f) continue;
          sum += light;
          total += bright;
          const float keep = bright / total;
          if (u < keep) {
            taken.torch = number;
            taken.piece = piece;
            u /= keep;
          } else {
            u = (u - keep) / (1.f - keep);
          }
          u = min(u, 0.99999994f);  // a rounded 1 would divide by 0 at the next torch
        }
      }
    } else if (any(and(walk.cell < 0, walk.turn <= 0)) || any(and(walk.cell >= int(TORCH_GRID_CELLS), walk.turn >= 0))) {
      break;  // left the grid for good
    }
    if (end >= to) break;
    // One side at a time: at a corner the second step has no length.
    if (walk.next.x <= walk.next.y) {
      walk.cell.x += walk.turn.x;
      walk.next.x += walk.each.x;
    } else {
      walk.cell.y += walk.turn.y;
      walk.next.y += walk.each.y;
    }
    from = max(from, end);  // behind a step that was left out the walk catches up
  }
  taken.light = sum * (weight / (step_piece.y - step_piece.x));
  taken.share = dot(taken.light, MARCH_LUMINANCE);
  return taken;
}

// Whether a kept torch of the game's own is seen from its piece: from one of up to 12 equal parts of it, drawn by its share of the light, an
// even place in it [NV: froxel_sampling.h:229-239].
bool PieceSeesTorch(TorchStep taken, float3 camera, float3 direction, float u) {
  const ListedLight torch = ListedLightOf(taken.torch, false);
  const float3 way = torch.place.xyz - camera;
  const bool linear_falloff = (torch.kind & LIGHT_LINEAR) != 0u;
  const float middle = dot(way, direction);
  const float off = length(way - direction * middle);
  const float nearest = length(float2(off, middle - clamp(middle, taken.piece.x, taken.piece.y)));
  const float parts = clamp(ceil((taken.piece.y - taken.piece.x) / max(0.5f * nearest, 0.5f * units_per_metre)), 1.f, 12.f);
  const float each = (taken.piece.y - taken.piece.x) / parts;
  float before = GameFalloffSum(taken.piece.x - middle, off, torch.place.w, linear_falloff);
  float left = u * (GameFalloffSum(taken.piece.y - middle, off, torch.place.w, linear_falloff) - before);
  float from = taken.piece.x;
  float light = 0.f;
  [loop]
  for (float part = 1.f; part <= parts; part += 1.f) {
    const float after = GameFalloffSum(taken.piece.x + each * part - middle, off, torch.place.w, linear_falloff);
    light = after - before;
    if (left < light || part == parts) break;
    left -= light;
    before = after;
    from += each;
  }
  return FogSees(camera + direction * (from + each * saturate(left / max(light, 1e-20f))), torch.place.xyz);
}

// The light of a group of steps by its one ray, from the step kept by its share of it [NV: Lin, Wyman, Yuksel 2021, "Fast Volume Rendering
// with Spatiotemporal Reservoir Resampling"]. Real torches are picked by chance, so the kept one stands for the group; the game's own are
// all in `light`, their answer alone is by chance.
float3 GroupLight(TorchStep kept, float group, float3 light, float3 camera, float3 direction, uint2 pixel, uint lane) {
  if (group <= 0.f) return 0.f;
  if ((march_bits & 4u) != 0u) return StepSeesTorch(kept, camera, direction, pixel, lane) ? kept.light * (group / kept.share) : 0.f;
  return PieceSeesTorch(kept, camera, direction, Random(uint4(pixel, frame, lane + 5u))) ? light : 0.f;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (any(id.xy >= march_size)) return;
  const uint2 render = uint2(width, height);
  const uint turn = frame & 3u;  // [NV: renderer.cpp:2430-2440]
  const uint2 pixel = min(id.xy * 2u + uint2(((turn + 1u) >> 1u) & 1u, turn & 1u), render - 1u);
  const float4 toward_sun = sun[uint2(0, 0)];
  const float3 camera = sun[uint2(1, 0)].xyz;  // about 0 (places are from the eye); GlobalPlace gives the world's
  const float4 position = positions[pixel];
  float3 direction;
  float way;
  if (position.w > 0.f) {
    way = distance(position.xyz, camera);
    direction = (position.xyz - camera) / max(way, 1.0003276e-3f);
  } else {
    // The pixel's ray as rt_fog.cs_6_5.hlsl has it (no camera rows: way 0).
    const float2 ndc = (float2(pixel) + 0.5f) / float2(render) * float2(2.f, -2.f) + float2(-1.f, 1.f);
    const float3 along = cross(view_projection[0].xyz - ndc.x * view_projection[3].xyz, view_projection[1].xyz - ndc.y * view_projection[3].xyz);
    const float along_length = length(along);
    direction = along / max(along_length, 1e-30f) * ((dot(along, view_projection[3].xyz) < 0.f) ? -1.f : 1.f);
    way = (along_length > 0.f) ? march_far / max(dot(direction, view_projection[3].xyz), 1e-3f) : 0.f;
  }
  const bool sun_there = toward_sun.w != 0.f;
  const bool torches = (march_bits & 2u) != 0u;
  const bool real_torches = (march_bits & 6u) == 6u && all(fog_cells != 0u) && listed_lights != 0u;
  const bool game_torches = (march_bits & 6u) == 2u;
  FogRay ray;
  ray.a = sun[uint2(BATTLE_FOG_TEXEL, 0)];
  ray.b = sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)];
  ray.c = sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  ray.level = length(direction.xz);
  ray.climb = direction.y;
  ray.eye_height = GlobalPlace(camera).y;
  const bool by_metres = ray.c.w != BATTLE_FOG_MARK;  // the game's fog is not known yet
  float2 stretch = float2(0.f, way);
  float most = 1.f;
  if (!by_metres) {
    stretch = BattleFogStretch(ray.a, ray.b, ray.c, way, ray.level, ray.eye_height, ray.climb);
    most = (stretch.x < stretch.y) ? max(FogTo(ray, 0.5f * (stretch.x + stretch.y)), FogTo(ray, stretch.y)) : 0.f;
  }
  const bool no_fog = most < MARCH_NO_FOG || way <= 0.f;

  // Without a value until a frame has seen fog here, for the next frames and for the tent (../rt_fog.hlsli) [NV: NRD
  // REBLUR_HitDistReconstruction.cs.hlsl:131-133, a sample without data has no weight].
  float4 now = float4(0.f, 0.f, 0.f, FOG_MARCH_NO_DATA);
  bool old = false;  // an older frame's value
  float half_way = no_fog ? way : 0.5f * way;  // where the history is looked up
  float torch_whole = 0.f;  // march_whole's
  if (!no_fog && (sun_there || torches)) {
    const float from = stretch.x;
    const float to = stretch.y;
    const uint steps = (uint)clamp(ceil((to - from) / (30.f * units_per_metre)), 32.f, 96.f);
    const float noise = frac(frac(dot(float2(pixel), float2(0.06711056f, 0.00583715f))) * 52.9829189f + (float)(frame & 1023u) * 0.61803398875f);
    const uint hash = Pcg4d(uint4(pixel, frame, DIM_FOG_JITTER)).x;
    const uint sun_each = max((steps + 11u) / 12u, 1u);
    const uint torch_each = max(steps / 12u, 1u);
    float3 torch_sum = 0.f;
    GroundWalk walk = StartWalk(camera, direction);
    // The open group of steps, one ray for each (GroupLight): its kept step, its light's brightness, its light.
    TorchStep kept = (TorchStep)0;
    uint kept_lane = 0u;
    float group = 0.f;
    float3 group_light = 0.f;
    bool grouped = false;
    uint slices;
    const bool smoke_map = SmokeMapSent(slices);
    float sun_seen = 1.f;
    bool looked = false;
    float covered = 0.f;   // the fog behind which the step stands: the curve can fall along a climbing ray, its most counts
    float weights = 0.f;
    float sun_sum = 0.f;
    bool half_found = by_metres;
    [loop]
    for (uint index = 0u; index < steps && covered <= 0.999f; ++index) {
      const float place = from + (to - from) * StepPlace(((float)index + noise) / (float)steps);
      if (place >= to) continue;
      const float start = (index == 0u) ? from : place;
      const float end = min(from + (to - from) * StepPlace(min(((float)index + noise + 1.f) / (float)steps, 1.f)), to);
      const float cover = by_metres ? 0.f : max(covered, FogTo(ray, end));
      const float weight = by_metres ? max(end - start, 0.f) : cover - covered;
      if (weight < 1e-7f) continue;
      if (!half_found && cover >= 0.5f * most) {
        half_way = lerp(start, end, saturate((0.5f * most - covered) / weight));
        half_found = true;
      }
      covered = cover;
      weights += weight;
      const float3 at = camera + direction * place;
      if (sun_there) {
        if (!looked || (index + hash % sun_each) % sun_each == 0u) {
          float seen = 1.f;
          if (toward_sun.y > -0.05f) {
            const float3 origin = at + toward_sun.xyz * (MARCH_SKIP * units_per_metre);
            const float range = (MARCH_SUN_RANGE - MARCH_SKIP) * units_per_metre;
            sun_cards_only = true;  // the sun's own cards of the flat soldiers are asked below
            const bool sun_hidden = OCCLUDED_KIND_A(origin, toward_sun.xyz, range, SUN_RAYS_GRASS_APART);
            sun_cards_only = false;
            if (sun_hidden) {
              seen = 0.f;
            } else if ((flags & FOG_SMOKE_RAYS) == FOG_SMOKE_RAYS) {
              seen = SmokeTransmittance(origin, toward_sun.xyz, range, 1.f, Random(uint4(pixel, frame, DIM_FOG_LIGHT + index * 16u + 8u)));
            } else {
              seen = SunCardsBlock(origin, toward_sun.xyz, range) ? 0.f : 1.f;
            }
          }
          sun_seen = looked ? lerp(sun_seen, seen, 0.35f) : seen;
          looked = true;
        }
        const bool by_map = smoke_map && (flags & FOG_SMOKE_RAYS) != FOG_SMOKE_RAYS;
        sun_sum += weight * sun_seen * (by_map ? SmokeMapLightAt(at, slices) : 1.f);
      }
      if (real_torches || game_torches) {
        const uint lane = DIM_FOG_LIGHT + index * 16u;
        if (grouped && (index + hash % torch_each) % torch_each == 0u) {
          torch_sum += GroupLight(kept, group, group_light, camera, direction, pixel, kept_lane);
          group = 0.f;
          group_light = 0.f;
        }
        grouped = true;
        TorchStep taken;
        if (real_torches) {
          taken = TorchOnStep(camera, direction, float2(start, end), weight, pixel, lane);
        } else {
          taken = GameTorchesOnStep(walk, camera, direction, float2(start, end), weight, Random(uint4(pixel, frame, lane)));
        }
        if (taken.share > 0.f) {
          torch_whole += taken.share;
          group += taken.share;
          group_light += taken.light;
          if (group * Random(uint4(pixel, frame, lane + 4u)) < taken.share) {
            kept = taken;
            kept_lane = lane;
          }
        }
      }
    }
    torch_sum += GroupLight(kept, group, group_light, camera, direction, pixel, kept_lane);
    if (weights > 0.f) {
      now = float4(clamp(torch_sum / weights, 0.f, MARCH_HIGHEST), sun_there ? saturate(sun_sum / weights) : 1.f);
      torch_whole = clamp(torch_whole / weights, 0.f, MARCH_HIGHEST);
    }
    if (any(isnan(now)) || any(isinf(now))) {
      now = float4(0.f, 0.f, 0.f, FOG_MARCH_NO_DATA);
      torch_whole = 0.f;
    }
  }

  if ((march_bits & 1u) != 0u) {
    const float3 seen_at = camera + direction * clamp(half_way, units_per_metre, 5000.f * units_per_metre);
    const float4 last_rows[4] = {march_last_rows[0], march_last_rows[1], (float4)0.f, march_last_rows[2]};
    if (dot(float4(seen_at, 1.f), march_last_rows[2]) > 1e-4f) {
      const float2 moved = UnshearedScreen(seen_at, last_rows) - UnshearedScreen(seen_at, view_projection);
      const float2 there = float2(pixel) + 0.5f + moved;
      if (all(there >= 0.f) && all(there <= float2(render))) {
        const float2 texel = there * 0.5f - 0.5f;
        const int2 base = int2(floor(texel));
        const float2 blend = texel - float2(base);
        // Of this frame's kind first: what an older frame saw behind a near thing must not come back beside it [NV: a sample without data has
        // no weight, REBLUR_HitDistReconstruction.cs.hlsl:129-133; here as in the tent, for with the tent alone a dead torch beside a post keeps
        // 17 to 27 % of its glow after 64 frames, with both 0.6 %].
        float4 last = 0.f;
        float last_whole = 0.f;
        float held = 0.f;
        float4 older = 0.f;
        float older_whole = 0.f;
        float older_held = 0.f;
        [unroll]
        for (uint corner = 0u; corner < 4u; ++corner) {
          const int2 side = int2(corner & 1u, corner >> 1u);
          const int2 tapped = clamp(base + side, 0, int2(march_size) - 1);
          const float4 tap = march_last[tapped];
          if (any(isnan(tap)) || any(isinf(tap)) || tap.a <= FOG_MARCH_NO_DATA) continue;
          const float2 blends = lerp(1.f - blend, blend, float2(side));
          const float share = blends.x * blends.y;
          const float4 light = float4(tap.rgb, FogShareOf(tap.a)) * share;
          const float whole = march_whole_last[tapped] * share;
          if (tap.a >= 0.f) {
            last += light;
            last_whole += whole;
            held += share;
          } else {
            older += light;
            older_whole += whole;
            older_held += share;
          }
        }
        if (held <= 1e-4f) {
          last = older;
          last_whole = older_whole;
          held = older_held;
        }
        if (held > 1e-4f) {
          last /= held;
          last_whole /= held;
          if (now.a < 0.f) {
            // A mean over the fog gets nothing from a frame that has none on the ray: the value stays [NV: SHaRC SharcCommon.h:849-868, an
            // entry without a sample this frame; her end after 8 to 1,024 such frames is left out: once the ray has fog again the old value
            // fades as every other does]. The forest sample's fog has no near end, so the case never comes there: this texel
            // marches a near edge in one frame, the hill behind it in the next.
            now = last;
            torch_whole = last_whole;
            old = true;
          } else {
            // The bound, where this frame has little noise: the sun on what the fog shows of it, which never falls under 0.2.
            const float shown_now = 0.2f + 0.8f * now.a;
            const float shown_last = 0.2f + 0.8f * last.a;
            last.a = max((shown_last * KeptShare(shown_last, shown_now) - 0.2f) / 0.8f, 0.f);  // her floor [NV: fog_raymarch.comp.hlsl:375]; under 0 is "no value" here
            // The game's own torches: their light and the same light without its shadows, both averaged with one weight [Heitz, Hill, McGuire
            // 2018, "Combining Analytic Direct Illumination and Stochastic Shadows"; so has rt_smoke_light.hlsl]. The band is measured on the
            // one without chance, where NVIDIA's condition for it holds ("the march noise stays well inside that band",
            // fog_raymarch.comp.hlsl:363), and its factor goes on both [OURS OP-466: one shadow ray a group is a coin: by what it lets through a
            // blocked frame would end the history]. Real ones are picked by chance: no bound [NV: RTX Remix averages its picks without one].
            if ((march_bits & 4u) == 0u) {
              const bool lit_before = last_whole > 0.f;  // else, as behind real torches, this frame's light counts whole
              const float bound = KeptShare(last_whole, torch_whole);
              last.rgb = lit_before ? last.rgb * bound : now.rgb;
              last_whole = lit_before ? last_whole * bound : torch_whole;
            }
            const float keeps = MARCH_KEEPS * (1.f - 0.75f * saturate(length(moved) * 0.5f / 8.f));
            now = lerp(now, last, keeps);
            torch_whole = lerp(torch_whole, last_whole, keeps);
          }
        }
      }
    }
  }
  if (now.a >= 0.f && !sun_there) now.a = 1.f;
  if (!torches) now.rgb = 0.f;
  // Neither light sent: the history ends, and the tent reads the fog as the game has it.
  if (!sun_there && !torches) {
    now.a = FOG_MARCH_NO_DATA;
  } else if (old) {
    now.a = OldFogShare(now.a);
  }
  march[id.xy] = StoredHalf(now);
  march_whole[id.xy] = game_torches ? StoredHalf(torch_whole.xxxx).x : 0.f;
}
