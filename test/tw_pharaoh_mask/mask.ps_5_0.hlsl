// The god rays' and the glow's mask of a frame (tests.cpp part 2).
#include "../../src/games/twpharaohdynasties/display_mask.hlsli"

Texture2D<float4> frame : register(t0);

float4 main(float4 position : SV_Position) : SV_Target
{
  return float4(PharaohDisplayMask(frame.Load(int3(position.xy, 0)).xyz).xxx, 1.f);
}
