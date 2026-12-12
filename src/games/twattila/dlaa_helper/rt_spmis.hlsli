/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Stochastic pairwise MIS (SPMIS) for the unified mode's GI spatial pass (R-1835; spmis_design_1211 rev 2b): Hedstrom,
// Kettunen, Lin, Wyman, Li 2026, "Stochastic Pairwise MIS for Unbiased Large-Kernel Reuse in Real-Time", CGF 45(2), DOI
// 10.1111/cgf.70391, CC-BY 4.0. Written from the paper's equations (their numbers below); the authors' sample was not
// used. Included after rt_path.hlsli by rt_path.cs_6_5.hlsl in its own stems only; every other build's bytes stay.
// - The cells pass (SpmisCellsTexel, -D REUSE_CELLS; Algorithm 1): one 8 x 8 thread group = one tile of bounce texels.
//   A cell = the tile's valid texels (a surface: THIS_SURFACE_ORIGIN.w > 0) with one key. Every valid texel is a member
//   (its count in c^, Eq. 12, whatever its sample holds); its Eq. 17 weight u = count x target x W x V is > 0 only for a
//   "drawable" one. V is the producer ray (the paper's p^ holds visibility: a sample hidden from its own texel can be
//   neither drawn nor delivered, Eq. 10's bracket; spmis_design 2.4 A3). Written per tile, entry tile x 64 + rank, in the
//   order (key, drawable first, slot), and a head per texel.
// - SpmisTexel (-D REUSE_SPMIS; Algorithm 2), per bounce texel c: a cell by Sec. 5.1's search (12 steps, radius 30 x
//   1.25^k, WRS by c^); the canonical term by Eq. 18 / 19 (N~_c = 1 uniform draw over all M members, the canonical ray);
//   N~ = 3 draws by Eq. 17 in one WRS walk after it, each merged with Eq. 14-16's weight; W = the weights' sum over p^
//   (Eq. 7).
//   Sec. 4.3's factor N~ / M scales c^ and every member count where the MIS weights are evaluated. Then the final ray and
//   the bounce as ReuseTexel's, and the result stored as next frame's history (Sec. 2.8, Alg. 2 line 20): set
//   1 - REUSE_SET with its ray origin, count c_c + c^ (Sec. 2.5, unscaled), the kept sample's age. Stored as computed
//   (RTXDI GI's flow, the old parent's); on the PT parent the paper's p^ (Alg. 2 line 19) and PT's target give an unseen
//   result W 0, which is SPMIS_STORE_VISIBLE's form: S4 / S5 / S7 decide (spmis_design 2.6 rule 3).
// The parent is the mode's PT default (fx12p, UNIFIED_PT_SHIFT; R-1835 rebase spr_1212): the inputs are its temporal
// pass's (ReSTIR PT's shift: no 1/3-3 clamp, the inverse shift's J and visibility ray), and SPMIS's shifts take its
// Jacobian rule: ReuseJacobian unfloored, a J of 0 or not finite cut (PT\HybridShift.hlsli :100-108; also J >= 1e30:
// the parent's [OURS], rt_path.hlsli :294-296), no 0.1-10 range. The 0.1-10 range was a narrower D(T), unbiased; the
// 1/3-3 clamp is no change of variables (Eq. 14 has none). Under CONTROL_UNIFIED_GI_BASIC_DROP (the RTXDI GI
// parent) RTXDI FullSample's 0.1-10 range cuts, as before. SPMIS_J_CLAMP=1: FullSample's whole form (the 0.1-10 range and
// the 1/3-3 clamp) in (16), (19) and w~, a stated row, biased by construction (both signs).
// Visibility in p^: the producer ray (the member's side of every draw), the canonical ray (the member's side of Eq. 18 /
// 19; SPMIS design 2.4 A3) and the forward ray per draw (the receiver's side: p^(Y_z) at c is 0 where c does not see
// Y_z, Sec. 4.1's p^ = luminance of f; PT\SpatialResampling.hlsli :151-161, the ray at :159; the PT default's,
// rt_path.hlsli REUSE_TEST_NEIGHBOUR_VISIBILITY under UNIFIED_PT_VISIBILITY). [OURS: SPMIS_NO_FORWARD_RAY, one ray less a
// draw: unbiased either way (the target at c is one function in 11a and 11b), costs noise where c is partly occluded;
// measured in S7 (cv, 99.9th percentile) and S9 (cost), the official form stays the default unless ours measures better
// beyond A/A (R-1849's rule).]
// [OURS-1] the cell key: floor(8 log2 depth) (9 % steps, the gate's 10 %) and the normal's octahedral square in 8 x 8 (a
// square spans about the gate's 0.9), for the paper's object id + quantised normal: no object id reaches the reuse and
// the paper prints no quantisation; any G-buffer key is unbiased, it sets only how alike a cell's members are.
// [OURS-2] Algorithm 1's lists per tile in groupshared memory, not GPU multimaps: its structure is only cited ([Boi21]);
// the same sets, sums and probabilities, no hash collisions, no sort pass.
// [OURS-3] 8 x 8 and the radius 30 in bounce texels (the paper's pixels at its one resolution, 1080p).
// [OURS-1] Sec. 5.1's reject test is ReuseTexel's gate (depth 10 %, n.n' >= NEIGHBOUR_NORMAL_MIN: 0.9; 0.6 in R-1849's
// UNIFIED_RTXDI_THRESHOLDS) against the probed texel only: the paper prints no test or threshold (a cell's other
// members differ from c by the gate plus a bucket: quality, not bias).
// [(a), named: spmis_design 8] no cell accepted in the steps: the texel's own reservoir alone (m~_c = 1); the paper names
// no behaviour for an empty search, this is the minimal unbiased one.
// [OURS] (fx12's, 4.4 N5) a weight or W that is not finite or past RP's 1e30 bound: not drawable, not merged, stored
// empty (W 0, count 0, age 0): the temporal store's guard since fc91027b3.
// Tests (all -D in a build of their own, never a player's; each carries an SPMIS_* define, so build.ps1's stem gate and
// the jobs' "+spmis" rule see it):
//   SPMIS_SCAN: no buffers, no cells pass; SpmisTexel reads each probed tile itself (SpmisSlotAt, SpmisTileCellOf: the
//     cells pass's code) and traces the chosen cell's producer rays; stores nothing. A control helper's define: the mode's
//     plain Basic reuse twins run it (rt_path.cs_6_5.hlsl). SPMIS_DETERMINISTIC (control D): every drawable member once,
//     the canonical sum over all M members, no 1 / (N~ P), the same scaled counts (Eq. 13's partner of T).
//   Arms: SPMIS_PRODUCER_RAY=1 (default) / 2 (the producer ray per draw) / 0 (rev 1's form, T1); SPMIS_CANONICAL_RAY=0
//     (with PRODUCER_RAY=0: T0, Basic's all-visible assumption); SPMIS_FEEDBACK=0 ([OURS-4]: nothing stored, today's
//     flow); SPMIS_STORE_VISIBLE (RTXDI DI's discardIfInvisible: W 0 with the count kept where the final ray fails);
//     SPMIS_COUNT=1 (c_c + the drawn members' counts) / 2 ([OURS]: c_c + round(c^ N~ / M)); SPMIS_J_CLAMP=1;
//     SPMIS_PICK_INVERT ([OURS] arm: Eq. 17 by a binary search of stored running sums, the paper draws by WRS; an own one
//     needs a measured, reviewed gain); SPMIS_CANDIDATES=1 / 2 (Sec. 6.5's lever); SPMIS_SEARCH_STEPS=n ([OURS] row: 6);
//     SPMIS_RADIUS=r ([OURS] arm: start radius 60 at Light Bounce Full, whose grid is 2 x the paper's 1080p); SPMIS_SEED=n (an
//     offset of every number, S3's A/A); SPMIS_NO_FORWARD_RAY ([OURS] arm: no forward ray per draw, the header). On the PT
//     parent SPMIS_J_CLAMP=1 differs from T by the 0.1-10 range AND the clamp. REUSE_TEST_NO_SPATIAL: no search
//     (ReuseTexel's no-spatial arm).
//   SPMIS_SCAN_MAX_TEXELS ([OURS], a TDR guard): the scan refuses a bounce grid past it (default the pb8 grid, 480 x 270):
//     every texel NaN, which S6 counts; never black (T = D = 0 would pass S3).
//   Mutants that must fail: SPMIS_MUTANT=1 (Eq. 15's 1 / (N~ P) left out), 3 (Sec. 4.3's factor in (16) only), 4 (c^
//     and the member counts over the drawable members only, in (16), (18), (19) and the stored count).
//   One-frame traces into the bounce, raw (no scale), by StoredHalf (nearest, ties toward zero: exact to 2048,
//     the nearest f16 above): SPMIS_CELLS_TRACE=1 (M, R, c^, U) of the texel's own cell,
//     =2 (rank, start, u, V: 1 seen, 0 hidden, -1 no ray), both from the cells pass; =3 (M, R, c^, c^_R) of the cell
//     the search chose; =4 (with SPMIS_DETERMINISTIC) rgb D's light, w = the members with stored weight 0 whose
//     deterministic term is > 0 (Sec. 3.1's condition, S6: must be 0), a plain store (small integers: exact).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SPMIS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SPMIS_HLSLI_

