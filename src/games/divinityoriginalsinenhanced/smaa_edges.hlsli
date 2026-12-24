// SMAA's edge search (luma, threshold 0.1, SMAA 1x) of the picture (0xB7FC46C3) and of the light shafts (0x25539638), the
// same program twice: its input cut at 1 as the 8-bit pictures were, so that it finds the game's edges.
SamplerState LinearSampler : register(s0);
Texture2D<float4> Base : register(t0);

float Luma(float2 uv) {
  return dot(saturate(Base.SampleLevel(LinearSampler, uv, 0.f).rgb), float3(0.2126f, 0.7152f, 0.0722f));
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0, float4 left_top : TEXCOORD1, float4 right_bottom : TEXCOORD2,
            float4 left_left_top_top : TEXCOORD3) : SV_Target0 {
  const float center = Luma(uv);
  const float2 near = float2(Luma(left_top.xy), Luma(left_top.zw));
  const float2 delta = abs(center - near);
  const float2 edges = step(0.1f, delta);
  if (dot(edges, 1.f) == 0.f) discard;

  // The local contrast adaptation: an edge under half of the largest one around it is none.
  const float2 delta_right_bottom = abs(center - float2(Luma(right_bottom.xy), Luma(right_bottom.zw)));
  const float2 delta_far = abs(near - float2(Luma(left_left_top_top.xy), Luma(left_left_top_top.zw)));
  const float2 largest_pair = max(delta, delta_right_bottom);
  const float2 largest = max(max(largest_pair.x, largest_pair.y), delta_far);
  return float4(edges * step(0.5f * largest, delta), 0.f, 0.f);
}
