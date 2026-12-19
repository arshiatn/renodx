/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R-1931's lab sampler arms for the NRD lane (NRD_SAMPLER_ARMS builds only; designs\d_r1931_1217.md rev 3.1 sections 5-6):
// the one list of the fields of b5's NrdSampler constants, which rt_nrd_sampler.hlsli reads and rt_nrd_sampler.hpp makes
// from RENODX_TW_NRD_SAMPLER. The arms and cycles words hold a byte a site (site s at bits 8 s): the arms word the site's
// family | NRD_ARM_FRAME_HELD | NRD_ARM_BLOCK_SHARED, the cycles word log2 of its cycle S (NRD_FREE_RUNNING for the
// free-running forms: the frame cut to 24 bits, design 5.5.1).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_ARMS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_ARMS_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_NRD_SAMPLER_CONSTANT inline constexpr uint32_t
#else
#define RT_NRD_SAMPLER_CONSTANT static const uint
#endif
// The sites (design 5.1): the sun's disk point (SIGMA), Ray-Traced AO's rays (REBLUR occlusion), the Light Bounce's first
// directions (REBLUR diffuse), the reflections' lobe samples (REBLUR specular).
RT_NRD_SAMPLER_CONSTANT NRD_SITE_SUN = 0u;
RT_NRD_SAMPLER_CONSTANT NRD_SITE_AO = 1u;
RT_NRD_SAMPLER_CONSTANT NRD_SITE_BOUNCE = 2u;
RT_NRD_SAMPLER_CONSTANT NRD_SITE_REFLECT = 3u;
RT_NRD_SAMPLER_CONSTANT NRD_SITES = 4u;
// The families, a site byte's low 4 bits (design 5.2, 5.5): the site's own sampler (DEFAULT), white noise (W), NRD-Sample's
// mask form (M), AO's gradient turn (G: AO's own sampler, so AO's DEFAULT), pbrt's Z sampler (Zs), and the Z++ models on
// a Q-ART-shuffled Z index (PP, TZ, RS; PPa: PP with ART's scramble; RSsz: RS with SZ's second pair for the Light
// Bounce's next direction; STZ on SZ's second pair and TZs, its confirm run's TZ there: 5.5.2a, on since ATN's Q6 (a),
// 12-17).
RT_NRD_SAMPLER_CONSTANT NRD_ARM_DEFAULT = 0u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_W = 1u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_M = 2u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_G = 3u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_ZS = 4u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_PP = 5u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_TZ = 6u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_RS = 7u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_PPA = 8u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_RSSZ = 9u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_STZ = 10u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_TZS = 11u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_FAMILY = 15u;
// The controls' changes to their site's O (design 5.2): F, the frame held at 0 in the sampler only; PX2, the four pixels
// of a 2 x 2 block drawing the same numbers (the sampler's cell >> 1).
RT_NRD_SAMPLER_CONSTANT NRD_ARM_FRAME_HELD = 16u;
RT_NRD_SAMPLER_CONSTANT NRD_ARM_BLOCK_SHARED = 32u;
RT_NRD_SAMPLER_CONSTANT NRD_FREE_RUNNING = 24u;
// The draws (pbrt's successive 2D draws: design 5.2, 5.5.2, 5.5.5): a record of NRD_DRAW_WORDS words each in b5, the draw's
// Q-ART table (16 words, then its 16 matrices a nibble each as two words; design 5.5.1, [OURS-23]), the halves of
// Hash(d + 2, seed) for FastOwen (pbrt's scramble), and PPa's ART words (4 a coordinate) and roots (design 5.5.4,
// [OURS-19]). Record r's dimension counter d (pbrt's, before its `+= 2` [pbrt samplers.h:274-278]) is NRD_DRAW_COUNTERS'
// nibble r: 0, 2, 4, 8 for the sites' draws and 6 for the Light Bounce's next direction, so every draw has its own counter
// and no two records share a table or a scramble, as NRD asks unique sequences per path and bounce [NV: NRD
// README.md:601] [OURS-7: the numbering; ATN 12-17 Q7 (b): the reflections at 8, not at the bounce's next direction's 6].
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_COUNTERS = 0x68420u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_BOUNCE_NEXT = 4u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAWS = 5u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_WORDS = 32u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_QART_WORDS = 0u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_QART_MATRICES = 16u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_OWEN = 18u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_ART_WORDS = 20u;
RT_NRD_SAMPLER_CONSTANT NRD_DRAW_ART_ROOTS = 28u;
#undef RT_NRD_SAMPLER_CONSTANT
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_SAMPLER_ARMS_H_
