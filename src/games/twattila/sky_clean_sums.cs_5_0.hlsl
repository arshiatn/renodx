/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Sky Debanding's running sums (sky_clean.hlsli): along each row, then down each column, so that any window's sum is four reads.
// Google's integral image, in whole numbers. One thread a line. The first round reads the picture, the others the round before.
#include "../../shaders/color/srgb.hlsl"
#include "./sky_clean.hlsli"

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const int first = FirstPlace();
  const int end = side - first;
  const int line_place = first + int(id.x);
  if (line_place >= end) return;
  uint3 values = 0u;
  uint3 squares = 0u;
  [loop]
  for (int along = first; along < end; ++along) {
    const int2 place = (columns != 0u) ? int2(line_place, along) : int2(along, line_place);
    const uint index = Index(place);
    [branch]
    if (columns != 0u) {
      values += sums[index].values;
      squares += sums[index].squares;
    } else if (round_index == 0u) {
      const float3 color = saturate(picture.Load(int3(PictureTexel(place), 0)).rgb);
      const uint3 codes = uint3(round(((srgb != 0u) ? renodx::color::srgb::Encode(color) : color) * 255.f));
      texels[index].codes = Pack(codes);
      values += codes * FIXED_POINT;
      squares += codes * codes;
    } else {
      values += texels[index].value;
    }
    sums[index].values = values;
    sums[index].squares = squares;
  }
}
