// WARHAMMER 3 dof00 (fx_summedareatable, its hashed blur) - depth of field's foreground, and the blur behind the interface.
// The game takes 30 random taps in a disc and leaves the noise to what runs behind it; here the same disc's exact mean (disc_blur.hlsli).
// Below 100% the radius is scaled back to native and the disc stays inside the rendered part.
#include "../dof_radius.hlsli"

RWTexture2D<float4> t_blur_output : register(u0);

[numthreads(32, 32, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float2 output_size;
  t_blur_output.GetDimensions(output_size.x, output_size.y);
  if (any(id.xy >= (uint2)output_size)) return;
  float2 image_size;
  t_image.GetDimensions(image_size.x, image_size.y);
  const float2 uv = (id.xy + 0.5f) / output_size;
  const float2 render_scale = RenderScale();
  const float radius = any(uv > render_scale) ? 0.f : DiscRadius(uv, output_size, image_size);
  t_blur_output[id.xy] = float4((radius == 0.f) ? t_image.Load(int3(id.xy, 0)).rgb : DiscMean(id.xy, radius, round(image_size * render_scale)).rgb, 1.f);
}