// Eq. 3's inputs: the mode's temporal Basic without a W clamp (a clamped or 1 / M W is no unbiased contribution weight).
#if !defined(UNIFIED_BIAS_BASIC) || UNIFIED_BASIC_CLAMP != 0
#error "SPMIS needs the unified mode's Basic temporal twin without a W clamp (UNIFIED_BIAS_BASIC, UNIFIED_BASIC_CLAMP 0)"
#endif
#if defined(TORCHES_IN_BOUNCE) || defined(REUSE_CLAMP_TRACE) || defined(NRD_HIT_TRACE) || defined(CONTROL_NRD_CHOSEN_HIT) \
    || defined(REUSE_LEAN) || defined(REUSE_NEAR) || defined(REUSE_COMPATIBLE) || defined(REUSE_RTXDI) || defined(REUSE_BALANCED_RAYTRACED) \
    || defined(REUSE_TESTS)
#error "SPMIS has no twin of Torch Light in the Bounce, the clamp / NRD traces, Lean / Near / Matched / RTXDI / Raytraced reuse or REUSE_TESTS"
#endif
// D outside the scan feeds its own history unless told: its terms are a control, not a player's result.
#if defined(SPMIS_DETERMINISTIC) && !defined(SPMIS_SCAN) && !defined(SPMIS_FEEDBACK)
#error "SPMIS_DETERMINISTIC outside SPMIS_SCAN: give SPMIS_FEEDBACK explicitly"
#endif
#if !defined(SPMIS_PRODUCER_RAY)
#define SPMIS_PRODUCER_RAY 1
#endif
#if !defined(SPMIS_CANONICAL_RAY)
#define SPMIS_CANONICAL_RAY 1
#endif
#if !defined(SPMIS_FEEDBACK)
#if defined(SPMIS_SCAN)
#define SPMIS_FEEDBACK 0
#else
#define SPMIS_FEEDBACK 1
#endif
#endif
#if !defined(SPMIS_COUNT)
#define SPMIS_COUNT 0
#endif
#if !defined(SPMIS_J_CLAMP)
#define SPMIS_J_CLAMP 0
#endif
#if !defined(SPMIS_CANDIDATES)
#define SPMIS_CANDIDATES 3
#endif
#if !defined(SPMIS_SEARCH_STEPS)
#define SPMIS_SEARCH_STEPS 12
#endif
#if !defined(SPMIS_RADIUS)
#define SPMIS_RADIUS 30
#endif
#if !defined(SPMIS_SEED)
#define SPMIS_SEED 0
#endif
#if !defined(SPMIS_MUTANT)
#define SPMIS_MUTANT 0
#endif
#if !defined(SPMIS_CELLS_TRACE)
#define SPMIS_CELLS_TRACE 0
#endif
#if !defined(SPMIS_SCAN_MAX_TEXELS)
#define SPMIS_SCAN_MAX_TEXELS 129600u
#endif
#if SPMIS_PRODUCER_RAY < 0 || SPMIS_PRODUCER_RAY > 2 || SPMIS_COUNT < 0 || SPMIS_COUNT > 2 || SPMIS_CELLS_TRACE < 0 || SPMIS_CELLS_TRACE > 4
#error "SPMIS_PRODUCER_RAY 0-2, SPMIS_COUNT 0-2, SPMIS_CELLS_TRACE 0-4"
#endif
#if SPMIS_MUTANT != 0 && SPMIS_MUTANT != 1 && SPMIS_MUTANT != 3 && SPMIS_MUTANT != 4
#error "SPMIS_MUTANT: 1, 3 or 4 (M2 is CONTROL_FOOTPRINT_ONE_SIDED)"
#endif
// N~ <= 3: the walk's three picks are one Pcg4d's lanes x / y / z. The search's numbers stay below the next kinds' (< 32).
#if SPMIS_CANDIDATES < 1 || SPMIS_CANDIDATES > 3 || SPMIS_SEARCH_STEPS < 1 || SPMIS_SEARCH_STEPS > 32
#error "SPMIS_CANDIDATES 1-3, SPMIS_SEARCH_STEPS 1-32"
#endif
#if defined(SPMIS_SCAN) && (defined(REUSE_CELLS) || SPMIS_FEEDBACK != 0 || SPMIS_CELLS_TRACE == 1 || SPMIS_CELLS_TRACE == 2)
#error "SPMIS_SCAN has no cells pass and no host flow: no REUSE_CELLS, no feedback, no SPMIS_CELLS_TRACE 1 / 2"
#endif
// SPMIS stores its own history (Alg. 2 line 20) at 1 - REUSE_SET: R-1849 arm 3's fixed sets would read another one.
#if defined(UNIFIED_RTXDI_SPATIAL_FEEDBACK)
#error "SPMIS has its own feedback: not with UNIFIED_RTXDI_SPATIAL_FEEDBACK"
#endif
// Arms that only change the store.
#if SPMIS_FEEDBACK == 0 && (defined(SPMIS_STORE_VISIBLE) || SPMIS_COUNT != 0)
#error "SPMIS_STORE_VISIBLE and SPMIS_COUNT change the stored history: SPMIS_FEEDBACK 1"
#endif
#if SPMIS_CELLS_TRACE == 4 && !defined(SPMIS_DETERMINISTIC)
#error "SPMIS_CELLS_TRACE=4 counts the deterministic control's terms: SPMIS_DETERMINISTIC"
#endif
#if SPMIS_CELLS_TRACE != 0 && defined(REUSE_HISTORY_TRACE)
#error "SPMIS_CELLS_TRACE and REUSE_HISTORY_TRACE each write the bounce's w: one a build"
#endif
// c^_R (M4's counts, trace 3's) is summed by the WRS walk, which the binary search replaces.
#if defined(SPMIS_PICK_INVERT) && (SPMIS_MUTANT == 4 || SPMIS_CELLS_TRACE == 3)
#error "SPMIS_PICK_INVERT has no WRS walk: no SPMIS_MUTANT=4, no SPMIS_CELLS_TRACE=3"
#endif
static const uint SPMIS_CANONICAL_DRAWS = 1u;  // N~_c (Sec. 6.4)
// ShiftCut's `cut`: the 0.1-10 range only in the RTXDI GI parent and SPMIS_J_CLAMP's row (the header).
#if defined(UNIFIED_PT_SHIFT) && !SPMIS_J_CLAMP
static const bool SPMIS_JACOBIAN_RANGE = false;
#else
static const bool SPMIS_JACOBIAN_RANGE = true;
#endif
static const uint SPMIS_NO_CELL = ~0u;         // a slot's key: outside the bounce texels or no surface

