/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun light's constants for its draw (contact_shadows.hpp; UE 4.23 FDeferredLightUniformStruct, 9 vectors), copied and
// bound in their place: DistanceFadeMAD (c1.xy) 0 where the light attenuation holds the distance fade already
// (sun_attenuation.hlsli), ContactShadowLength (c1.z) with contact shadows.
cbuffer Light : register(b0) {
  uint4 light[16];
};

cbuffer Settings : register(b1) {
  float contact_shadow_length;  // Unreal's: positive, a share of the screen; 0: the game's
  uint fade_written;            // the attenuation holds the fade
};

RWByteAddressBuffer light_copy : register(u0);

[numthreads(16, 1, 1)]
void main(uint index : SV_GroupIndex) {
  uint4 value = light[index];
  if (index == 1u) {
    if (fade_written != 0u) value.xy = 0u;
    if (contact_shadow_length > 0.f) value.z = asuint(contact_shadow_length);
  }
  light_copy.Store4(index * 16u, value);
}
