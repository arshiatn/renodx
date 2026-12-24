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
// What the wind moves (twattila/unreal_motion.hpp; unbound: none).
Texture2D<uint2> LeafMotion : register(t3);
RWTexture2D<float> OutputDepth : register(u0);
RWTexture2D<float2> OutputMotion : register(u1);
RWTexture2D<float4> OutputColor : register(u2);

cbuffer PreparationConstants : register(b0) {
  float4 ClipToPrevious[4];
  uint2 Extent;
  float2 PixelJitter;
  uint CopyColor;
  uint3 Padding;
};

[numthreads(8, 8, 1)]
void main(uint3 dispatch_id : SV_DispatchThreadID) {
  if (any(dispatch_id.xy >= Extent)) return;

  const int2 pixel = int2(dispatch_id.xy);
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
  OutputMotion[pixel] = clamp(motion_pixels, -65504.f, 65504.f);
}
