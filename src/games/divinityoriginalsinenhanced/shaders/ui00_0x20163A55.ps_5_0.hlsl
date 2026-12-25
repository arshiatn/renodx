// CombineUI: the whole interface, drawn before into an 8-bit picture of its own (colours times opacity), over the frame
// (ONE / INV_SRC_ALPHA): its white at UI in a frame whose white is Paper White.
#include "../shared.h"

Texture2D<float4> Base : register(t0);

float4 main(float4 position : SV_Position) : SV_Target0 {
  const float4 ui = Base.Load(int3(position.xy, 0));
  const float scale = (DIVINITY_SDR_OUTPUT ? 1.f : pow(SI.graphics_white_nits / SI.diffuse_white_nits, 1.f / TW_FRAME_GAMMA));
  return float4(ui.rgb * scale, ui.a);
}
