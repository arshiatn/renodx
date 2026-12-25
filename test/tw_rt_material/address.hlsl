// A texture read through the sampler MaterialSampler picks of the helper's sixteen, and through the game's own (in slot 0); the
// layer of an array that MaterialTexture picks, and D3D11 itself.
struct NoInputs {
  float4 Sample(uint map, float3 place, float unit_level) { return 0.f; }
  float4 BlendScale(uint index) { return 0.f; }
  float4 BlendConstant(uint index) { return 0.f; }
  float ShroudSight(float2 uv) { return 1.f; }
};
#define MATERIAL_INPUTS NoInputs
#include "../../src/games/twattila/dlaa_helper/rt_material.hlsli"

cbuffer Parameters : register(b0) {
  uint texture_word;
  uint game;  // 1: slot 0's sampler, whatever the word says
  uint array;
  uint spare;
};
Texture2D<float4> game_texture : register(t0);
Texture2DArray<float4> game_array : register(t1);  // each layer its number / 255
SamplerState samplers[MATERIAL_SAMPLERS] : register(s0);
RWStructuredBuffer<float4> results : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (array != 0u) {
    const float slice = -2.f + float(id.y * 64u + id.x) / 256.f;
    const uint number = texture_word & MATERIAL_TEXTURE_NUMBER;
    const uint none = texture_word & ~MATERIAL_TEXTURE_NUMBER;
    results[id.y * 64u + id.x] = float4(round(255.f * game_array.SampleLevel(samplers[0], float3(0.5f, 0.5f, slice), 0.f).r), MaterialTexture(texture_word, slice) - number, round(max(slice, 0.f)),
                                        (MaterialTexture(none, slice) == 0u && MaterialTexture(none | MATERIAL_TEXTURE_NUMBER, slice) == MATERIAL_TEXTURE_NUMBER) ? 0.f : 1.f);
    return;
  }
  const float2 uv = -2.f + 5.f * (float2(id.xy) + 0.5f) / 64.f;
  const uint picked = (game != 0u) ? 0u : MaterialSampler(texture_word);
  float4 value = 0.f;
  [unroll] for (uint i = 0u; i < MATERIAL_SAMPLERS; ++i) {
    if (i == picked) value = game_texture.SampleLevel(samplers[i], uv, 0.f);
  }
  results[id.y * 64u + id.x] = value;
}
