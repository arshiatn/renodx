/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// sign_sweep.cpp's probe (R-960, O-DI6): DiTarget's value before its `target > 0 ? target : 0` guard
// (rt_rtxdi_bridge.hlsli RAB_GetLightSampleTargetPdfForSurface: Luminance(DiLight(...)), which takes the matte colour at 0.2 and up:
// a part of the range here) over the G-buffer byte range and
// the light geometry. DiLight's arguments: the texels decoded as bytes / 255 (rt_di_surface.hlsli DiLight), the colour at
// 0 and up (DiLight's max), ssao 1, low_def false. Each thread makes one case from its index (PCG hash) and counts its
// sign class into `results` (atomics); the first cases with a negative or non-finite value are kept with their inputs.
// dxc cs_6_5 -O3 (the helper's compiler and flags) on D3D12.
#include "../../src/games/twattila/tw_point_light.hlsli"

// sweep_mode: 0 the sweep; 1 control C1 (colour.g negated: a sign error in the input); 2 control C2 (colour.r +inf);
// 3 control C3 (slm reflectance 1 + byte / 255: channel_2.w out of the byte range).
struct SweepConstants {
  uint sweep_mode;
  uint first_case;
  uint seed;
};
ConstantBuffer<SweepConstants> sweep : register(b0);
RWByteAddressBuffer results : register(u0);

// results' words (sign_sweep.cpp reads the same).
static const uint NEGATIVE = 0u;          // luminance < 0 (sign set, not -0, not NaN)
static const uint NEGATIVE_ZERO = 1u;     // luminance -0
static const uint NOT_A_NUMBER = 2u;
static const uint INFINITY_COUNT = 3u;
static const uint MOST_NEGATIVE = 4u;     // the largest asuint among the negative ones
static const uint LARGEST = 5u;           // the largest finite positive asuint
static const uint NEGATIVE_SLM = 6u;
static const uint NEGATIVE_SKIN = 7u;
static const uint LIT = 8u;               // luminance > 0
static const uint NEGATIVE_CHANNEL = 9u;  // any rgb channel < 0 (DiStore's B2 trigger), NaN apart
static const uint EXAMPLE_COUNT = 10u;
static const uint EXAMPLES = 16u;         // 8 examples of EXAMPLE_WORDS words from here
static const uint EXAMPLE_WORDS = 24u;
static const uint MAX_EXAMPLES = 8u;

// PCG hash (Jarzynski and Olano, "Hash Functions for GPU Rendering", JCGT 9(3) 2020, pcg).
uint Pcg(uint value) {
  const uint state = value * 747796405u + 2891336453u;
  const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
  return (word >> 22u) ^ word;
}

