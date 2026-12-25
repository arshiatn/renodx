/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
#define SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_

// `stencil`: the game's (material_id.hpp Stencil), unbound 0.
// NRD's material id by the marks the add-on's draws leave in it (material_id.hpp MARK_STRAND, MARK_UNIT: under NRD alone, else
// 0): 2 grass, leaves and cloth [NV: NRD-Sample Shared.hlsli:62 MATERIAL_ID_HAIR; NRDSettings.h:160 "hair (grass)"; so does
// Dagor's denoiser_material.dshl], 3 soldiers [OURS OP-260: nrd_settings.hpp minMaterialForDiffuse]. A ship's sail has both marks.
float MaterialId(uint stencil) {
  if ((stencil & 0x10u) != 0u) return 2.f;
  return ((stencil & 0x20u) != 0u) ? 3.f : 0.f;
}

// The guides' normals carry one of these in their fourth channel beside NRD's id. A surface turned from the sun gets a sun ray where the
// game's own formula lights it all the same [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:491 `Luminance( Ldirect ) != 0`].
// Skin, leaves, hair: light through them or round them. In Attila the pixels its skin model lights (stencil & 3 = 3) [NV: NRD-Sample
// Shared.hlsli:150 FLAG_SKIN] where tw_sun_light.hlsli's SunLightWeight is above 0 (aa_rr_guides.cs).
static const float GUIDE_LIT_BEHIND = 4.f;
// The sun's highlight does not end at N.L = 0 (Warhammer III, Shogun 2): no ray only where the face is turned away too [NV: NRD-Sample
// a4f1be9 RaytracingShared.hlsli:1261-1266: the light ends by the face's normal]. Never together with GUIDE_LIT_BEHIND.
static const float GUIDE_GLINT = 8.f;

// NRD's id out of that channel.
float NrdMaterialId(float guide_material) {
  return fmod(guide_material, GUIDE_LIT_BEHIND);
}

#endif  // SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
