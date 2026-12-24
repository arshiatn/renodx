// ---- Rebuilt from 3Dmigoto v1.3.16 output (thread group / UAV writes were missing).

// WARHAMMER 3 dofcoc00 - DOF blur amount (circle of confusion) per pixel from the focus range
// (doffocus00), split into foreground / background. Heat-haze distortion is applied here too.
// Fixes:
//  - Render scale (DLSS mod): the frame only fills the viewport part of these full-size
//    textures. Stock used the full size, so the tilt-shift centre sat outside the picture.
// The tilt-shift stays in the game's own pixels, the whole texture's, so a picture below 100% has the one of 100%.
// Behind the upscaler (taa_dlss.hpp, DLSS Before Depth of Field) the split is the kept one.

#include "../dof_layers.hlsli"

Texture2D<float4> t_distortion_srv : register(t1);
Texture2D<float4> t_image : register(t3);
Texture2D<float4> t_kept : register(t4);  // dof_keep.cs_5_0.hlsl, bound by the addon behind the upscaler
RWTexture2D<float> t_coc_bokeh_foreground : register(u1);
RWTexture2D<float> t_coc_bokeh_background : register(u2);
RWTexture2D<float4> t_forground_image_output : register(u3);
RWTexture2D<float4> t_background_image_output : register(u4);

#include "../shared.h"

// Rendered part (viewport) of the full-size targets. Native: the whole texture.
float2 RenderRect(float2 texture_size)
{
  const float2 rect = g_viewport_dimensions.xy;
  return (rect.x >= 1.f && rect.y >= 1.f) ? min(rect, texture_size) : texture_size;
}

[numthreads(32, 32, 1)]
void main(uint3 vThreadID : SV_DispatchThreadID)
{
  uint distortion_width, distortion_height, distortion_levels;
  t_distortion_srv.GetDimensions(0, distortion_width, distortion_height, distortion_levels);
  const float2 distortion_size = float2(distortion_width, distortion_height);
  uint image_width, image_height, image_levels;
  t_image.GetDimensions(0, image_width, image_height, image_levels);
  const float2 image_size = float2(image_width, image_height);
  // Behind the upscaler the picture fills the texture, whatever the camera's viewport says; the distortion still lies in the render size's corner.
  const float2 share = float2(SI.dof_input_share_x, SI.dof_input_share_y);
  const bool upscaled = share.x != 0.f;
  const float2 rect = upscaled ? image_size : RenderRect(image_size);

  // Heat-haze distortion: offset (0-1 of the picture) -> pixels of the rendered part.
  const float4 distortion = t_distortion_srv.Load(int3(upscaled ? (int2)((vThreadID.xy + 0.5f) * share) : (int2)vThreadID.xy, 0));
  float2 offset = distortion.xy / ((distortion.z < 0.00100000005) ? 1.f : distortion.z);
  offset = offset * (1.f - distortion.w);
  offset = offset - distortion.w * offset;
  const float2 distortion_rect = distortion_size * (rect / image_size);
  const float2 coords = offset * distortion_rect * 0.0199999996 + (float2)vThreadID.xy;
  const int2 pixel = clamp((int2)coords, 0, (int2)rect - 1);  // stays inside the picture

  const float3 image = t_image.Load(int3(pixel, 0)).xyz;

  if (upscaled) {
    // The depth has the render size and moves with the camera's jitter: its split comes filtered over the frames (dof_layers, dof_keep).
    const float4 kept = t_kept.Load(int3(pixel, 0));
    t_background_image_output[vThreadID.xy] = float4(image * kept.b, kept.b);
    t_forground_image_output[vThreadID.xy] = float4(image, 1.f);
    t_coc_bokeh_background[vThreadID.xy] = kept.r;
    t_coc_bokeh_foreground[vThreadID.xy] = kept.g;
    return;
  }

  const DofSplit split = SplitDepthOfField(pixel, rect, image_size);
  t_background_image_output[vThreadID.xy] = split.is_background ? float4(image, 1.f) : 0.f;
  t_forground_image_output[vThreadID.xy] = float4(image, 1.f);
  t_coc_bokeh_background[vThreadID.xy] = split.background;
  t_coc_bokeh_foreground[vThreadID.xy] = split.foreground;
}
