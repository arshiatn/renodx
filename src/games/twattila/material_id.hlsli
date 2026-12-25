/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
#define SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_

// `stencil`: the game's (material_id.hpp Stencil), unbound 0.
// NRD's material id by the marks the add-on's draws leave in it (material_id.hpp MARK_STRAND, MARK_UNIT). NRD alone reads it: the
// screen-space Light Bounce's marks make it 2 on grass and leaves without NRD too, and Ray Reconstruction takes the guides' xyz.
// 2 grass, leaves and cloth [NV: NRD-Sample Shared.hlsli:62 MATERIAL_ID_HAIR; NRDSettings.h:160 "hair (grass)"; so does Dagor's
// denoiser_material.dshl], 3 soldiers [OURS OP-260: nrd_settings.hpp minMaterialForDiffuse]. A ship's sail has both marks.
// Bits 2 and 3 come from no draw's reference (0, 1, 2, 3, 65 and 129 in the recorded frames; 2 is unlit). The ships' bodies that keep the
// sea out of their inside take one from whatever stands in them (skin 2, a solid 0), and from the sea's 0: 255. Not a mark: the inside is a solid's.
float MaterialId(uint stencil) {
  if ((stencil & 0x0Cu) != 0u) return 0.f;
  if ((stencil & 0x10u) != 0u) return 2.f;
  return ((stencil & 0x20u) != 0u) ? 3.f : 0.f;
}

// The guides' normals carry this in their fourth channel beside NRD's id (aa_rr_guides.cs): skin the sun lights, turned from it too. Skin:
// the pixels the game's skin model lights (stencil & 15 = 3) [NV: NRD-Sample Shared.hlsli:150 FLAG_SKIN]; lit: tw_sun_light.hlsli
// SunLightWeight above 0 [NV: TraceOpaque.cs.hlsl:491].
static const float GUIDE_SKIN = 4.f;

// NRD's id out of that channel.
float NrdMaterialId(float guide_material) {
  return (guide_material >= GUIDE_SKIN) ? guide_material - GUIDE_SKIN : guide_material;
}

#endif  // SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
