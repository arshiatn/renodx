/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWTHRONESOFBRITANNIA_SHADERS_VFX_STOCK_HLSLI_
#define SRC_GAMES_TWTHRONESOFBRITANNIA_SHADERS_VFX_STOCK_HLSLI_

// Attila's vfx00 / vfx01 controls (twattila/shared.h): VFX Brightness (Flame, Dust, Clouds & Smoke) as Attila's row, the
// rest at the game's look (1 is the stock shader's). The pictures glow_cells_a and flame_cells_v1 (told by their content,
// twattila/effect_sheets.hlsli) keep the game's brightness, as in Attila's snow and weather rows.
#define VfxBaseBrightness       SI.vfxbasebrightness
#define VfxWeatherBrightness    1.0f
#define VfxSnowBrightness       1.0f
#define VfxOpacity              1.0f
#define VfxOverallBrightness    1.0f
#define VfxFireBrightness       1.0f
#define VfxNormalStrength       1.0f
#define VfxShadowStrength       1.0f
#define VfxLightingStrength     1.0f
#define VfxSpecularBrightness   1.0f
#define VfxReflectionBrightness 1.0f
#define VfxSoftParticleStrength 1.0f
#define VfxFogAmount            1.0f
#define VfxFogBrightness        1.0f

#endif  // SRC_GAMES_TWTHRONESOFBRITANNIA_SHADERS_VFX_STOCK_HLSLI_
