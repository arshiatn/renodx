// Ryse: Son of Rome skin blur, pass 1 of 2 (0xEDDDA22B: 13 taps across). Here (Natural Skin Light on; off: the game's own
// shader, addon.cpp) nothing: Burley's curve does not split into two passes, skin01 does it whole. Only skin01 reads this
// pass's target, and only the game's own.
void main(out float4 o0 : SV_Target0) {
  o0 = 0.f;
  discard;
}
