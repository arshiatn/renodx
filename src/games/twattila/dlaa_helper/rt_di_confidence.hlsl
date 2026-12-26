/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's NRD's history confidence for the pair's matte light and shine (R-2760; IN_DIFF_CONFIDENCE, IN_SPEC_CONFIDENCE) from
// rt_di_gradient.hlsl's blocks of the last trace's picture, four passes over them:
// - CONFIDENCE_LIGHT: the light a change is held against becomes the whole light the denoiser holds there, its own last output with the
//   material's colours, where that is more than the torch's [NV: "Normalize against full radiance (more stable)", NVIDIA's talk on NRD's
//   confidence, slide 53; NRD-Sample ConfidenceBlur.cs.hlsl:107, SharcUpdate.cs.hlsl:284 "normalized to the blurred final HDR image"].
// - CONFIDENCE_BLUR, five times: 5 x 5 blocks, 1 to 5 apart, by the distance, the block's plane and its normal [NV: NRD README.md, HISTORY
//   CONFIDENCE; the numbers of NRD-Sample's ConfidenceBlur.cs.hlsl:41-103, written anew].
// - CONFIDENCE_CONVERT: (1 - change / light)^8 with a bias for the dark [NV: RTXDI FullSample ConfidencePass.hlsl:52-59,
//   LightingPasses.h:88-89].
// - CONFIDENCE_HOLD, with HELD_FRAMES alone (tests): this confidence where this trace's blocks lay, for the next one's CONVERT [NV:
//   ConfidencePass.hlsl:62-94, LightingPasses.h:90; not NRD README.md's advice].
// Build (build.ps1, with NRD's Shaders folder): dxc -T cs_6_5 -D CONFIDENCE_<pass> -Vn RT_DI_CONFIDENCE_<pass>.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_di_confidence.hlsli"

cbuffer Confidence : register(b2) {
  uint4 di_pass[2];        // rt_di_surface.hlsli DiPass
  uint2 confidence_grid;   // the blocks: a third of the render pixels, rounded up
  uint confidence_step;    // CONFIDENCE_BLUR: how far apart its blocks are, 1 to 5
  uint confidence_flags;
};
static const uint HELD_FRAMES = 2u;  // (1: the host leaves CONFIDENCE_LIGHT out)
static const uint HELD_VALID = 4u;   // the trace before wrote `held`

RWTexture2D<unorm float> confidence[2] : register(u144);  // matte, shine
RWTexture2D<unorm float> held[2] : register(u177);

#if defined(CONFIDENCE_LIGHT)
#include "NRD.hlsli"
#define TW_POINT_LIGHT_PARTS
#include "./rt_di_store.hlsli"
RWTexture2D<float4> last_clean[2] : register(u146);  // the pair's OUT_DIFF_RADIANCE_HITDIST and OUT_SPEC_RADIANCE_HITDIST, the last frame's still
RWTexture2D<uint4> light_surface_previous : register(u79);
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= confidence_grid)) return;
  const uint4 surface = block_surface[id.xy];
  const uint shown = surface.w >> 28u;
#if defined(CONFIDENCE_LIGHT)
  if (shown == NO_BLOCK_SURFACE) return;
  const uint2 pixel = id.xy * GRADIENT_BLOCK + uint2(shown % GRADIENT_BLOCK, shown / GRADIENT_BLOCK);
  const TwPointLightSurface material = DiLightSurface(light_surface_previous[pixel], asfloat(surface.xyz));
  const float2 whole = float2(Luminance(REBLUR_BackEnd_UnpackRadiance(last_clean[0][pixel]).rgb * TwPointLightMatteColour(material)),
                              Luminance(REBLUR_BackEnd_UnpackRadiance(last_clean[1][pixel]).rgb * TwPointLightShineColour(material)));
  float4 change = gradient[0][id.xy];
  change.zw = max(change.zw, min(select(isfinite(whole), whole, 0.f) * GRADIENT_SCALE, GRADIENT_MOST));
  gradient[0][id.xy] = change;
#elif defined(CONFIDENCE_BLUR)
  const uint from = (confidence_step - 1u) & 1u;
  if (shown == NO_BLOCK_SURFACE) {
    gradient[1u - from][id.xy] = 0.f;
    return;
  }
  const float3 place = asfloat(surface.xyz);
  const float3 normal = BlockNormal(surface);
  // How far off the block's plane counts nothing: 0.02 of the picture's width there, in the last camera's view.
  const float reach = 0.02f * 4.f * (float)width * QuarterPixel(place, previous_view_projection[1], previous_view_projection[3]);
  float4 sum = 0.f;
  float weights = 0.f;
  for (int y = -2; y <= 2; ++y) {
    for (int x = -2; x <= 2; ++x) {
      const int2 at = int2(id.xy) + int2(x, y) * (int)confidence_step;
      if (any(at < 0) || any(at >= int2(confidence_grid))) continue;
      const uint4 beside = block_surface[at];
      if ((beside.w >> 28u) == NO_BLOCK_SURFACE) continue;
      const float near = saturate(1.f - abs(dot(normal, asfloat(beside.xyz) - place)) / reach);
      const float facing = saturate(dot(normal, BlockNormal(beside)));
      const float weight = exp(-0.5f * (float)(x * x + y * y)) * near * near * (3.f - 2.f * near) * facing * facing;
      sum += gradient[from][at] * weight;
      weights += weight;
    }
  }
  gradient[1u - from][id.xy] = sum / weights;  // its own weight is 1
#elif defined(CONFIDENCE_CONVERT)
  float2 kept = 1.f;
  if (shown != NO_BLOCK_SURFACE) {
    const float4 change = gradient[1][id.xy];
    kept = pow(saturate(1.f - change.xy / (change.zw + GRADIENT_SCALE / 4096.f)), 8.f);
  }
  if ((confidence_flags & (HELD_FRAMES | HELD_VALID)) == (HELD_FRAMES | HELD_VALID)) {
    const float2 before = float2(held[0][id.xy], held[1][id.xy]);
    kept = pow(lerp(pow(before, 0.25f), pow(kept, 0.25f), 1.f / 1.75f), 4.f);
  }
  confidence[0][id.xy] = kept.x;
  confidence[1][id.xy] = kept.y;
#else  // CONFIDENCE_HOLD
  float2 kept = 1.f;
  const uint2 pixel = id.xy * GRADIENT_BLOCK + GRADIENT_BLOCK / 2u;
  const float4 position = (all(pixel < uint2(width, height)) ? positions[pixel] : 0.f);
  const float4 clip = ClipOf(position.xyz, previous_view_projection);
  if (position.w > 0.f && clip.w > 0.f) {
    const float2 seen = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + LastPictureShift(clip.w);
    if (all(seen >= 0.f) && all(seen < 1.f)) {
      const float2 at = seen * float2(width, height) / (float)GRADIENT_BLOCK - 0.5f;
      const int2 first = int2(floor(at));
      const float2 part = at - floor(at);
      kept = 0.f;
      for (int corner = 0; corner < 4; ++corner) {
        const int2 beside = int2(corner & 1, corner >> 1);
        const int2 block = clamp(first + beside, 0, int2(confidence_grid) - 1);
        const float2 share = select(beside == 1, part, 1.f - part);
        kept += float2(confidence[0][block], confidence[1][block]) * share.x * share.y;
      }
    }
  }
  held[0][id.xy] = kept.x;
  held[1][id.xy] = kept.y;
#endif
}
