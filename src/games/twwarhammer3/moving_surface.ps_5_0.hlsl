/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Marks what the game's own vertices cover, for FSR's masks (taa_dlss.hpp OnMovingSurface).
float4 main() : SV_Target0 {
  return 1.f;
}
