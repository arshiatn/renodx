// WARHAMMER 3 dofbg00 (fx_summedareatable, its masked hashed blur) - depth of field's background: the background layer's mean over
// the disc (premultiplied, alpha = coverage from dofcoc00), written over the sharp picture where there is background.
// The game takes 29 random taps; here the same disc's exact mean, as dof00.
#include "../dof_radius.hlsli"

RWTexture2D<float4> t_blur_output : register(u0);

[numthreads(32, 32, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float2 output_size;
  t_blur_output.GetDimensions(output_size.x, output_size.y);
  const float2 uv = (id.xy + 0.5f) / output_size;
  const float2 render_scale = RenderScale();
  if (any(uv > min(render_scale, 1.f))) return;
  float2 image_size;
  t_image.GetDimensions(image_size.x, image_size.y);
  const float radius = DiscRadius(uv, output_size, image_size);
  const float4 background = (radius == 0.f) ? t_image.Load(int3(id.xy, 0)) : DiscMean(id.xy, radius, round(image_size * render_scale));
  // No background in reach: keep the picture. The table's rounding leaves a trace where there is none.
  if (background.a < 0.0001f) return;
  const float3 blurred = background.rgb / background.a;
  // The layers joined by alpha blending with their matte [Kosloff, Tao, Barsky, UCB/EECS-2008-187, section 2, after Scofield; NVIDIA's GPU
  // Gems 1, chapter 23.4, names the same layers]: behind the upscaler an edge pixel is only part background (dof_keep), and written whole it
  // would eat what stands before it. A coverage of 1 is the game's own number, bit for bit; an empty layer reaches here by the second blur alone.
  const float4 layer = t_image.Load(int3(id.xy, 0));
  const float share = (layer.a < 0.0001f) ? 1.f : saturate(max(layer.a, SecondBlur(uv, output_size).y));
  t_blur_output[id.xy] = float4(((share == 1.f) ? 0.f : (layer.rgb / layer.a * (1.f - share))) + (blurred * share), 1.f);
}
