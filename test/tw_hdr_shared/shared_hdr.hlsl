// The shared HDR code of the Total War add-ons (src/games/twattila) on one case per thread, for tests.cpp, with Attila's
// shared.h. Entries: v31 = psycho31.hlsli's ApplyPsychoV31 (run.ps1's copies of it: /D CONTROL with the Gamut Compression
// slider as an on / off switch, as it was, /D WITHOUT_FIT without its last fit) and the frame HdrToFrame makes of it;
// proxy = the swap chain proxy's whole pass at a texel of the frame; bloom = bloom_filter.hlsli's SampleBloom, the game's
// own tap, the cubic one.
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
// A pixel shader's main, called here at a texel (a compute shader has no Sample).
#define main ProxyMain
#define Sample(sampler_state, uv) SampleLevel(sampler_state, uv, 0.f)
#include "../../src/games/twattila/swap_chain_proxy.hlsli"
#undef Sample
#undef main

// The proxy's t0 / s0 are the frame, or the bloom.
StructuredBuffer<float4> cases : register(t1);
RWStructuredBuffer<float4> results : register(u0);

[numthreads(64, 1, 1)]
void v31(uint3 id: SV_DispatchThreadID) {
  const float3 color = ApplyPsychoV31(cases[id.x].rgb);
  results[id.x * 2] = float4(color, 1.f);
  results[id.x * 2 + 1] = float4(HdrToFrame(color, ATTILA_PAPER_WHITE), 1.f);
}

[numthreads(64, 1, 1)]
void proxy(uint3 id: SV_DispatchThreadID) {
  results[id.x] = ProxyMain(0.f, cases[id.x].xy);
}

[numthreads(64, 1, 1)]
void bloom(uint3 id: SV_DispatchThreadID) {
  const float2 uv = cases[id.x].xy;
  results[id.x * 3] = SampleBloom(t0, s0, uv);
  results[id.x * 3 + 1] = t0.SampleLevel(s0, uv, 0.f);
  results[id.x * 3 + 2] = SampleBloomSmooth(t0, uv);
}
