/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's room: each surface's own light, colour and sky by formula, for the shipped update (rt_sharc_update.hlsli
// SHARC_ROOM) and the second loop (remix_order.hlsl).
#ifndef TEST_TW_SHARC_UPDATE_ROOM_HLSLI_
#define TEST_TW_SHARC_UPDATE_ROOM_HLSLI_

cbuffer Room : register(b0, space7) {
  float3 room_axis;     // toward the bright spot, from the room's middle
  float room_cosine;    // the spot's edge
  float room_bright;    // own light in the spot
  float room_base;      // and everywhere else
  float room_sky;       // through the hole
  float room_colour;    // the walls' base colour
  float room_colour_2;  // every second place's (0: one colour)
};

float3 RoomLight(float3 position) {
  return (dot(normalize(position), room_axis) > room_cosine) ? room_bright : room_base;
}

float3 RoomColour(float3 position) {
  const uint3 bits = asuint(position);
  const uint mixed = (bits.x * 73856093u) ^ (bits.y * 19349663u) ^ (bits.z * 83492791u);
  return (room_colour_2 > 0.f && (((mixed ^ (mixed >> 13u)) * 2654435761u) >> 31u) != 0u) ? room_colour_2 : room_colour;
}

float3 RoomSky() {
  return room_sky;
}

#endif  // TEST_TW_SHARC_UPDATE_ROOM_HLSLI_
