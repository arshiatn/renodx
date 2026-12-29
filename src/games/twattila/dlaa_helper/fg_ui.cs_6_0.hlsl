// Frame generation's UI layer (fg_d3d12.hpp, user interface recomposition): how far the presented frame's light is from its
// HUD-less image's, 1 from a tenth on [AMD: FidelityFX SDK 2.4.0 ffx_frameinterpolation_common.h:199-208
// CalculateStaticContentFactor on linear colours, ffx_frameinterpolation_inpainting.h:121-124; MIT]. DLSS-G takes it as its
// UI alpha and lays that UI over the frames it generates instead of warping it with the scene. With `layer` the opacity of the
// UI's own draws goes first [NV: ProgrammingGuideDLSS_G.md 5.1 :269, the alpha of the UI, 0.0 to 1.0], and the difference stands
// where they had none: light that is added, ReShade's text. The difference's alpha is never under 1 - frame / HUD-less, so the
// UI's colour in Streamline's blend formula (Final = UI + (1 - alpha) x HUD-less) is never negative; with the draws' own it goes
// below 0 by 2.2 ten-bit steps at most (calculated), with fg_hud_alpha_shown's far below 0 behind dark panels: DLSS-G keeps such a
// colour (measured, tw_fg_hud). With `debug`, the frame with that layer tinted magenta too (the debug view the helper presents).
// FG_UI_COLOUR (fg_proxy_d3d12.hpp): the UI with its colour, multiplied by that alpha, for AMD's composition [AMD: FidelityFX SDK 2.4.0
// frame-interpolation-api.md "UI Composition", FrameInterpolationSwapchainUiComposition.hlsl FFX_UI_PREMUL: (1 - alpha) x frame + UI].
Texture2D<float4> frame : register(t0);
Texture2D<float4> hudless : register(t1);
Texture2D<float> hud_alpha : register(t2);  // dlaa_bridge.h fg_hud_alpha
#if defined(FG_UI_COLOUR)
RWTexture2D<float4> ui : register(u0);
#else
RWTexture2D<unorm float> ui : register(u0);
RWTexture2D<unorm float4> debug_view : register(u1);
#endif

cbuffer Constants : register(b0) {
  uint2 size;
  float threshold;  // in the swap chain format's steps: differences below it (rounding) are the scene's
  uint debug;
  uint pq;  // the swap chain holds PQ (HDR10), else sRGB
  uint layer;  // hud_alpha is this frame's
};

// A swap chain colour's light, up to a factor (AMD: ffx_frameinterpolation_common.h:53-71 RawRGBToLinear).
float3 LightOf(float3 color) {
  if (pq == 0u) return select(color <= 0.04045f, color / 12.92f, pow((color + 0.055f) / 1.055f, 2.4f));
  const float3 root = pow(color, 1.f / 78.84375f);
  return pow(max(root - 0.8359375f, 0.f) / (18.8515625f - 18.6875f * root), 1.f / 0.1593017578125f);
}

#if defined(FG_UI_COLOUR)
[RootSignature("DescriptorTable(SRV(t0, numDescriptors = 3), UAV(u0)), RootConstants(num32BitConstants = 6, b0)")]
#endif
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= size)) return;
  const float3 presented = frame[pixel].rgb;
  const float3 scene = hudless[pixel].rgb;
  float alpha = (layer != 0u ? hud_alpha[pixel] : 0.f);
  if (alpha == 0.f && any(abs(presented - scene) > threshold)) {
    const float3 light = LightOf(presented);
    const float3 scene_light = LightOf(scene);
    const float3 most = max(light, scene_light);
    const float3 share = select(most != 0.f, min(light, scene_light) / most, 0.f);
    const float3 factor = saturate((1.f - share) / 0.1f);
    alpha = max(factor.x, max(factor.y, factor.z));
  }
#if defined(FG_UI_COLOUR)
  // With the alpha as the half float holds it, so that the frame itself comes back over its HUD-less image.
  const float stored = f16tof32(f32tof16(alpha));
  ui[pixel] = float4(presented - ((1.f - stored) * scene), stored);
#else
  ui[pixel] = alpha;
  if (debug != 0) debug_view[pixel] = float4(lerp(presented, float3(0.6f, 0.f, 0.6f), 0.6f * alpha), 1.f);
#endif
}
