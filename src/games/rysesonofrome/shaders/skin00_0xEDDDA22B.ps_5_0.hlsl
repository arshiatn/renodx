// Ryse: Son of Rome skin blur, pass 1 of 2 (0xEDDDA22B: 13 taps across). Here (Natural Skin Light on; off: the game's own
// shader, addon.cpp), for skin01's fixed set: the light under a small bell on the surface, which skin01's outer points read.
// [OURS: 26 dots alone draw faint copies of a hard shadow's edge in the dark beside it.] With random points nothing: Burley's
// curve does not split into two passes. Only skin01 reads this pass's target.
#include "./skin_curve.hlsli"

// The bell's points, in its standard deviations: equal shares of its light.
float2 BellPoint(float i) {
  return sqrt(-2.f * log(1.f - (i + 0.5f) / float(SKIN_BELL_POINTS))) * SkinDirection(i);
}
static const float2 BELL_POINTS[SKIN_BELL_POINTS] = {
  BellPoint(0), BellPoint(1), BellPoint(2), BellPoint(3), BellPoint(4), BellPoint(5), BellPoint(6), BellPoint(7),
  BellPoint(8), BellPoint(9), BellPoint(10), BellPoint(11), BellPoint(12), BellPoint(13), BellPoint(14), BellPoint(15),
};

void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  if (SKIN_RANDOM_POINTS) discard;
  SkinSurface surface = ReadSkinSurface(v1.xy);
  if (surface.kind == SKIN_NONE) discard;
  float width = surface.widest * SKIN_BELL_WIDTH;
  float4 light = 0.f;
  [loop]
  for (uint i = 0u; i < SKIN_BELL_POINTS; ++i) {
    SkinPoint taken = TakeSkinPoint(surface, width * BELL_POINTS[i]);
    if (!taken.counts) continue;
    float gap = taken.depth_gap / width;
    light += taken.same * exp(-0.5f * gap * gap) * float4(_tex0.Load(int3(taken.pixel, 0)).rgb, 1.f);
  }
  o0.rgb = (light.a > 0.f) ? light.rgb / light.a : _tex0.Load(int3(surface.pixel, 0)).rgb;
  o0.a = 0.f;
}
