// Half the pixels a frame, the others the next: which ones. `field` is RTXDI's (1: the pixels with an odd x + y, 2: with an even one, 0: every
// pixel), Black's in every use here, made from the number NRD counts by (nrd_settings.hpp NrdCheckerboardField), so that they are the pixels
// NRD's BLACK holds light for [NV: RTXDI-Library Checkerboard.hlsli:16-26, ReSTIRDI.cpp:257-271; NRD REBLUR_Common_SpatialFilter.hlsli:76-83;
// both together: RTXDI FullSample SceneRenderer.cpp:1499-1511]. Tested: test/tw_nrd_checkerboard.
#ifndef TW_RT_CHECKERBOARD_HLSLI_
#define TW_RT_CHECKERBOARD_HLSLI_

// The pixel of a place in the half wide picture of the traced ones [NV: ReservoirAddressing.hlsli:24-32].
uint2 CheckerboardPixel(uint2 packed_place, uint field) {
  return (field == 0u) ? packed_place : uint2((packed_place.x << 1u) + ((packed_place.y + field) & 1u), packed_place.y);
}

// Where a pixel's light lies in that picture [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:403-416, :729-737].
uint2 CheckerboardPlace(uint2 pixel, uint field) { return uint2((field == 0u) ? pixel.x : (pixel.x >> 1u), pixel.y); }

bool CheckerboardTraced(uint2 pixel, uint field) { return field == 0u || ((pixel.x + pixel.y) & 1u) == (field & 1u); }

// The traced pixel a reader of the untraced `pixel` goes to, its pair in the row [NV: RTXDI-Library Checkerboard.hlsli:27-36
// RTXDI_ActivateCheckerboardPixel, a neighbour in the row]. Past an odd width's edge: outside, nothing is read there.
uint2 CheckerboardActive(uint2 pixel, uint field) { return CheckerboardPixel(CheckerboardPlace(pixel, field), field); }

#endif  // TW_RT_CHECKERBOARD_HLSLI_
