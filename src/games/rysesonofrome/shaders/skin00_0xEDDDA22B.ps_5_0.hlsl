// Ryse: Son of Rome skin blur, pass 1 of 2 (0xEDDDA22B: 13 taps across). With Softer Skin Light nothing: Burley's curve
// does not split into two passes, so pass 2 (skin01) reads the light from before the blur, and nobody else reads this
// pass's target. Off: the game's own shader (addon.cpp).
void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  o0 = 0;
  discard;
}
