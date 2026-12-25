#ifndef SRC_GAMES_TWATTILA_RENDER_SCALE_HLSLI_
#define SRC_GAMES_TWATTILA_RENDER_SCALE_HLSLI_

// DLSS below 100% (view_share.hpp binds it for the shaders that declare it): xy the draw's viewport over its target,
// zw the frame's render size over the display's. Unbound (100%) it reads 0.
cbuffer render_scale : register(b12) {
  float4 g_render_scale : packoffset(c0);
}

// The part of a display-size target the 3D draws into (after DLSS: of the textures it drew before).
float2 FrameRenderShare() {
  return (g_render_scale.z > 0.f && g_render_scale.w > 0.f) ? g_render_scale.zw : float2(1.f, 1.f);
}

// The part of its target this draw's viewport covers.
float2 DrawRenderShare() {
  return (g_render_scale.x > 0.f && g_render_scale.y > 0.f) ? g_render_scale.xy : float2(1.f, 1.f);
}

// The frame's render share for a whole-screen pass that may run on either side of the upscaler (the games' own depth of field): after it
// the draw covers its whole target and what the 3D drew lies in the corner; before it the draw lies in that corner too, texel on texel.
float2 PassRenderShare() {
  return any(DrawRenderShare() < 1.f) ? float2(1.f, 1.f) : FrameRenderShare();
}

// The frame's render share where a camera's view covers that part of its screen texture (DLSS below 100%: the main
// view's cameras, their viewport the render scale's), else 1: for textures that hold the whole view (the bloom) read at
// a screen texture's uv, whatever the draw's own viewport (anti_aliasing.hpp ReplaceScene binds cb12 at 1 when the
// upscaler's display-size result is the tone mapper's scene).
float2 CameraRenderShare(float4 screen_size, float4 viewport_dimensions) {
  const float2 frame = FrameRenderShare();
  const float2 camera = viewport_dimensions.xy / max(screen_size.xy, 1.f);
  return all(abs(camera - frame) < 0.0020006893f) ? frame : float2(1.f, 1.f);
}

// The part of the lit scene a camera's viewport covers (`camera_share`: g_viewport_dimensions over the target's size): the whole
// one where the upscaler's result is bound in its place. Only ReplaceScene binds 1 in all four; unbound (0) and at the place after
// the tone mapper it is the camera's.
float2 SceneReaderShare(float2 camera_share) {
  return all(g_render_scale == 1.f) ? float2(1.f, 1.f) : camera_share;
}

// A texture the 3D drew (`size`: its own) sampled after DLSS at a display uv: uv x the frame's share, held on the share's
// last texel as a clamp sampler holds it on the texture's at 100% (then `uv` itself).
float2 RenderShareUv(float2 uv, float2 size) {
  const float2 share = FrameRenderShare();
  return all(share >= 1.f) ? uv : min(uv * share, share - 0.5f / size);
}

// A texel of a texture the 3D drew (Load coordinates, mip / sample index kept) read at the display's size.
int2 RenderShareTexel(float2 texel) {
  return int2(texel * FrameRenderShare());
}

int3 RenderShareTexel(float3 texel) {
  return int3(int2(texel.xy * FrameRenderShare()), int(texel.z));
}

#endif  // SRC_GAMES_TWATTILA_RENDER_SCALE_HLSLI_