// The cells pass's output (rt_d3d12.hpp's SPMIS buffers, the host's). Members: entry tile x 64 + rank = (slot | count
// << 6, u as float bits: 0 for a member that is not drawable; SPMIS_PICK_INVERT: the running sum of u to it). Heads, at
// each bounce texel: (start | M << 6 | R << 13, c^): 64 x 1023 < 2^22. U is not stored: every reader sums it in entry
// order, so all get the same float. Float32, never f16: a flushed u would break Eq. 15's condition P > 0 where m > 0.
RWBuffer<uint2> spmis_members : register(u89);
RWTexture2D<uint2> spmis_heads : register(u90);
#if defined(SPMIS_SCAN)
// The scan's copies (per thread): a probed tile's slots and the chosen cell's entries as spmis_members holds them.
static uint spmis_keys[64];
static uint spmis_counts[64];
static float spmis_weights[64];
static uint2 spmis_scan_entries[64];
#else
groupshared uint spmis_keys[64];
groupshared uint spmis_counts[64];
groupshared float spmis_weights[64];
#endif

// Random's form with SPMIS_SEED's offset on the frame lane (the inputs, made by the paths with the frame, stay the same).
uint4 SpmisLanes(uint2 id, uint dimension) {
  return Pcg4d(uint4(id, frame + SPMIS_SEED * 0x9E3779B9u, dimension));
}
float SpmisRandom(uint2 id, uint dimension) {
  return (float)(SpmisLanes(id, dimension).y >> 8) * (1.f / 16777216.f);
}

