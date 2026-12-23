// Tests alone: NVIDIA Research's one-bounce light from the screen, whole (Mara, McGuire, Nowrouzezahrai and Luebke 2016, "Deep G-Buffers
// for Stable Global Illumination Approximation"), DeepGBufferRadiosity.pix as the G3D Innovation Engine ships it (BSD license, Copyright (c)
// NVIDIA) in HLSL, by its lines, on Light Bounce's prepared textures: R-2800's contest against GT-VBGI. Which tap counts and what it brings
// is her own text (nvidia_backface.hlsli). t46 the light, t47 the taps' depth and direction, with the levels of light_bounce_levels_texel
// (= her minify pass); t48 the receiver's; with LAYERS 2 also t50 and t51, the second layer's light, view depth and direction.
// Changed, each in her favour or without an effect on the result:
// - a tap outside the picture counts for nothing (hers reads a guard band round the picture; there is none here);
// - her spin is brought into one turn before the taps' angles are added: as a float of up to 5 million its angles have steps of half a radian;
// - the levels' last row and column are held (her own commented clamp at :145);
// - the sum is divided by all N taps, E_X / pi x M / N: the light in Light Bounce's unit of what the taps found, the rest of the hemisphere
//   left to other light (paper 3.2). DEMO 1: over the M taps that count, x saturate((M / N - 0.35) x 2 + 0.35), the demo's blend.
#include "../src/games/twattila/light_bounce.hlsli"
#include "../src/games/twattila/light_bounce.h"
#include "../src/games/twattila/light_bounce_geometry.hlsli"
#include "./nvidia_backface.hlsli"

Texture2D<float4> t_light : register(t46);
Texture2D<uint2> t_receiver : register(t48);
Texture2D<float4> t_behind_light : register(t50);
Texture2D<uint2> t_behind : register(t51);

// Changed by the tests' mutations: the taps with their turns (the paper's Listing 3), the layers, the output.
static const int NUM_SAMPLES = 30;
static const int NUM_SPIRAL_TURNS = 11;
static const int LAYERS = 1;
static const int DEMO = 0;
static const int RAW = 0;  // 1: the spin, the jitter, the sum's luminance and M
static const int LOG_MAX_OFFSET = 4;
static const int MAX_MIP_LEVEL = 5;

float3 Decoded(uint packed) {
  const float2 octahedron = float2(packed & 0xFFFFu, packed >> 16) / 65535.f * 2.f - 1.f;
  float3 normal = float3(octahedron, 1.f - abs(octahedron.x) - abs(octahedron.y));
  normal.xy += (normal.xy >= 0.f) ? -saturate(-normal.z) : saturate(-normal.z);
  return normalize(normal);
}

float4 main(float4 v0 : SV_Position0) : SV_Target0 {
  const int2 ssC = int2(v0.xy);
  const uint2 receiver = t_receiver.Load(int3(ssC, 0));
  if (asfloat(receiver.x) == 1.f) return 0.f;  // the sky (Attila's depth buffer is cleared to 1)
  const float3 C = BounceViewPositionAt(ssC * (int)LB.scale, asfloat(receiver.x));
  const float3 n_C = Decoded(receiver.y);
  const int2 size = int2(BounceViewportSize() / LB.scale);
  // :384.
  const float ssDiskRadius = LB.radius * BouncePixelsPerMetre(abs(C.z)) / LB.scale;
  // :387-396, TEMPORALLY_VARY_TAPS; 64 frames make one turn.
  const float scene_time = LB.frame * (6.2831853f / 64.f);
  const float spin = fmod((float)((3 * ssC.x ^ ssC.y + ssC.x * ssC.y) * 10), 6.2831853f) + scene_time;
  const float radialJitter = frac(sin(v0.x * 1e2f + scene_time + v0.y) * 1e5f + sin(v0.y * 1e3f) * 1e3f) * 0.8f + 0.1f;
  float numSamplesUsed = 0.f;
  float3 irradianceSum = 0.f;
  [loop]
  for (int i = 0; i < NUM_SAMPLES; ++i) {
    // tapLocation, :103-110.
    const float alpha = (i + radialJitter) * (1.f / NUM_SAMPLES);
    const float angle = alpha * (NUM_SPIRAL_TURNS * 6.28f) + spin;
    const float ssR = alpha * ssDiskRadius;
    const int2 ssP = int2(ssR * float2(cos(angle), sin(angle))) + ssC;
    if (any(ssP < 0) || any(ssP >= size)) continue;
    // computeMipInfo, :133-146.
    const int level = clamp((int)floor(log2(max(ssR, 1.f))) - LOG_MAX_OFFSET, 0, MAX_MIP_LEVEL);
    const int3 texel = int3(min(ssP >> level, max(size >> level, 1) - 1), level);
    // getOffsetPositionsNormalsAndLambertians, :192-243: the tap's own pixel with the level's depth.
    const uint2 tap = t_prepared_geometry.Load(texel);
    float3 E = 0.f;
    float weight = 0.f;
    float unused;
    if (asfloat(tap.x) != 1.f) {
      const float3 Q = BounceViewPositionAt(ssP * (int)LB.scale, asfloat(tap.x));
      iiValueFromPositionsAndNormalsAndLambertian(ssP, C, n_C, Q, Decoded(tap.y), t_light.Load(texel).rgb, E, weight, unused);
      if (all(Q == C)) weight = 0.f, E = 0.f;  // the texel itself: her normalize gives no number there
    }
    if (LAYERS == 2) {
      // :314-344: the brighter tap of the two, the second layer's where neither is.
      const uint2 behind = t_behind.Load(texel);
      float3 E1 = 0.f;
      float weight1 = 0.f;
      if (asfloat(behind.x) > 0.f) {
        const float3 ray = BounceViewPositionAt(ssP * (int)LB.scale, 0.5f);
        const float3 Q1 = ray * (asfloat(behind.x) / abs(ray.z));
        iiValueFromPositionsAndNormalsAndLambertian(ssP, C, n_C, Q1, Decoded(behind.y), t_behind_light.Load(texel).rgb, E1, weight1, unused);
      }
      const float adjusted0 = weight * dot(E, E) + weight;
      const float adjusted1 = weight1 * dot(E1, E1) + weight1;
      if (!(adjusted0 > adjusted1)) weight = weight1, E = E1;
    }
    numSamplesUsed += weight;
    irradianceSum += E;
  }
  if (RAW == 1) return float4(spin, radialJitter, dot(irradianceSum, float3(0.25f, 0.5f, 0.25f)), numSamplesUsed);
  // :406-412: E_X = irradianceSum x 2 pi / M; over pi.
  const float share = numSamplesUsed / NUM_SAMPLES;
  const float3 bounce = irradianceSum * (2.f / (numSamplesUsed + 0.00001f)) * ((DEMO == 1) ? saturate((share - 0.35f) * 2.f + 0.35f) : share);
  return float4(bounce, length(C));
}
