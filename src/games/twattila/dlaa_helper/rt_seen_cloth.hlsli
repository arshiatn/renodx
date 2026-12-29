/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SEEN_CLOTH_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SEEN_CLOTH_HLSLI_

#include "../material_id.hlsli"

// What rt_seen_cloth.hlsl does (rt_d3d12.hpp sends it in b1).
static const uint SEEN_CLOTH_NONE = 0u;  // nobody asks: every pixel 0
static const uint SEEN_CLOTH_FIND = 1u;
static const uint SEEN_CLOTH_MARK = 2u;  // into the light surface

// 1: the pixel shows table cloth (rt_scene.hlsli TableCloth). Its draws stand on a stencil reference of the game's that takes no mark, and its
// mesh holds posts too: a ray says it (rt_seen_cloth.hlsl). 0 as well while nobody asks, and without the texture.
RWTexture2D<unorm float> seen_cloth : register(u195);

// Whether light goes through the cloth or sail that the pixel shows, by the draw's mark (`guide`: the guides' fourth channel) or by the ray. One
// answer for all who ask, or a cloth would share one light and not the other.
bool ShowsSheet(uint2 pixel, float guide) { return GuideHas(guide, GUIDE_SHEET) || seen_cloth[pixel] != 0.f; }

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SEEN_CLOTH_HLSLI_
