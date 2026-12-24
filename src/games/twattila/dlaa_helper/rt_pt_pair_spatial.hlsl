/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module's neighbours in pairs, the second of two passes in the spatial pass's place (R-2560, a test arm;
// rt_pt_pair.hlsli): each pixel's path and its partners' as one reservoir, each weighed by how well the other pixel could have
// found it (pairwise weights inside the pick, where RTXDI's own spatial pass corrects the picked path afterwards). No ray here:
// both moves of a pair lie in the slots. After NVIDIA Falcor's ReSTIRPathTracing (BSD-3, rt_pt_pair.hlsli's notice):
// SpatialResampling.cs.slang:89-291, Shift.slang:106-129. The store and what goes with it are rt_pt_spatial.hlsl's,
// from RTXDI. This software contains source code provided by NVIDIA Corporation.
// PT_COLOUR (R-2562): the pixel shows the light of all the paths it weighed, not the kept one's alone (Falcor's
// USE_DECOUPLED_SHADING, off by default there); the final pass's twin leaves that light in `bounce`.
// PT_RESTCV (with PT_COLOUR): it shows ReSTCV's colour F instead, from the same slots (rt_pt_restcv.hlsli, whose notice holds here too).
// Where the frame has the shine, either is two colours (PtParts): the matte one goes to `bounce`, the shine to its slice, for the final pass.
#include "./rt_pt_pair.hlsli"
#include "./rt_pt_boiling.hlsli"
#include "Rtxdi/PT/Decorrelation.hlsli"
#include "Rtxdi/PT/DuplicationMap.hlsli"

#if defined(PT_COLOUR_TEST)
RWStructuredBuffer<float4> pt_pair_colour : register(u162);  // tests only: the light, w the kept path's own
#endif

[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
  const uint2 size = uint2(bounce_width, bounce_height);
  const RTXDI_ReservoirBufferParameters buffer = g_Const.restirPT.reservoirBuffer;
  const uint input = g_Const.restirPT.bufferIndices.spatialResamplingInputBufferIndex;
  RTXDI_PTReservoir kept = RTXDI_EmptyPTReservoir();
  bool took_neighbour = false;
#if defined(PT_COLOUR)
  float3 colour[PT_RESTCV_PARTS] = (float3[PT_RESTCV_PARTS])0;
#endif
#if !defined(PT_MATTE)
  RAB_PathTracerUserData moved = (RAB_PathTracerUserData)0;
#endif
#if defined(PT_RESTCV)
  uint partners = 0u;
#endif
  // Past the picture's edge (the reservoirs' last block) too, every thread of a group goes on to the firefly test's barrier.
  const bool inside = all(pixel < size);
  RAB_Surface surface = RAB_EmptySurface();
  if (inside) surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (RAB_IsSurfaceValid(surface)) {
    const uint at = RTXDI_ReservoirPositionToPointer(buffer, pixel, 0u);
    const uint2 word = pt_pair_words[at];
    const RTXDI_PTReservoir own = RTXDI_LoadPTReservoir(buffer, pixel, input);
    const float own_target = RTXDI_Luminance(own.targetFunction);
    const float sum = asfloat(word.y);
    const float others = sum - own.M;
    float own_share = own.M / sum;
    RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_SPATIAL_RESAMPLING_RANDOM_SEED);
    const PtPairTransform transform = PtPairTransformOf(PtPairRandom(size, g_Const.runtime.frameIndex), size);
    [loop]
    for (uint index = 0u; index < PT_PARTNERS; ++index) {
      if ((word.x & (1u << index)) == 0u) continue;
      const uint2 partner = uint2(PtPartner(transform, pixel, index));
      RTXDI_PTReservoir other = RTXDI_LoadPTReservoir(buffer, partner, input);
      const PtPairSlot here = pt_pair_slots[at * PT_PARTNERS + index];
      const PtPairSlot there = pt_pair_slots[RTXDI_ReservoirPositionToPointer(buffer, partner, 0u) * PT_PARTNERS + index];
      // The own path as the partner would have found it, and the partner's as this pixel does.
      const float own_there = RTXDI_Luminance(there.target) * there.jacobian;
      const float other_here = RTXDI_Luminance(here.target) * here.jacobian;
      own_share += other.M / sum * ((own_there > 0.f) ? 1.f - own_there * others / (own_there * others + own_target * own.M) : 1.f);
      const float other_target = RTXDI_Luminance(other.targetFunction) * others;
      const float weight = other.weightSum * here.jacobian * (other.M / sum * other_target / (other_target + other_here * own.M));
      other.partialJacobian = here.partial_jacobian;
      if (RTXDI_InternalSimplePTResample(kept, other, RTXDI_GetNextRandom(random), here.target, weight, other.M)) {
        took_neighbour = true;
#if !defined(PT_MATTE)
        moved.first_distance = here.first_distance;
#endif
      }
#if defined(PT_RESTCV)
      // The partner's colour, with its kept path's light there taken away and brought here and the own path's the other way round. These
      // shares are ReSTCV's, not the pick's above; its count weighs no colour. The two surfaces' base colours scale what is the partner's.
      // src: ReSTCV SpatialReuse.cs.slang:396-443, :476-479, :499-507; whether a move brought light: PathReservoir.slang:327-332.
      // A partner whose path the firefly test emptied (count 0; without Ray Reconstruction only) has no say, as in the pick: the light the
      // test took away would come back through its colour. [OURS OP-343: the authors have no such test; count 0 = not valid is RTXDI's own rule,
      // spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Reservoir.hlsli:96-99]
#if !defined(MUTANT_RESTCV_EMPTIED_SPEAKS)  // tests only
      if (other.M == 0.f) continue;
#endif
      const float own_asked = own_target * own.M / PT_PARTNERS;
      const float own_part = (own_there > 0.f) ? 1.f - own_there * other.M / (own_there * other.M + own_asked) : 1.f;
      const float own_part_there = (own_there > 0.f) ? own_part : 0.f;
      const float other_light = other_here * other.M * other.weightSum;
      const bool moved = !isnan(other_light) && other_light != 0.f;
      const float asked_there = RTXDI_Luminance(other.targetFunction) * other.M;
      float other_part = moved ? asked_there / (asked_there + other_here * own.M / PT_PARTNERS) : 0.f;
      if (!isfinite(other_part)) other_part = 0.f;
      const float other_part_there = moved ? other_part : 1.f;
      const RAB_Surface other_surface = RAB_GetGBufferSurface(int2(partner), false);
#if defined(MUTANT_RESTCV_RATIO_DOWN)
      float3 ratio = PtRestcvRate(other_surface) / PtRestcvRate(surface);  // tests only: upside down
#else
      float3 ratio = PtRestcvRate(surface) / PtRestcvRate(other_surface);
#endif
      ratio = min(select(isfinite(ratio), ratio, (float3)1.f), 2.f);
      float3 other_kept[PT_RESTCV_PARTS];
      float3 own_moved[PT_RESTCV_PARTS];
      float3 other_moved[PT_RESTCV_PARTS];
      float3 own_kept[PT_RESTCV_PARTS];
#if defined(MUTANT_RESTCV_SPLIT_HERE)
      PtParts(surface, other, other.targetFunction, other_kept);  // tests only, a fault of the wiring: the partner's light split at this pixel's surface
#else
      PtParts(other_surface, other, other.targetFunction, other_kept);
#endif
      PtParts(other_surface, own, there.target, own_moved);
      PtParts(surface, other, here.target, other_moved);
      PtParts(surface, own, own.targetFunction, own_kept);
      [unroll]
      for (uint part = 0u; part < PT_RESTCV_PARTS; ++part) {
        colour[part] += PtRestcvFinite(ratio * (pt_restcv[PtRestcvPlace(partner, 2u * part)] - other_part_there * other_kept[part] * other.weightSum
                                                - own_part_there * own_moved[part] * there.jacobian * own.weightSum)
                                       + other_part * other_moved[part] * here.jacobian * other.weightSum + own_part * own_kept[part] * own.weightSum);
      }
      ++partners;
#elif defined(PT_COLOUR)
      // What the pick takes as no number is none here either (RTXDI_InternalSimplePTResample), path by path.
      const float share = RTXDI_Luminance(here.target) * weight;
      if (!isnan(share) && !isinf(share)) {
        float3 parts[PT_RESTCV_PARTS];
        PtParts(surface, other, here.target, parts);
        [unroll]
        for (uint part = 0u; part < PT_RESTCV_PARTS; ++part) colour[part] += parts[part] * weight;
      }
#endif
    }
    if (RTXDI_InternalSimplePTResample(kept, own, RTXDI_GetNextRandom(random), own.targetFunction, own.weightSum * own_share, own.M)) took_neighbour = false;
#if defined(PT_RESTCV)
    // src: ReSTCV SpatialReuse.cs.slang:515, :562-566.
#if defined(MUTANT_RESTCV_OWN_WEIGHT_1)
    const float own_weight = 1.f;  // tests only
#else
    const float own_weight = (own.M > 0.f) ? PT_RESTCV_OWN_WEIGHT : 0.f;
#endif
    [unroll]
    for (uint part = 0u; part < PT_RESTCV_PARTS; ++part) {
      colour[part] = (partners + own_weight > 0.f) ? (colour[part] + PtRestcvFinite(own_weight * pt_restcv[PtRestcvPlace(pixel, 2u * part)])) / (partners + own_weight) : 0.f;
    }
    PtPartsOnto(surface, colour);
#elif defined(PT_COLOUR) && !defined(MUTANT_COLOUR_WITHOUT_OWN)
    const float share = own_target * own.weightSum * own_share;
    if (!isnan(share) && !isinf(share)) {
      float3 parts[PT_RESTCV_PARTS];
      PtParts(surface, own, own.targetFunction, parts);
      [unroll]
      for (uint part = 0u; part < PT_RESTCV_PARTS; ++part) colour[part] += parts[part] * (own.weightSum * own_share);
    }
#endif
#if defined(PT_PAIR_STRICT)
    // Tests only: every sum the kept weight comes from in the order written, so that two builds of this pass agree to the bit.
    precise const float strict_sum = kept.weightSum;
    kept.weightSum = strict_sum;
#endif
    RTXDI_FinalizePTResampling(kept, 1.f, RTXDI_Luminance(kept.targetFunction));
#if !defined(PT_MATTE) && !defined(MUTANT_DISTANCE_OF_THE_DRAW)
    if (PT_SHINE_ON && took_neighbour) specular_hit_distance[pixel] = PtMovedDistance(surface, kept, moved);  // as rt_pt_spatial.hlsl
#endif
  }
#if defined(PT_RESTCV)
  if (inside) {
    [unroll]
    for (uint part = 0u; part < PT_RESTCV_PARTS; ++part) {
      pt_restcv[PtRestcvPlace(pixel, 2u * part + 1u)] = colour[part];
#if defined(MUTANT_RESTCV_EARLY_LAST)
      pt_restcv[PtRestcvPlace(pixel, 2u * part + 1u)] = pt_restcv[PtRestcvPlace(pixel, 2u * part)];  // tests only: from before the neighbours
#endif
    }
  }
#elif defined(PT_COLOUR) && !defined(PT_MATTE)
  if (inside) pt_restcv[PtRestcvPlace(pixel, 3u)] = colour[1];
#endif
#if defined(PT_COLOUR)
  if (inside) {
    // rt_pt_final.hlsl's own lines, with the sum in the kept path's place.
    const float3 base_colour = PtLobeColour(surface);
#if defined(PT_RESTCV)
    // F is below 0 where what is taken away is more than what is there, and is right on average only with those: the authors show them as
    // they are (ReSTCV SpatialReuse.cs.slang:568, :706), where PtDemodulate would make them 0. NRD gets F here too: the Light Bounce is one
    // texture for the picture and every denoiser. [OURS OP-344: the authors' release gives NRD the kept path's light, SpatialReuse.cs.slang:717-787,
    // as Falcor does beside its decoupled shading; with that ReSTCV would change nothing under NRD]
    bounce[pixel] = (RAB_IsSurfaceValid(surface) && any(base_colour > 0.f)) ? float4(PtRestcvFinite(colour[0] / base_colour), positions[pixel].w) : 0.f;
#else
    bounce[pixel] = (RAB_IsSurfaceValid(surface) && any(base_colour > 0.f)) ? float4(PtDemodulate(colour[0], base_colour), positions[pixel].w) : 0.f;
#endif
#if defined(PT_COLOUR_TEST)
    pt_pair_colour[pixel.y * bounce_width + pixel.x] = float4(colour[0], kept.weightSum * RTXDI_Luminance(kept.targetFunction));
#endif
  }
#endif
  // A neighbour's path is not stagnant here: its age counts the frames this pixel has shown it.
  if (took_neighbour && !g_Const.restirPT.temporalResampling.enableAgeBasedRejection) kept.age = 0;
  if (RTXDI_PTNeedsDuplicationInputs(g_Const.restirPT.bufferIndices.spatialResamplingOutputBufferIndex, g_Const.restirPT)) {
    RTXDI_PTStoreDuplicationInputs(pixel, kept);
  }
  RTXDI_PTDetectDecorrelationFireflies(local_index, kept, g_Const.restirPT.decorrelation, g_Const.restirPT.bufferIndices);
  RTXDI_StorePTReservoir(kept, buffer, pixel, g_Const.restirPT.bufferIndices.spatialResamplingOutputBufferIndex);
}
