/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's far soldiers drawn as cards (the game's imposter.hlsl vs30_main, 0x1B9E7692) with its outputs as the game's, this
// frame's and last frame's clip positions beside them (MOTION0 / MOTION1; object_motion.hpp MotionKind::SPRITE). Both places
// of a corner go through both cameras in the draw itself, as RTXDI's FullSample does (GBufferHelpers.hlsli): the soldier's
// last place from the plugin's table by his number (attila64_plugin/soldier_key.h), the card turned to last frame's eye. The
// card keeps this frame's shape: one who fell or changed from a mesh moves with his place, as an object that changed its
// level of detail.
#include "./attila64_plugin/soldier_key.h"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 view_projection : packoffset(c9);
}

// Last frame's, whole (object_motion.hpp CAMERA_SLOT).
cbuffer last_camera_VS : register(b11)
{
  float3 last_camera_position : packoffset(c0);
}

// motion_draw: x the table's slots (0: none this frame), y its frame, z its movements.
StructuredBuffer<SoldierKeySlot> card_keys : register(t9);
Buffer<float4> card_moves : register(t10);  // plugin_block.h SoldierMove: his last place - this one, 1: drawn last frame

// The game's corner of a card at `place`, upright either way: standing, or fallen (v1.w below 0: its picture lies). Its side is
// not normalized, as the game's: seen from above the card gets narrower. precise, with the game's own mads: the card's depth is
// the game's to the bit.
float3 CardCorner(float3 place, float3 eye, float4 v1, float4 v2, float4 v3, out float3 way)
{
  precise const float3 to_eye = eye - place;
  precise const float3 toward = rsqrt(dot(to_eye, to_eye)) * to_eye;
  way = toward;
  precise const float3 side = mad(toward.yzx, float3(0, 0, 1), -(toward.zxy * float3(1, 0, 0)));
  precise float3 corner = mad(side, v2.zzz, place);
  corner.y += v3.w;
  precise const float3 fallen = mad(side, v3.yyy, float3(corner.x, corner.y - v3.z, corner.z));
  return (v1.w >= 0) ? corner : fallen;
}

void main(
  float4 v0 : POSITION0,
  float4 v1 : POSITION1,
  float4 v2 : POSITION2,
  float4 v3 : TEXCOORD0,
  float4 v4 : TEXCOORD1,
  float4 v5 : TEXCOORD2,
  float2 v6 : TEXCOORD3,
  out float4 o0 : SV_Position0,
  out float3 o1 : TEXCOORD0,
  out float2 o2 : TEXCOORD1,
  out float4 o3 : TEXCOORD2,
  out float3 o4 : TEXCOORD4,
  out float4 o5 : TEXCOORD5,
  out float4 o6 : TEXCOORD6,
  out float3 o7 : TEXCOORD7,
  out float4 motion_now : MOTION0,
  out float4 motion_before : MOTION1)
{
  // The game's.
  const bool stands = v1.w >= 0;
  float3 way;
  const float4 world = float4(CardCorner(v0.xyz, camera_position, v1, v2, v3, way), 1);
  o0.x = dot(world, view_projection._m00_m10_m20_m30);
  o0.y = dot(world, view_projection._m01_m11_m21_m31);
  o0.z = dot(world, view_projection._m02_m12_m22_m32);
  o0.w = dot(world, view_projection._m03_m13_m23_m33);
  precise const float3 to_eye = camera_position - v0.xyz;
  precise const float3 raised = mad(to_eye, rsqrt(dot(to_eye, to_eye)), float3(0, 0.699999988, 0));
  o1 = stands ? (rsqrt(dot(raised, raised)) * raised) : way;
  o4 = way;
  float4 r0, r1;
  r0.x = 1;
  r0.y = -v6.y;
  r0.z = -v0.w * v6.x + v1.x;
  r1.x = v1.w * v6.x;
  r1.x = -r1.x * 8 + r0.z;
  r0.z = -v6.x * 0.99000001 + r1.x;
  r1.z = floor(-r0.z);
  const bool wraps = r0.z < 0;
  r1.z = 1 + r1.z;
  r1.y = v1.y;
  r0.xy = r0.xy * r1.zz + r1.xy;
  r0.xy = wraps ? r0.xy : r1.xy;
  r1.xy = v6.xy * v2.xy;
  r0.xy = -r1.xy * float2(0.980000019, 0.99000001) + r0.xy;
  r0.y = v3.z + r0.y;
  r0.z = v6.y + r0.y;
  o2 = stands ? r0.xz : float2(r1.x * 0.980000019 + v1.x, -r1.y * 0.99000001 + v1.y);
  o3 = world;
  o5.x = dot(world, view._m00_m10_m20_m30);
  o5.y = dot(world, view._m01_m11_m21_m31);
  o5.z = dot(world, view._m02_m12_m22_m32);
  o5.w = dot(world, view._m03_m13_m23_m33);
  o6 = v4;
  o7 = float3(v5.xy, v2.w);

  // His last place. Not known: new, not drawn last frame, a cut, no table, a place it does not name.
  float4 move = 0;
  if (motion_unit.y != 0u && motion_draw.x != 0u) {
    uint words[12] = {SoldierKeyWord(asuint(v0.x)), SoldierKeyWord(asuint(v0.z)), SOLDIER_SPRITE_WORD, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
    const uint index = (SoldierFind(card_keys, motion_draw.x, motion_draw.y, SoldierKeyOf(words)) & ((1u << SOLDIER_INDEX_BITS) - 1u)) - 1u;
    if (index < motion_draw.z) {  // none: the largest number
      move = card_moves[index];
    }
  }
  const bool known = move.w != 0;
  MotionSetKnown(known);
  // He and the eye stand, so the card does: no motion of its own, as a rigid object at rest (motion_past.hlsli). By what is one for
  // all its corners: with an eye that moves, single corners of a far card may round to the same place.
  motion_stands = known && all(move.xyz == 0) && all(last_camera_position == camera_position);
  float3 unused;
  const float4 previous_world = known ? float4(CardCorner(v0.xyz + move.xyz, last_camera_position, v1, v2, v3, unused), 1) : world;
  // As the other in-draw versions: this frame's clip position without the jitter, last frame's beside it.
  const float2 motion_scale = float2(0.5f, -0.5f) * motion_times.zw;
  motion_now = float4((o0.xy - motion_game_jitter.xy * o0.w) * motion_scale, o0.zw);
  motion_before = MotionBefore(motion_now, motion_scale, MotionFromEye(world), MotionFromEye(previous_world));
  MOTION_WORD(motion_now);
  if (motion_stands) motion_now.z = 0.f;
}
