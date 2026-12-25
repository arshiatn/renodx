/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A soldier's depth and motion in one (unit_motion.hpp), in place of the game's vertex shader in its own draw of the prepass: the
// game's twelve depth-only soldier shaders in one text. Before the include: MOTION_BONES 0 (rigid), 1 or 2 a vertex; MOTION_TABLE 1:
// the draw's soldiers through t8 (else their rows follow each other); MOTION_VARIANTS 1: a soldier's head and shield are
// chosen among the mesh's (t11). The place now is the game's to the last bit: its own steps, sum by sum, and `precise` as there.
// The place before is the same vertex under last frame's matrix and last frame's bones [NV: Donut gbuffer_vs.hlsl:64-66,
// skinning_cs.hlsl:94-99], both found by the soldier's own four numbers (motion_common.hlsli).
#include "./motion_common.hlsli"

cbuffer GameCamera : register(b5)
{
  float4 g_camera_rows[12];  // rows 8-11: the view-projection, with the jitter
};
cbuffer GameUnit : register(b0)
{
  float g_place_w;
  uint g_unit_row;
  uint g_unit_bone;
  uint g_unit_bones;
};

struct Matrix {
  float4 rows[4];
};
struct Bone {
  float4 turn;  // w, x, y, z
  float4 place;
};
#if MOTION_TABLE
StructuredBuffer<uint2> t_soldiers : register(t8);  // row, first bone
#endif
StructuredBuffer<Matrix> t_matrices : register(t9);
#if MOTION_BONES
StructuredBuffer<Bone> t_bones : register(t10);
#endif
#if MOTION_VARIANTS
StructuredBuffer<LookRecord> t_records : register(t11);
#endif
StructuredBuffer<Matrix> t_last_matrices : register(t20);
StructuredBuffer<Bone> t_last_bones : register(t21);
StructuredBuffer<LookRecord> t_last_records : register(t22);
Buffer<uint> t_heads : register(t23);
StructuredBuffer<SoldierEntry> t_entries : register(t24);
StructuredBuffer<LookRecord> t_own_records : register(t25);  // this frame's, our copy: not every shader has t11 in its stage

// Every input of the game's shader, used or not: its input layout stays bound.
struct SoldierVertex {
  float4 position : POSITION;
#if MOTION_BONES == 2
  float weight : BLENDWEIGHT;
#endif
#if MOTION_BONES
  float4 bones : COLOR;
#endif
  float2 normal : NORMAL;
  float2 texcoord : TEXCOORD;
  uint instance : SV_InstanceID;
};

#if MOTION_BONES
precise float3 Turn(float4 q, float3 v)
{
  precise float4 s = q * q;
  precise float4 a = q.yzwz * q.xxxy;
  precise float2 b = q.ww * q.zy;
  precise float m00 = s.y + s.x;
  m00 = -s.z + m00;
  m00 = -s.w + m00;
  precise float other = -s.y + s.x;
  precise float m11 = s.z + other;
  m11 = -s.w + m11;
  precise float m22 = -s.z + other;
  m22 = s.w + m22;
  precise float2 up = (a.xy + b) * 2.f;
  precise float2 down = (-a.yx + b.yx) * 2.f;
  precise float m10 = (a.z + a.w) * 2.f;
  precise float m01 = (-a.z + a.w) * 2.f;
  precise float3 turned;
  turned.x = dot(v, float3(m00, m01, up.y));
  turned.y = dot(v, float3(m10, m11, down.y));
  turned.z = dot(v, float3(down.x, up.x, m22));
  return turned;
}
#endif

// A vertex of the mesh under the bones of one frame. The first bone's place alone is added: the game's form.
precise float4 Posed(SoldierVertex vertex, uniform StructuredBuffer<Bone> bones, uint first)
{
  precise float4 posed = float4(vertex.position.xyz, 1.f);
#if MOTION_BONES
  const uint2 index = uint2(vertex.bones.zy * 255.01f) + first;
  const Bone bone = bones[index.x];
#endif
#if MOTION_BONES == 1
  posed.xyz = Turn(bone.turn, vertex.position.xyz) + bone.place.xyz;
  posed.w = g_place_w;
#elif MOTION_BONES == 2
  posed.xyz = Turn(bone.turn, vertex.position.xyz) * vertex.weight;
  posed.xyz = posed.xyz + bone.place.xyz;
  precise float rest = vertex.weight * g_place_w;
  rest = -rest + g_place_w;
  if (rest != 0.f) {
    precise float3 second = Turn(bones[index.y].turn, vertex.position.xyz) * rest;
    posed.xyz = second + posed.xyz;
  }
  posed.w = g_place_w;
#endif
  return posed;
}