// V(o, X), one rule at every end (the shading's final ray): Eq. 10's bracket for a target without visibility.
bool SpmisVisible(float3 origin, float3 hit) {
  const float3 to_hit = hit - origin;
  const float hit_distance = length(to_hit);
  return hit_distance > 1e-3f && !SURFACE_OCCLUDED(origin, to_hit / hit_distance, hit_distance * 0.99f);
}

// Eq. 11's defensive pairwise fraction of one member against the canonical technique, which (11a) and (19) share:
// front / (c^' + c_c) x numerator / (c^' x + c_c y), x the member's side, y the canonical's. The denominator tested as a
// whole (RTXDI GI\Reservoir.hlsli :237-243; "> 0" also takes a NaN to 0). Past 3.4e38 (c_c y with J near 1e30, no case)
// the denominator is inf and the share reads 0, not its bounded limit.
float SpmisPairwise(float front, float numerator, float member_side, float canonical_side, float cell_counts, float own_count) {
  const float denominator = (cell_counts + own_count) * (cell_counts * member_side + own_count * canonical_side);
  return (denominator > 0.f) ? front * numerator / denominator : 0.f;
}

// A tile's first entry in spmis_members.
uint SpmisTileEntries(uint2 texel) {
  return ((texel.y / 8u) * ((bounce_width + 7u) / 8u) + texel.x / 8u) * 64u;
}

struct SpmisSlot {
  uint key;          // SPMIS_NO_CELL: in no cell
  uint count;        // c_i: its reservoir's M
  float weight;      // u_i (with `weighed`), 0: not drawable
  float visibility;  // its producer ray: 1 seen, 0 hidden, -1 none traced (SPMIS_CELLS_TRACE=2)
};

// A texel's slot (Algorithm 1 lines 5-8): its key [OURS-1], count and Eq. 17 weight with the paper's p^.
SpmisSlot SpmisSlotAt(uint2 texel, bool weighed) {
  SpmisSlot slot;
  slot.key = SPMIS_NO_CELL;
  slot.count = 0u;
  slot.weight = 0.f;
  slot.visibility = -1.f;
  if (texel.x >= bounce_width || texel.y >= bounce_height) return slot;
  const float4 origin = THIS_SURFACE_ORIGIN[texel];
  if (origin.w <= 0.f) return slot;
  const float3 normal = surface_normal[texel].xyz;
  float3 key_normal = normal;
  OCTAHEDRAL_FOLD(key_normal, folded)
  const uint2 square = (uint2)clamp((folded + 1.f) * 4.f, 0.f, 7.f);
  const int depth_bucket = (int)floor(8.f * log2(origin.w)) + 4096;  // >= 0 down to 2^-512 m
  slot.key = ((uint)depth_bucket << 6) | (square.y << 3) | square.x;
  const Reservoir reservoir = LoadReservoir(reuse_samples[REUSE_SET], reuse_data[REUSE_SET], texel);
  slot.count = (uint)reservoir.count;
  if (!weighed) return slot;
  // N1 ([OURS], fx12's): a NaN, an inf or a weight past RP's 1e30 bound is not drawable (its count stays in c^).
  const float weight = reservoir.count * ReuseTarget(origin.xyz, normal, reservoir) * reservoir.weight;
  if (!(weight > 0.f && weight < 1e30f)) return slot;
#if SPMIS_PRODUCER_RAY == 1
  const bool visible = SpmisVisible(origin.xyz, reservoir.hit);
  slot.visibility = visible ? 1.f : 0.f;
  if (!visible) return slot;
#endif
  slot.weight = weight;
  return slot;
}

struct SpmisTileCell {
  uint start;     // its first entry: the tile's valid slots of lower keys
  uint members;   // M: its valid texels
  uint drawable;  // R: those with u > 0
  uint counts;    // c^: the counts of all M
  uint rank;      // the slot's entry: start, then the drawable ones, then the rest, each in slot order
  float running;  // the drawable u summed in entry order up to the slot's (SPMIS_PICK_INVERT's stored value)
  float total;    // U, all R summed in entry order (SPMIS_CELLS_TRACE=1)
};

