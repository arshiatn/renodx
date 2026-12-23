/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and Lamp Shadows (torch_shadows.hpp): the ray-traced shadow of each lamp into the slice and channel the game's
// tiled lighting (cs 0x897232B5 and its two permutations) reads for it. A full-screen pass, drawn twice: PASS_LIT writes 1
// in the channels to clear (the mask x (1 - it)), PASS_DARK 1 in the channels to darken (the larger of the two). Every
// "skip" below leaves the game's own shadow: the lamp lights no more than the game's map lets through there.
// [NV: one ray per lamp, each lamp its own visibility: NRD README:944 "applied per light"; the rays: dlaa_helper
// rt_lights_pixel.hlsli.]
#include "../twattila/dlaa_helper/rt_surface_normal.hlsli"
#include "../twattila/rt_local_lights.hlsli"

static const uint MAX_SLICES = 8u;
static const uint NO_RECORD = 0xFFFFFFFFu;
static const uint PROJECTOR = 6u;       // the light list's light type; 7: one face of a point light
static const uint FACE_TRACED = 0x80000000u;  // the face's map was drawn whole this frame: the rays hold all it holds
// The helper's planar rule (rt_scene.hlsli PlanarOf: 0.2) with a margin for another compiler's rounding: a pixel ours
// calls uneven surely was to the helper, which sends a ray there whatever the normal says.
static const float PLANAR_SHARE = 0.202f;
static const float TURNED_AWAY_MARGIN = 0.02f;

struct LampRecord {
  float4 place_reach;
  float4 clip_rows[3];       // the clip volume, world to 0-1; its first number 0: none
  float4 projector_rows[3];  // x, y and w, from the camera's place
  uint type;
  uint next;      // the next record of the same traced lamp
  uint faces[6];  // FACE_TRACED | slice x 4 + channel (a projector: the first); 0: the game's shadow stays
};

Texture2D<float4> positions : register(t0);  // rt_core's: world metres, w the distance from the camera, 0 the sky
StructuredBuffer<LampRecord> lamps : register(t1);

cbuffer PerBatch : register(b0) {
  float4 frustum_top_left;
  float4 frustum_bottom_left;
  float4 camera_position;
  float4 projection_parameters;
  float4 toward_sun;
  float4 ssdo_parameters;
  float4 frustum_top_right;
  float4 screen_size;  // width, height, 1 / width, 1 / height
};

cbuffer Records : register(b1) {
  uint4 first_records[32];  // a traced lamp's first record, four a row
  uint2 render_size;
};

cbuffer DrawnPass : register(b2) {
  uint pass_darkens;
};

