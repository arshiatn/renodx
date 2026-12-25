// depth_of_field.hlsl pixel_dof_coc with distortion: the game's, with Depth of Field (SI.dof: x its amount, 0 = off, 1: the game's),
// Distortion (SI.uvdistort, the same way) and the depth and the distortion read right on either side of the upscaler
// (twattila/dof_coc_ps.hlsli).
#define DOF_COC_DISTORTION
#define DOF_COC_SAMPLED
#define DOF_COC_FOCUS_LIMIT
#include "../shared.h"
#include "../../twattila/dof_coc_ps.hlsli"

void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0)
{
  o0 = DofCoc(v0);
}
