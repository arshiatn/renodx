// Adds one frame of the game's blur to the running sum (tests.cpp B2): a pixel the frame left alone (the clear's -7) does not count.
Texture2D<float4> t_frame : register(t0);
RWStructuredBuffer<float4> u_sum : register(u0);

[numthreads(32, 32, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  t_frame.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float4 light = t_frame.Load(int3(id.xy, 0));
  if (light.a > 0.f) u_sum[id.y * size.x + id.x] += float4(light.rgb, 1.f);
}
