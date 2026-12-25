// Ray tracing's capture versions (rt_core.hpp): an alpha-tested vertex for the stream output, its world position and in w
// its UV as two halves.

#include "./dlaa_helper/rt_corner_places.h"

// A float as a half's bits (truncated; tiny values 0, huge ones infinite). RT_CAPTURE_UV_NEAREST, defined before this file: the
// nearest one, for UVs that are 32-bit floats (grass, the campaign's plants and trees, a card's worked out here). A half stays itself both ways.
uint RtHalfBits(float value)
{
#if defined(RT_CAPTURE_UV_NEAREST)
  const uint bits = asuint(value) + 0x1000;
#else
  const uint bits = asuint(value);
#endif
  const uint sign = (bits >> 16) & 0x8000;
  const int exponent = int((bits >> 23) & 0xFF) - 112;
  if (exponent <= 0) return sign;
  if (exponent >= 31) return sign | 0x7C00;
  return sign | (uint(exponent) << 10) | ((bits >> 13) & 0x3FF);
}

float4 RtWorldUv(float3 world, float2 uv)
{
  return float4(world, asfloat(RtHalfBits(uv.x) | (RtHalfBits(uv.y) << 16)));
}

// What the game cuts off a soldier (dlaa_bridge.h RT_SEVERED): below 0, its pixel shader drops it.
float RtSevered(float value, float limit)
{
  return value - limit;
}
