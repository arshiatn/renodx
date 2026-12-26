// mlaa.hlsl mlaa_blend_ps: the last pass of the game's Anti-Aliasing "MLAA".
#include "../mlaa_blend_ps.hlsli"

float4 main(float4 position : SV_POSITION0) : SV_TARGET0
{
  return MlaaBlend(position);
}