// `slot`'s cell over the tile's slots in spmis_keys / _counts / _weights (Algorithm 1's sets and sums).
SpmisTileCell SpmisTileCellOf(uint slot) {
  const uint key = spmis_keys[slot];
  const bool drawn = spmis_weights[slot] > 0.f;
  SpmisTileCell cell = (SpmisTileCell)0;
  uint before = 0u;  // the cell's slots before `slot` on its side (drawable or not)
  [loop]
  for (uint other = 0u; other < 64u; ++other) {
    const uint other_key = spmis_keys[other];
    if (other_key == SPMIS_NO_CELL) continue;
    if (other_key < key) {
      ++cell.start;
      continue;
    }
    if (other_key != key) continue;
    const float weight = spmis_weights[other];
    ++cell.members;
    cell.counts += spmis_counts[other];
    if (weight > 0.f) {
      ++cell.drawable;
      cell.total += weight;
      if (other <= slot) cell.running = cell.total;
    }
    if (other < slot && (weight > 0.f) == drawn) ++before;
  }
  cell.rank = cell.start + (drawn ? before : cell.drawable + before);
  return cell;
}

#if defined(REUSE_CELLS)
// The cells pass (rt_reuse_cells_unified), one thread group a tile, after the boiling filter, before SpmisTexel: a texel
// it empties is a member with count 0.
void SpmisCellsTexel(uint2 id, uint2 local) {
  const uint slot = local.x + local.y * 8u;
  const SpmisSlot own = SpmisSlotAt(id, true);
  spmis_keys[slot] = own.key;
  spmis_counts[slot] = own.count;
  spmis_weights[slot] = own.weight;
  GroupMemoryBarrierWithGroupSync();
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  if (own.key == SPMIS_NO_CELL) {
    spmis_heads[id] = 0u;
#if SPMIS_CELLS_TRACE == 1 || SPMIS_CELLS_TRACE == 2
    bounce[id] = 0.f;
#endif
    return;
  }
  const SpmisTileCell cell = SpmisTileCellOf(slot);
#if defined(SPMIS_PICK_INVERT)
  const float stored_weight = (own.weight > 0.f) ? cell.running : 0.f;
#else
  const float stored_weight = own.weight;
#endif
  spmis_members[SpmisTileEntries(id) + cell.rank] = uint2(slot | (own.count << 6), asuint(stored_weight));
  spmis_heads[id] = uint2(cell.start | (cell.members << 6) | (cell.drawable << 13), cell.counts);
#if SPMIS_CELLS_TRACE == 1
  bounce[id] = StoredHalf(float4(cell.members, cell.drawable, cell.counts, cell.total));
#elif SPMIS_CELLS_TRACE == 2
  bounce[id] = StoredHalf(float4(cell.rank, cell.start, own.weight, own.visibility));
#endif
}
#endif

struct SpmisCell {
  uint base;      // its first entry in spmis_members (the scan: 0, in spmis_scan_entries)
  uint members;   // M
  uint drawable;  // R
  uint counts;    // c^
};

// Entry `index` of `cell` (0 to M - 1: the drawable ones first).
uint2 SpmisEntry(SpmisCell cell, uint index) {
#if defined(SPMIS_SCAN)
  return spmis_scan_entries[index];
#else
  return spmis_members[cell.base + index];
#endif
}

void SpmisTexel(uint2 id) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
#if defined(SPMIS_SCAN)
  // [OURS] the TDR guard: up to SPMIS_SEARCH_STEPS + 1 tiles of 64 reads a texel. Past the cap, loud: NaN, never black.
  if (bounce_width * bounce_height > SPMIS_SCAN_MAX_TEXELS) {
    bounce[id] = asfloat(0x7FC00000u);
    return;
  }
#endif
  const uint set = REUSE_SET;
  // ReuseTexel's head: the texel's position (the bounce's w), its rays' origin and normal.
  const float4 position = positions[min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)];
  const float4 surface = THIS_SURFACE_ORIGIN[id];
  if (position.w <= 0.f) {
#if SPMIS_CELLS_TRACE != 1 && SPMIS_CELLS_TRACE != 2
    bounce[id] = 0.f;
#endif
#if SPMIS_FEEDBACK
    // As PathTraceTexel's store at the sky: an empty reservoir and the origin (w <= 0).
    StoreReservoir(reuse_samples[1u - set], reuse_data[1u - set], id, (Reservoir)0, 0.f);
    surface_origins[1u - set][id] = surface;
#endif
    return;
  }
  const float3 normal = surface_normal[id].xyz;
  const float3 origin = surface.xyz;
  const Reservoir own = LoadReservoir(reuse_samples[set], reuse_data[set], id);

  // Sec. 5.1: one WRS pass over the probed texels' cells, weighted by their c^ (the cell's probability enters no weight:
  // it is the set of domains, not a sample, and the choice reads no sample).
  SpmisCell cell = (SpmisCell)0;
  uint2 cell_tile = 0u;
#if defined(SPMIS_SCAN)
  uint cell_key = SPMIS_NO_CELL;
