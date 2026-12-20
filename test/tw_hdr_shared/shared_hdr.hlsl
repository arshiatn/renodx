// The shared HDR code of the Total War add-ons (src/games/twattila) on one case per thread, for tests.cpp, with Attila's
// shared.h. Entries: v31 = psycho31.hlsli's ApplyPsychoV31 (run.ps1's copies of it: /D CONTROL with the Gamut Compression
// slider as an on / off switch, as it was, /D WITHOUT_FIT without its last fit); bloom = bloom_filter.hlsli's SampleBloom,
// the game's own tap, the cubic one.
#include "../../src/games/twattila/shared.h"
#if defined(CONTROL)
#include "psycho31_control.hlsli"
#elif defined(WITHOUT_FIT)
#include "psycho31_without_fit.hlsli"
#else
#include "../../src/games/twattila/psycho31.hlsli"
#endif
#define BLOOM_SAMPLE_ONLY
#include "../../src/games/twattila/bloom_filter.hlsli"

StructuredBuffer<float4> cases : register(t0);
Texture2D<float4> bloom_texture : register(t1);
SamplerState bloom_sampler : register(s0);
RWStructuredBuffer<float4> results : register(u0);

[numthreads(64, 1, 1)]
void v31(uint3 id: SV_DispatchThreadID) {
  results[id.x] = float4(ApplyPsychoV31(cases[id.x].rgb), 1.f);
}

[numthreads(64, 1, 1)]
void bloom(uint3 id: SV_DispatchThreadID) {
  const float2 uv = cases[id.x].xy;
  results[id.x * 3] = SampleBloom(bloom_texture, bloom_sampler, uv);
  results[id.x * 3 + 1] = bloom_texture.SampleLevel(bloom_sampler, uv, 0.f);
  results[id.x * 3 + 2] = SampleBloomSmooth(bloom_texture, uv);
}
