/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_sss_pcss's bar R1 (camera independence): the shipped sss_soft_pcss.cs_5_0.hlsl (fxc /I its folder: this tree's, or
// 50a59ee90's for the CONTROL) with an entry that writes pixel (0, 0)'s light-view axes in view space: across at u1 (0, 0),
// along at (1, 0). tests.cpp maps them back to world with each pose's view.
#include "sss_soft_pcss.cs_5_0.hlsl"

RWTexture2D<float4> t_rw_basis : register(u1);

[numthreads(1, 1, 1)]
void basis(uint2 pixel : SV_DispatchThreadID)
{
  const SssSoftReceiver receiver = SssSoftReceiverAt(int2(pixel));
  t_rw_basis[uint2(0, 0)] = float4(receiver.across, 0.f);
  t_rw_basis[uint2(1, 0)] = float4(receiver.along, 0.f);
}
