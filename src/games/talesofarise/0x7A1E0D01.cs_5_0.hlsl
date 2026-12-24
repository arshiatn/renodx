/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#include "../twattila/unreal_motion.hlsli"

// Private input-preparation shader, not a game replacement registration: the helper's inputs (twattila/dlaa_bridge.hpp's
// color, depth and motion, the render size at their top-left).
Texture2D<float> SceneDepth : register(t0);
Texture2D<float2> PackedVelocity : register(t1);
Texture2D<float4> SceneColor : register(t2);
// Spark trails fix: UE's separate translucency (composited before the TAA: rgb the light particles add, alpha the
// background's share) and last frame's particle mask.
Texture2D<float4> Translucency : register(t3);
Texture2D<float> PreviousParticleMask : register(t4);
// Spark motion: the sprites' own motion this frame (last minus this frame, NDC; alpha 1 where a sprite was drawn), at
// the separate translucency's size.
Texture2D<float4> ParticleMotion : register(t5);
SamplerState LinearSampler : register(s0);
// What the wind moves (twattila/unreal_motion.hpp; unbound: none).
Texture2D<uint2> LeafMotion : register(t6);
RWTexture2D<float> OutputDepth : register(u0);
RWTexture2D<float2> OutputMotion : register(u1);
RWTexture2D<float4> OutputColor : register(u2);
RWTexture2D<float> OutputParticleMask : register(u3);

cbuffer PreparationConstants : register(b0) {
  float4 ClipToPrevious[4];
  uint2 Extent;
  float2 PixelJitter;
  uint CopyColor;
  uint ParticleMask;          // 1: Translucency bound (Spark trails fix)
  uint PreviousParticleMaskValid;
  uint ParticleMotionValid;
};

