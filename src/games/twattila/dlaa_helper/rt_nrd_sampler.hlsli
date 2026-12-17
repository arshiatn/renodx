/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The Zs arm below ports pbrt-v4's ZSobolSampler with its FastOwen scrambler (commit 20e41fd: src/pbrt/samplers.h
 * :225-365, util/hash.h :70-77, util/lowdiscrepancy.h :167-180, :221-236, util/math.h :83-96, util/float.h :46),
 * Copyright (c) 1998-2020 Matt Pharr, Wenzel Jakob, and Greg Humphreys, licensed under the Apache License, Version 2.0
 * (http://www.apache.org/licenses/LICENSE-2.0). Changed: written in HLSL as one Get2D a draw, its scramble's hash made by
 * the host (rt_nrd_sampler.hpp), and the run's seed keys the shuffle too (R-1931 [OURS-18]). NrdWeyl2D is NVIDIA
 * MathLib's Sequence::Weyl2D (ml.hlsli :1715-1716, ML_VERSION 11), Copyright (c) 2021 NVIDIA CORPORATION, MIT License.
 * Q-ART Owen Scrambling, Abdalla G. M. Ahmed, EG UK CGVC 2025, CC BY 4.0, used as the Z index shuffle; code written from
 * the paper's text. Z++ (CC BY 4.0, the authors): its temporal models' equations (Eq. 3 PerPixel, Eq. 5 temporal
 * interlacing, Eq. 6 spatio-temporal interlacing, and ReShuffle) used as printed, with credit. SZ sequences (Ahmed et al.):
 * the second pair at sigma(i) = P(s2) i, the host's columns from the paper's rule (Eq. 24), with credit. ART-Owen (Ahmed,
 * Pharr, Wonka 2023): its scramble written from the description in its section 4.1, its printed 4-symbol Thue-Morse grammar
 * (Fig. 4 a) used as data, with credit.
 */

// R-1931's lab sampler arms for the NRD lane (designs\d_r1931_1217.md rev 3.1, sections 5-6, step A1): lab builds only
// (NRD_SAMPLER_ARMS through build.ps1's RENODX_TW_CONTROL_DEFINES; a player's helper has none). rt_scene.hlsli includes this
// file last. Four sites take their two numbers from NrdLanePoint: the sun's disk point under SIGMA (rt_sun_pixel.hlsli),
// Ray-Traced AO's rays under REBLUR (rt_trace.cs_6_5.hlsl), the Light Bounce's first directions and the next one at
// their first hit (rt_path.hlsli PathTraceTexel and PathRadiance; rt_bounce.cs_6_5.hlsl) and the reflections' lobe
// samples (rt_path.hlsli ReflectPixel). The host makes b5 for each request (rt_nrd_sampler.hpp, rt_d3d12.hpp).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_HLSLI_

#include "./rt_nrd_sampler_arms.h"

// rt_nrd_sampler.hpp NrdSamplerConstants.
cbuffer NrdSampler : register(b5) {
  uint nrd_sampler_arms;    // a site's family | controls, a byte each
  uint nrd_sampler_cycles;  // a site's log2 S, a byte each
  uint nrd_sampler_tz;      // the frame's TZ word (Z++ Eq. 5, once a frame on the host)
  uint nrd_sampler_padding;
  uint4 nrd_sampler_grammar[2];                       // Q-ART's child table, child d of symbol s the nibble 4 s + d
  uint4 nrd_sampler_sigma[8];                         // P(s2)'s columns
  uint4 nrd_sampler_draws[(NRD_DRAWS * NRD_DRAW_WORDS) / 4];  // a record a draw (rt_nrd_sampler_arms.h NRD_DRAW_*)
};

// SIGMA's sun-disk masks (rt_sun.hlsli's declaration, here in the lab builds: every site's M arm reads them; t17 is a
// range of the one root signature, which the paths' dispatches bind too, rt_d3d12.hpp).
Texture2DArray<float2> sun_blue_noise : register(t17);

static uint NrdDrawWord(uint draw, uint word) {
  return nrd_sampler_draws[(draw * (NRD_DRAW_WORDS / 4u)) + (word >> 2)][word & 3u];
}

// NVIDIA MathLib's Sequence::Weyl2D: R2's steps from the offset `p` [NV: ml.hlsli:1715-1716].
static float2 NrdWeyl2D(float2 p, uint n) {
  return frac(p + float2(float(n * 12664745u), float(n * 9560333u)) / 16777216.f);
}

// pbrt's MixBits [pbrt util/hash.h:70-77].
static uint64_t NrdMixBits(uint64_t v) {
  v ^= v >> 31;
  v *= 0x7fb5d329728ea185ull;
  v ^= v >> 27;
  v *= 0x81dadef4bc2dd44dull;
  v ^= v >> 33;
  return v;
}

// pbrt's Morton bit spread [pbrt util/math.h:83-92].
static uint64_t NrdLeftShift2(uint64_t x) {
  x &= 0xffffffffull;
  x = (x ^ (x << 16)) & 0x0000ffff0000ffffull;
  x = (x ^ (x << 8)) & 0x00ff00ff00ff00ffull;
  x = (x ^ (x << 4)) & 0x0f0f0f0f0f0f0f0full;
  x = (x ^ (x << 2)) & 0x3333333333333333ull;
  x = (x ^ (x << 1)) & 0x5555555555555555ull;
  return x;
}

// pbrt's FastOwenScrambler [pbrt util/lowdiscrepancy.h:221-236].
static uint NrdFastOwen(uint v, uint seed) {
  v = reversebits(v);
  v ^= v * 0x3d20adeau;
  v += seed;
  v *= (seed >> 16) | 1u;
  v ^= v * 0x05526c56u;
  v ^= v * 0x53a22864u;
  return reversebits(v);
}

// Sobol's second dimension at `index`: the Pascal matrix by its recurrence [pbrt util/lowdiscrepancy.h:167-180 over
// sobolmatrices.cpp's second matrix; rt_reference.hlsli RefSobol's].
static uint NrdSobolSecond(uint index) {
  uint value = 0u;
  uint direction_number = 0x80000000u;
  for (uint bits = index; bits != 0u; bits >>= 1u) {
    if ((bits & 1u) != 0u) value ^= direction_number;
    direction_number ^= direction_number >> 1u;
  }
  return value;
}

// ART-Owen's scramble of one coordinate (ART 4.1, written from its description; design 5.5.4): from the top bit, XOR the
// symbol's word shifted to this depth, then step to the child the INPUT bit picks in the printed 4-symbol Thue-Morse
// grammar ((0, 3), (1, 2), (0, 1), (1, 0)) [ART Fig. 4 a], two bits a child in 0x149C.
static uint NrdArtScramble(uint value, uint4 words, uint root) {
  uint scrambled = value;
  uint symbol = root;
  for (uint depth = 0u; depth < 32u; ++depth) {
    scrambled ^= words[symbol] >> depth;
    symbol = (0x149Cu >> (2u * ((2u * symbol) + ((value >> (31u - depth)) & 1u)))) & 3u;
  }
  return scrambled;
}

// pbrt's 24 permutations of a base-4 digit [pbrt samplers.h:303-327], entry p's image of digit d at bits 2 d.
static const uint NRD_DIGIT_PERMUTATIONS[24] = {0xE4u, 0xB4u, 0xD8u, 0x78u, 0x6Cu, 0x9Cu, 0xE1u, 0xB1u, 0xC9u, 0x39u, 0x2Du, 0x8Du,
                                                0xC6u, 0x36u, 0xD2u, 0x72u, 0x4Eu, 0x1Eu, 0x27u, 0x87u, 0x1Bu, 0x4Bu, 0x63u, 0x93u};

// A site's two numbers from its arm (rt_nrd_sampler_arms.h), in the order its own map takes them. `draw`: 0 the site's
// draw, 1 the Light Bounce's next direction at its first hit (pbrt's next Get2D: d + 2; NRD-Sample's bounceIndex 2).
// `denoised`: NRD denoises the site's signal now (NRD_SUN, NRD_AMBIENT, PATH_NRD, NRD_BOUNCE); under RR and the built-in
// denoisers the site keeps `today`, its own pair, as it does at NRD_ARM_DEFAULT and at NRD_ARM_G (AO's own). `cell` on
// the denoiser's grid of `grid` cells: the render pixel, the bounce texel, the 2 x 2 block under AO Rate Quarter (design
// 5.1, [OURS-3]); `k` the ray of `rays` in the cell and frame; `white_dim` the site's Random dimension of ray k (today's
// white draws, W's). The cell's traced-frame count is `frame` at every site.
static float2 NrdLanePoint(uint site, uint draw, bool denoised, uint2 cell, uint2 grid, uint k, uint rays, uint white_dim, float2 today) {
  const uint arm = (nrd_sampler_arms >> (8u * site)) & 0xFFu;
  const uint family = arm & NRD_ARM_FAMILY;
  if (!denoised || family == NRD_ARM_DEFAULT || family == NRD_ARM_G) return today;
  const bool block_shared = (arm & NRD_ARM_BLOCK_SHARED) != 0u;
  const uint2 sampled_cell = block_shared ? (cell >> 1u) : cell;
  const uint2 sampled_grid = block_shared ? ((grid + 1u) >> 1u) : grid;
  const bool held = (arm & NRD_ARM_FRAME_HELD) != 0u;
  const uint t = held ? 0u : frame;
  const uint log2_cycle = (nrd_sampler_cycles >> (8u * site)) & 0xFFu;
  const uint cycle_mask = (log2_cycle >= NRD_FREE_RUNNING) ? 0xFFFFFFFFu : ((1u << log2_cycle) - 1u);
  const uint record = (draw == 0u) ? site : NRD_DRAW_BOUNCE_NEXT;
  // The pixel digits of a Z index: the grid's side rounded up to a power of two [pbrt samplers.h:228-238], 12 at 3840 x
  // 2160. [OURS: pbrt's rule on the sampled grid, so 11 on AO Rate Quarter's and PX2's 1920 x 1080 grids, where A3's KAT
  // keeps 12: the same nets, other values.]
  const uint side = max(sampled_grid.x, sampled_grid.y);
  const uint pixel_digits = (side > 1u) ? (firstbithigh(side - 1u) + 1u) : 0u;
  const uint log2_rays = (rays > 1u) ? (firstbithigh(rays - 1u) + 1u) : 0u;
  const uint2 owen = uint2(NrdDrawWord(record, NRD_DRAW_OWEN), NrdDrawWord(record, NRD_DRAW_OWEN + 1u));
#if defined(NOISE_SEED_TERM)
  const uint seed = noise_seed;
#else
  const uint seed = 0u;
#endif
  uint index = 0u;
  switch (family) {
    case NRD_ARM_W:
      return float2(Random(uint4(sampled_cell, t, white_dim)), Random(uint4(sampled_cell, t, white_dim + 1u)));
    case NRD_ARM_M: {
      // NRD-Sample's form on Falcor's masks [OURS-1]: GetBlueNoise's bin centres at pixelPos + bounceIndex, frame & (S - 1)
      // [NV: NRD-Sample Shaders/RaytracingShared.hlsli:764-775, :805-807], the 8-bit read as the sun's today
      // (rt_sun_pixel.hlsli; with NOISE_SEED_TERM its screen-constant tile offset and slice). The sun: NRD-Sample's own
      // call, no offset, no shift [NV: TraceOpaque.cs.hlsl:656-659], in the helper's roles (DiskPoint: radius from x)
      // [OURS-22: M4 is today's default to the byte, T5d measured this assignment]. Elsewhere the per-path and per-bounce
      // screen-constant shifts [NV: RaytracingShared.hlsli:811-812, :825 frac(blueBase + Halton2D(0)), Halton2D(0) = 0;
      // README.md:601] with NRD-Sample's indices for a tracer that sends a diffuse and a specular path from every pixel
      // each frame [NV: TraceOpaque.cs.hlsl:730, :737 diffuse = odd path, :143 bounce from 1]: AO ray k and the Light
      // Bounce's path k p = 2 k + 1, the reflections' sample k p = 2 k, b = 1 (2 at the bounce's next direction).
      // NVIDIA's roles there [NV: ml.hlsli:2445-2449 Cosine::GetRay, azimuth 2 pi x, cos theta = sqrt(y):
      // CosineDirection(normal, 1 - y, x)]; the helper's GgxVisibleNormal already takes VNDF::GetRay's (azimuth 2 pi x,
      // z = 1 - y (1 + b) [NV: ml.hlsli:2570-2598]).
      const uint bounce_index = (site == NRD_SITE_SUN) ? 0u : (1u + draw);
      const uint3 texel = uint3((sampled_cell + bounce_index + seed * uint2(37u, 61u)) & 127u, (t + seed) & cycle_mask);
      const float2 u0 = sun_blue_noise[texel] * (255.f / 256.f) + (0.5f / 256.f);
      if (site == NRD_SITE_SUN) return u0;
      const uint path_index = (site == NRD_SITE_REFLECT) ? (2u * k) : (2u * k + 1u);
      float2 shifted = u0;
      shifted += NrdWeyl2D(rsqrt(float2(5.f, 7.f)), path_index);
      shifted += NrdWeyl2D(rsqrt(float2(11.f, 13.f)), bounce_index);
      shifted = frac(shifted);
      return (site == NRD_SITE_REFLECT) ? shifted : float2(1.f - shifted.y, shifted.x);
    }
    case NRD_ARM_ZS: {
      // pbrt's ZSobolSampler, "fastowen" its default [pbrt samplers.cpp:157]: one Get2D at pbrt's dimension counter
      // d, the record's (rt_nrd_sampler_arms.h NRD_DRAW_COUNTERS). As pbrt's Get2D does, the index is shuffled with key
      // 0x55555555 x d, d the counter before its `dimension += 2` (:274-292, :342, :352), and the scramble hashed at
      // d + 2 (:278; the host's Hash(d + 2, seed)); design 5.2, rev 3.1. samplesPerPixel = S x N', N' the rays rounded up to a power of two (pbrt's warning,
      // :231-234), the sample index (t mod S) x N' + k: a cell walks its S x N' points over S frames [OURS-7].
      // [OURS-18]: the run's seed keys the shuffle too (XOR MixBits(seed)'s low 32 bits, so the key stays pbrt's 32-bit
      // width; 0 at seed 0: pbrt's own key there).
      const uint log2_samples = log2_cycle + log2_rays;
      const uint64_t morton = (NrdLeftShift2(sampled_cell.y) << 1) | NrdLeftShift2(sampled_cell.x);
      const uint64_t morton_index = (morton << log2_samples) | ((t & cycle_mask) << log2_rays) | k;
      const uint digits = pixel_digits + (log2_samples + 1u) / 2u;
      const uint dimension = (NRD_DRAW_COUNTERS >> (4u * record)) & 15u;
      const uint64_t key = uint64_t((0x55555555u * dimension) ^ uint(NrdMixBits(uint64_t(seed))));
      // GetSampleIndex [pbrt samplers.h:301-358]: each base-4 digit from the top permuted by the digits above it; with an
      // odd log2 of the samples the last bit flipped by a hashed bit.
      const uint odd = log2_samples & 1u;
      uint64_t sample_index = 0ull;
      for (uint digit_index = digits; digit_index > odd; --digit_index) {
        const uint shift = 2u * (digit_index - 1u) - odd;
        const uint digit = uint(morton_index >> shift) & 3u;
        const uint permutation = uint((NrdMixBits((morton_index >> (shift + 2u)) ^ key) >> 24) % 24ull);
        sample_index |= uint64_t((NRD_DIGIT_PERMUTATIONS[permutation] >> (2u * digit)) & 3u) << shift;
      }
      if (odd != 0u) sample_index |= (morton_index & 1ull) ^ (NrdMixBits((morton_index >> 1) ^ key) & 1ull);
      index = uint(sample_index);
      break;
    }
    case NRD_ARM_PP:
    case NRD_ARM_TZ:
    case NRD_ARM_RS:
    case NRD_ARM_PPA:
    case NRD_ARM_RSSZ:
    case NRD_ARM_STZ:
    case NRD_ARM_TZS: {
      // The Z++ models (design 5.5.1-5.5.2). z = Q-ART(Morton2(cell)) (QA 3, 5, written from the text): from the top digit,
      // XOR the symbol's word into the output from this digit down (two bits a level), map the digit by the symbol's
      // matrix, step to the child of the INPUT digit; the root is symbol 0, the tables the host's [OURS-23]. RSsz's next
      // direction walks its first draw's curve (one curve for its four dimensions, ZP 4.1).
      const uint curve = (family == NRD_ARM_RSSZ) ? site : record;
      uint2 spread = sampled_cell & 0xFFFFu;
      spread = (spread | (spread << 8u)) & 0x00FF00FFu;
      spread = (spread | (spread << 4u)) & 0x0F0F0F0Fu;
      spread = (spread | (spread << 2u)) & 0x33333333u;
      spread = (spread | (spread << 1u)) & 0x55555555u;
      const uint morton = (spread.y << 1u) | spread.x;
      uint symbol = 0u;
      uint code = 0u;
      uint z = 0u;
      for (uint level = 0u; level < pixel_digits; ++level) {
        const uint position = 2u * (pixel_digits - 1u - level);
        code ^= NrdDrawWord(curve, NRD_DRAW_QART_WORDS + symbol) >> (30u - position);
        const uint digit = (morton >> position) & 3u;
        const uint matrix = (NrdDrawWord(curve, NRD_DRAW_QART_MATRICES + (symbol >> 3u)) >> (4u * (symbol & 7u))) & 15u;
        z = (z << 2u) | (((digit & 1u) * (matrix & 3u)) ^ ((digit >> 1u) * (matrix >> 2u)));
        const uint entry = (4u * symbol) + digit;
        symbol = (nrd_sampler_grammar[entry >> 5u][(entry >> 3u) & 3u] >> (4u * (entry & 7u))) & 15u;
      }
      z ^= code;
      if (pixel_digits < 16u) z &= (1u << (2u * pixel_digits)) - 1u;
      // The frame forms on the shuffled index (design 5.5.2; ZP 4.1): PerPixel zf = z ^ t (Eq. 3), temporal interlacing
      // zf = z ^ T (Eq. 5, T the host's), STZ zf = (z ^ (z << 2)) ^ T (Eq. 6 before Eq. 3), ReShuffle a fresh table each
      // frame (the host's); t cut to 24 bits [OURS-13], and to the cycle S in the cycle forms (T of t & (S - 1) =
      // T & (S - 1) at S = 8, 32).
      const uint frame_word = (family == NRD_ARM_PP || family == NRD_ARM_PPA) ? (t & 0xFFFFFFu)
                              : ((family == NRD_ARM_TZ || family == NRD_ARM_STZ || family == NRD_ARM_TZS) && !held) ? nrd_sampler_tz
                                                                                                                       : 0u;
      if (family == NRD_ARM_STZ) z ^= z << 2u;
      index = ((z ^ (frame_word & cycle_mask)) << log2_rays) | k;
      // SZ's second pair, Sobol's pair at sigma(i) (design 5.5.3, [OURS-20]): RSsz's next direction; STZ's draws and
      // TZs's (5.5.2a, [OURS-21]).
      if ((family == NRD_ARM_RSSZ && draw != 0u) || family == NRD_ARM_STZ || family == NRD_ARM_TZS) {
        uint sigma = 0u;
        for (uint bits = index, column = 0u; bits != 0u; bits >>= 1u, ++column) {
          if ((bits & 1u) != 0u) sigma ^= nrd_sampler_sigma[column >> 2u][column & 3u];
        }
        index = sigma;
      }
      if (family == NRD_ARM_PPA) {
        // PPa: ART's scramble in FastOwen's place for both coordinates (design 5.5.4, [OURS-19]).
        const uint4 words_x = uint4(NrdDrawWord(record, NRD_DRAW_ART_WORDS), NrdDrawWord(record, NRD_DRAW_ART_WORDS + 1u),
                                    NrdDrawWord(record, NRD_DRAW_ART_WORDS + 2u), NrdDrawWord(record, NRD_DRAW_ART_WORDS + 3u));
        const uint4 words_y = uint4(NrdDrawWord(record, NRD_DRAW_ART_WORDS + 4u), NrdDrawWord(record, NRD_DRAW_ART_WORDS + 5u),
                                    NrdDrawWord(record, NRD_DRAW_ART_WORDS + 6u), NrdDrawWord(record, NRD_DRAW_ART_WORDS + 7u));
        const uint2 scrambled = uint2(NrdArtScramble(reversebits(index), words_x, NrdDrawWord(record, NRD_DRAW_ART_ROOTS)),
                                      NrdArtScramble(NrdSobolSecond(index), words_y, NrdDrawWord(record, NRD_DRAW_ART_ROOTS + 1u)));
        return min(float2(scrambled) * 2.3283064365386963e-10f, 0.99999994f);
      }
      break;
    }
    default:
      // Families 12-15: none (the host never sets them).
      return today;
  }
  // Sobol's first two dimensions at the index, each FastOwen-scrambled by a half of the host's Hash(d + 2, seed), as
  // floats below 1 [pbrt samplers.h:278-288; util/float.h:46 FloatOneMinusEpsilon].
  const uint2 scrambled = uint2(NrdFastOwen(reversebits(index), owen.x), NrdFastOwen(NrdSobolSecond(index), owen.y));
  return min(float2(scrambled) * 2.3283064365386963e-10f, 0.99999994f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_HLSLI_
