// The helper's reading of a roughness guide (rt_camera.hlsli GuideRoughness, ReflectAlpha), rr_specular.hlsli's own functions;
// CONTROL_PLAIN: the guide without the mirrors' reserved value, from the G-buffer's gloss.
#include "../../src/games/twattila/rr_specular.hlsli"
Texture2D<float4> input : register(t0);
RWTexture2D<float2> decoded : register(u0);
RWTexture2D<unorm float> plain_guide : register(u1);
cbuffer guides_camera : register(b0) {
  float4 g_unused[5];
  float2 g_inverse_render_size;
  float g_water_roughness;
  uint g_reflection_squared_lobe;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const bool squared = g_reflection_squared_lobe != 0u;
#ifdef CONTROL_PLAIN
  plain_guide[id.xy] = sqrt(ReflectAlphaOf(saturate(1.f - input[id.xy].a), squared));
#else
  const float roughness = ReflectRoughnessOf(saturate(input[id.xy].r), true, squared);
  decoded[id.xy] = float2(roughness, ReflectAlphaOf(roughness, squared));
#endif
}
