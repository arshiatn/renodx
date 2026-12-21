// The add-on's motion shared as R32G32B32A32_FLOAT (D3D11 shares no R32G32_FLOAT: dlaa_bridge.hpp Prepare): its xy into the
// helper's own R32G32_FLOAT texture, the format NVIDIA lists (motion_xy.hpp), over the render rect it is dispatched for.
// cs_5_0 for the D3D11 device (fxc), cs_6_0 with its root signature for the D3D12 ones (dxc, -D MOTION_XY_ROOT).
Texture2D<float4> shared_motion : register(t0);
RWTexture2D<float2> motion_xy : register(u0);

#if defined(MOTION_XY_ROOT)
[RootSignature("DescriptorTable(SRV(t0), UAV(u0))")]
#endif
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint width;
  uint height;
  motion_xy.GetDimensions(width, height);
  if (id.x < width && id.y < height) motion_xy[id.xy] = shared_motion[id.xy].xy;
}
