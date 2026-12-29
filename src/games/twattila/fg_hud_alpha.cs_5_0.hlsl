/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The HUD's opacity for frame generation (frame_generation.hpp HudLayer): the picture's alpha holds it, 0 where no HUD was drawn [NV:
// ProgrammingGuideDLSS_G.md 5.1: 0.0 for pixels with no UI elements].
Texture2D<float4> picture : register(t0);
RWTexture2D<unorm float> opacity : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  opacity.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  opacity[id.xy] = saturate(picture[id.xy].a);
}
