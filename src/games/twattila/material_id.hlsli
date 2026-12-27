/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
#define SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_

// `stencil`: the game's (material_id.hpp Stencil), unbound 0.
// NRD's material id by the marks the add-on's draws leave in it (material_id.hpp MARK_STRAND, MARK_UNIT). In the guides NRD alone
// reads it (the traced reflections ask NO_SHINE_MARK, below). The screen-space Light Bounce's marks set it without NRD too, and Ray
// Reconstruction takes the guides' xyz. The Light Bounce's own history asks the same id (light_bounce.hlsli BounceMaterial).
// 2 grass, leaves and cloth [NV: NRD-Sample Shared.hlsli:62 MATERIAL_ID_HAIR; NRDSettings.h:160 "hair (grass)"; so does Dagor's
// denoiser_material.dshl], 3 soldiers [OURS OP-260: nrd_settings.hpp minMaterialForDiffuse]. A ship's sail has both marks.
// Bits 2 and 3 come from no draw's reference (0, 1, 2, 3, 65 and 129 in the recorded frames; 2 is unlit). The ships' bodies that keep the
// sea out of their inside take one from whatever stands in them (skin 2, a solid 0), and from the sea's 0: 255. Not a mark: the inside is a solid's.
float MaterialId(uint stencil) {
  if ((stencil & 0x0Cu) != 0u) return 0.f;
  if ((stencil & 0x10u) != 0u) return 2.f;
  return ((stencil & 0x20u) != 0u) ? 3.f : 0.f;
}

// Whether light goes through the drawn cloth or sail (material_id.hpp MARK_SHEET). Not the 255 of the ships' inside (above), which has every bit.
bool MaterialIsSheet(uint stencil) { return (stencil & 0x7Cu) == 0x70u; }

// The guides' normals carry one of these in their fourth channel beside NRD's id. A surface turned from the sun gets a sun ray where the
// game's own formula lights it all the same [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:491 `Luminance( Ldirect ) != 0`].
// Skin, leaves, hair: light through them or round them. In Attila the pixels its skin model lights (stencil & 15 = 3) [NV: NRD-Sample
// Shared.hlsli:150 FLAG_SKIN] where tw_sun_light.hlsli's SunLightWeight is above 0 (aa_rr_guides.cs).
static const float GUIDE_LIT_BEHIND = 4.f;
// The sun's highlight does not end at N.L = 0 (Warhammer III, Shogun 2): no ray only where the sun's whole disk is under the surface's own triangle too
// [NV: RTX Remix a437ee8 sphere_light.slangh:41-47]. Never together with GUIDE_LIT_BEHIND. 8 is NO_SHINE_MARK.
static const float GUIDE_GLINT = 16.f;
// Cloth or a sail that light goes through (MaterialIsSheet): the unified paths' first surface passes the share a path's later ones do
// (dlaa_helper/rt_rtxdi_pt_bridge.hlsli PtSheet). 32 is GUIDE_SKIN.
static const float GUIDE_SHEET = 64.f;

// And this where the material does not shine, whose reflections send no ray (dlaa_helper/rt_path.hlsli ReflectPixel).
static const float NO_SHINE_MARK = 8.f;

// Whether the guides' fourth channel carries `mark` (4, 8, 16 or 64); water's -1: none.
bool GuideHas(float guide_material, float mark) {
  return fmod(guide_material, 2.f * mark) >= mark;
}

// NRD's id out of that channel (-1 on water stays). NRD keeps two bits of it: with a mark left on, such a pixel would read 3.
float NrdMaterialId(float guide_material) {
  return fmod(guide_material, GUIDE_LIT_BEHIND);
}

#endif  // SRC_GAMES_TWATTILA_MATERIAL_ID_HLSLI_
