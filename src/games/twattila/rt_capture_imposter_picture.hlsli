/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which of a sprite soldier's eight pictures (one each 45 degrees) shows him from the side `toward` points to (flat, x and z), as the
// game numbers them: `facing` is where he looks, in radians (POSITION1.z, which no shader of the games reads). With the way to the
// camera it is the game's own POSITION0.w; with the way to the sun it is what his shadow shows, whose half width the game keeps in
// TEXCOORD0.x; the rays' boxes ask it for the side each ray comes from (dlaa_helper/rt_scene.hlsli CardSide).
#ifndef SRC_GAMES_TWATTILA_RT_CAPTURE_IMPOSTER_PICTURE_HLSLI_
#define SRC_GAMES_TWATTILA_RT_CAPTURE_IMPOSTER_PICTURE_HLSLI_

// The picture's number, and how far the side is on its way to the next one's.
float RtSpriteTurn(float facing, float2 toward)
{
  return min(8.f * frac((atan2(toward.x, toward.y) - facing) * 0.159154937f + 0.0625f), 7.9999995f);
}
float RtSpritePicture(float facing, float2 toward)
{
  return floor(RtSpriteTurn(facing, toward));
}

// The widths the game gives the eight come from two numbers, his front's (pictures 0 and 4) and his side's (2 and 6); the four between have
// their mean x sqrt 2. `deeper`: how much more the side is than that mean, as a share of it (men and horsemen 0, elephants 0.17).
float RtSpriteSide(uint picture)
{
  return ((picture & 1u) != 0u) ? 0.f : (((picture & 2u) != 0u) ? 1.f : -1.f);
}
float RtSpriteWidth(uint picture, float deeper)
{
  return ((picture & 1u) != 0u) ? 1.41421356f : 1.f + RtSpriteSide(picture) * deeper;
}
// Half a square turned to where he looks that holds every picture's card at every side it shows him from: sqrt 2 x cos 22.5 degrees.
float RtSpriteBox(float deeper)
{
  return max(1.30656296f, 1.f + abs(deeper));
}

#endif  // SRC_GAMES_TWATTILA_RT_CAPTURE_IMPOSTER_PICTURE_HLSLI_
