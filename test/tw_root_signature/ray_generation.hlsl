/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The smallest ray generation shader, for the state object of row P1 (tests.cpp): made, never run.

RWByteAddressBuffer written : register(u6);

[shader("raygeneration")]
void RayGen() {
  written.Store(0u, DispatchRaysIndex().x);
}
