/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's local light shadows (bridge v9; dlaa_helper/rt_d3d12.hpp), a pass after the trace: from
// each render pixel's world position a ray toward each light within reach (hard shadows, the rays ending at
// rt_scene.hlsli's VisibilityReach). Up to 128 lights (bridge v31): each 8 x 8 tile (a group) lists the first 32 its pixels reach in
// the addon's order (by importance), those behind every pixel's plane last, bit i of light_mask the list's light i (lit or out of reach); the lists in the
// mask's rows from light_tile_row down (rt_local_lights.hlsli: tile (x, y)'s 8 words at column x * 4 + (word & 3), row
// light_tile_row + y * 2 + (word >> 2), a light's index a byte each, 0xFF past the end). light_tile_row 0 (an addon
// before v31, at most 32 lights): the lights' own order. With more lights in reach than LIGHT_RAYS_ALWAYS +
// LIGHT_RAYS_TURNS (a burning city: each light every pixel reaches cost ~0.18 ms at 4K) the list's first are traced
// every frame and the others in turns; one not traced keeps the last trace's bit where it saw the same surface
// (light_history, in the ambient's parity, its tiles' lists below it as the mask's). The harness at 4K: 16 lights in
// every pixel's reach 3.80 -> 3.13 ms, 32 lights 6.64 -> 5.17 ms, the bits the same as tracing all once the turns came
// round. Importance-Sampled Torch Shadows (LIGHT_IMPORTANCE) instead: LIGHT_IMPORTANCE_RAYS lights a pixel, picked by
// what they give it (ReSTIR DI's candidates: their colour, falloff and angle), stratified with one number a pixel under
// Ray Reconstruction, else one a 8 x 8 block (its pixels refresh the same lights), as the turns above (R-2015,
// rt_lights_pixel.hlsli); the others keep their bits (dim lights' shadows follow slower). Steady Torch
// Shadows (LIGHT_STEADY, helpers 106 on) instead: every light the pixel reaches traced every frame (no turns, picks or kept
// bits: a still pixel's bits change only with the scene and the lights), hard (helpers 108 on): a bit can't hold a share of
// a light without noise that moves each frame, and helper106's fixed disk point a pixel was a fixed dither, black dots in
// every penumbra (Pharaoh's campaign, its torches' disk a quarter of their reach).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_lights.h -Vn RT_LIGHTS; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_LIGHTS_OMM;
// with -D LIGHTS_DI (RTXDI builds) rt_lights_di, Path-Traced Torch Light's (the tiles' members, the DI pixels' words), with
// TORCHES_IN_BOUNCE too rt_lights_di_bounce (only for Torch and Fire Shadows from the Light Bounce: DI wins there).
// TORCH_IRRADIANCE (the PATH_REGIR builds' twins, rt_lights_torch / rt_lights_bounce_torch, and with LIGHTS_DI
// rt_lights_di_torch / rt_lights_di_bounce_torch): Torch Light in Path-Traced GI's T1 too, in builds of their own (in this one it took every
// rt_lights 56 -> 64 registers, Nsight at 4K).
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"

#include "./rt_lights.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
#define RT_LIGHTS_PIXEL_BODY
#include "./rt_lights_pixel.hlsli"
#undef RT_LIGHTS_PIXEL_BODY
}
