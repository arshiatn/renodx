/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Unreal's G-buffer B: metallic, specular, roughness, the shading model in alpha's low 4 bits. Bandai's characters (Tales of Arise: models 11
// skin, 12 eyes, 13 metal, 14, 15 hair; Unreal's own end before) hold something else in it, read here as the game's lamp and reflection
// passes read them (0x038D003A, 0x7EF5B0CC, 0xCB0EC552): no metal, roughness z^1.6 (hair 0.7), x the reflection seen head-on (metal: 1,
// its x is the direction it is brushed in), 2y x (0.2 + 0.8 x roughness) its strength.
#ifndef SRC_GAMES_TALESOFARISE_DLSS_UE_MATERIAL_HLSLI_
#define SRC_GAMES_TALESOFARISE_DLSS_UE_MATERIAL_HLSLI_

static const uint UE_MODEL_CHARACTER = 11u;
static const uint UE_MODEL_CHARACTER_METAL = 13u;
static const uint UE_MODEL_CHARACTER_HAIR = 15u;

uint UeShadingModel(float4 material) {
  return uint(round(material.a * 255.f)) & 15u;
}

float UeMetallic(float4 material) {
  return (UeShadingModel(material) >= UE_MODEL_CHARACTER) ? 0.f : saturate(material.r);
}

float UeRoughness(float4 material) {
  const uint model = UeShadingModel(material);
  if (model == UE_MODEL_CHARACTER_HAIR) return 0.7f;
  return (model >= UE_MODEL_CHARACTER) ? pow(saturate(material.b), 1.6f) : saturate(material.b);
}

#endif  // SRC_GAMES_TALESOFARISE_DLSS_UE_MATERIAL_HLSLI_
