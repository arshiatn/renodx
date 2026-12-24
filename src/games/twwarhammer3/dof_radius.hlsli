// What fx_summedareatable's blurs share: the inputs and the disc's size at a pixel (dofbg00, dof00, dof_any).
#include "../twattila/disc_blur.hlsli"
#include "./shared.h"

cbuffer cb_summed_area_table : register(b0) {
  float g_summed_area_table_blur_kernel_radius : packoffset(c0);
  float g_summed_area_table_blur_kernel_radius_masked : packoffset(c0.y);
  float g_blur_timer : packoffset(c0.z);
}

SamplerState s_blur_size_s : register(s0);
Texture2D<float4> t_image : register(t0);
Texture2D<float2> t_blur_size : register(t1);
Texture2D<float2> t_override_blur_size : register(t2);
Texture2D<float4> t_table : register(t3);  // disc_table.cs_5_0.hlsl, bound by the addon
Texture2D<float4> t_kept : register(t4);   // dof_keep.cs_5_0.hlsl, bound by the addon behind the upscaler: a = the second blur's size

// Rendered fraction of the targets (1 = native / unknown).
float2 RenderScale() {
  const float2 scale = float2(SI.render_scale_x, SI.render_scale_y);
  return (scale.x > 0.f && scale.y > 0.f) ? min(scale, 1.f) : 1.f;
}

// The second blur: x its size, y how much of it stands in the depth of field's place. In battles and on the campaign map it is the fog's
// (34719E09 writes x from the pixel's own depth, y 0). Behind the upscaler that depth is jittered as the depth of field's is, so x comes from
// the same filter; y still lies in the render size's corner.
float2 SecondBlur(float2 uv, float2 output_size) {
  const float2 share = float2(SI.dof_input_share_x, SI.dof_input_share_y);
  float2 blur = t_override_blur_size.SampleLevel(s_blur_size_s, (share.x == 0.f) ? uv : min(uv * share, share - (0.5f / output_size)), 0.f).xy;
  if (share.x != 0.f) blur.x = t_kept.Load(int3(uv * output_size, 0)).a;
  return blur;
}

// Radius in pixels of the disc the game's taps fill; 0: too small to see, the game takes the pixel as it is.
float DiscRadius(float2 uv, float2 output_size, float2 image_size) {
  float blur = t_blur_size.SampleLevel(s_blur_size_s, uv, 0.f).x * SI.dof;  // DOF slider: 0 = off, like in-game off; the UI's blur stays
  const float2 override_blur = SecondBlur(uv, output_size);
  blur = lerp(max(blur, override_blur.x), override_blur.x, override_blur.y);
  blur *= g_summed_area_table_blur_kernel_radius * 3.07692313f / output_size.x * RenderScale().y;  // scaled: as wide on screen as native
  if (!(blur >= 1.f / max(image_size.x, image_size.y))) return 0.f;
  // The taps are linear samples: a disc of whole pixels is as soft with 1/3 more (4 x the tent's 1/6 less the pixel's 1/12).
  // [OURS OP-250: her sample has no disc]
  const float radius = 0.5f * blur * output_size.y;
  return min(sqrt(radius * radius + 1.f / 3.f), 64.f);
}

// The disc's mean around a pixel; a: its mean coverage. `rendered` in whole pixels (size x scale can end just above them in floats).
float4 DiscMean(uint2 pixel, float radius, float2 rendered) {
  const float2 centre = pixel + 0.5f;
  float4 mean;
  [branch]
  if (radius < DISC_TABLE_RADIUS) {
    mean = DiscMeanPicture(t_image, centre, radius, rendered);
  } else {
    mean = DiscMeanTable(t_table, centre * 0.5f, radius * 0.5f, rendered * 0.5f, ceil(ceil(rendered.x * 0.5f) / DISC_BLOCK));
  }
  return mean;
}
