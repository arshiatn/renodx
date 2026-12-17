/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * mix_bits and hash below port pbrt-v4's MixBits and Hash (commit 20e41fd: src/pbrt/util/hash.h :19-64, :70-77, :99-107),
 * Copyright (c) 1998-2020 Matt Pharr, Wenzel Jakob, and Greg Humphreys, licensed under the Apache License, Version 2.0
 * (http://www.apache.org/licenses/LICENSE-2.0). Changed: written as lambdas over 32-bit words.
 * Q-ART Owen Scrambling, Abdalla G. M. Ahmed, EG UK CGVC 2025, CC BY 4.0, used as the Z index shuffle; code written from
 * the paper's text. Its 16-symbol grammar follows the rule of ART-Owen section 5.1 (Ahmed, Pharr, Wonka 2023) on the
 * Thue-Morse word; the SZ sequences' Pascal matrix P(s2) follows its printed rule (Ahmed et al., SZ sequences, Eq. 24).
 * Z++ (CC BY 4.0, the authors): its temporal models' equations (Eq. 3, 5, 6) are used as printed (rt_nrd_sampler.hlsli).
 */

// R-1931's lab sampler constants (NRD_SAMPLER_ARMS builds; designs\d_r1931_1217.md rev 3.1 sections 5-6): b5's NrdSampler,
// which rt_nrd_sampler.hlsli reads, made by the host for each request from the sites' arms (RENODX_TW_NRD_SAMPLER).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "./rt_nrd_sampler_arms.h"

namespace twattila::dlaa_helper {

// b5's layout (rt_nrd_sampler.hlsli NrdSampler), in 16-byte registers.
struct NrdSamplerConstants {
  uint32_t arms = 0;    // a site's family | controls, a byte each (rt_nrd_sampler_arms.h)
  uint32_t cycles = 0;  // a site's log2 S, a byte each
  uint32_t tz = 0;      // the frame's TZ word: T = t ^ ((t & 0xAAAAAAAA) << 1), t the frame cut to 24 bits (Z++ Eq. 5)
  uint32_t padding = 0;
  std::array<uint32_t, 8> grammar = {};  // Q-ART's child table: child d of symbol s the nibble 4 s + d
  std::array<uint32_t, 32> sigma = {};   // P(s2)'s columns: sigma(n) = their XOR at n's set bits (SZ's second pair)
  std::array<uint32_t, NRD_DRAWS * NRD_DRAW_WORDS> draws = {};  // a record a draw (rt_nrd_sampler_arms.h NRD_DRAW_*)
};

// The constants of the request at `frame` for the sites' `arms` and `cycles` and the run's `seed`. Nullopt when Q-ART's
// grammar or P(s2) fails its checks; both are built once and hold no state, so Initialize's one call checks every request.
inline std::optional<NrdSamplerConstants> MakeNrdSamplerConstants(uint32_t arms, uint32_t cycles, uint32_t frame, uint32_t seed) {
  struct Rules {
    std::array<uint32_t, 8> grammar = {};
    std::array<uint32_t, 32> sigma = {};
  };
  static const std::optional<Rules> RULES = []() -> std::optional<Rules> {
    Rules rules;
    // Q-ART's grammar (design 5.5.1, ART-Owen 5.1's rule read by position): the symbols are the 16 distinct length-6
    // substrings of the Thue-Morse word T (T[i] = the parity of i's bits), named by first occurrence, so the root, T's
    // first string 011010, is symbol 0; the string at position i has child d at position 4 i + d (the rule applied once per
    // bit of a base-4 digit). Checked: 16 symbols, one child table (every position of a symbol gives the same children),
    // no twins.
    constexpr uint32_t SPAN = 1u << 13;
    const auto substring = [](uint32_t position) {
      uint32_t bits = 0;
      for (uint32_t offset = 0; offset < 6; ++offset) {
        bits = (bits << 1) | static_cast<uint32_t>(std::popcount(position + offset) & 1);
      }
      return bits;
    };
    std::array<int32_t, 64> names = {};
    names.fill(-1);
    int32_t symbols = 0;
    for (uint32_t position = 0; position < SPAN; ++position) {
      int32_t& name = names[substring(position)];
      if (name >= 0) continue;
      if (symbols == 16) return std::nullopt;
      name = symbols++;
    }
    if (symbols != 16) return std::nullopt;
    std::array<std::array<int32_t, 4>, 16> children = {};
    for (std::array<int32_t, 4>& digits : children) {
      digits.fill(-1);
    }
    for (uint32_t position = 0; position < (SPAN / 4) - 2; ++position) {
      std::array<int32_t, 4>& digits = children[names[substring(position)]];
      for (uint32_t digit = 0; digit < 4; ++digit) {
        const int32_t child = names[substring((4 * position) + digit)];
        if (digits[digit] >= 0 && digits[digit] != child) return std::nullopt;
        digits[digit] = child;
      }
    }
    for (uint32_t symbol = 0; symbol < 16; ++symbol) {
      const std::array<int32_t, 4>& digits = children[symbol];
      for (uint32_t digit = 0; digit < 4; ++digit) {
        if (digits[digit] < 0) return std::nullopt;
        for (uint32_t other = 0; other < digit; ++other) {
          if (digits[other] == digits[digit]) return std::nullopt;
        }
        const uint32_t entry = (4 * symbol) + digit;
        rules.grammar[entry >> 3] |= static_cast<uint32_t>(digits[digit]) << (4 * (entry & 7));
      }
    }

    // P(s2), SZ's base-4 Pascal matrix at s2 (design 5.5.3; SZP Eq. 24, Eq. 26), for RSsz's, STZ's and TZs's second
    // pair: column c (index bit c) a word whose bit r is row r, of 2 x 2 binary blocks, block (i, j) = s^(j - i) where i's
    // bits lie in j's (C(j, i) odd), s1 = I, s2 = [1 1; 1 0], s3 = s2 s2 (s2^3 = I). Checked as A3's KAT checks it: K-SZ2a
    // (U P(s1), U = [1 1; 0 1] on each block, is Sobol's second dimension) and K-SZ2c (P(s3) = P(s1) P(s2), and so after U).
    using Columns = std::array<uint32_t, 32>;
    const auto pascal_matrix = [](uint32_t s2_power) {
      // s2^e, e = s2_power (j - i) mod 3 (s1: 0, s2: 1, s3: 2), row-major: I, [1 1; 1 0], [0 1; 1 1].
      static constexpr std::array<std::array<uint32_t, 4>, 3> POWERS = {{{1, 0, 0, 1}, {1, 1, 1, 0}, {0, 1, 1, 1}}};
      Columns columns = {};
      for (uint32_t i = 0; i < 16; ++i) {
        for (uint32_t j = i; j < 16; ++j) {
          if ((i & j) != i) continue;
          const std::array<uint32_t, 4>& block = POWERS[(s2_power * (j - i)) % 3];
          for (uint32_t row = 0; row < 2; ++row) {
            for (uint32_t column = 0; column < 2; ++column) {
              columns[(2 * j) + column] |= block[(2 * row) + column] << ((2 * i) + row);
            }
          }
        }
      }
      return columns;
    };
    const auto restored = [](Columns columns) {
      for (uint32_t& column : columns) {
        column ^= (column >> 1) & 0x55555555u;
      }
      return columns;
    };
    const auto product = [](const Columns& left, const Columns& right) {
      Columns columns = {};
      for (uint32_t column = 0; column < 32; ++column) {
        for (uint32_t row = 0; row < 32; ++row) {
          if (((right[column] >> row) & 1u) != 0) {
            columns[column] ^= left[row];
          }
        }
      }
      return columns;
    };
    Columns sobol_second = {};
    for (uint32_t column = 0, direction = 0x80000000u; column < 32; ++column, direction ^= direction >> 1) {
      uint32_t reversed = 0;
      for (uint32_t bit = 0; bit < 32; ++bit) {
        reversed |= ((direction >> bit) & 1u) << (31 - bit);
      }
      sobol_second[column] = reversed;
    }
    const Columns pascal_s1 = pascal_matrix(0);
    const Columns pascal_s3 = pascal_matrix(2);
    rules.sigma = pascal_matrix(1);
    if (restored(pascal_s1) != sobol_second || pascal_s3 != product(pascal_s1, rules.sigma)
        || restored(pascal_s3) != product(restored(pascal_s1), rules.sigma)) {
      return std::nullopt;
    }
    return rules;
  }();
  if (!RULES) return std::nullopt;

  // pbrt's MixBits [pbrt util/hash.h:70-77].
  const auto mix_bits = [](uint64_t v) {
    v ^= v >> 31;
    v *= 0x7fb5d329728ea185ull;
    v ^= v >> 27;
    v *= 0x81dadef4bc2dd44dull;
    v ^= v >> 33;
    return v;
  };
  // pbrt's Hash of C ints: MurmurHash64A over their bytes, seed 0 [pbrt util/hash.h:19-64, :99-107].
  const auto hash = [](std::span<const uint32_t> ints) {
    constexpr uint64_t MURMUR = 0xc6a4a7935bd1e995ull;
    uint64_t hashed = (ints.size() * 4) * MURMUR;
    size_t at = 0;
    for (; at + 2 <= ints.size(); at += 2) {
      uint64_t block = ints[at] | (uint64_t{ints[at + 1]} << 32);
      block *= MURMUR;
      block ^= block >> 47;
      block *= MURMUR;
      hashed ^= block;
      hashed *= MURMUR;
    }
    if (at < ints.size()) {
      hashed ^= ints[at];
      hashed *= MURMUR;
    }
    hashed ^= hashed >> 47;
    hashed *= MURMUR;
    hashed ^= hashed >> 47;
    return hashed;
  };
  const uint32_t t = frame & 0xFFFFFFu;
  NrdSamplerConstants constants = {
      .arms = arms, .cycles = cycles, .tz = t ^ ((t & 0xAAAAAAAAu) << 1), .grammar = RULES->grammar, .sigma = RULES->sigma};

  // Each draw's record, d its counter (rt_nrd_sampler_arms.h NRD_DRAW_COUNTERS). Q-ART's table [OURS-23]: symbol s's word
  // and matrix from MixBits(key ^ (s + 1) x 0x9E3779B97F4A7C15), the low 32 bits the word, the high 32 bits mod 6 the
  // matrix, key = Hash(d, seed, QART_DOMAIN) [OURS-18] (ReShuffle: ^ MixBits(t + 1), a fresh table each frame; design
  // 5.5.2). The third word keeps the key off every scramble's hash: Hash(d, seed) is the Owen seed word of the draw whose
  // counter is d - 2, and pbrt gives each such word one scramble [pbrt samplers.h:275-279, :342] (Opus ruling D6, 12-17;
  // QART_DOMAIN outside ART's third words 0-4). QA Eq. 3's six invertible 2 x 2 matrices over GF(2) in their printed order,
  // each a nibble: bits 0-1 the image of digit 1, bits 2-3 of digit 2. FastOwen's seeds: the halves of Hash(d + 2, seed),
  // pbrt's Get2D. PPa's ART words and roots [OURS-19]: word s = Hash(d + 2 + axis, seed, s)'s low 32 bits, the root
  // Hash(d + 2 + axis, seed, 4) mod 4.
  static constexpr std::array<uint32_t, 6> MATRICES = {9, 13, 11, 6, 7, 14};
  static constexpr uint32_t QART_DOMAIN = 0x51415254u;  // "QART"
  for (uint32_t draw = 0; draw < NRD_DRAWS; ++draw) {
    const uint32_t site = (draw == NRD_DRAW_BOUNCE_NEXT) ? NRD_SITE_BOUNCE : draw;
    const uint32_t dimension = (NRD_DRAW_COUNTERS >> (4 * draw)) & 15u;
    const uint32_t arm = (arms >> (8 * site)) & 0xFFu;
    const uint32_t family = arm & NRD_ARM_FAMILY;
    const uint32_t draw_t = ((arm & NRD_ARM_FRAME_HELD) != 0) ? 0u : t;
    const bool reshuffled = family == NRD_ARM_RS || family == NRD_ARM_RSSZ;
    const uint64_t key = hash(std::array{dimension, seed, QART_DOMAIN}) ^ (reshuffled ? mix_bits(uint64_t{draw_t} + 1) : 0ull);
    const std::span<uint32_t> record(constants.draws.data() + (draw * NRD_DRAW_WORDS), NRD_DRAW_WORDS);
    for (uint32_t symbol = 0; symbol < 16; ++symbol) {
      const uint64_t drawn = mix_bits(key ^ ((symbol + 1) * 0x9E3779B97F4A7C15ull));
      record[NRD_DRAW_QART_WORDS + symbol] = static_cast<uint32_t>(drawn);
      record[NRD_DRAW_QART_MATRICES + (symbol >> 3)] |= MATRICES[(drawn >> 32) % 6] << (4 * (symbol & 7));
    }
    const uint64_t owen = hash(std::array{dimension + 2, seed});
    record[NRD_DRAW_OWEN] = static_cast<uint32_t>(owen);
    record[NRD_DRAW_OWEN + 1] = static_cast<uint32_t>(owen >> 32);
    for (uint32_t axis = 0; axis < 2; ++axis) {
      for (uint32_t symbol = 0; symbol < 4; ++symbol) {
        record[NRD_DRAW_ART_WORDS + (4 * axis) + symbol] = static_cast<uint32_t>(hash(std::array{dimension + 2 + axis, seed, symbol}));
      }
      record[NRD_DRAW_ART_ROOTS + axis] = static_cast<uint32_t>(hash(std::array{dimension + 2 + axis, seed, 4u}) % 4);
    }
  }
  return constants;
}

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_HPP_
