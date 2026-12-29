/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila ray tracing (rt_scene.hpp): each pixel's world position from the scene's depth and the camera it was drawn with
// (its jittered inverse view-projection), and its distance from the camera (0: the sky, the depth's cleared value), for
// the helper's trace; and the camera's position in the sun texture (texel 1). On the campaign map a pixel below its sea is the
// sea floor: its rays start on the water above it (its forward pass takes their shadows, and the floor's tile edges shaded
// themselves: a thin stepped line over the open sea, debug view, 2026-10-31).
// RT_PLACES_FROM_EYE (rt_positions_eye.cs_5_0.hlsl, Attila's): the places from this frame's eye, which is 0 in texel 1.
Texture2D<float> depth : register(t0);
#ifdef RT_PLACES_FROM_EYE
Texture2D<float2> drawn : register(t1);  // object_motion.hpp's depth target: x the word of the draw that wrote it, y its view depth
Texture2D<uint> drawn_face : register(t2);  // its triangle's normal (dxbc.hpp FACE_TARGET)
#endif
RWTexture2D<float4> positions : register(u0);
RWTexture2D<float4> sun : register(u1);
#ifdef RT_PLACES_FROM_EYE
RWTexture2D<uint> faces : register(u2);  // the normal of the surface whose place this is, 0: none [NV: RTXDI FullSample o_geoNormal]
#endif

static const uint POSITIONS_GROUND_LIFTED = 1u;  // the ground is drawn off the captured one (dlaa_helper/rt_start_place.hlsli)
static const uint POSITIONS_FROM_EYE = 2u;  // the rows give the offset from the camera, for 1 - depth (rt_core.hpp Camera::pixel_offsets: R.U.S.E.)

cbuffer rt_positions : register(b0)
{
  float4 inverse_view_projection[4];  // camera_VS_PS's registers: rows acting on column vectors
  float4 camera;                      // xyz the camera's position
  uint4 size;                         // xy the render size, z the campaign map (its sea's level: y = 0), w POSITIONS_GROUND_LIFTED |
                                      // POSITIONS_FROM_EYE
}

#ifdef RT_PLACES_FROM_EYE
// The view depth the pixel's own draw wrote [NV: RTXDI FullSample RasterizedGBuffer.hlsl:204]; 0: none, or of another surface than the depth's.
// [OURS OP-273: she needs no such question, each of her draws writes the target; here a draw without a pixel shader, or one the
// list does not hold, leaves the older surface's.] The word holds the draw's depth: of what stands to the bit before the depth's 24 bits
// round it (dxbc.hpp STANDING_WORD), of what moves as its own clip place has it.
float DrawnViewDepth(uint2 pixel, float z, out bool plant)
{
  static const float DEPTH_STEP = 1.f / 16777216.f;
  const float2 own = drawn[pixel];
  const bool stands = own.x <= -2.f;
  const float own_z = stands ? asfloat(asuint(own.x) & 0x3FFFFFFFu) : abs(own.x);
  plant = own.y < 0.f;  // dxbc.hpp `plant`
  return abs(own_z - z) <= (stands ? 1.5f : 6.f) * DEPTH_STEP ? abs(own.y) : 0.f;
}
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
#ifdef RT_PLACES_FROM_EYE
  if (all(id.xy == 0u)) sun[uint2(1, 0)] = float4(0.f, 0.f, 0.f, 1.f + (float)(size.w & POSITIONS_GROUND_LIFTED));
#else
  if (all(id.xy == 0u)) sun[uint2(1, 0)] = float4(camera.xyz, 1.f + (float)(size.w & POSITIONS_GROUND_LIFTED));
#endif
  if (any(id.xy >= size.xy)) return;
  const float z = depth[id.xy];
  if (z <= 0.f || z >= 1.f) {
    positions[id.xy] = 0.f;
#ifdef RT_PLACES_FROM_EYE
    faces[id.xy] = 0u;
#endif
    return;
  }
  const float2 ndc = (float2(id.xy) + 0.5f) / float2(size.xy) * float2(2.f, -2.f) + float2(-1.f, 1.f);
#ifdef RT_PLACES_FROM_EYE
  // rows: (ndc.xy, depth - 1, 1) to (the place from the eye, 1) / view depth. depth - 1: the depth from the far plane, exact
  // in float32 for depth >= 0.5.
  const float4 clip = float4(ndc, z - 1.f, 1.f);
  const float4 along = float4(dot(inverse_view_projection[0], clip), dot(inverse_view_projection[1], clip),
                              dot(inverse_view_projection[2], clip), dot(inverse_view_projection[3], clip));
  bool plant;
  const float view_depth = DrawnViewDepth(id.xy, z, plant);
  float3 position = along.xyz * (view_depth > 0.f ? view_depth : 1.f / along.w);  // the pixel's ray x its view depth [NV: RTXDI FullSample GBufferHelpers.hlsli:101-113]
  uint face = (view_depth > 0.f) ? drawn_face[id.xy] : 0u;
  // A plant's beside its normal: the lowest bit of the upper half [NV: NRD.hlsli:689-702 keeps a material id beside the normal]. A level leaf's
  // half (0xFFFE) would become a mark with it: 0xFFFD. A solid's neighbour of (0, 0, -1) would become 0, "no normal", without it: 2.
  if (face != 0u && face < 0xFFFF0000u) {
    const uint lower = face & 0xFFFFu;
    const uint upper = face >> 16;
    face = lower | ((plant ? (min(upper, 0xFFFDu) | 1u) : max(upper & ~1u, (lower == 0u) ? 2u : 0u)) << 16);
  }
  if (size.z != 0u && position.y < -camera.y && camera.y > 0.f)  // the campaign's sea at -E.y, level
  {
    static const uint FACE_UP = 0xFFFE7FFFu;
    position *= -camera.y / position.y;
    face = FACE_UP;
  }
  faces[id.xy] = face;
  positions[id.xy] = float4(position, length(position));
#else
  const bool from_eye = (size.w & POSITIONS_FROM_EYE) != 0u;
  const float4 clip = float4(ndc, from_eye ? 1.f - z : z, 1.f);
  const float4 world = float4(dot(inverse_view_projection[0], clip), dot(inverse_view_projection[1], clip),
                              dot(inverse_view_projection[2], clip), dot(inverse_view_projection[3], clip));
  float3 position = world.xyz / world.w + (from_eye ? camera.xyz : 0.f);
  if (size.z != 0u && position.y < 0.f && camera.y > 0.f) position = lerp(camera.xyz, position, camera.y / (camera.y - position.y));
  positions[id.xy] = float4(position, length(position - camera.xyz));
#endif
}
