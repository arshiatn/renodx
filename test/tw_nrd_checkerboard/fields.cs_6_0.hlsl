// The pixels three texts trace or hold in one frame (tests.cpp): the helper's own (rt_checkerboard.hlsli), RTXDI's and NRD's.
#include "ml.hlsli"
#include "Rtxdi/RtxdiParameters.h"
#include "Rtxdi/Utils/Checkerboard.hlsli"
#include "Rtxdi/Utils/ReservoirAddressing.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_checkerboard.hlsli"

cbuffer Case : register(b0) {
  uint width;
  uint height;
  uint frame_index;       // NRD's CommonSettings::frameIndex
  uint field;             // nrd_settings.hpp NrdCheckerboardField of it
  uint held;              // the value CheckerBoard has at the pixels NRD holds: BLACK 0, WHITE 1 [NV: NRD Reblur.cpp:306-318, the diffuse signal]
  uint block_row_pitch;   // RTXDI_ReservoirBufferParameters
  uint array_pitch;
};
RWByteAddressBuffer counts : register(u0);

void Count(uint row, bool wrong) {
  if (wrong) counts.InterlockedAdd(row * 4u, 1u);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 pixel = id.xy;
  if (pixel.x >= width || pixel.y >= height) return;
  const bool traced = CheckerboardTraced(pixel, field);
  Count(0u, traced);
  Count(1u, traced != (Sequence::CheckerBoard(pixel, frame_index) == held));
  Count(2u, traced != RTXDI_IsActiveCheckerboardPixel(pixel, false, field));
  Count(3u, any(CheckerboardPlace(pixel, field) != RTXDI_PixelPosToReservoirPos(pixel, field)));
  if (traced) Count(4u, any(CheckerboardPixel(CheckerboardPlace(pixel, field), field) != pixel));
  // A reader of an untraced pixel goes to a traced one beside it, of a traced one stays.
  const uint2 active = CheckerboardActive(pixel, field);
  Count(7u, !RTXDI_IsActiveCheckerboardPixel(active, false, field) || active.y != pixel.y || abs((int)active.x - (int)pixel.x) != (traced ? 0 : 1));
  if (pixel.x >= (width + 1u) / 2u) return;
  RTXDI_ReservoirBufferParameters parameters = (RTXDI_ReservoirBufferParameters)0;
  parameters.reservoirBlockRowPitch = block_row_pitch;
  parameters.reservoirArrayPitch = array_pitch;
  Count(5u, any(CheckerboardPixel(pixel, field) != RTXDI_ReservoirPosToPixelPos(pixel, field)));
  Count(6u, RTXDI_ReservoirPositionToPointer(parameters, pixel, 0u) >= array_pitch);
}
