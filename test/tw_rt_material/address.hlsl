// A texture read through the sampler MaterialSampler picks of the helper's sixteen, and through the game's own (in slot 0).
struct NoInputs {
  float4 Sample(uint map, float3 place) { return 0.f; }
  float4 BlendScale(uint index) { return 0.f; }
  float4 BlendConstant(uint index) { return 0.f; }
};
#define MATERIAL_INPUTS NoInputs
#include "../../src/games/twattila/dlaa_helper/rt_material.hlsli"

cbuffer Parameters : register(b0) {
  uint texture_word;
  uint game;  // 1: slot 0's sampler, whatever the word says
  uint2 spare;
};
Texture2D<float4> game_texture : register(t0);
SamplerState samplers[MATERIAL_SAMPLERS] : register(s0);
RWStructuredBuffer<float4> results : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float2 uv = -2.f + 5.f * (float2(id.xy) + 0.5f) / 64.f;
  const uint picked = (game != 0u) ? 0u : MaterialSampler(texture_word);
  float4 value = 0.f;
  [unroll] for (uint i = 0u; i < MATERIAL_SAMPLERS; ++i) {
    if (i == picked) value = game_texture.SampleLevel(samplers[i], uv, 0.f);
  }
  results[id.y * 64u + id.x] = value;
}
