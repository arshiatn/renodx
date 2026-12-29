/*
 * Copyright 2021 Google LLC
 * SPDX-License-Identifier: Apache-2.0
 */

// Sky Debanding's filter (sky_clean.hlsli), changed by us from Google's find_adaptive_window_size.m and video_postproc_deband_frame.m:
// 1. Half a window of 64 texels, halved while the variance of the file's codes in it is over the limit, for each colour (first round).
// 2. The mean over a window of random size up to that, one draw a texel for good, limited to `change_limit` codes from the file's.
// The last round adds the grain before the limit, keeps the file's value on texture (the paper's rule; what counts as texture is
// BBAD_I.m's: a gradient over 12 codes in at least 5 of 3 x 3 texels) and writes the copy as the game's view gives its numbers, alpha too.
#include "../../shaders/color/srgb.hlsl"
#include "./output_dither.hlsli"
#include "./sky_clean.hlsli"

Sums SumsTo(int2 place) {
  Sums none = {uint3(0u, 0u, 0u), uint3(0u, 0u, 0u)};
  if (any(place < FirstPlace())) return none;
  return sums[Index(place)];
}

// The sums over the window of (2 x half_window + 1)^2 texels.
Sums Window(int2 center, int half_window) {
  const int2 before = center - half_window - 1;
  const int2 last = center + half_window;
  const Sums whole = SumsTo(last);
  const Sums left = SumsTo(int2(before.x, last.y));
  const Sums above = SumsTo(int2(last.x, before.y));
  const Sums corner = SumsTo(before);
  Sums window;
  window.values = whole.values - left.values - above.values + corner.values;
  window.squares = whole.squares - left.squares - above.squares + corner.squares;
  return window;
}

// count x b > c x c in 64 bits (a float's 24 bits would take some windows for calm ones); count below 2^16, c below 2^24.
bool3 ProductOver(uint count, uint3 b, uint3 c) {
  const uint3 high = (count * (b >> 16u) + ((count * (b & 0xFFFFu)) >> 16u)) >> 16u;
  const uint3 low_half = c & 0xFFFFu;
  const uint3 high_half = c >> 16u;
  const uint3 square_high = high_half * high_half + ((2u * low_half * high_half + ((low_half * low_half) >> 16u)) >> 16u);
  return (high > square_high) || ((high == square_high) && (count * b > c * c));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const int first = FirstPlace() + LARGEST_WINDOW;
  const int2 place = first + int2(id.xy);
  if (any(place >= side - first)) return;
  const bool last_round = (round_index + 1u == round_count);
  const int2 place_of_first_texel = border - tile_origin;
  // Past the picture's edge: its last texel's result.
  int2 center = clamp(place, place_of_first_texel, place_of_first_texel + picture_size - 1);
  if (last_round && any(center != place)) return;
  if (wraps != 0u) center.x = place.x;
  const int2 texel = PictureTexel(place);
  const uint index = Index(place);
  const uint center_index = Index(center);
  const uint3 codes = Unpack(texels[center_index].codes);

  uint3 windows = uint(LARGEST_WINDOW);
  [branch]
  if (round_index == 0u) {
    bool3 shrinking = true;
    [loop]
    for (uint half_window = LARGEST_WINDOW; half_window > 1u && any(shrinking); half_window >>= 1u) {
      const uint count = (2u * half_window + 1u) * (2u * half_window + 1u);
      const Sums window = Window(center, int(half_window));
      // squares / (n - 1) - sum^2 / (n (n - 1)) > limit, in whole numbers.
      const uint calm = variance_limit * (count - 1u);
      shrinking = shrinking && (window.squares > calm)
                  && ProductOver(count, window.squares - min(calm, window.squares), window.values / FIXED_POINT);
      windows = shrinking ? (half_window >> 1u) : windows;
    }
    texels[index].windows = Pack(windows);
  } else {
    windows = Unpack(texels[center_index].windows);
  }

  float3 change;
  [unroll]
  for (uint channel = 0u; channel < 3u; ++channel) {
    const uint half_window = 1u + (DitherHash(uint3(texel, round_index * 3u + channel)) % windows[channel]);
    const uint count = (2u * half_window + 1u) * (2u * half_window + 1u);
    const uint sum = Window(center, int(half_window)).values[channel];
    // The whole part apart: a float holds the rest exactly enough.
    const uint whole = sum / (count * FIXED_POINT);
    change[channel] = float(int(whole) - int(codes[channel])) + float(sum - whole * count * FIXED_POINT) / float(count * FIXED_POINT);
  }
  change = clamp(change, -change_limit, change_limit);
  if (!last_round) {
    texels[index].value = uint3(round((float3(codes) + change) * float(FIXED_POINT)));
    return;
  }

  // One number for the three colours, from a set of its own.
  const float noise = float(DitherHash(uint3(texel, round_count * 3u))) * (2.f / 4294967296.f) - 1.f;
  change = clamp(change + grain * noise, -change_limit, change_limit);

  uint3 steep = 0u;
  [unroll]
  for (int row = -1; row <= 1; ++row) {
    [unroll]
    for (int column = -1; column <= 1; ++column) {
      const int2 at = place + int2(column, row);
      const int3 upper_left = int3(Unpack(texels[Index(at + int2(-1, -1))].codes));
      const int3 upper_right = int3(Unpack(texels[Index(at + int2(1, -1))].codes));
      const int3 lower_left = int3(Unpack(texels[Index(at + int2(-1, 1))].codes));
      const int3 lower_right = int3(Unpack(texels[Index(at + int2(1, 1))].codes));
      const int3 across = upper_right + lower_right - upper_left - lower_left
                          + 2 * (int3(Unpack(texels[Index(at + int2(1, 0))].codes)) - int3(Unpack(texels[Index(at + int2(-1, 0))].codes)));
      const int3 down = lower_left + lower_right - upper_left - upper_right
                        + 2 * (int3(Unpack(texels[Index(at + int2(0, 1))].codes)) - int3(Unpack(texels[Index(at + int2(0, -1))].codes)));
      steep += (uint3(across * across + down * down) > texture_limit) ? 1u : 0u;
    }
  }

  const float4 file = picture.Load(int3(texel, 0));
  const float3 filtered = saturate((float3(codes) + change) / 255.f);
  clean[texel] = float4((steep >= 5u) ? file.rgb : ((srgb != 0u) ? renodx::color::srgb::Decode(filtered) : filtered), file.a);
}
