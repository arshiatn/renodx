/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One march for GT-VBAO and GT-VBGI (R-745, design d_gtvb_unified_build_1204.md; OURS: Therrien, Levesque and Gilet's
// Algorithm 1 (arXiv 2301.11376) runs AO and GI in one loop over one mask with this frame's light; Total War's sun
// shaders need the AO before the light exists, so the AO's march (bitmask_ssao.hlsli, GTVB_UNIFIED) records where the
// light is and how much counts, and the GI pass (light_bounce_trace.hlsli) gathers this frame's light from the records
// after the first sun draw). The layouts both passes share: the AO writes them at u1-u3, the GI reads them at t60-t62.
// A GI texel g has a recording AO texel a = round(g x r) (r = SI.gtvb_ratio, the GI's texel over the AO's, >= 1), and
// a records only if round(a / r) == g: one AO texel a GI texel, the same display pixel at integer r (sec. 3.2).

// A record (one uint): the level-0 GI texel the sample's light sits in (x 12 bits, y 12), the GI level it reads (3)
// and the sectors it is the first to cover, less one (5).
uint GtvbPackRecord(uint2 texel, uint level, uint sectors) {
  return (texel.x & 0xFFFu) | ((texel.y & 0xFFFu) << 12) | ((level & 7u) << 24) | ((sectors - 1u) << 27);
}

// GtvbPackRecord's fields back.
struct GtvbRecord {
  uint2 texel;
  uint level;
  uint sectors;
};

GtvbRecord GtvbUnpackRecord(uint packed) {
  GtvbRecord record;
  record.texel = uint2(packed & 0xFFFu, (packed >> 12) & 0xFFFu);
  record.level = (packed >> 24) & 7u;
  record.sectors = (packed >> 27) + 1u;
  return record;
}

// The receiver's bits: the frame stamp (SI.gtvb_stamp, 20 bits), then the flags, then the slices less one.
static const uint GTVB_STAMP_MASK = 0xFFFFFu;
static const uint GTVB_MARCHED = 1u << 20;   // the AO marched here (not the sky, its reach at least one AO pixel)
static const uint GTVB_NEAR = 1u << 21;      // too few AO steps inside the GI's reach (SI.gtvb_near_min): no records
static const uint GTVB_OVERFLOW = 1u << 22;  // a slice found more fresh samples than SI.gtvb_record_cap
static const uint GTVB_SLICES_SHIFT = 23;    // 3 bits

// Per recording GI texel (20 B).
struct GtvbReceiver {
  uint bits;
  float reach;      // the AO's screen reach in GI texels (the GI pass's tail starts past it)
  float3 position;  // the AO's receiver position (view space): the GI pass checks it is its own texel's surface
};

// Per recording GI texel and AO slice: what the GI pass's tail goes on from (76 B).
struct GtvbSlice {
  float2 screen_direction;
  float normal_angle;
  float cos_normal;
  float jitter;
  uint gi_occluded;  // the GI's mask at the AO's last step
  uint count;        // records written (at most SI.gtvb_record_cap)
  float3 occluder_minus_start;
  float3 occluder_minus_previous;
  float3 occluder_plus_start;
  float3 occluder_plus_previous;
};

// The GI texel's place in the buffers. With the GI's Checkerboard only the traced half of the 16 x 16 blocks records
// (one of each horizontal pair: the block's x / 2), so the buffers hold half the texture.
uint GtvbTexelIndex(uint2 texel) {
  const uint width = (uint)SI.gtvb_gi_width;
  const uint2 block = texel / 16u;
  const uint row_blocks = ((width + 15u) / 16u + 1u) / 2u;
  return (SI.gtvb_parity_frame < 0.f) ? (texel.y * width + texel.x)
                                      : (((block.y * row_blocks + block.x / 2u) * 16u + texel.y % 16u) * 16u + texel.x % 16u);
}
