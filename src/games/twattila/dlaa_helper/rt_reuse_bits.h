/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// PathConstants::reuse_tests' bits (tests: the RENODX_TW_REUSE_* switches, rt_d3d12.hpp; the bisection of ReSTIR GI's bias
// rising with the rays), the one list rt_path.hlsli and rt_d3d12.hpp include (C++: twattila::dlaa_helper's constants).
// ReuseTexel merges no neighbours (_NO_SPATIAL); PathTraceTexel validates no history (_NO_VALIDATE); ReuseTexel leaves Own
// Sky Rays' sky out (_NO_SKY); HitLight's
// SeenDiffuseLight picks keyed by the frame as well (_SEEN_LIGHTS_FRAME). PT DI step 2's suspects (G0, each its own switch):
// _SPATIAL_CLAMP the receiver-unit W clamp after the spatial Finish too; _SKY_DIRECTION a neighbour's sky sample (a point at
// its first ray's reach) moved as a direction; _NO_JACOBIAN_CUT no 0.1-10 cut; _HISTORY_PLAIN the history cap without the
// rays; _NEIGHBOUR_VISIBILITY a neighbour's sample shadow-tested before its merge (its target 0 when blocked);
// _JACOBIAN_ABS (X06: ReuseJacobian's cosines are saturated by default, RTXDI_CalculateJacobian's: a sample
// whose surface faces away from the receiver 0, cut) today's old abs as the control.
// RENODX_TW_REUSE_BIAS (G1, RTXDI's GI bias correction modes): unset or 1 the spatial merge's MIS-like normalization over
// the neighbours that could have made the chosen sample (Basic: every hybrid reuse build's own since R-1940), 2 they also
// seeing it (Raytraced, a ray each), 0 (any other value) 1 / M, the default before R-1940 (the tests' builds run for it).
// RENODX_TW_REUSE_BIAS=3 (PT DI step 5's G2): pairwise MIS between each neighbour and the texel's own reservoir instead.
// Validate's parts (part C, the bias that grows with the rays): _VALIDATE_DROP (X01: the history is kept by
// default) drops a history whose sample's ray is blocked, today's old rule as the control, _VALIDATE_KEEP_LIGHT keeps its stored light, _VALIDATE_NO_CUTS its count and weight, _VALIDATE_RESCALE takes
// the light now with its weight over the change (W x the target stays), _VALIDATE_NO_INVALIDITY returns no change (the
// history cap stays whole), _VALIDATE_KEEP_CHROMA takes the light now's luminance in the stored light's colour,
// _VALIDATE_NO_CACHE asks the screen only (no cache answer: the stored light stays); _NO_HISTORY_CLAMP: no ClampWeight after
// the history merge. _BOIL the boiling filter's pass (BoilTexel), _BOIL_PLANT its pass plants a texel 100 x too bright
// first; _RTXDI RTXDI's spatial resampling in the reuse's place (the reference build; the host's only).
// Balanced ReSTIR Light (bridge RT_PATH_REUSE_BALANCED, the player's row): REUSE_BIAS_BASIC in its REUSE_BALANCED reuse builds
// (the plain builds' own since R-1940; REUSE_BIAS_RAYTRACED in its REUSE_BALANCED_RAYTRACED ones: RT_PATH_REUSE_BALANCED_RAYTRACED),
// _VALIDATE_KEEP_LIGHT set by the host: the only one the player's paths read (rt_path.hlsli REUSE_SUSPECTS). The kept light
// is RTXDI GI's stored radiance (GI/TemporalResampling.hlsli:171); Validate's pass and its refresh are kajiya's (rtdgi
// diffuse_validate.rgen.hlsl:82-104); tying the bit to the bias mode is ours, unmeasured (R-1847's PIC-REF picks).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REUSE_BITS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REUSE_BITS_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_REUSE_BIT inline constexpr uint32_t
#else
#define RT_REUSE_BIT static const uint
#endif
RT_REUSE_BIT REUSE_TEST_NO_SPATIAL = 1u;
RT_REUSE_BIT REUSE_TEST_NO_VALIDATE = 2u;
RT_REUSE_BIT REUSE_TEST_NO_SKY = 4u;
RT_REUSE_BIT REUSE_TEST_SEEN_LIGHTS_FRAME = 16u;
RT_REUSE_BIT REUSE_TEST_SPATIAL_CLAMP = 32u;
RT_REUSE_BIT REUSE_TEST_SKY_DIRECTION = 64u;
RT_REUSE_BIT REUSE_TEST_NO_JACOBIAN_CUT = 128u;
RT_REUSE_BIT REUSE_TEST_HISTORY_PLAIN = 256u;
RT_REUSE_BIT REUSE_TEST_NEIGHBOUR_VISIBILITY = 512u;
RT_REUSE_BIT REUSE_BIAS_BASIC = 1024u;
RT_REUSE_BIT REUSE_BIAS_RAYTRACED = 2048u;
RT_REUSE_BIT REUSE_TEST_JACOBIAN_ABS = 4096u;
RT_REUSE_BIT REUSE_TEST_BOIL = 8192u;
RT_REUSE_BIT REUSE_TEST_BOIL_PLANT = 16384u;
RT_REUSE_BIT REUSE_TEST_RTXDI = 32768u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_DROP = 65536u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_KEEP_LIGHT = 131072u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_NO_CUTS = 262144u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_RESCALE = 524288u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_NO_INVALIDITY = 1048576u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_KEEP_CHROMA = 2097152u;
RT_REUSE_BIT REUSE_TEST_NO_HISTORY_CLAMP = 4194304u;
RT_REUSE_BIT REUSE_TEST_VALIDATE_NO_CACHE = 8388608u;
RT_REUSE_BIT REUSE_BIAS_PAIRWISE = 16777216u;
// The unified mode's GI arms (U3; read only by its -D UNIFIED_PT twins, rt_path.hlsli; never a REUSE_SUSPECT_BITS one, so the
// mode stays on): _PAIRED (item 4, RENODX_TW_UNIFIED_PAIRED) Falcor's paired neighbours in the reuse in place of the random
// ones (the host clears it without its patterns); _PERMUTE_HASH (item 5, RENODX_TW_UNIFIED_PERMUTE_HASH) the history's
// 2 x 2 permutation from a hash of the block and the frame, _PERMUTE_CONSTANT (RENODX_TW_UNIFIED_PERMUTE_CONSTANT) its
// control, one XOR always.
RT_REUSE_BIT REUSE_UNIFIED_PAIRED = 33554432u;
RT_REUSE_BIT REUSE_UNIFIED_PERMUTE_HASH = 67108864u;
RT_REUSE_BIT REUSE_UNIFIED_PERMUTE_CONSTANT = 134217728u;
// _DUAL_MOTION (item 6, RENODX_TW_UNIFIED_DUAL_MOTION): the history's camera-only second guess past an occluder.
RT_REUSE_BIT REUSE_UNIFIED_DUAL_MOTION = 268435456u;
// _B6 (item 9, RENODX_TW_UNIFIED_B6): the history merge's Raytraced bias correction (RTXDI GI's): the visibility ray on
// top of the mode's Basic (R-1812).
RT_REUSE_BIT REUSE_UNIFIED_B6 = 536870912u;
// _RTXDI_DEFAULTS (item 10, RENODX_TW_UNIFIED_RTXDI_DEFAULTS): RTXDI GI's defaults (Source\ReSTIRGI.cpp :29-40
// temporal, :50-59 spatial, :42-48 boiling) where ours differ and the arm can carry them. Since R-1812 (fix round 2,
// fqfx12b M1) the mode's default has Basic bias in both merges, the kept light, the boiling filter at 0.2, history 8 and
// age 30 (below): the arm's own part is permutation off.
// Named, not carried: normal threshold 0.6 (ours 0.8 temporal, 0.9 spatial), depth 0.1 (ours: 10 %, the same), fallback
// sampling (ours: none), 2 neighbours within 32 pixels (ours 5 within 12 texels).
// Ours kept, RTXDI's defaults have none of them (fbu3 S6): item 3's footprint cut (P26's; compiled in), Validate's cuts
// and its invalidity cap (the kept light is the light only), and one reprojected history texel (RTXDI searches 5 taps,
// GI\TemporalResampling.hlsli :69-133). So the arm reads "RTXDI's defaults on ours", not RTXDI GI.
RT_REUSE_BIT REUSE_UNIFIED_RTXDI_DEFAULTS = 1073741824u;
// _OURS (R-1812 fix round 2, RENODX_TW_UNIFIED_OURS, an arm): the mode's history as before it took RTXDI GI's set (its
// default since fqfx12b M1): cap 20 x samples, no age limit, Validate's relight (kajiya's) and no boiling filter. The
// mode's non-Basic control builds (CONTROL_FOOTPRINT_OFF, MUTANT_FOOTPRINT_ONE_OVER_M, UNIFIED_CW_*, CONTROL_TEMPORAL_U58)
// compile the parent's twins but the host runs RTXDI GI's set (filter, kept light) in every mode build: they read the
// parent only with this bit (RENODX_TW_UNIFIED_OURS=1; the smoke's F1, fqfx12c M3). Their twins never read it. In the
// default build it is c43bcfcbc's default (no W clamp), not "the set before" (that is the c1 build + this bit, S6).
// Not stable under Ray Reconstruction's permutation over 60 frames (NF r4 l49: its largest value still rising, 66 at
// the last frame, its mean +3.2 % over frame 9): never a Q-U3 baseline without the boiling filter.
RT_REUSE_BIT REUSE_UNIFIED_OURS = 2147483648u;
// R-879: the old names for rt_d3d12.hpp's two uses only, until its own hunk (renames + the old switches refused) lands
// there; that hunk deletes these two lines.
RT_REUSE_BIT REUSE_TEST_JACOBIAN_SATURATE = REUSE_TEST_JACOBIAN_ABS;
RT_REUSE_BIT REUSE_TEST_VALIDATE_NO_DROP = REUSE_TEST_VALIDATE_DROP;
// ReSTIR GI in RTXDI's form (R-2377; rt_gi_bridge.hlsli gi_roles): the reservoir array each pass reads or writes, set: 1
// (RTXDI_GIBufferIndices), the final shading's two parts (RTXDI_GIFinalShadingParameters) and its filter of the shown
// light. Bits 16-31: the neighbour offsets' mask.
RT_REUSE_BIT GI_TEMPORAL_INPUT = 1u;
RT_REUSE_BIT GI_TEMPORAL_OUTPUT = 2u;
RT_REUSE_BIT GI_SPATIAL_INPUT = 4u;
RT_REUSE_BIT GI_SPATIAL_OUTPUT = 8u;
RT_REUSE_BIT GI_FINAL_INPUT = 16u;
RT_REUSE_BIT GI_FINAL_VISIBILITY = 32u;
RT_REUSE_BIT GI_FINAL_MIS = 64u;
RT_REUSE_BIT GI_OBJECT_MOTION = 128u;  // render_motion holds this frame's motion (dlaa_bridge.h RT_SCENE_TRACE_MOTION)
RT_REUSE_BIT GI_OBJECT_DEPTH = 32768u;  // and its z the change of the view depth (dlaa_bridge.h RT_SCENE_MOTION_DEPTH)
RT_REUSE_BIT GI_FILTER_SHOWN = 256u;  // RTX Remix's filter of the light the final shading shows (rt_gi_final.hlsl)
RT_REUSE_BIT GI_FILTER_RECONSTRUCTED = 512u;  // its limits for Ray Reconstruction
#if defined(CONTROL_GI_FRESH)
RT_REUSE_BIT GI_FILTER_FRESH = 1024u;  // tests: RTXDI's firefly replacement in the place of that filter
#endif
#undef RT_REUSE_BIT
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif
// PT DI step 5's G4 (a build option, 0: off): ReSTIR GI's and Own ReSTIR's reservoirs in 24 bytes a texel, not 32 (the
// hit's position and sqrt(W) as f16 | M as R32G32B32A32_UINT; the light RGB9E5 and both normals 8 + 8 octahedral as R32G32_UINT).
#define RT_RESERVOIR_COMPACT 0

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REUSE_BITS_H_
