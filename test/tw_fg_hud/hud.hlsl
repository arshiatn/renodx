// tw_fg_hud's frame: tw_fg_pictures' scene, a panel that stands still over it, the panel's opacity as the HUD's draws leave it, and the
// planted opacities.
#include "../tw_fg_pictures/scene.hlsl"

cbuffer panel : register(b1) {
  float4 colour;    // w: its opacity (0: no panel)
  float2 top_left;  // pixels
  float2 bottom_right;
  float level;      // the scene's middle, a share of the PQ signal
  uint as_game;     // blended as the game does, in the frame's gamma 2.2; 0: in the signal
  uint planted;     // the opacity handed over: 1 turned round, 2 none, 3 the one that holds in the signal (OpacityInSignal)
}

RWTexture2D<unorm float4> hudless : register(u4);
RWTexture2D<unorm float> opacity : register(u5);

// SMPTE ST 2084; light in units of 203 nits, the panel's own colour then the same number both ways.
static const float WHITE = 203.f / 10000.f;
float3 LightOfSignal(float3 signal) {
  const float3 root = pow(signal, 1.f / 78.84375f);
  return pow(max(root - 0.8359375f, 0.f) / (18.8515625f - 18.6875f * root), 1.f / 0.1593017578125f) / WHITE;
}
float3 SignalOfLight(float3 light) {
  const float3 root = pow(light * WHITE, 0.1593017578125f);
  return pow((0.8359375f + 18.8515625f * root) / (1.f + 18.6875f * root), 78.84375f);
}

// The opacity a with which NVIDIA's formula [ProgrammingGuideDLSS_G.md :269: Final = UI + (1 - alpha) x HUD-less] holds for a small
// step of the scene when the panel was blended in gamma 2.2 and the pictures hold PQ: 1 - d(frame) / d(HUD-less), the channels' mean.
float OpacityInSignal(float3 scene_signal, float alpha) {
  const float3 scene_light = LightOfSignal(scene_signal);
  const float3 scene_gamma = pow(scene_light, 1.f / 2.2f);
  const float3 blended = lerp(scene_gamma, colour.rgb, alpha);
  const float3 light = pow(blended, 2.2f);
  const float3 slope = (SignalOfLight(light * 1.001f) - SignalOfLight(light * 0.999f)) / light;
  const float3 scene_slope = (SignalOfLight(scene_light * 1.001f) - SignalOfLight(scene_light * 0.999f)) / scene_light;
  const float3 kept = (1.f - alpha) * slope * pow(blended, 1.2f) / (scene_slope * pow(scene_gamma, 1.2f));
  return clamp(1.f - dot(kept, 1.f / 3.f), 1.f / 255.f, 1.f);
}

[numthreads(8, 8, 1)]
void Hud(uint3 id : SV_DispatchThreadID) {
  const float2 at = id.xy + 0.5f;
  // The HUD-less picture as the ten-bit frame holds it.
  const float3 scene_signal = round(saturate(Scene(at) * (level / 0.5f)) * 1023.f) / 1023.f;
  const float alpha = (all(at > top_left) && all(at < bottom_right) ? colour.w : 0.f);
  float3 shown = lerp(scene_signal, SignalOfLight(pow(colour.rgb, 2.2f)), alpha);
  if (as_game != 0u && alpha != 0.f) {
    shown = SignalOfLight(pow(lerp(pow(LightOfSignal(scene_signal), 1.f / 2.2f), colour.rgb, alpha), 2.2f));
  }
  picture[id.xy] = float4(shown, 1.f);
  hudless[id.xy] = float4(scene_signal, 1.f);
  opacity[id.xy] = (planted == 1u ? 1.f - alpha : (planted == 2u ? 0.f : alpha));
  if (planted == 3u && alpha != 0.f) opacity[id.xy] = OpacityInSignal(scene_signal, alpha);
}
