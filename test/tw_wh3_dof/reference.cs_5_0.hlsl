// The disc's mean without a table (tests.cpp B1): every texel of the disc's rows added one by one, each weighed by how much of it lies
// inside. MASKED: the background's, divided by its coverage. a: the mean coverage. The table's half-size texels from 4 pixels of
// radius on are sampled as disc_table.hlsli does. The disc's size is dof_radius.hlsli's; B2 judges that one.
#include "../../src/games/twwarhammer3/dof_radius.hlsli"

SamplerState s_linear_clamp : register(s2);
RWTexture2D<float4> t_blur_output : register(u0);

[numthreads(32, 32, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float2 output_size;
  t_blur_output.GetDimensions(output_size.x, output_size.y);
  float2 image_size;
  t_image.GetDimensions(image_size.x, image_size.y);
  const float2 uv = (id.xy + 0.5f) / output_size;
  if (any(id.xy >= (uint2)output_size) || any(uv > RenderScale())) return;
  const float2 rendered = round(image_size * RenderScale());
  float radius = DiscRadius(uv, output_size, image_size);
  float4 mean = t_image.Load(int3(id.xy, 0));
  if (radius != 0.f) {
    const float texel = (radius < 4.f) ? 1.f : 2.f;
    const float2 centre = (id.xy + 0.5f) / texel;
    const float2 size = rendered / texel;
    radius /= texel;
    precise float4 sum = 0.f;
    precise float area = 0.f;
    const int2 first = max(int2(floor(centre - radius)) - 1, 0);
    const int2 last = min(int2(floor(centre + radius)) + 1, int2(ceil(size)) - 1);
    [loop]
    for (int row = first.y; row <= last.y; ++row) {
      // From the centre on: at the disc's rim the square root below makes a rounding of 0.00001 a hundredth of a pixel.
      const float top = max(row - centre.y, -radius);
      const float bottom = min(min(row + 1.f, size.y) - centre.y, radius);
      if (bottom <= top) continue;
      const float3 distances = float3(top, 0.5f * (top + bottom), bottom);
      const float3 widths = sqrt(max((radius - distances) * (radius + distances), 0.f));
      const float half_width = (widths.x + 4.f * widths.y + widths.z) / 6.f;
      precise float4 row_sum = 0.f;
      precise float row_width = 0.f;
      [loop]
      for (int column = first.x; column <= last.x; ++column) {
        const float inside = min(min(column + 1.f, size.x), centre.x + half_width) - max(column, centre.x - half_width);
        if (inside <= 0.f) continue;
        float4 light;
        [branch]
        if (texel == 1.f) {
          light = t_image.Load(int3(column, row, 0));
        } else {
          light = clamp(t_image.SampleLevel(s_linear_clamp, min(float2(column, row) * 2.f + 1.f, rendered - 0.5f) / image_size, 0.f), 0.f, 65504.f);
        }
        row_sum += light * inside;
        row_width += inside;
      }
      sum += row_sum * (bottom - top);
      area += row_width * (bottom - top);
    }
    mean = sum / max(area, 0.000001f);
  }
#ifdef MASKED
  if (mean.a < 0.0001f) return;
  t_blur_output[id.xy] = float4(mean.rgb / mean.a, mean.a);
#else
  t_blur_output[id.xy] = mean;
#endif
}
