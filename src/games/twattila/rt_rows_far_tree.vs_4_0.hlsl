// Attila's far trees (0x4D50E1C7, 0x398BD3DF, 0xB2585ABA: one input signature) as placements (rt_core.hpp SceneShader::card_rows_shader): the
// tree's upright rows, its foot the mesh's origin and its facing the mesh's own +Z, one point an instance through stream output. Rows with a
// NaN are left out (rt_place): a card the game has faded out, or one its pixel shader cuts. With RT_ROWS_VALUES what a hit reads of a leaf of
// it too (rt_material_inputs.hpp LEAF_INPUTS): tint, fade, burn, and its rows.
#include "./rt_capture_values.hlsli"

// The game's tree_billboard_constants where the pixel shader cuts the card near the camera (MATERIAL_CAMERA_CUT), else nothing bound: zeros.
cbuffer CardConstants : register(b13)
{
  float4 unread[3];
  float unread_radius;
  float3 cut_camera;
  float2 cut_range;  // gone nearer than x, whole from y on
};

void main(
  float4 v0 : POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  float4 v3 : TEXCOORD2,
  float v4 : TEXCOORD3,
  out float4 motion_row0 : TEXCOORD0,
  out float4 motion_row1 : TEXCOORD1,
  out float4 motion_row2 : TEXCOORD2,
  out uint4 motion_record : TEXCOORD3
#if defined(RT_ROWS_VALUES)
  , out RtInstanceValues rt_values
#endif
)
{
  const float2 facing = normalize(v3.xz);
  const float size = v3.w;
  const bool there = v2.w > 0.f && !(distance(v2.xyz, cut_camera) < cut_range.y);
  motion_row0 = float4(there ? size * facing.y : asfloat(0x7FC00000u), 0.f, size * facing.x, v2.x);
  motion_row1 = float4(0.f, size, 0.f, v2.y);
  motion_row2 = float4(-size * facing.x, 0.f, size * facing.y, v2.z);
  motion_record = uint4(0u, 0u, 0u, asuint(1.f - v2.w));  // w: how much of it the game does not show (rt_place PLACE_CARDS)
#if defined(RT_ROWS_VALUES)
  rt_values.words0 = asuint(float4(v3.y, 0.f, v4, 0.f));
  rt_values.words4 = asuint(motion_row0);
  rt_values.words8 = asuint(motion_row1);
  rt_values.words12 = asuint(motion_row2);
#endif
}
