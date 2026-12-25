/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A torch's or fire's light as a flat body in place of the game's ball (torch_body.hpp): eight sides round the ball's outline on the
// screen, standing at the ball's nearest depth, or at the near plane where that lies behind it. With the depth test on, what stands in
// front of the ball costs no pixel. The game's instance (POSITION1 the colour, POSITION2 the place and the reach) and outputs.
// [NV: M. Mara, M. McGuire, "2D Polyhedral Bounds of a Clipped, Perspective-Projected 3D Sphere", JCGT 2(2), 2013: listing 1 (the bound
//  along an axis, clipped by the near plane), listing 5 (N = 8 sides from N / 2 axes; the depth they stand at, min(nearZ, C.z + r) with
//  its z negative; a ball behind the near plane left out). Their geometry shader makes the corners from points; here each corner is a
//  vertex of the game's own instanced draw, so each works out its two bounding lines.]
// [Depth test on, no depth writes, the near plane for a nearest point behind it: D. Calver, "Photo-realistic Deferred Lighting",
//  Beyond3D, 2003, page 6 (https://beyond3d.com/content/articles/19/6). OP-435]

cbuffer camera_VS_PS : register(b0)
{
  float4 view_rows[4] : packoffset(c1);
  float4 projection_rows[4] : packoffset(c5);
}

static const float SIDE_ANGLE = 6.28318531f / 8.f;
// The light is exactly 0 from one reach on, and the paper's body encloses the ball itself; 1 % more against rounding. (The game's ball has
// its flat sides at 1.004 reaches or more.)
static const float BALL_REACHES = 1.01f;
// The body's depth is this much nearer: four steps of the game's 24-bit depth, for the rounding of the two depths compared.
static const float DEPTH_ALLOWANCE = 4.f / 16777216.f;

// Listing 1's upper bound along `axis`: the largest place / depth of the ball in front of the near plane.
float BoundAlong(float2 axis, float3 centre, float radius, float near_plane) {
  const float2 c = float2(dot(axis, centre.xy), centre.z);
  const float tangent_squared = dot(c, c) - (radius * radius);
  const bool eye_inside = tangent_squared <= 0.f;
  float2 bound = 0.f;
  if (!eye_inside) {
    const float2 turn = float2(sqrt(tangent_squared), radius) / length(c);
    bound = float2((turn.x * c.x) + (turn.y * c.y), (turn.x * c.y) - (turn.y * c.x)) * turn.x;
  }
  if (centre.z - radius <= near_plane && (eye_inside || bound.y < near_plane)) {
    const float behind = near_plane - centre.z;
    bound = float2(c.x + sqrt(max((radius * radius) - (behind * behind), 0.f)), near_plane);
  }
  return bound.x / bound.y;
}

void main(
  uint corner : SV_VertexID,
  float4 colour : POSITION1,
  float4 light : POSITION2,
  out float4 position : SV_Position,
  out float4 place : TEXCOORD0,
  out float4 colour_out : POSITION1,
  out float4 light_out : POSITION2)
{
  place = float4(light.xyz, 1.f);
  colour_out = colour;
  light_out = light;
  const float3 centre = float3(dot(view_rows[0], place), dot(view_rows[1], place), dot(view_rows[2], place));
  const float radius = light.w * BALL_REACHES;
  const float near_plane = -projection_rows[2].w / projection_rows[2].z;
  if (centre.z + radius <= near_plane) {
    position = float4(0.f, 0.f, -1.f, 1.f);
    return;
  }
  // Where bounding lines `corner` and the next one meet, as place / depth. Corners run counter-clockwise on the screen.
  float2 axis, next_axis;
  sincos(corner * SIDE_ANGLE, axis.y, axis.x);
  sincos((corner + 1u) * SIDE_ANGLE, next_axis.y, next_axis.x);
  const float bound = BoundAlong(axis, centre, radius, near_plane);
  const float next_bound = BoundAlong(next_axis, centre, radius, near_plane);
  const float2 meeting = (axis * bound) + (float2(-axis.y, axis.x) * ((next_bound - (bound * cos(SIDE_ANGLE))) / sin(SIDE_ANGLE)));
  const float depth = max(centre.z - radius, near_plane);
  position.xy = ((meeting * float2(projection_rows[0].x, projection_rows[1].y)) + float2(projection_rows[0].z, projection_rows[1].z)) * depth;
  position.z = max((projection_rows[2].z * depth) + projection_rows[2].w - (DEPTH_ALLOWANCE * depth), 0.f);
  position.w = depth;
}
