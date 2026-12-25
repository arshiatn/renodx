#ifndef SRC_GAMES_TWATTILA_SKY_CLEAN_HLSLI_
#define SRC_GAMES_TWATTILA_SKY_CLEAN_HLSLI_

/*
 * Copyright 2021 Google LLC
 * SPDX-License-Identifier: Apache-2.0
 */

// Sky Debanding: Google's Adaptive Debanding Filter (github.com/google/bband-adaband; Tu, Lin, Wang, Adsumilli, Bovik: arXiv
// 2009.10804) over a game's sky picture, once, changed by us:
// - It runs on every texel but texture (the original: on the pixels of a band it found), with the largest window to start with.
//   [OURS OP-420: without the original's band finder: a packed block holds four values, so no area of one code exists for it]
// - Each colour alone, where the original filters a video's brightness.
//   The file is RGB and its colours step at different places [REF: the paper, section III: it "could also be applied to each color";
//   FFmpeg vf_deband.c without coupling: each plane by its own test].
// - The change is limited, not refused (projection onto the allowed interval: Zakhor 1992; Luzardo and others 2017).
// In tiles, by the CPU's order (sky_clean.hpp): for each round the tile's running sums (sky_clean_sums), then the filter (sky_clean).

static const int LARGEST_WINDOW = 64;  // half a window, as Google's max_half_ws
static const uint FIXED_POINT = 512u;  // a value's unit is 1/512 code: the sum of the largest window, 129 x 129 x 255 x 512, fits 32 bits

cbuffer SkyClean : register(b0) {
  int2 tile_origin;      // the tile's first texel in the picture
  int2 picture_size;
  int border;            // texels around the tile that the rounds read: LARGEST_WINDOW for each
  int side;              // the square of texels worked on: the tile with its border
  uint round_index;
  uint round_count;
  uint columns;          // the sums' second pass: down the columns
  uint wraps;            // the game's sampler repeats the picture along x
  uint srgb;             // the game's view decodes sRGB
  uint variance_limit;   // in codes^2
  float change_limit;    // in codes, from the file's code
  uint texture_limit;    // a Sobel gradient's square, in codes^2
  float grain;           // in codes
};

struct Sums {
  uint3 values;   // they wrap around; a window's difference fits
  uint3 squares;  // of the file's codes, in the first round
};

struct Texel {
  uint codes;    // the file's: R, G, B, 8 bits each
  uint windows;  // half of each colour's largest calm window, 8 bits each
  uint3 value;   // the last round's
};

Texture2D<float4> picture : register(t0);
RWTexture2D<float4> clean : register(u0);
RWStructuredBuffer<Sums> sums : register(u1);
RWStructuredBuffer<Texel> texels : register(u2);

// A place is a texel of that square, a texel one of the picture.
uint Index(int2 place) {
  return uint(place.y * side + place.x);
}

// The first place this round's sums cover: each round reads one largest window less of the border.
int FirstPlace() {
  return int(round_index) * LARGEST_WINDOW;
}

// Past the picture's edge its last texel again (Google's padding); around the sky where the game's sampler repeats.
int2 PictureTexel(int2 place) {
  const int2 texel = tile_origin + place - border;
  const int2 inside = clamp(texel, 0, picture_size - 1);
  const uint around = uint(texel.x + border * picture_size.x) % uint(picture_size.x);  // no less than -border before
  return int2((wraps != 0u) ? int(around) : inside.x, inside.y);
}

uint3 Unpack(uint packed) {
  return (packed >> uint3(0u, 8u, 16u)) & 0xFFu;
}

uint Pack(uint3 values) {
  return values.r | (values.g << 8u) | (values.b << 16u);
}

#endif  // SRC_GAMES_TWATTILA_SKY_CLEAN_HLSLI_
