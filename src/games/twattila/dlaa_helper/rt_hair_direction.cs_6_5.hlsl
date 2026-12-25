/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The direction of the strands painted on a hair texture (R-2955, R-2953), once a texture: at every texel (cos 2a, sin 2a) x how sure
// it is (0 to 1), a = the angle of the strands from the texture's right to its bottom, in texels.
// The filter is HairCS 4.1's [PUB: arXiv 2609.16465, after Paris et al., "Capture of Hair Geometry from Multiple Images", SIGGRAPH
// 2004]: grey, high-pass, the answer of a cosine and a sine Gabor filter in every direction; each texel keeps its own best one [PUB:
// Chai et al., "Single-View Hair Modeling for Portrait Manipulation", SIGGRAPH 2012].
// 32 directions as Chai et al. [OURS OP-319: HairCS names no sizes: waves of 3, 5 and 8 texels, bells half a wave wide and 1.8 x as long,
// high-pass over 6 texels, the mean over 2].
// HAIR_DIRECTION_STEPS dispatches (`number` 0, 1, ...) over the texture's largest loaded level, each after the one before.
// `painting`: that level as mip 0, the numbers as stored (a view without sRGB): in linear light the error at 90 % of the texels grows by
// 6 degrees.

#include "rt_hair_strands.h"

Texture2D<float4> painting : register(t0);
RWTexture2D<float4> picture : register(u0);  // both as large as the texture, 32-bit floats
RWTexture2D<float4> answers : register(u1);
RWTexture2D<float2> field : register(u2);  // R16G16_SNORM

cbuffer Dispatch : register(b0) {
  uint number;
  float cut_off;  // a texel below it is a hole: the draw's own alpha test, 0.5 without one
};

static const uint FIRST_DIRECTION = 4u;
static const uint DIRECTIONS = HAIR_DIRECTION_STEPS - FIRST_DIRECTION - 2u;
static const float WAVES[3] = {3.f, 5.f, 8.f};
static const float ALONG = 1.8f;  // the filter's bell is so much longer along the strands than across
static const float HIGH_PASS = 6.f;
static const float MEAN = 2.f;

// Hair textures repeat: a filter reads on from the other side.
uint2 Wrapped(float2 place, float2 size) { return uint2(place - (size * floor(place / size))); }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float2 size;
  painting.GetDimensions(size.x, size.y);
  const uint2 texel = id.xy;
  if (any(float2(texel) >= size)) return;
  const float2 centre = float2(texel) + 0.5f;

  if (number >= FIRST_DIRECTION && number < FIRST_DIRECTION + DIRECTIONS) {
    // The length of cosine and sine answer is how strongly the grey waves across the direction, wherever a strand's middle lies.
    const uint direction = number - FIRST_DIRECTION;
    const float angle = (HAIR_TAU * 0.5f) * (float(direction) / float(DIRECTIONS));
    const float2 along = float2(cos(angle), sin(angle));
    const int reach = int(ceil(3.f * ALONG * 0.5f * WAVES[2]));
    float2 answer[3] = {float2(0.f, 0.f), float2(0.f, 0.f), float2(0.f, 0.f)};
    for (int y = 0; y <= reach; ++y) {
      for (int x = (y == 0) ? 0 : -reach; x <= reach; ++x) {
        // The texel and the one opposite: the cosine is the same there, the sine turned over.
        const float grey = picture[Wrapped(centre + float2(x, y), size)].x;
        const float opposite = (x == 0 && y == 0) ? 0.f : picture[Wrapped(centre - float2(x, y), size)].x;
        const float2 place = float2(dot(along, float2(x, y)), (along.x * float(y)) - (along.y * float(x)));
        [unroll]
        for (uint wave = 0u; wave < 3u; ++wave) {
          const float bell = 0.5f * WAVES[wave];
          const float2 distances = place / (bell * float2(ALONG, 1.f));
          float2 waves;
          sincos(HAIR_TAU * place.y / WAVES[wave], waves.y, waves.x);
          answer[wave] += waves * float2(grey + opposite, grey - opposite) * (exp(-0.5f * dot(distances, distances)) / (HAIR_TAU * ALONG * bell * bell));
        }
      }
    }
    const float strength = length(answer[0]) + length(answer[1]) + length(answer[2]);
    // x the best answer, y its direction's number, z the sum of all.
    float4 kept = (direction == 0u) ? float4(-1.f, 0.f, 0.f, 0.f) : answers[texel];
    if (strength > kept.x) kept.xy = float2(strength, direction);
    kept.z += strength;
    answers[texel] = kept;
    return;
  }

  // Everything else is one half, across or down, of a mean under a bell.
  const bool down = (number & 1u) != 0u;
  const float bell = (number < FIRST_DIRECTION) ? HIGH_PASS : MEAN;
  const int reach = int(ceil(3.f * bell));
  float4 mean = 0.f;  // w: the weights
  for (int offset = -reach; offset <= reach; ++offset) {
    const uint2 there = Wrapped(centre + (down ? float2(0.f, offset) : float2(offset, 0.f)), size);
    float3 value = 0.f;
    if (number == 0u) {
      const float4 colour = painting.Load(uint3(there, 0u));
      if (colour.a >= cut_off) value.xy = float2(1.f, dot(colour.rgb, 1.f / 3.f));
    } else if (number == 1u || number == 3u) {
      value.xy = (number == 1u) ? answers[there].xy : answers[there].xx;
    } else if (number == 2u) {
      const float4 around = picture[there];  // share of hair, mean grey, grey, hair
      value.x = (around.z - around.y) * (around.z - around.y) * around.w;
    } else if (number == FIRST_DIRECTION + DIRECTIONS) {
      const float4 kept = answers[there];
      const float turned = HAIR_TAU * (kept.y / float(DIRECTIONS));  // twice the angle
      const float beat = max(kept.x - (kept.z / float(DIRECTIONS)), 0.f);  // the best against the mean one: the weight
      value = float3(cos(turned), sin(turned), 1.f) * beat;
    } else {
      value = picture[there].xyz;
    }
    const float weight = exp(-0.5f * (float(offset) / bell) * (float(offset) / bell));
    mean += float4(value, 1.f) * weight;
  }
  mean.xyz /= mean.w;

  if (number == 0u) {
    const float4 colour = painting.Load(uint3(texel, 0u));
    answers[texel] = float4(mean.xy, dot(colour.rgb, 1.f / 3.f), (colour.a >= cut_off) ? 1.f : 0.f);
  } else if (number == 1u) {
    const float share = max(mean.x, 1e-3f);
    picture[texel] = float4(share, mean.y / share, answers[texel].zw);
  } else if (number == 2u) {
    const float4 here = picture[texel];
    answers[texel] = float4(mean.x, here.z - here.y, here.x, here.w);
  } else if (number == 3u) {
    // The same contrast everywhere; a hole is dark, so the edges of a cut-out help.
    const float4 here = answers[texel];
    picture[texel] = float4((here.w != 0.f) ? here.y / sqrt((mean.x / here.z) + 1e-5f) : -1.f, 0.f, 0.f, 0.f);
  } else if (number == FIRST_DIRECTION + DIRECTIONS) {
    picture[texel] = float4(mean.xyz, 0.f);
  } else {
    field[texel] = mean.xy / max(mean.z, 1e-6f);
  }
}