#endif
  float search_sum = 0.f;
  float radius = (float)SPMIS_RADIUS;
  const uint steps = ((reuse_tests & REUSE_TEST_NO_SPATIAL) != 0u) ? 0u : SPMIS_SEARCH_STEPS;
  [loop]
  for (uint step = 0u; step < steps; ++step) {
    const float angle = 6.2831853f * SpmisRandom(id, DIM_REUSE_NEIGHBOUR + 256u + step * 2u);
    const float reach = radius * sqrt(SpmisRandom(id, DIM_REUSE_NEIGHBOUR + 257u + step * 2u));
    radius *= 1.25f;
    const int2 probe = int2(id) + int2(round(float2(cos(angle), sin(angle)) * reach));
    if (any(probe < 0) || probe.x >= (int)bounce_width || probe.y >= (int)bounce_height) continue;
    const float4 probe_surface = THIS_SURFACE_ORIGIN[uint2(probe)];
    if (probe_surface.w <= 0.f || abs(probe_surface.w - position.w) > 0.1f * position.w
        || dot(surface_normal[uint2(probe)].xyz, normal) < NEIGHBOUR_NORMAL_MIN) {
      continue;
    }
    SpmisCell probed;
#if defined(SPMIS_SCAN)
    const uint2 probe_tile = uint2(probe) / 8u;
    [loop]
    for (uint slot = 0u; slot < 64u; ++slot) {
      const SpmisSlot member = SpmisSlotAt(probe_tile * 8u + uint2(slot & 7u, slot >> 3), false);
      spmis_keys[slot] = member.key;
      spmis_counts[slot] = member.count;
      spmis_weights[slot] = 0.f;
    }
    const uint probe_slot = (uint(probe.x) & 7u) | ((uint(probe.y) & 7u) << 3);
    const SpmisTileCell tile_cell = SpmisTileCellOf(probe_slot);
    probed.base = 0u;
    probed.members = tile_cell.members;
    probed.drawable = 0u;  // its producer rays only once it is chosen
    probed.counts = tile_cell.counts;
#else
    const uint2 head = spmis_heads[uint2(probe)];
    probed.base = SpmisTileEntries(uint2(probe)) + (head.x & 63u);
    probed.members = (head.x >> 6) & 127u;
    probed.drawable = (head.x >> 13) & 127u;
    probed.counts = head.y;
#endif
    const float cell_weight = (float)probed.counts;
    if (!(cell_weight > 0.f)) continue;
    search_sum += cell_weight;
    if (SpmisRandom(id, DIM_REUSE_MERGE + 64u + step) * search_sum < cell_weight) {
      cell = probed;
      cell_tile = uint2(probe) / 8u;
#if defined(SPMIS_SCAN)
      cell_key = spmis_keys[probe_slot];
#endif
    }
  }
#if defined(SPMIS_SCAN)
  // The chosen tile again, its cell's members weighed (their producer rays), each at its entry as the cells pass puts it.
  if (cell.members > 0u) {
    [loop]
    for (uint slot = 0u; slot < 64u; ++slot) {
      const uint2 texel = cell_tile * 8u + uint2(slot & 7u, slot >> 3);
      SpmisSlot member = SpmisSlotAt(texel, false);
      if (member.key == cell_key) member = SpmisSlotAt(texel, true);
      spmis_keys[slot] = member.key;
      spmis_counts[slot] = member.count;
      spmis_weights[slot] = member.weight;
    }
    [loop]
    for (uint member_slot = 0u; member_slot < 64u; ++member_slot) {
      if (spmis_keys[member_slot] != cell_key) continue;
      const SpmisTileCell tile_cell = SpmisTileCellOf(member_slot);
#if defined(SPMIS_PICK_INVERT)
      const float stored_weight = (spmis_weights[member_slot] > 0.f) ? tile_cell.running : 0.f;
#else
      const float stored_weight = spmis_weights[member_slot];
#endif
      spmis_scan_entries[tile_cell.rank - tile_cell.start] = uint2(member_slot | (spmis_counts[member_slot] << 6), asuint(stored_weight));
      cell.drawable = tile_cell.drawable;
    }
  }
#endif

  uint drawable_counts = 0u;  // c^_R: M4's counts, trace 3's
#if SPMIS_MUTANT == 4
  // M4 needs c^_R before the canonical term; the walk below sums it after it in every other build.
  [loop]
  for (uint entry = 0u; entry < cell.drawable; ++entry) drawable_counts += SpmisEntry(cell, entry).x >> 6;
#endif
  // Sec. 4.3: c^' = c^ N~ / M and c_i' = c_i N~ / M where the weights are evaluated; c_c unscaled. The paper's factor as
  // printed for M < N~ too (above 1 there: variance only).
  const float scale = (cell.members > 0u) ? (float)SPMIS_CANDIDATES / (float)cell.members : 0.f;
#if SPMIS_MUTANT == 4
  const float cell_counts = (float)drawable_counts * scale;
#else
  const float cell_counts = (float)cell.counts * scale;
#endif
#if SPMIS_MUTANT == 3
  const float canonical_scale = 1.f;
  const float canonical_counts = (float)cell.counts;
#else
  const float canonical_scale = scale;
  const float canonical_counts = cell_counts;
