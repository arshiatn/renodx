#ifndef SRC_TWATTILA_MLAA_BLEND_PS_HLSLI_
#define SRC_TWATTILA_MLAA_BLEND_PS_HLSLI_

// mlaa.hlsl mlaa_blend_ps, the last pass of the game's own MLAA: Attila and Thrones (E311B98C), Rome II (022EAC59),
// Shogun 2 (950E67AE). The game's maths, but for the blend of an edge: it mixes squares and takes the root, and the game
// squared without the sign and stopped the root at 1. The frame here holds signed BT.709 with highlights above 1, so
// bright edges ended at UI Brightness and wide colours lost their sign. The squares keep the sign, the limit is gone.
// Colours of 0 to 1 come out as the game's in every Rendering Mode: a share of at most 0.5 never passes the brighter one.
#include "../../shaders/math.hlsl"

Texture2D<float4> g_txInitialImage : register(t0);
Texture2D<uint> g_txHorzCount : register(t1);  // edges above a pixel
Texture2D<uint> g_txVertCount : register(t2);  // edges on its right

// Whether the edge ends in a crossing edge: the colours on both sides of the step differ by more than 1/16.
bool MlaaCrosses(int2 inside, int2 outside)
{
  return any(abs(g_txInitialImage.Load(int3(inside, 0)).rgb - g_txInitialImage.Load(int3(outside, 0)).rgb) > 0.0625f);
}

// One edge of the pixel onto `color`. owner: the pixel that holds the edge's count; across: from it over the edge. The
// count: two lengths of three bits (bits 4 to 6 along `along`, bits 0 to 2 against it) and two marks (0x88: an edge).
float4 MlaaBlendEdge(float4 color, Texture2D<uint> counts, int2 pixel, int2 owner, int2 across, int2 along)
{
  const uint count = counts.Load(int3(owner, 0));
  float4 blended = color;
  [branch]
  if ((count & 0x88u) != 0u) {
    const bool owns = all(pixel == owner);
    const float4 neighbor = g_txInitialImage.Load(int3(owns ? owner + across : owner, 0));
    const int ahead = (count >> 4) & 7u;
    const int behind = count & 7u;
    if (ahead + behind == 0) {
      blended = (neighbor - color) * 0.125f + color;
    } else {
      const float span = ahead + behind + 1;
      const bool crosses_ahead = MlaaCrosses(owner + along * ahead, owner + along * (ahead + 1));
      const bool crosses_behind = MlaaCrosses(owner - along * behind, owner - along * (behind + 1));
      // The pixels on the edge's two sides share its line: where one side blends the other does not, but in the middle.
      const bool near_ahead = ahead <= 0.5f * span;
      const bool near_behind = ahead >= 0.5f * span;
      const bool blends = (crosses_ahead == crosses_behind)
          ? (crosses_ahead == owns)
          : ((crosses_ahead == owns) ? near_ahead : near_behind);
      if (blends) {
        const float place = span - ahead;
        const float share = 0.5f * (abs(place / span - 0.5f) + abs((place - 1.f) / span - 0.5f));
        const float4 squared = color * abs(color);
        blended = renodx::math::SignSqrt(share * (neighbor * abs(neighbor) - squared) + squared);
      }
    }
  }
  return blended;
}

float4 MlaaBlend(float4 position)
{
  const int2 pixel = position.xy;
  float4 color = g_txInitialImage.Load(int3(pixel, 0));
  color = MlaaBlendEdge(color, g_txHorzCount, pixel, pixel, int2(0, -1), int2(-1, 0));
  color = MlaaBlendEdge(color, g_txHorzCount, pixel, pixel + int2(0, 1), int2(0, -1), int2(-1, 0));
  color = MlaaBlendEdge(color, g_txVertCount, pixel, pixel, int2(1, 0), int2(0, 1));
  color = MlaaBlendEdge(color, g_txVertCount, pixel, pixel + int2(-1, 0), int2(1, 0), int2(0, 1));
  return color;
}

#endif  // SRC_TWATTILA_MLAA_BLEND_PS_HLSLI_
