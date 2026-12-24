// depth_of_field.hlsl pixel_dof_horizontal_blur: the game's (instruction for instruction Warhammer's), its taps above
// 1 kept in HDR (twattila/dof_blur_ps.hlsli).
#include "../shared.h"
#include "../../twattila/dof_blur_ps.hlsli"

void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0)
{
  o0 = DofBlurHorizontal(v0, false);
}