#endif
  Reservoir combined = (Reservoir)0;

  // The canonical term, Eq. 18 / 19: m~_c = c_c / (c^' + c_c) + M / N~_c x the uniform draws' mu (P_c = 1 / M over ALL
  // members: an empty one's count stands in (11b)'s sum). q = the canonical sample moved to the drawn member, its target
  // there x the Jacobian, 0 where that shift is cut or the member does not see the sample (the canonical ray).
  const float own_target = ReuseTarget(origin, normal, own);
  if (own_target > 0.f && own.weight > 0.f && canonical_counts + own.count > 0.f) {
    float share = own.count / (canonical_counts + own.count);
#if defined(SPMIS_DETERMINISTIC)
    const uint draws = cell.members;
    const float draw_factor = 1.f;
#else
    const uint draws = (cell.members > 0u) ? SPMIS_CANONICAL_DRAWS : 0u;
    const float draw_factor = (float)cell.members / (float)SPMIS_CANONICAL_DRAWS;
#endif
    [loop]
    for (uint draw = 0u; draw < draws; ++draw) {
#if defined(SPMIS_DETERMINISTIC)
      const uint index = draw;
#else
      // P_c = 1 / M exactly: a 24-bit lane below the largest multiple of M (the next lane past it; all four past it:
      // p < (64 / 2^24)^4), mod M.
      const uint4 lanes = SpmisLanes(id, DIM_REUSE_NEIGHBOUR + 320u + draw) >> 8;
      const uint limit = (16777216u / cell.members) * cell.members;
      const uint index = ((lanes.y < limit) ? lanes.y : ((lanes.x < limit) ? lanes.x : ((lanes.z < limit) ? lanes.z : lanes.w))) % cell.members;
#endif
      const uint2 member = SpmisEntry(cell, index);
#if SPMIS_MUTANT == 4
      const float member_count = (index < cell.drawable) ? (float)(member.x >> 6) * canonical_scale : 0.f;
#else
      const float member_count = (float)(member.x >> 6) * canonical_scale;
#endif
      if (!(member_count > 0.f)) continue;
      const uint2 texel = cell_tile * 8u + uint2(member.x & 7u, (member.x >> 3) & 7u);
      const float3 member_origin = THIS_SURFACE_ORIGIN[texel].xyz;
      const float3 member_normal = surface_normal[texel].xyz;
      float jacobian = ReuseJacobian(own, origin, member_origin);
      bool cut = ShiftCut(jacobian, SPMIS_JACOBIAN_RANGE);
#if !defined(CONTROL_FOOTPRINT_OFF)
      cut = cut || FootprintCut(member_origin, member_normal, origin, normal, own);
#endif
      float member_target = 0.f;
      if (!cut) {
#if SPMIS_J_CLAMP
        jacobian = clamp(jacobian, 1.f / 3.f, 3.f);
#endif
        Reservoir there = own;
        member_target = ReuseTarget(member_origin, member_normal, origin, there) * jacobian;
#if SPMIS_CANONICAL_RAY
        if (member_target > 0.f && !SpmisVisible(member_origin, own.hit)) member_target = 0.f;
#endif
      }
      share += draw_factor * SpmisPairwise(member_count, own.count * own_target, member_target, own_target, canonical_counts, own.count);
    }
    // N5 ([OURS], fx12's): a term merges only finite and below RP's bound.
    const float weight = share * own_target * own.weight;
    if (weight > 0.f && weight < 1e30f) {
      if (Merge(combined, own, weight, SpmisRandom(id, DIM_REUSE_OWN))) combined.age = own.age;
    }
  }

  // Eq. 17's N~ draws by one WRS walk over the R drawable entries, after the canonical merge (Algorithm 2's order; Algorithm
  // 3's test, one Pcg4d an entry, its lanes x / y / z the draws). Named, not a deviation (spmis_design 8): Eq. 15 needs
  // each draw's marginal only (App. B Eq. 20-22); no statistic may treat the three as independent. U and c^_R summed in
  // entry order.
  float total = 0.f;
  uint3 picks = 0u;
#if defined(SPMIS_PICK_INVERT)
  if (cell.drawable > 0u) total = asfloat(SpmisEntry(cell, cell.drawable - 1u).y);
#else
  [loop]
  for (uint entry = 0u; entry < cell.drawable; ++entry) {
    const uint2 member = SpmisEntry(cell, entry);
    const float weight = asfloat(member.y);
#if SPMIS_MUTANT != 4
    drawable_counts += member.x >> 6;
#endif
    total += weight;
    picks = select((float3)(SpmisLanes(id, DIM_REUSE_NEIGHBOUR + 512u + entry).xyz >> 8) * (1.f / 16777216.f) * total < weight, entry,
                   picks);
  }
#endif

  // The draws, Eq. 14-16: w~_z = 1 / (N~ P(z)) x m_z x p^(Y_z) x W_z x J, P(z) = u_z / U from the stored weights (the
  // sampler's real probability), m_z = (11a) with q_z(Y_z) = a / J (both sides x J). A cut draw is spent, not redrawn.
  // Rays: the member's side passed V in the cells pass (SPMIS_PRODUCER_RAY=2: the ray here instead); the forward ray to c
  // below (the header).
#if defined(SPMIS_DETERMINISTIC) && SPMIS_CELLS_TRACE == 4
  const uint terms = cell.members;
  float violations = 0.f;
#elif defined(SPMIS_DETERMINISTIC)
  const uint terms = cell.drawable;
#else
  const uint terms = (cell.drawable > 0u) ? SPMIS_CANDIDATES : 0u;