void main(float4 at : SV_Position, out float4 slices[MAX_SLICES] : SV_Target) {
  [unroll]
  for (uint empty = 0u; empty < MAX_SLICES; ++empty) slices[empty] = 0.f;
  const int2 pixel = int2(at.xy);
  const int2 tile = pixel >> 3;
  const uint count = min(rt_light_count.x, 128u);
  const int tile_row = int(rt_light_count.z);
  // The bits as such only (no ratio, no Path-Traced Torch Light) and with the tiles' lists.
  const float4 position = positions.Load(int3(pixel, 0));
  uint word = t_rt_light_mask.Load(int3(tile.x * 4, tile_row + (tile.y * 2), 0));
  if (tile_row == 0 || rt_light_count.w != 0u || (word & 0xFFu) >= count || position.w <= 0.f) {
    discard;
    return;
  }
  const uint reached_bits = t_rt_light_mask.Load(int3(pixel, 0));

  // The surface as the helper sees it (rt_surface_normal.hlsli, rt_scene.hlsli PlanarOf): it sends no ray where a planar one is
  // turned away from the lamp and calls it lit. [OURS: NVIDIA counts such a place as blocked; Ryse lights skin, leaves and
  // cloth from behind, so the game's shadow stays. Not the G-buffer's normal: only this rule tells where no ray went.]
  // The helper asks such a lamp by a ray too since rt_lights_pixel.hlsli's list has a part for the lamps behind a tile: its bit
  // is there for this shader to read once Ryse is worked on.
  const int2 last = int2(render_size) - 1;
  Neighbours neighbours;
  neighbours.left = positions.Load(int3(max(pixel.x - 1, 0), pixel.y, 0));
  neighbours.right = positions.Load(int3(min(pixel.x + 1, last.x), pixel.y, 0));
  neighbours.above = positions.Load(int3(pixel.x, max(pixel.y - 1, 0), 0));
  neighbours.below = positions.Load(int3(pixel.x, min(pixel.y + 1, last.y), 0));
  neighbours.left_2 = positions.Load(int3(max(pixel.x - 2, 0), pixel.y, 0));
  neighbours.right_2 = positions.Load(int3(min(pixel.x + 2, last.x), pixel.y, 0));
  neighbours.above_2 = positions.Load(int3(pixel.x, max(pixel.y - 2, 0), 0));
  neighbours.below_2 = positions.Load(int3(pixel.x, min(pixel.y + 2, last.y), 0));
  // The world along the picture, from a pixel to the next, and into it.
  const float3 across = (frustum_top_right.xyz - frustum_top_left.xyz) * screen_size.z;
  const float3 down = (frustum_bottom_left.xyz - frustum_top_left.xyz) * screen_size.w;
  const float4 camera_rows[4] = {float4(across, 0.f), float4(down, 0.f), (float4)0.f, float4(normalize(cross(across, down)), 0.f)};
  const float3 normal = SurfaceNormalBy(pixel, int2(render_size), position, neighbours, camera_rows, camera_position.xyz);
  const float4 sides[4] = {neighbours.left, neighbours.right, neighbours.above, neighbours.below};
  bool planar = true;
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    const float3 to_side = sides[side].xyz - position.xyz;
    if (sides[side].w <= 0.f || abs(dot(to_side, normal)) > PLANAR_SHARE * length(to_side)) planar = false;
  }
  // The game's lighting takes a pixel's place at its top-left corner (0x897232B5: x / width, no half), the rays at its middle:
  // the lamp's own cuts below are made where the game makes them, or a cone's and a face's last pixels differ. From the
  // camera as there: a world place rounds to 0.1 mm 2 km from the zero point.
  const float depth = position.w / length(frustum_top_left.xyz + (at.x * across) + (at.y * down));
  const float3 from_camera = (frustum_top_left.xyz + ((at.x - 0.5f) * across) + ((at.y - 0.5f) * down)) * depth;
  const float4 game_place = float4(camera_position.xyz + from_camera, 1.f);
  // How far off the surface its rays start (rt_scene.hlsli SurfaceOffset).
  const float start_offset = 0.0029994224f + (position.w * 0.001f);

  uint traced = 0u;  // bit slice x 4 + channel: a traced lamp's
  uint lit = 0u;
  // The list's place of the lamp a traced channel holds, a word for each of its five bits (an array of 32 numbers took 0.5 ms
  // at 3840 x 2160 on an RTX 5090, whatever it held).
  uint4 holders = 0u;
  uint holders_high = 0u;
  [loop]
  for (uint slot = 0u; slot < 32u; ++slot) {
    if (slot != 0u && (slot & 3u) == 0u) {
      word = t_rt_light_mask.Load(int3((tile.x * 4) + int((slot >> 2) & 3u), tile_row + (tile.y * 2) + int(slot >> 4), 0));
    }
    const uint light = (word >> ((slot & 3u) * 8u)) & 0xFFu;
    if (light >= count) break;
    // No ray went here where the helper's own lamp (the last frame's: a carried torch has moved, a fire's reach pulses) is out
    // of reach or behind the surface: its bit says lit there.
    const float4 traced_lamp = rt_light_positions[light];
    const float3 to_traced = traced_lamp.xyz - position.xyz;
    const float traced_distance = length(to_traced);
    if (traced_distance + start_offset >= traced_lamp.w) continue;
    if (planar && dot(normal, to_traced) <= start_offset + (TURNED_AWAY_MARGIN * traced_distance)) continue;
    [loop]
    for (uint index = first_records[light >> 2u][light & 3u]; index != NO_RECORD; index = lamps[index].next) {
      const float4 place_reach = lamps[index].place_reach;
      if (distance(place_reach.xyz, position.xyz) >= place_reach.w) continue;
      // The game's own cuts (0x897232B5): the clip volume, then the projector's cone or the point light's face.
      const float4 clip_x = lamps[index].clip_rows[0];
      if (clip_x.x != 0.f) {
        const float3 clipped = float3(dot(clip_x, game_place), dot(lamps[index].clip_rows[1], game_place), dot(lamps[index].clip_rows[2], game_place));
        if (any(abs((clipped * 2.f) - 1.f) > 1.f)) continue;
      }
      uint face = 0u;
      if (lamps[index].type == PROJECTOR) {
        const float4 seen = float4(from_camera, 1.f);
        const float projected_w = dot(lamps[index].projector_rows[2], seen);
        const float2 projected = float2(dot(lamps[index].projector_rows[0], seen), dot(lamps[index].projector_rows[1], seen)) / projected_w;
        if (!(projected_w >= 0.f) || any(abs((projected * 2.f) - 1.f) > 1.f)) continue;
      } else {
        const float3 game_way = (place_reach.xyz - camera_position.xyz) - from_camera;
        const float3 size = abs(game_way);
        if (size.y < size.x) {
          face = (size.z < size.x) ? ((game_way.x < 0.f) ? 0u : 1u) : ((game_way.z < 0.f) ? 4u : 5u);
        } else {
          face = (size.z < size.y) ? ((game_way.y < 0.f) ? 2u : 3u) : ((game_way.z < 0.f) ? 4u : 5u);
        }
      }
      const uint face_word = lamps[index].faces[face];
      if ((face_word & FACE_TRACED) == 0u) continue;
      // Two lamps on one channel here: the nearer one's, by its distance over its reach.
      const uint channel_bit = 1u << (face_word & 31u);
      if ((traced & channel_bit) != 0u) {
        const uint4 held_bits = ((holders & channel_bit) != 0u) ? uint4(1u, 2u, 4u, 8u) : 0u;
        const uint held = held_bits.x + held_bits.y + held_bits.z + held_bits.w + (((holders_high & channel_bit) != 0u) ? 16u : 0u);
        const uint held_word = t_rt_light_mask.Load(int3((tile.x * 4) + int((held >> 2) & 3u), tile_row + (tile.y * 2) + int(held >> 4), 0));
        const float4 held_lamp = rt_light_positions[(held_word >> ((held & 3u) * 8u)) & 0xFFu];
        if (traced_distance * held_lamp.w >= distance(held_lamp.xyz, position.xyz) * traced_lamp.w) continue;
      }
      holders = (holders & ~channel_bit) | (((slot & uint4(1u, 2u, 4u, 8u)) != 0u) ? channel_bit : 0u);
      holders_high = (holders_high & ~channel_bit) | (((slot & 16u) != 0u) ? channel_bit : 0u);
      traced |= channel_bit;
      lit = (lit & ~channel_bit) | ((((reached_bits >> slot) & 1u) != 0u) ? channel_bit : 0u);
    }
  }
  const uint written = traced & ((pass_darkens != 0u) ? ~lit : lit);
  if (written == 0u) discard;
  [unroll]
  for (uint slice = 0u; slice < MAX_SLICES; ++slice) {
    slices[slice] = float4((written >> (slice * 4u)) & 1u, (written >> ((slice * 4u) + 1u)) & 1u, (written >> ((slice * 4u) + 2u)) & 1u,
                           (written >> ((slice * 4u) + 3u)) & 1u);
  }
}
