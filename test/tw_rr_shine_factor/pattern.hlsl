/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_rr_shine_factor's wall (tests.cpp): one ray a pixel on eight squares whose roughness changes from place to place, and two for the
// controls, in a light whose mean is known exactly. The shine's own colour is the same value in the picture and in the guide; only the guide gets RTX Remix' factor.
#include "../../src/games/twattila/rr_specular.hlsli"
#include "../tw_rr_wall.hlsli"

cbuffer Frame : register(b0) {
  uint2 size;             // the inputs'
  float2 jitter;          // render pixels
  uint frame;
  uint seed;
  float slide;            // render pixels a frame, to the right
  uint guide;             // what the shine guide holds, the GUIDE_ values
  float roughness_steps;  // of the roughness guide: 255 or 65535
  uint probe;             // 1: the squares 1 to 5 hold PROBED and a shine colour of 1, so that the guide holds the factor alone
  float motion_sign;      // 1; planted fault: -1
  float hit_metres;       // the shine's hit distance
};

static const uint GUIDE_PLAIN = 0u;   // the shine's colour, NVIDIA's guide
static const uint GUIDE_FACTOR = 1u;  // times the factor, ended at 1
static const uint GUIDE_OPEN = 2u;    // times the factor, not ended
static const uint GUIDE_NONE = 3u;    // 0; on the inlay its flat mean
static const uint GUIDE_ALPHA = 4u;   // planted fault: the factor of alpha, ended at 1

static const float PROBED[5] = {0.f, 0.0842f, 0.15f, 0.5f, 1.f};
static const float WAVE = 40.f;     // of the light round the wall, a radian
static const float SHINE = 8.f;     // its mean: at 1 the matte part's noise would hide the shine's detail
static const float SLOPE = 0.57735027f / 1080.f;  // tan 30 degrees over half the picture's height

float Ripple(float along, float period) { return sin(along * (2.f * PI / period)); }

// The inlay's cells of 4 x 4 output pixels, bright metal or dark. tests.cpp has the same.
bool Bright(float2 inside) {
  const uint2 cell = uint2((inside + HALF_SQUARE) / 4.f);
  uint bits = (cell.x | (cell.y << 8)) * 0x9E3779B1u;
  bits ^= bits >> 15;
  bits *= 0x85EBCA77u;
  return ((bits ^ (bits >> 13)) & 1u) != 0u;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  const float2 place = WallPlace(id.xy, size.x, jitter);  // on the screen: the light and the eye stay, the wall slides
  float2 inside;
  const uint square = SquareAt(float2(place.x - slide * frame * (OUTPUT_WIDTH / size.x), place.y), inside);

  float rough = 0.5f;  // the wall beside the squares
  float f0 = 0.04f;
  float matte = 0.2f;
  if (square == 1u || square == 3u) rough = 0.35f + 0.2f * Ripple(inside.x, 8.f);
  if (square == 2u) rough = 0.35f + 0.2f * Ripple(inside.x, 24.f);
  if (square == 4u) rough = (inside.x < 0.f) ? 0.05f : 0.4f;
  if (square == 5u) rough = 0.3f;
  if (square == 6u) {
    rough = 0.9f;
    matte = 0.25f + 0.15f * Ripple(inside.x, 8.f);
  }
  if (square == 7u) rough = 0.202f + 0.118f * Ripple(inside.x, 8.f);
  if (square == 8u) {
    rough = 0.03f;
    f0 = 0.02f;
  }
  if (square == 3u) f0 = 0.9f;
  if (square == 3u || square == 8u || square == 9u) matte = 0.f;
  if (square == 9u) {
    rough = 0.35f;
    f0 = Bright(inside) ? 0.9f : 0.2f;
  }

  const float2 tangent = (place - float2(1920.f, 1080.f)) * SLOPE;
  const float cosine = rsqrt(1.f + dot(tangent, tangent));
  float shine = RrSpecularAlbedo(f0, rough, cosine).x;
  if (probe != 0u && square >= 1u && square <= 5u) {
    rough = PROBED[square - 1u];
    shine = 1.f;
  }

  // One draw round the mirrored direction, a Gaussian as wide as the lobe (radians) [Box and Muller 1958].
  const float3 random = Random(id.xy, frame, seed, 0u);
  const float width = 0.5f * rough * rough + 0.002f;
  const float seen = atan(tangent.x) + width * sqrt(-2.f * log(1.f - random.y)) * cos(2.f * PI * random.z);
  const float light = (square == 9u) ? SparseRay(random.x) : 1.f + 0.9f * sin(WAVE * seen);
  color[id.xy] = float4((matte * OneRay(random.x) + shine * SHINE * light).xxx, 1.f);

  // RTX Remix a437ee8 prepare_ray_reconstruction.comp.slang:87-92: .15 x (1 / (r + .1)) ^ 1.5, r the roughness guide's own value.
  const float held = floor(rough * roughness_steps + 0.5f) / roughness_steps;
  const float read = (guide == GUIDE_ALPHA) ? held * held : held;
  float shown = shine;
  if (guide == GUIDE_NONE) shown = (square == 9u) ? RrSpecularAlbedo(0.55f, rough, cosine).x : 0.f;  // linear in f0: .55 gives the mean of .9 and .2
  if (guide == GUIDE_FACTOR || guide == GUIDE_OPEN || guide == GUIDE_ALPHA) shown *= 0.15f * pow(abs(1.f / (read + 0.1f)), 1.5f);
  if (guide == GUIDE_FACTOR || guide == GUIDE_ALPHA) shown = saturate(shown);

  depth[id.xy] = HardwareDepth(20.f);
  motion[id.xy] = float2(-((square == 10u) ? 3.f * size.x / OUTPUT_WIDTH : slide) * motion_sign, 0.f);  // where it was, from where it is
  diffuse_albedo[id.xy] = RrDiffuseAlbedo(matte, shown);
  specular_albedo[id.xy] = shown;
  normals[id.xy] = float4(0.f, 0.f, -1.f, 0.f);
  roughness[id.xy] = held;
  extra[id.xy] = hit_metres;
  if (square == 10u) {  // tw_rr_forget's square 8: matte, 3 output pixels a frame whatever the wall does, no reflection
    const float3 texel = TextureA(float2(place.x - 3.f * frame, place.y));
    color[id.xy] = float4(texel * OneRay(random.x), 1.f);
    diffuse_albedo[id.xy] = texel;
    specular_albedo[id.xy] = 0.04f;
    roughness[id.xy] = floor(0.9f * roughness_steps + 0.5f) / roughness_steps;
    extra[id.xy] = 0.f;
  }
}
