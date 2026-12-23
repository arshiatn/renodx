/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// An Unreal mesh in its own space, in metres (rt_core Host::unreal): the still copy every instance is placed from. Never an
// instance's pose: the first one can be faded away, and the wind blew when it was taken. ATTRIBUTE0 is the first input of
// every one of the game's instanced vertex shaders, so its input layout fits.
void main(float4 position : ATTRIBUTE0, out float4 corner : TEXCOORD0)
{
  corner = float4(position.xyz * 0.01f, 1.f);
}
