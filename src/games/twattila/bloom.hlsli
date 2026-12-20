#ifndef SRC_TWATTILA_BLOOM_HLSLI_
#define SRC_TWATTILA_BLOOM_HLSLI_

#include "./shared.h"
#include "./bloom_cap.hlsli"

// The game's high pass of one source pixel (its luminance in alpha) above `cutoff` (the auto exposure's or the constant
// tone map's threshold).
float4 BloomHighPassTap(float4 source, float cutoff) {
  const float3 bloom = max(0.f, CapBloomSource(source.rgb * source.a / cutoff - source.rgb));
  return float4((source.a >= cutoff) ? bloom : 0.f, 1.f);
}

#include "./bloom_filter.hlsli"

#endif  // SRC_TWATTILA_BLOOM_HLSLI_
