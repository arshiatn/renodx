/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's 0x077B8740: a pixel's list of blended leaves and grass, sorted and laid over the scene, but for the pixels where the rays answered
// (see_through.hpp). Without an answer the same bits as the game's.
#include "./see_through_lay.hlsli"

struct Fragment
{
  uint light;
  uint depth_alpha;  // the depth's 24 bits, then the alpha's 8
  uint next;
};

Buffer<uint> heads : register(t0);
StructuredBuffer<Fragment> fragments : register(t1);

static const uint LIST_END = 0xFFFFFFFFu;
static const uint LIST_FULL = 0xFFFFFFFEu;  // the game's memory for all lists was full at this pixel
static const uint MOST_READ = 64u;
static const uint MOST_SORTED = 32u;

float4 main(float4 position : SV_Position) : SV_Target
{
  const uint2 pixel = uint2(position.xy);
  uint next = heads[uint(float(pixel.y) * floor(g_screen_size.x) + float(pixel.x))];
  if (next == LIST_END) discard;
  float4 laid;
  if (RaysAnswer(pixel, laid)) return laid;
  if (next == LIST_FULL) discard;

  uint sorted[(MOST_SORTED + 1u) * 2u];  // light, then depth and alpha
  // No [loop] on these: with it fxc 10.1 takes the first for one that ends at once and leaves the sums out.
  uint count = 0u;
  uint read = 0u;
  while (next != LIST_END && read < MOST_READ)
  {
    const Fragment fragment = fragments[next];
    sorted[count * 2u] = fragment.light;
    sorted[count * 2u + 1u] = fragment.depth_alpha;
    int at = int(count);
    while (at > 0)
    {
      const uint2 nearer = uint2(sorted[(at - 1) * 2], sorted[(at - 1) * 2 + 1]);
      const uint2 here = uint2(sorted[at * 2], sorted[at * 2 + 1]);
      if ((here.y >> 8) >= (nearer.y >> 8)) break;
      sorted[(at - 1) * 2] = here.x;
      sorted[(at - 1) * 2 + 1] = here.y;
      sorted[at * 2] = nearer.x;
      sorted[at * 2 + 1] = nearer.y;
      --at;
    }
    next = fragment.next;
    ++read;
    count = min(count + 1u, MOST_SORTED);
  }

  float3 light = 0.f;
  float covered = 0.f;
  if (count != 0u)
  {
    light = GameLight(sorted[0]);
    covered = float(sorted[1] & 255u) * (1.f / 255.f);
  }
  uint layer = 1u;
  while (layer < count && covered < 0.99f)
  {
    const float alpha = float(sorted[layer * 2u + 1u] & 255u);
    light = (1.f - covered) * GameLight(sorted[layer * 2u]) + light;
    covered = -covered * (alpha * (1.f / 255.f)) + (alpha * (1.f / 255.f) + covered);
    ++layer;
  }
  return float4(light, saturate(covered));
}
