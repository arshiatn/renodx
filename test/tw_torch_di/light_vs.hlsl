/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's light draws (W3's reference): the game's point-light pixel shaders' inputs (SV_Position, TEXCOORD0,
// POSITION1 the light's colour, POSITION2 its centre and reach) over a full-screen triangle, one instance a light (the
// game draws every light in one instanced draw).
cbuffer lights : register(b0) {
  float4 lights[8];
  float4 colours[8];
}

void main(uint id : SV_VertexID, uint instance : SV_InstanceID, out float4 position : SV_Position,
          out float4 texcoord : TEXCOORD0, out float4 colour : POSITION1, out float4 light : POSITION2) {
  position = float4(float2((id << 1) & 2, id & 2) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);
  texcoord = 0.f;
  colour = colours[instance];
  light = lights[instance];
}
