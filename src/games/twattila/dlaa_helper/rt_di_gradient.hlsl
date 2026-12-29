/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How much the torches' light changed since the last trace, for NVIDIA's NRD (R-2760; rt_di_confidence.hlsl makes its history confidence of
// it): in each block of 3 x 3 pixels the brighter of the last trace's torch pick and this one's is lit again as the other trace had that
// torch, with a ray, and the two brightnesses are compared; a torch the other trace did not have changed by all of its light. NVIDIA's
// RTXDI, FullSample DenoisingPasses\ComputeGradients.hlsl, written anew over this helper's passes (NVIDIA RTX SDKs License;
// rt_rtxdi_bridge.hlsli). This software contains source code provided by NVIDIA Corporation.
// The blocks lie on the LAST trace's pixels, and its pick is asked again from its last surface [NV: talk "Beyond the High End", slide 53:
// "Trace against last frame's selected light", "Store in last frame's pixel pos"]: NRD reads the confidence at a pixel's last place (NRD
// 8f54396 REBLUR_TemporalAccumulation.cs.hlsl:350, :582, :903; NRDDescs.h:54).
// [OURS OP-523: this trace's pick stands on those blocks too, found where the block's last surface stands now. FullSample has this rule on
// this frame's pixels; the talk has the last pick alone, which is never a torch that comes on.]
// - A surface that moved away from its last place is left out (SurfaceGone): its own body would block its ray [NV: Quake II RTX
//   asvgf_gradient_reproject.comp, NRD-Sample SharcUpdate.cs.hlsl:287-289]. Its block keeps its surface with a change of 0, so the blur
//   brings it what its neighbours saw [NV: SharcUpdate.cs.hlsl:289-292, ConfidenceBlur.cs.hlsl:44-103].
// - Each pick's ray asks the other trace's scene: the last pick's this trace's, this pick's the last one's while the host keeps it
//   (DI_LAST_SCENE) [NV: ComputeGradients.hlsl:150-151 with ShadingHelpers.hlsli:91-94, on by default in LightingPasses.h:81; RTX Remix
//   rtxdi_compute_gradients.comp.slang:143-159, :173-174]; while it does not, both this trace's [NV: the same without enablePrevTLAS]:
//   a shade that leaves is not seen then.
// Build (build.ps1, RTXDI builds): as rt_di_shade's DI_PAIR.
#define TW_POINT_LIGHT_PARTS
#define SMOKE_READ  // as rt_di_shade.hlsl's: the same ray
#define DI_GRADIENT
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"
#include "./rt_di_surface.hlsli"
#include "./rt_rtxdi_bridge.hlsli"
#include "./rt_di_confidence.hlsli"

RWTexture2D<float2> torch_luminance[2] : register(u170);  // rt_di_shade.hlsl's

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= confidence_grid)) return;
  SceneRayFlags();
  const float3 eye = sun[uint2(1, 0)].xyz;
  float2 brightest = 0.f;
  uint winner = NO_BLOCK_SURFACE;  // the pixel of the brightest pick
  int2 picked = 0;                 // whose reservoir it is, in the last picture (`picked_last`) or in this one
  bool picked_last = false;
  uint shown = NO_BLOCK_SURFACE;   // the pixel that stands for the block without a pick: the middle one, else the first
  for (uint index = 0u; index < GRADIENT_BLOCK * GRADIENT_BLOCK; ++index) {
    const int2 last_pixel = int2(id.xy * GRADIENT_BLOCK + uint2(index % GRADIENT_BLOCK, index / GRADIENT_BLOCK));
    const RAB_Surface was = RAB_GetGBufferSurface(last_pixel, true);
    if (!RAB_IsSurfaceValid(was)) continue;
    if (shown == NO_BLOCK_SURFACE || index == GRADIENT_BLOCK * GRADIENT_BLOCK / 2u) shown = index;
    if (SurfaceGone(float4(was.position, was.depth), was.origin, was.face)) continue;
    // The surface in this trace's picture, by today's depth of its place and the reuse's two tests (DiTemporalParameters).
    float2 now = 0.f;
    int2 pixel = -1;
    const float4 clip = ClipOf(was.position, view_projection);
    if (clip.w > 0.f) {
      pixel = int2(floor((clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f) * float2(width, height) + jitter_words.xy + jitter.zw / clip.w));
      const RAB_Surface here = RAB_GetGBufferSurface(pixel, false);
      const float slope = max(abs(dot(normalize(was.position - eye), was.normal)), 0.01f);
      if (RAB_IsSurfaceValid(here) && abs(here.view_depth - clip.w) <= 0.01f * clip.w / slope && dot(here.normal, was.normal) > 0.8f) {
        now = torch_luminance[DiParity()][pixel];
      }
    }
    const float2 before = torch_luminance[1u - DiParity()][last_pixel];
    const float now_most = max(now.x, now.y);
    const float before_most = max(before.x, before.y);
    const float most = max(brightest.x, brightest.y);
    if (now_most > most && now_most > before_most) {
      brightest = now;
      winner = index;
      picked = pixel;
      picked_last = false;
    } else if (before_most > most) {
      brightest = before;
      winner = index;
      picked = last_pixel;
      picked_last = true;
    }
  }
  float4 change = 0.f;
  if (winner != NO_BLOCK_SURFACE) {
    shown = winner;
    const RAB_Surface surface = RAB_GetGBufferSurface(picked, picked_last);
    const RTXDI_DIReservoir reservoir = RTXDI_LoadDIReservoir(DiReservoirParameters(), uint2(picked), picked_last ? DI_HISTORY_ARRAY : DI_SHADE_ARRAY);
    // The other trace's torch. (In a trace without one the maps are the last trace's: the sample says that it is none.)
    const int light = RAB_TranslateLightIndex(RTXDI_GetDIReservoirLightIndex(reservoir), !picked_last);
    RAB_LightSample light_sample = RAB_EmptyLightSample();
    if (light >= 0) {
      light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo((uint)light, !picked_last), surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    }
    fade_pixel = id.xy;  // the block's [NV: dxvk-remix a437ee8 rtxdi_compute_gradients.comp.slang:43, :59 with noise.slangh:210-215]
    float2 other = 0.f;
    if (light_sample.light != RTXDI_InvalidLightIndex
        && DiVisible(DiStart(surface, light_sample), light_sample.position, DiFace(surface, light_sample), !picked_last && (di_flags & DI_LAST_SCENE) != 0u)) {
      float3 matte, shine;
      DiPairLight(surface.texel, surface.position, light_sample.light, !picked_last, light_sample.position,
                  // The share that the smoke and the fog leave, as rt_di_shade.hlsl has it, by the picked light's own random number: what stands still
                  // is the same light again [NV: ComputeGradients.hlsl:153-155 through ShadingHelpers.hlsli:91-102, the final ray's half clear share].
                  RTXDI_GetDIReservoirInvPdf(reservoir) * TorchSmokeLeft(DiStart(surface, light_sample), light_sample.position, uint4(uint2(picked), picked_last ? frame - 1u : frame, DIM_SMOKE_TORCH))
                      * TorchFogLeft(DiLightOf(light_sample.light, !picked_last).real, light_sample.position, surface.position),
                  (picked_last && any(di_last_eye != 0.f)) ? di_last_eye : eye, matte, shine, other,
                  surface.face.plant && UnderTriangle(surface.face, light_sample.position - surface.origin));
    }
    change = float4(abs(brightest - other), max(brightest, other));
  }
  gradient[0][id.xy] = min(change * GRADIENT_SCALE, GRADIENT_MOST);
  if (shown == NO_BLOCK_SURFACE) {
    block_surface[id.xy] = uint4(0u, 0u, 0u, NO_BLOCK_SURFACE << 28u);
  } else {
    const RAB_Surface stands = RAB_GetGBufferSurface(int2(id.xy * GRADIENT_BLOCK + uint2(shown % GRADIENT_BLOCK, shown / GRADIENT_BLOCK)), true);
    block_surface[id.xy] = PackBlockSurface(stands.position, stands.normal, shown);
  }
}
