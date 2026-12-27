// tw_fg_hud's frame: tw_fg_pictures' scene, a panel that stands still over it, the panel's opacity as the HUD's draws leave it, and the
// planted opacities; still text and icons on the panel, and the add-on's own HDR10 output.
#include "../tw_fg_pictures/scene.hlsl"
#include "../../src/shaders/color/gamma.hlsl"
#include "../../src/shaders/color/pq.hlsl"
#include "../../src/shaders/color/rgb.hlsl"

cbuffer panel : register(b1) {
  float4 colour;    // w: its opacity (0: no panel)
  float2 top_left;  // pixels
  float2 bottom_right;
  float level;      // the scene's middle, a share of the PQ signal
  uint as_game;     // blended as the game does, in the frame's gamma 2.2; 0: in the signal; 2: and shown by the add-on (Output)
  uint planted;     // the opacity handed over: 1 turned round, 2 none, 3 the one that holds in the signal (OpacityInSignal, OpacityInOutput)
  uint text;        // still strokes and icons on the panel (Coverage)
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

// src/games/twattila/swap_chain_proxy.hlsli's HDR10 output with Gamma Correction on, UI 203 nits, Peak 1000 nits: the frame (gamma 2.2,
// BT.709, its 1 the UI's nits) as the chain's PQ in BT.2020; and back.
float3 Output(float3 frame) {
  float3 light = max(renodx::color::bt2020::from::BT709(renodx::color::gamma::DecodeSafe(frame, 2.2f)), 0.f);
  const float most = max(light.r, max(light.g, light.b));
  if (most > 1000.f / 203.f) light *= 1000.f / 203.f / most;
  return renodx::color::pq::EncodeSafe(light * WHITE);
}
float3 FrameOfOutput(float3 signal) {
  return renodx::color::gamma::EncodeSafe(renodx::color::bt709::from::BT2020(renodx::color::pq::DecodeSafe(signal) / WHITE), 2.2f);
}

// The opacity that holds in the signal, from the same HUD over two scenes, the second with .9 of the light [Smith and Blinn, Blue Screen
// Matting, SIGGRAPH 1996, Theorem 4: 1 - sum(dF x dB) / sum(dB x dB)]. `scene_signal`: the ten-bit HUD-less picture.
float OpacityInOutput(float3 scene_signal, float3 frame, float alpha) {
  if (alpha == 0.f || alpha == 1.f || all(scene_signal <= 1.f / 1023.f)) return alpha;
  const float3 scene_frame = FrameOfOutput(scene_signal);
  const float3 darker = scene_frame * pow(0.9f, 1.f / 2.2f);
  const float3 scene_step = Output(scene_frame) - Output(darker);
  const float3 frame_step = Output(frame) - Output(frame + ((1.f - alpha) * (darker - scene_frame)));
  const float under = dot(scene_step, scene_step);
  return (under == 0.f ? alpha : clamp(1.f - (dot(frame_step, scene_step) / under), 1.f / 255.f, 1.f));
}

float ToLine(float2 at, float2 from, float2 to) {
  return length(at - from - ((to - from) * saturate(dot(at - from, to - from) / dot(to - from, to - from))));
}

// How much of the pixel a stroke covers. The panel holds 4 x 2 fields of 300 x 300 pixels: letters (H N O V, 8 strokes high) with strokes of
// 2, 3 and 6 pixels, then an icon (a compass) of 1-pixel lines; the upper row is white, the lower one black. A stroke is that many full
// pixels, with one pixel of soft edge on each side.
float Coverage(float2 at) {
  const float2 on_panel = at - top_left;
  if (any(on_panel < 0.f) || any(on_panel >= float2(1200.f, 600.f))) return 0.f;
  const uint field_index = (uint)(on_panel.x / 300.f);
  const float2 inside = fmod(on_panel, 300.f) - 30.f;
  if (field_index == 3u) {
    const float2 q = inside - 120.5f;
    const float middle = length(q);
    const float rings = min(abs(middle - 110.f), min(abs(middle - 75.f), abs(middle - 40.f)));
    const float straight = min(abs(q.x), abs(q.y));
    const float slanted = min(abs(q.x - q.y), abs(q.x + q.y)) * 0.70710678f;
    return saturate(1.5f - min(rings, max(min(straight, slanted), middle - 110.f)));
  }
  const float stroke = (field_index == 0u ? 2.f : (field_index == 1u ? 3.f : 6.f));
  const float2 cell = {8.f * stroke, 14.f * stroke};
  const float2 index = floor(inside / cell);
  if (any(index < 0.f) || any(((index + 1.f) * cell) - float2(0.f, 5.f * stroke) > 240.f)) return 0.f;
  // A stroke's centre lies between two pixels or on one: its full pixels are whole ones.
  const float2 q = inside - (index * cell) - stroke - (field_index == 1u ? 0.5f : 0.f);
  const float2 size_of = {5.f * stroke, 7.f * stroke};
  const uint letter = ((uint)index.x + ((uint)index.y * 3u)) % 4u;
  float away;
  if (letter == 2u) {
    const float2 corner = abs(q - (size_of * 0.5f)) - float2(0.f, stroke);  // a rounded box of radius 2.5 strokes
    away = abs(length(max(corner, 0.f)) - (2.5f * stroke));
  } else if (letter == 3u) {
    const float2 foot = {size_of.x * 0.5f, size_of.y};
    away = min(ToLine(q, 0.f, foot), ToLine(q, float2(size_of.x, 0.f), foot));
  } else {
    away = min(ToLine(q, 0.f, float2(0.f, size_of.y)), ToLine(q, float2(size_of.x, 0.f), size_of));
    away = min(away, (letter == 0u ? ToLine(q, float2(0.f, 3.f * stroke), float2(size_of.x, 3.f * stroke)) : ToLine(q, 0.f, size_of)));
  }
  return saturate((stroke * 0.5f) + 1.f - away);
}

// The strokes alone, for the areas the answers are counted in.
[numthreads(8, 8, 1)]
void Cover(uint3 id : SV_DispatchThreadID) {
  picture[id.xy] = float4(Coverage(id.xy + 0.5f).xxx, 1.f);
}

[numthreads(8, 8, 1)]
void Hud(uint3 id : SV_DispatchThreadID) {
  const float2 at = id.xy + 0.5f;
  // The HUD-less picture as the ten-bit frame holds it.
  const float3 scene_signal = round(saturate(Scene(at) * (level / 0.5f)) * 1023.f) / 1023.f;
  float alpha = (all(at > top_left) && all(at < bottom_right) ? colour.w : 0.f);
  float3 shown = lerp(scene_signal, SignalOfLight(pow(colour.rgb, 2.2f)), alpha);
  if (as_game != 0u && alpha != 0.f) {
    shown = SignalOfLight(pow(lerp(pow(LightOfSignal(scene_signal), 1.f / 2.2f), colour.rgb, alpha), 2.2f));
  }
  if (as_game == 2u) {
    // The HUD's draws one after the other: the panel, then its text; the opacity is what they leave together.
    const float3 scene_frame = pow(LightOfSignal(saturate(Scene(at) * (level / 0.5f))), 1.f / 2.2f);
    const float covered = (text != 0u ? Coverage(at) : 0.f);
    const float3 frame = lerp(lerp(scene_frame, colour.rgb, alpha), (at.y < top_left.y + 300.f ? 1.f : 0.f), covered);
    alpha = 1.f - ((1.f - alpha) * (1.f - covered));
    const float3 scene_shown = round(Output(scene_frame) * 1023.f) / 1023.f;
    picture[id.xy] = float4(Output(frame), 1.f);
    hudless[id.xy] = float4(scene_shown, 1.f);
    opacity[id.xy] = (planted == 3u ? OpacityInOutput(scene_shown, frame, alpha) : alpha);
    return;
  }
  picture[id.xy] = float4(shown, 1.f);
  hudless[id.xy] = float4(scene_signal, 1.f);
  opacity[id.xy] = (planted == 1u ? 1.f - alpha : (planted == 2u ? 0.f : alpha));
  if (planted == 3u && alpha != 0.f) opacity[id.xy] = OpacityInSignal(scene_signal, alpha);
}
