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

// The guides' normals carry this in their fourth channel beside NRD's id (aa_rr_guides.cs): skin, the pixels the game's skin model
// lights (stencil & 3 = 3, tw_point_light.hlsli TW_POINT_LIGHT_SKIN) [NV: NRD-Sample Shared.hlsli:150 FLAG_SKIN].
static const float GUIDE_SKIN = 4.f;

// NRD's id out of that channel.
float NrdMaterialId(float guide_material) {
  return (guide_material >= GUIDE_SKIN) ? guide_material - GUIDE_SKIN : guide_material;
}

#endif  // SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
