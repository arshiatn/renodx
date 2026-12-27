/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light of a lamp's point on a cloth or sail that light goes through (LIGHT_SURFACE_SHEET), made of the light on solids, so without the code
// that is tested (rt_scene.hlsli SideCosine, rt_rtxdi_bridge.hlsli DiStart): the seen side's matte light x (1 - the share) with its shine, and the
// matte light x the share on a solid whose stored normal is turned round. Other surfaces: a solid's. Ours, not NVIDIA's test: the mark, the game's
// light surface and the split between its lights are our wiring; RTXPT's picture has none of them.
// Includers: di_probe.hlsl, ../tw_rt_neeat/first_truth.hlsl, after the helper's files, with TW_POINT_LIGHT_PARTS.
float3 SheetLight(uint4 texel, float3 position, DiLocalLight lamp, float3 aim, out bool behind) {
  const uint4 solid = uint4(texel.xyz, texel.w & 0xFFu);
  float3 matte, shine;
  behind = false;
  const float3 whole = DiLight(solid, position, lamp, aim, matte, shine);
  if (texel.w == solid.w) return whole;
  const float3 colour = TwPointLightMatteColour(DiLightSurface(solid, position));
  const float3 front = matte * colour * (1.f - THIN_TRANSMITTANCE) + shine;
  DiLight(uint4(solid.x ^ 0x00FFFFFFu, solid.yzw), position, lamp, aim, matte, shine);  // each of the normal's bytes from the other end
  behind = any(matte > 0.f);
  return behind ? matte * colour * THIN_TRANSMITTANCE : front;
}
