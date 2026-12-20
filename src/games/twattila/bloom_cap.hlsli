#ifndef SRC_TWATTILA_BLOOM_CAP_HLSLI_
#define SRC_TWATTILA_BLOOM_CAP_HLSLI_

// hdr_tone_mapper's high pass (bloom source, both cutoffs) in Attila, Thrones of Britannia, Warhammer, Warhammer II, Troy
// and Pharaoh. Include after the game's shared.h (HDR). The game caps every pixel's bloom at luminance 25, invisible
// in SDR (the frame clips) but in HDR every bright source gets the same flat halo. HDR: stock up to 25, then a
// logarithm (100 -> 75, 1000 -> 158), so brighter sources keep brighter bloom without fireflies. Not a shoulder from its
// start: its slope at 25 is 1 / ln 2 = 1.44, so 25 - 50 comes out above the source (36 -> 38.2), 50 as it is, only
// more below it. [OURS: the game has the SDR cap alone]
float3 CapBloomSource(float3 bloom_source) {
  float luminance = dot(bloom_source, float3(0.212599993f, 0.715200007f, 0.0722000003f));
  if (luminance <= 25.f) return bloom_source;
  // Rendering Mode SDR: the game's cap in its own order (x 25, then / luminance), bit for bit.
  if (HDR < 1.f) return bloom_source * 25.f / luminance;
  return bloom_source * ((25.f + 25.f * log2(luminance / 25.f)) / luminance);
}

#endif  // SRC_TWATTILA_BLOOM_CAP_HLSLI_
