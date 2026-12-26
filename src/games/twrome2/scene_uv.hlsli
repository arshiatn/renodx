#ifndef SRC_TWROME2_SCENE_UV_HLSLI_
#define SRC_TWROME2_SCENE_UV_HLSLI_

#include "../twattila/render_scale.hlsli"

// Where a pass behind the tone mapper (hdr_to_screen, the depth of field) finds its pixel in a texture the 3D drew at the render
// size (the heat haze, the depth). `uv`: its place in its own target, so the picture's. With the upscaler before the tone mapper
// the pass covers the display and the 3D the frame's share of the texture; with it after them both are drawn at that share, and
// this gives `uv` back.
float2 SceneUv(Texture2D<float4> scene_texture, float2 uv) {
  float2 size;
  scene_texture.GetDimensions(size.x, size.y);
  return RenderShareUv(uv / DrawRenderShare(), size);
}

#endif  // SRC_TWROME2_SCENE_UV_HLSLI_