static uint rng_state;
uint Next() {
  rng_state = Pcg(rng_state);
  return rng_state;
}
float Uniform() { return (float)(Next() >> 8u) * (1.f / 16777216.f); }
float LogUniform(float low, float high) { return low * exp2(Uniform() * log2(high / low)); }
float3 Direction() {
  const float z = mad(Uniform(), 2.f, -1.f);
  const float phi = 6.28318531f * Uniform();
  const float radius = sqrt(max(1.f - z * z, 0.f));
  return float3(radius * cos(phi), radius * sin(phi), z);
}
// A G-buffer byte: a quarter from the edges (0, 1, 127, 128, 254, 255), the rest uniform.
uint Byte() {
  static const uint EDGE_BYTES[6] = {0u, 1u, 127u, 128u, 254u, 255u};
  const uint pick = Next();
  return ((pick & 3u) == 0u) ? EDGE_BYTES[(pick >> 2u) % 6u] : ((pick >> 8u) & 0xFFu);
}
uint Texel() { return Byte() | (Byte() << 8u) | (Byte() << 16u) | (Byte() << 24u); }
float4 Unpack(uint texel) {
  return float4(texel & 0xFFu, (texel >> 8u) & 0xFFu, (texel >> 16u) & 0xFFu, texel >> 24u) / 255.f;
}
float ColourChannel() {
  const uint pick = Next() % 8u;
  if (pick == 0u) return 0.f;
  if (pick == 1u) return asfloat(0x80000000u);  // -0: what max(-0, 0) may return
  if (pick == 2u) return 65504.f;
  return LogUniform(1e-4f, 1e4f);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  rng_state = Pcg((sweep.first_case + id.x) ^ Pcg(sweep.seed + sweep.sweep_mode * 0x9E3779B9u));
  uint4 texel = uint4(Texel(), Texel(), Texel(), ((Next() & 1u) != 0u) ? TW_POINT_LIGHT_SLM : TW_POINT_LIGHT_SKIN);
  TwPointLightSurface surface;
  // DiLight's decode (rt_di_surface.hlsli :83-87).
  surface.channel_1 = Unpack(texel.x);
  surface.channel_2 = Unpack(texel.y);
  surface.channel_3 = Unpack(texel.z);
  surface.model = texel.w;
  if (sweep.sweep_mode == 3u) surface.channel_2.w = 1.f + surface.channel_2.w;

  const float3 camera = float3(mad(Uniform(), 4000.f, -2000.f), Uniform() * 300.f, mad(Uniform(), 4000.f, -2000.f));
  surface.position = ((Next() % 16u) == 0u) ? camera : camera + Direction() * LogUniform(0.01f, 3000.f);
  const uint reach_pick = Next() % 8u;
  float reach = LogUniform(0.1f, 100.f);
  if (reach_pick == 0u) reach = 0.f;
  if (reach_pick == 1u) reach = -reach;
  if (reach_pick == 2u) reach = 1e-30f;
  if (reach_pick == 3u) reach = 1e30f;
  const uint distance_pick = Next() % 8u;
  float distance = LogUniform(1e-6f, 2.f * clamp(abs(reach), 0.1f, 100.f));
  if (distance_pick == 0u) distance = 0.f;
  if (distance_pick == 1u) distance = abs(reach);
  if (distance_pick == 2u) distance = LogUniform(1e-6f, 1e-3f);
  float3 to_light = Direction();
  if ((Next() % 4u) == 0u) {
    // Grazing: n.l within +-1e-3 of 0 for the decoded normal.
    const float3 normal = normalize(mad(surface.channel_1.xyz, 2.f, -1.f));
    const float3 tangent = normalize(cross(normal, (abs(normal.x) < 0.9f) ? float3(1.f, 0.f, 0.f) : float3(0.f, 1.f, 0.f)));
    to_light = normalize(tangent + normal * mad(Uniform(), 2e-3f, -1e-3f));
  }
  const float4 light = float4(surface.position + to_light * distance, reach);
  float3 colour = float3(ColourChannel(), ColourChannel(), ColourChannel());
  if (sweep.sweep_mode == 1u) colour.g = -LogUniform(1e-4f, 1e4f);
  if (sweep.sweep_mode == 2u) colour.r = asfloat(0x7F800000u);
  static const float DIFFUSE_SCALES[5] = {0.004f, 1.f, 0.f, -1.f, 0.5f};
  const float diffuse_scale = DIFFUSE_SCALES[Next() % 5u];
  const bool linear_falloff = (Next() & 1u) != 0u;

  const float3 lit = TwPointLight(surface, light, colour, linear_falloff, camera, diffuse_scale, 1.f, false);
  // rt_scene.hlsli Luminance = RTXDI_Luminance (RTXDI-Library Include/Rtxdi/Utils/Color.hlsli:17).
  const float target = dot(lit, float3(0.2126f, 0.7152f, 0.0722f));

  const uint bits = asuint(target);
  const uint magnitude = bits & 0x7FFFFFFFu;
  bool keep = false;
  uint ignored;
  if (magnitude > 0x7F800000u) {
    results.InterlockedAdd(NOT_A_NUMBER * 4u, 1u, ignored);
    keep = true;
  } else if (magnitude == 0x7F800000u) {
    results.InterlockedAdd(INFINITY_COUNT * 4u, 1u, ignored);
    keep = true;
  } else if (bits == 0x80000000u) {
    results.InterlockedAdd(NEGATIVE_ZERO * 4u, 1u, ignored);
  } else if (bits > 0x80000000u) {
    results.InterlockedAdd(NEGATIVE * 4u, 1u, ignored);
    results.InterlockedMax(MOST_NEGATIVE * 4u, bits, ignored);
    results.InterlockedAdd(((surface.model == TW_POINT_LIGHT_SLM) ? NEGATIVE_SLM : NEGATIVE_SKIN) * 4u, 1u, ignored);
    keep = true;
  } else if (bits != 0u) {
    results.InterlockedAdd(LIT * 4u, 1u, ignored);
    results.InterlockedMax(LARGEST * 4u, bits, ignored);
  }
  if (any(lit < 0.f)) {
    results.InterlockedAdd(NEGATIVE_CHANNEL * 4u, 1u, ignored);
    keep = true;
  }
  if (keep) {
    uint slot;
    results.InterlockedAdd(EXAMPLE_COUNT * 4u, 1u, slot);
    if (slot < MAX_EXAMPLES) {
      const uint at = (EXAMPLES + slot * EXAMPLE_WORDS) * 4u;
      results.Store4(at, texel);
      results.Store4(at + 16u, asuint(light));
      results.Store4(at + 32u, uint4(asuint(colour), asuint(diffuse_scale)));
      results.Store4(at + 48u, uint4(asuint(surface.position), linear_falloff ? 1u : 0u));
      results.Store4(at + 64u, uint4(asuint(camera), bits));
      results.Store4(at + 80u, uint4(asuint(lit), sweep.first_case + id.x));
    }
  }
}
