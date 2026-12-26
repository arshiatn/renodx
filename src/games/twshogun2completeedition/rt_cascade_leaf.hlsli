/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2 ray tracing: what a cut-out shadow caster's capture version (cloth, sprite soldiers) writes for the shared outside-view
// geometry shader (twpharaohdynasties/rt_outside_view.gs_5_0.hlsl, RT_LEAF: __rt_outside_view_leaf). Its Corner's signature in
// its order, so both pack alike (TEXCOORD1, 3 and 4 share a register).
// A capture version runs under the game's own input layout, which knows its inputs by their registers alone (D3D11.3 specification, 8.1.3):
// it declares the game's whole input signature up to its last read input, in the game's order, the unread ones too.
struct RtCascadeLeaf {
  float4 position : SV_Position;
  float2 uv : TEXCOORD1;
  float burn : TEXCOORD3;
  float fade : TEXCOORD4;
  float4 world : TEXCOORD2;
};