[numthreads(8, 8, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID) {
  if (any(dispatch_id.xy >= Extent)) return;

  const int2 pixel = int2(dispatch_id.xy);
  const int2 last_pixel = int2(Extent) - 1;
  if (CopyColor != 0) {
    // Non-finite pixels would stay in the upscaler's history: cleaned.
    const float3 color = SceneColor.Load(int3(pixel, 0)).rgb;
    OutputColor[pixel] = float4(all(isfinite(color)) ? color : 0.f, 0.f);
  }
  const float scene_depth = SceneDepth.Load(int3(pixel, 0));
  const float depth = (isfinite(scene_depth) ? scene_depth : 0.f);
  // The helper's depth runs forward (Attila's: 0 near, 1 far); UE's is reversed (1 near, 0 at infinity).
  OutputDepth[pixel] = 1.f - depth;

  // Velocity and depth of the pixel itself, not dilated: NVIDIA's "Dense Motion Vector Resolve Shader" for UE4 (DLSS
  // programming guide 310.9.16, 3.6.1.1; 3.6.2: render-size motion vectors "do not need to be dilated, DLSS dilates them
  // internally"; DLSS-RR integration guide 3.4.7: the depth the motion was made from).
  // Input pixels include projection jitter; the camera matrix operates in unjittered clip space.
  const float2 current_ndc = (float2(pixel) + 0.5f - PixelJitter) / float2(Extent) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float2 ndc_to_pixels = float2(Extent) * float2(0.5f, -0.5f);
  float2 motion_pixels = float2(0.f, 0.f);
  const float2 packed_velocity = PackedVelocity.Load(int3(pixel, 0));
  float2 leaf_motion;
  const bool leaf = OwnMotion(LeafMotion.Load(int3(pixel, 0)), depth, leaf_motion);
  if (all(packed_velocity > 0.f) && all(isfinite(packed_velocity))) {
    // UE stores current-minus-previous NDC; DLSS wants current-to-previous pixels.
    motion_pixels = -(packed_velocity * 4.00801611f - 2.00397754f) * ndc_to_pixels;
  } else if (leaf) {
    motion_pixels = leaf_motion * ndc_to_pixels;
  } else {
    // ClipToPrevious must be unjittered. SDK evaluation receives pixel jitter separately.
    const float4 previous_clip = current_ndc.x * ClipToPrevious[0]
                                 + current_ndc.y * ClipToPrevious[1]
                                 + depth * ClipToPrevious[2]
                                 + ClipToPrevious[3];
    if (all(isfinite(previous_clip)) && previous_clip.w > 0.f) {
      motion_pixels = (previous_clip.xy / previous_clip.w - current_ndc) * ndc_to_pixels;
    }
  }

  // RG16F must remain finite even for invalid matrices or extreme disocclusions.
  if (!all(isfinite(motion_pixels))) {
    motion_pixels = float2(0.f, 0.f);
  }

  // Spark trails fix [NV: RTX Remix render_target_motion_output.slangh:123-127: a pixel without valid history gets a motion well
  // outside the last picture; the bias current color mask "should not be used" with presets L and M (DLSS programming guide 3.15)
  // and changed nothing in the game]: small bright particles have no motion vectors, so
  // the upscaler (DLSS preset L most) keeps them in its history where they were. Where a particle adds more light than its background has (sparks, embers, flames; not smoke or
  // haze), and where one was last frame (its mask moved with the motion, x 3/4 a frame), the motion points off the
  // screen: DLSS finds no history there and shows this frame.
  if (ParticleMask != 0) {
    uint2 translucency_size;
    Translucency.GetDimensions(translucency_size.x, translucency_size.y);
    // Its share of the scene's buffer, padding included (Unreal scales the whole buffer), not of the view.
    uint2 buffer_size;
    SceneColor.GetDimensions(buffer_size.x, buffer_size.y);
    const float2 translucency_place = (float2(pixel) + 0.5f) * float2(translucency_size) / float2(buffer_size);
    const uint2 translucency_pixel = min(uint2(translucency_place), translucency_size - 1u);
    // At 100% the effects are drawn at half the size and put on the scene through a linear filter (ps 0xC7A2979E): read the same way,
    // so that a spark's outer pixels count too.
    const bool scaled = any(translucency_size != buffer_size);
    const float3 added = max((scaled ? Translucency.SampleLevel(LinearSampler, (float2(pixel) + 0.5f) / float2(buffer_size), 0.f)
                                     : Translucency.Load(int3(translucency_pixel, 0)))
                                 .rgb,
                             0.f);
    const float3 luma = float3(0.2126f, 0.7152f, 0.0722f);
    const float particle = dot(added, luma);
    const float background = dot(max(SceneColor.Load(int3(pixel, 0)).rgb - added, 0.f), luma);
    const float current_mask = (all(isfinite(added)) ? saturate(particle / (background + 1e-3f) - 1.f) : 0.f);
    float mask = current_mask;
    if (PreviousParticleMaskValid != 0) {
      const int2 previous_pixel = clamp(int2(floor(float2(pixel) + 0.5f + motion_pixels)), int2(0, 0), last_pixel);
      mask = max(mask, 0.75f * PreviousParticleMask.Load(int3(previous_pixel, 0)));
    }
    OutputParticleMask[pixel] = mask;
    // Spark motion: where a sprite is this frame and has its own motion, DLSS follows it (the spark stays sharp); where
    // one only was, and for other particle kinds, no history as before.
    float4 particle_motion = 0.f;
    if (ParticleMotionValid != 0 && !scaled) {
      particle_motion = ParticleMotion.Load(int3(translucency_pixel, 0));
    } else if (ParticleMotionValid != 0) {
      // The nearest of the filter's four texels that holds a sprite [OURS OP-377: a linear filter would mix its motion with the empty
      // texels' 0; GPU Gems 3 chapter 23 filters the colour alone].
      const int2 corner = int2(floor(translucency_place - 0.5f));
      float nearest = 1e9f;
      [unroll]
      for (uint index = 0; index < 4; ++index) {
        const int2 texel = clamp(corner + int2(index & 1, index >> 1), int2(0, 0), int2(translucency_size) - 1);
        const float2 offset = float2(texel) + 0.5f - translucency_place;
        const float4 texel_motion = ParticleMotion.Load(int3(texel, 0));
        if (texel_motion.w > 0.f && dot(offset, offset) < nearest) {
          nearest = dot(offset, offset);
          particle_motion = texel_motion;
        }
      }
    }
    if (current_mask > 0.25f && particle_motion.w > 0.f && all(isfinite(particle_motion.xy))) {
      motion_pixels = particle_motion.xy * ndc_to_pixels;
    } else if (mask > 0.25f) {
      motion_pixels = 4.f * float2(Extent);
    }
  }
  OutputMotion[pixel] = clamp(motion_pixels, -65504.f, 65504.f);
}