precise float4 Placed(float4 posed, Matrix rows)
{
  precise float4 place;
  place.x = dot(posed, rows.rows[0]);
  place.y = dot(posed, rows.rows[1]);
  place.z = dot(posed, rows.rows[2]);
  place.w = dot(posed, rows.rows[3]);
  return place;
}

float3 PlaceOf(Matrix rows)
{
  return float3(rows.rows[0].w, rows.rows[1].w, rows.rows[2].w);
}

SoldierPixel main(SoldierVertex vertex)
{
#if MOTION_TABLE
  const uint2 soldier = t_soldiers[vertex.instance + g_unit_row];
  const uint row = soldier.x;
  const uint first_bone = soldier.y;
#else
  const uint row = vertex.instance + g_unit_row;
  const uint first_bone = vertex.instance * g_unit_bones + g_unit_bone;
#endif
#if MOTION_VARIANTS
  // A vertex of another head or shield than this soldier's goes nowhere, as in the game.
  const float kind = -vertex.texcoord.y + 1.f;
  if (kind >= 4.f) {
    const uint choice = t_records[row].part.y;
    const uint chosen = (kind < 5.f) ? (choice & 31u) : ((kind < 6.f) ? ((choice >> 5u) & 15u) : choice);
    if (chosen != uint(trunc(vertex.texcoord.x))) return (SoldierPixel)0;
  }
#endif

  const Matrix rows = t_matrices[row];
#if MOTION_BONES
  precise float4 posed = Posed(vertex, t_bones, first_bone);
#else
  precise float4 posed = Posed(vertex, t_last_bones, 0u);
#endif
  precise float4 place = Placed(posed, rows);
  precise float4 position = Clip(place, g_camera_rows[8], g_camera_rows[9], g_camera_rows[10], g_camera_rows[11]);

  // The same soldier in the same mesh: whole. In another mesh only (another detail level came in): last frame's matrix with
  // this frame's pose, of his parts the one that stood nearest. None: this place, so the camera's motion alone.
  uint whole = 0u;
  uint other = 0u;
  if (g_has_last != 0u) {
    const uint4 numbers = SoldierNumbers(t_own_records, row + g_first_row);
    const float3 stands = PlaceOf(rows);
    float nearest = 3.402823466e+38f;
    uint next = t_heads[SoldierHead(numbers)];
    [loop]
    for (uint step = 0u; step < SOLDIER_STEPS && next != 0u && whole == 0u; ++step) {
      const uint index = next;
      const SoldierEntry entry = t_entries[index - 1u];
      next = entry.next & ~SOLDIER_TWIN;
      if ((entry.next & SOLDIER_TWIN) != 0u || any(SoldierNumbers(t_last_records, entry.row) != numbers)) continue;
      if (entry.mesh == g_mesh) {
        whole = index;
      } else {
        const float3 away = PlaceOf(t_last_matrices[entry.row]) - stands;
        const float distance_squared = dot(away, away);
        if (distance_squared < nearest) {
          nearest = distance_squared;
          other = index;
        }
      }
    }
  }
  precise float4 last_place = place;
  if (whole != 0u) {
    const SoldierEntry entry = t_entries[whole - 1u];
    last_place = Placed(Posed(vertex, t_last_bones, entry.bone), t_last_matrices[entry.row]);
  } else if (other != 0u) {
    last_place = Placed(posed, t_last_matrices[t_entries[other - 1u].row]);
  }
  SoldierPixel result;
  result.moved = MotionOut(position, place, last_place);
  result.row = row;
  result.texcoord = vertex.texcoord;
  return result;
}
