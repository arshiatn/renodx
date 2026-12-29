/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_PARTICLE_LAYER_H_
#define SRC_GAMES_TWATTILA_PARTICLE_LAYER_H_

// A half-size particle layer's constants (b8), set by the addon (particle_history.hpp, particle_layer.hpp): its passes'
// and, bound for the particle draws drawn into it, the particle shaders' (Attila's, particle_small.hlsli).

// small_level where no card is kept out of the layer.
static const float NO_SMALL_CARDS = 100.f;
// Levels past small_level from which a card is out of the layer. Its mark at full size is made from small_level on: the two passes
// measure the level on pixels of different size, and a card must be missing in neither [OURS OP-646: Microsoft draws both sizes in one pass].
static const float SMALL_BAND = 0.25f;

struct ParticleLayerConstants {
  float history_most;   // the share of the last frames kept at most (0: none, the history starts again)
  float camera_cut;     // world units the camera may move between two frames with the history kept (camera_cut.hpp)
  float region_width;   // the layer's part of its textures (its viewport), in texels
  float region_height;
  float layer_scale;    // render pixels per layer texel along a side (2 or 4), whole; unbound: 0, read as 1
  float ratio_x;        // the same as the layer lies over the render, its last texels past it (3839 pixels in 1920 texels); 0: layer_scale
  float ratio_y;
  float small_level;    // cards whose picture is read finer than this stay out of the layer (particle_small.hlsli)
};

#ifndef __cplusplus
cbuffer particle_layer : register(b8) {
  ParticleLayerConstants PL;
}

// Render pixels per layer texel along a side, whole (Attila's 2 or 4); unset 2 (Warhammer III's half layer).
int ParticleLayerScale() {
  return (PL.layer_scale > 0.f) ? int(PL.layer_scale + 0.5f) : 2;
}

// The same along each axis as the layer lies over the render.
float2 ParticleLayerRatio() {
  return (PL.ratio_x > 0.f) ? float2(PL.ratio_x, PL.ratio_y) : (float2)ParticleLayerScale();
}
#endif

#endif  // SRC_GAMES_TWATTILA_PARTICLE_LAYER_H_