#endif
  float drawn_counts = 0.f;  // SPMIS_COUNT=1's
  [loop]
  for (uint term = 0u; term < terms; ++term) {
#if defined(SPMIS_DETERMINISTIC)
    const uint index = term;
#elif defined(SPMIS_PICK_INVERT)
    // The first entry whose running sum passes the point: P(z) = (F_z - F_(z-1)) / F_last, exact for this sampler.
    const float drawn_sum = SpmisRandom(id, DIM_REUSE_NEIGHBOUR + 328u + term) * total;
    uint index = 0u;
    uint last = cell.drawable - 1u;
    [loop]
    while (index < last) {
      const uint middle = (index + last) / 2u;
      if (drawn_sum < asfloat(SpmisEntry(cell, middle).y)) {
        last = middle;
      } else {
        index = middle + 1u;
      }
    }
#else
    // Selects, not picks[term]: a dynamic index makes the three picks a local-memory array live across the loop's loads.
    const uint index = (term == 0u) ? picks.x : ((term == 1u) ? picks.y : picks.z);
#endif
    const uint2 member = SpmisEntry(cell, index);
#if defined(SPMIS_PICK_INVERT)
    const float member_weight = asfloat(member.y) - ((index > 0u) ? asfloat(SpmisEntry(cell, index - 1u).y) : 0.f);
#else
    const float member_weight = asfloat(member.y);
#endif
    drawn_counts += (float)(member.x >> 6);
    const uint2 texel = cell_tile * 8u + uint2(member.x & 7u, (member.x >> 3) & 7u);
    const float3 member_origin = THIS_SURFACE_ORIGIN[texel].xyz;
    const float3 member_normal = surface_normal[texel].xyz;
    const Reservoir sample = LoadReservoir(reuse_samples[set], reuse_data[set], texel);
    float jacobian = ReuseJacobian(sample, member_origin, origin);
    bool cut = ShiftCut(jacobian, SPMIS_JACOBIAN_RANGE);
#if !defined(CONTROL_FOOTPRINT_OFF)
    cut = cut || FootprintCut(origin, normal, member_origin, member_normal, sample);
#endif
    if (cut) continue;
#if SPMIS_J_CLAMP
    jacobian = clamp(jacobian, 1.f / 3.f, 3.f);
#endif
    const float member_target = ReuseTarget(member_origin, member_normal, sample);
    Reservoir moved = sample;
    const float target = ReuseTarget(origin, normal, member_origin, moved);
#if !defined(SPMIS_NO_FORWARD_RAY)
    // p^(Y_z) = 0 at c: the draw is spent (Eq. 14; PT\SpatialResampling.hlsli :159).
    if (target > 0.f && !SpmisVisible(origin, moved.hit)) continue;
#endif
#if SPMIS_PRODUCER_RAY == 2
    if (member_target > 0.f && target > 0.f && !SpmisVisible(member_origin, sample.hit)) continue;
#endif
    const float share = SpmisPairwise(cell_counts, (float)(member.x >> 6) * scale * member_target, member_target, target * jacobian,
                                      cell_counts, own.count);
#if defined(SPMIS_DETERMINISTIC) || SPMIS_MUTANT == 1
    const float pick_factor = 1.f;
#else
    const float pick_factor = total / ((float)SPMIS_CANDIDATES * member_weight);
#endif
    const float weight = pick_factor * share * target * sample.weight * jacobian;
#if SPMIS_CELLS_TRACE == 4
    // A member with stored weight 0: its deterministic term with its producer ray (Eq. 15's P > 0 where m > 0).
    if (index >= cell.drawable) {
      if (weight > 0.f && SpmisVisible(member_origin, sample.hit)) violations += 1.f;
      continue;
    }
#endif
    if (weight > 0.f && weight < 1e30f) {
      if (Merge(combined, moved, weight, SpmisRandom(id, DIM_REUSE_MERGE + 96u + term))) combined.age = sample.age;
    }
  }

  // Eq. 7 (Algorithm 2 line 19): W = the weights' sum over p^(Y), 0 where that is 0. N5 ([OURS], fx12's): a W that is not
  // finite or past 1e30 is stored empty (W 0, count 0, age 0), the temporal store's rule.
  const float final_target = ReuseTarget(origin, normal, combined);
  combined.weight = (final_target > 0.f) ? combined.weight / final_target : 0.f;
  const bool finite = combined.weight >= 0.f && combined.weight < 1e30f;
  if (!finite) combined.weight = 0.f;
  // The final ray and the light, as ReuseTexel's.
  const bool visible = combined.weight > 0.f && SpmisVisible(origin, combined.hit);
  float3 arriving = ((path_flags & PATH_SKY_APART) != 0u && (reuse_tests & REUSE_TEST_NO_SKY) == 0u) ? bounce[id].rgb : 0.f;
  if (visible) {
    arriving += combined.light * (max(dot(normal, normalize(combined.hit - origin)), 0.f) / 3.14159265f) * combined.weight;
  }
#if SPMIS_CELLS_TRACE == 3
  bounce[id] = StoredHalf(float4(cell.members, cell.drawable, cell.counts, drawable_counts));
#elif SPMIS_CELLS_TRACE == 4
  bounce[id] = float4(arriving, violations);
#elif SPMIS_CELLS_TRACE == 1 || SPMIS_CELLS_TRACE == 2
  // The cells pass wrote this frame's trace.
#elif defined(REUSE_HISTORY_TRACE)
  bounce[id] = float4(arriving, surface_normal[id].w);
#else
  bounce[id] = float4(arriving, distance(position.xyz, Camera()));
#endif
#if SPMIS_FEEDBACK
  // Sec. 2.5: the count = the inputs' confidences, all M members' (unscaled), capped on read by the temporal pass;
  // StoreReservoir keeps M <= 1023 with the age. Stored as computed, before and apart from the final ray (RTXDI GI's flow;
  // SPMIS_STORE_VISIBLE is the paper's and PT's form on this parent: the header).
  Reservoir stored = combined;
#if SPMIS_COUNT == 1
  stored.count = own.count + drawn_counts;
#elif SPMIS_COUNT == 2
  stored.count = own.count + ((cell.members > 0u) ? round((float)cell.counts * (float)SPMIS_CANDIDATES / (float)cell.members) : 0.f);
#elif SPMIS_MUTANT == 4
  stored.count = own.count + (float)drawable_counts;
#else
  stored.count = own.count + (float)cell.counts;
#endif
  if (!finite) {  // [OURS], fx12's (N5)
    stored.count = 0.f;
    stored.age = 0u;
  }
#if defined(SPMIS_STORE_VISIBLE)
  if (!visible) stored.weight = 0.f;
#endif
  StoreReservoir(reuse_samples[1u - set], reuse_data[1u - set], id, stored, normal);
  surface_origins[1u - set][id] = surface;
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SPMIS_HLSLI_
