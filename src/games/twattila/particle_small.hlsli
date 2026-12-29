/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_PARTICLE_SMALL_HLSLI_
#define SRC_GAMES_TWATTILA_PARTICLE_SMALL_HLSLI_

// Particle Resolution's small cards (sparks, rain, far flames): the particle's quads whose picture is read finer than a limit
// stay out of the half or quarter layer and are drawn at full size (particle_layer.hpp). The rule and the level are Microsoft's
// [REF: DirectX-Graphics-Samples MiniEngine (MIT), Core/Shaders/ParticleTileRenderCS.hlsl:146 DoFullRes = TextureLevel >
// gDynamicResLevel; ParticleLargeBinCullingCS.hlsl:63-64 TextureLevel = log2(texels) - log2(pixels)].
#include "./particle_layer.h"

// The level of `pictures` that fits a card, without the sampler's own bias (Microsoft's MipBias stands apart too), by the change of
// its coordinates across a pixel; over 0: more texels than pixels
// [OURS OP-646: by D3D's own rule, not by the height of a sprite: Attila's cards are also stretched, tilted and cells of a sheet;
// an upright square card has Microsoft's number]. Not CalculateLevelOfDetail: five of the particles' builds are Shader Model 4.0.
float ParticleCardLevel(float2 uv, Texture2DArray<float4> pictures) {
  float3 size;
  pictures.GetDimensions(size.x, size.y, size.z);
  const float2 across = ddx(uv) * size.xy;
  const float2 down = ddy(uv) * size.xy;
  return 0.5f * log2(max(dot(across, across), dot(down, down)));
}

// Whether a particle draw into the layer leaves this card out, `level` its ParticleCardLevel there (a layer texel is layer_scale
// render pixels wide). A card without a picture (`pictured` false) has nothing to magnify: small. b8 unbound: never.
bool ParticleLeftOut(bool pictured, float level) {
  return PL.layer_scale > 0.f && PL.small_level < NO_SMALL_CARDS
         && (!pictured || level - log2(PL.layer_scale) > PL.small_level + SMALL_BAND);
}

// The render pixel of a particle's pixel `position`: in the layer its texel's, else (b8 unbound) its own.
float2 ParticleRenderPixel(float2 position) {
  return (PL.layer_scale > 0.f) ? position * ParticleLayerRatio() : position;
}

#endif  // SRC_GAMES_TWATTILA_PARTICLE_SMALL_HLSLI_
