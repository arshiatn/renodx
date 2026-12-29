/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's reference build (tests only: build.ps1 with RENODX_TW_REFERENCE_BUILD; a player's helper has none; the
// design in tools/tw/round_notes/plan_1117/reference_suite.md). Brute-force integrals of the effects on frozen copies
// of a frame's inputs, the candidate's own output accumulated beside them, a census of every output, a digest of the
// scene. Its own code apart from the estimators': its own random stream (RefRandom's own inputs, lane .x of the shared
// Pcg4d in rt_scene.hlsli; the estimators' Random reads lane .y; RefSobol's seeds lanes .x-.z of inputs no other caller
// hashes), its own sampling (concentric disk and Malley, Duff et al.'s basis, Heitz 2018's visible normals, Burley
// 2020's Owen-scrambled Sobol for a sample's first draw), its own starts (Waechter and Binder 2019) and uncapped
// visibility loops; shared with the helper only the scene (both TLASes, records, pools, the alpha atlas) and the model
// terms of the design's table 1.1 (the ambient cube, OpenSky, LightArriving, HitColour, ReflectAlpha). rt_d3d12.hpp
// binds the frozen copies at the live registers for its slices (a second descriptor table), so every function here and
// every shared model term reads the frozen frame and nothing the helper rewrites.
// World units: metres, y up.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REFERENCE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REFERENCE_HLSLI_

// The reference's seen hits (RefRouteIncoming's HitLight -> SeenDiffuseLight) take every light's exact sum for the torch
// term (RefSeenTorchLight, below RefLights), as its unseen ones do: T2 read from the reference's one frozen ReGIR build
// moved it +-0.5-0.8 % at 128 lights between frozen frames (pd3c_ Should 2, pd3r_ S3; R-883). A declaration here because
// rt_path.hlsli's SeenDiffuseLight calls it and RefLights needs rt_path.hlsli's LightArriving. CONTROL_REF_SEEN_TORCH_T2 (a
// lab arm): T2 / T1 as before, the control that must still move.
#if !defined(CONTROL_REF_SEEN_TORCH_T2)
float3 RefSeenTorchLight(float3 surface, float3 normal, uint4 light_seed, float transmittance, float3 behind);
#define SEEN_TORCH_LIGHT(surface, normal, light_seed, transmittance, behind) RefSeenTorchLight(surface, normal, light_seed, transmittance, behind)
#endif

#if defined(RT_HIT_MATERIALS)
#define SLOT_FORM_ASKED  // the hits' materials in either form (rt_material_slot.hlsli slot_unified): REF_UNIFIED_HITS says which
#endif
#define LOBE_SHARES  // for REF_UNIFIED_HITS
#include "./rt_path.hlsli"

// A dispatch's constants (b1): the entry's word (REF_ACCUMULATE: the output; REF_CENSUS: the output; REF_DIGEST: its lane;
// REF_STATE: the operation; a slice: the variant), then the entry's own.
cbuffer Reference : register(b1) {
  uint ref_word;
  uint ref_a;  // a slice: its samples a texel; REF_ACCUMULATE: the frame in its batch; REF_DIGEST: the words
  uint ref_b;  // a slice: its first sample in the group; REF_ACCUMULATE: the batch; REF_DIGEST: the CPU's hash
  uint ref_c;  // a slice: the group; REF_GROUP: the groups finished with it
  uint ref_d;  // a slice: the samples a group; REF_GROUP: the slices it should hold
  uint ref_e;  // a slice: the run's seed
  uint ref_f;  // the grid's width
  uint ref_g;  // the grid's height; a slice: its band's rows
};
// More of a slice's (b2): the variant's parameters (asfloat); [1].y the first row of its band (RENODX_TW_REF_BANDS, whole eights:
// a slice in bands is a request a band; the sums are the whole slice's bit for bit).
cbuffer ReferenceParameters : register(b2) {
  float4 ref_parameters[5];
};

// The candidate's statistics (B1): per texel the current 16-frame batch's sum, then Welford's mean and M2 over the batch
// means shifted by the first batch's (no E[x^2] - E[x]^2 cancellation where a history flattens the series), the sum of
// products of consecutive shifted batch means (their lag-1 correlation), the last batch's shifted mean, the last frame;
// a colour's w its luminance (not the bounce's camera distance).
RWTexture2D<float4> ref_candidate_batch : register(u60);
RWTexture2D<float4> ref_candidate_shift : register(u61);
RWTexture2D<float4> ref_candidate_mean : register(u62);
RWTexture2D<float4> ref_candidate_m2 : register(u63);
RWTexture2D<float4> ref_candidate_cross : register(u64);
RWTexture2D<float4> ref_candidate_previous : register(u65);
RWTexture2D<float4> ref_candidate_last : register(u66);
// The reference's: the current group's sum, Welford's mean and M2 over the group means, each group's mean (grids up to
// 1920 x 1080), the aux counts (x the primary surfaces met, twice those off their pixel (RefPrimary), y the rays past a cap or an
// overflow, z the paths cut at the vertex cap (the variant `sun`, which has no paths: 1/512ths of the sun's visible share), w
// REF_REFLECT's samples above the horizon, REF_PATHS's and REF_REFLECT_LIGHT's inside hits: RefNearest's `inside`, counted always, each
// ending its path only with REF_INSIDE_DARK; the variant `sun`: its draws whose ray left from behind the first triangle, RefFromBehind).
RWTexture2D<float4> ref_group_sum : register(u67);
RWTexture2D<float4> ref_mean : register(u68);
RWTexture2D<float4> ref_m2 : register(u69);
RWTexture2DArray<float4> ref_groups : register(u70);
RWTexture2D<uint4> ref_aux : register(u71);
// The run's state words (REF_STATE_*).
RWBuffer<uint> ref_state : register(u72);
// REF_DIGEST's input: a raw range of a buffer (the TLAS's instance descs, the records) at the capture table's root SRV.
ByteAddressBuffer ref_digest_input : register(t8);
// The trace's AO output (rt_trace.cs_6_5.hlsl's u1): accumulated and counted.
RWTexture2D<unorm float> ref_ambient_output : register(u1);

// ref_state's words (rt_d3d12.hpp's REF_STATE_* the same): the census (four counts an output: NaN, Inf, below 0, above
// FP16's most), each output's first texel counted (x | y << 16, + 1), the digest's lanes (this frame's, the freeze
// frame's, the last frame's), the digest's counts, the slices each group holds.
static const uint REF_STATE_CENSUS = 0u;
static const uint REF_CENSUS_OUTPUTS = 16u;
static const uint REF_STATE_FIRST_BAD = 64u;
static const uint REF_STATE_DIGEST = 128u;         // 4 words: this frame's
static const uint REF_STATE_DIGEST_FROZEN = 132u;  // 4 words: the freeze frame's
static const uint REF_STATE_DIGEST_LAST = 136u;    // 4 words: the frame before's
static const uint REF_STATE_DIGEST_FLAGS = 140u;   // 1: the frozen digest set, 2: the last one set
static const uint REF_STATE_DIGEST_CHANGES = 141u; // frames whose digest differed from the frame before's
static const uint REF_STATE_MISMATCH = 142u;       // this frame's digest differs from the freeze frame's
static const uint REF_STATE_DROPPED = 143u;        // slices dropped for it
static const uint REF_STATE_GROUP_SLICES = 144u;   // 64 words: the slices each group holds
static const uint REF_STATE_GROUPS_DONE = 208u;    // the groups finished (a group whose every slice was dropped is none)
// REF_GRASS_HITS (below): seven kinds of ray (REF_RAY_*), three counts each (the rays, those that met grass, those that met a still
// copy), then the first hits, those off their pixel and those off by more than the place's own error (ref_off_place), a texel a
// slice; every count two words (low, high).
static const uint REF_STATE_GRASS_HITS = 209u;
static const uint REF_STATE_FIRST_HITS = 251u;
static const uint REF_STATE_WORDS = 260u;
// REF_STATE's operations (its word).
static const uint REF_OP_CLEAR = 0u;         // words ref_a .. ref_a + ref_b - 1 to 0
static const uint REF_OP_DIGEST_BEGIN = 1u;  // this frame's digest lanes to 0
static const uint REF_OP_DIGEST_END = 2u;    // the CPU's hash (ref_a, ref_b) mixed in; compared with the frame before's and the frozen
static const uint REF_OP_DIGEST_FREEZE = 3u; // this frame's digest kept as the freeze frame's
static const uint REF_OP_GROUP_DONE = 4u;    // group ref_a counted as finished if any slice of it ran

// The census's outputs (REF_CENSUS's word).
static const uint REF_OUT_BOUNCE = 0u;
static const uint REF_OUT_REFLECTION = 1u;
static const uint REF_OUT_SPECULAR = 2u;   // specular_accumulated
static const uint REF_OUT_OWN_SKY = 3u;    // both sets: 3, 4
static const uint REF_OUT_REUSE = 5u;      // ReSTIR GI's W and light: the paths' samples (5), the reflections' copy (6)
static const uint REF_OUT_FOG_LIGHTS = 7u;
static const uint REF_OUT_REF_MEAN = 8u;
static const uint REF_OUT_CANDIDATE_MEAN = 9u;
static const uint REF_OUT_REF_M2 = 10u;
static const uint REF_OUT_CANDIDATE_M2 = 11u;

// REF_ACCUMULATE's sources (its word).
static const uint REF_SOURCE_BOUNCE = 0u;
static const uint REF_SOURCE_REFLECTION = 1u;
// REF_REFLECT's without the light: x what its sums' x / y is, the share of the lobe that met a surface where the request traces the
// pixel (the split's; with the game's environment it is 1 and the host refuses the run), else the open share; y the first, z the second,
// w 1 where traced (RefReflectionTraced).
static const uint REF_SOURCE_SHARE = 2u;
static const uint REF_SOURCE_VISIBILITY = 3u;
static const uint REF_SOURCE_AMBIENT = 4u;
static const uint REF_SOURCE_FOG = 5u;  // rt_fog's sun visibility along the camera's ray (K3, u0a1b_)
static const uint REF_BATCH = 16u;

// A slice's variants (its word's low byte): `full` (the effect's integral, the reference's own start and the game's values),
// `same_start` (the effect's own start and normal: isolates everything after the start), `furnace` (every surface albedo
// ref_parameters[0].x, lit by ref_parameters[0].y, no sun, sky or lights: G1), `lout` (the light leaving each texel's own
// surface under the screen route's cut: G5), `contact` (`full`: the helper's fade of a near hit it stood for is gone; its number stays for the
// scripts that name it), `same_route` (`full` with the helper's route model:
// a surface the screen or the cache knows sends their light, an unseen one its sun (one ray to a point of its disk) and its first
// 32 lights and goes on path_bounces surfaces; the last surface's own sun and lights, then one more ray (RTXPT; R-1815,
// rt_path.hlsli PATH_SEGMENT; CONTROL_PATH_TAIL_KEPT: ending as its base colour x KeptShade); past the first vertex the sky
// is SkyLight's x SkyCalibration at the surface left; the design's 1.2: the candidate against it is the estimator alone, with the
// player's firefly filter off (RENODX_TW_TEST_MIDDLE_GREY=0; this picture has none),
// `full` against it the routes' model), `contact_sky` (`full` with the helper's sky past the first vertex,
// PathRadiance's SkyLight x SkyCalibration: the sky model alone, Kept Cube's or the learned scale's).
static const uint REF_FULL = 0u;
static const uint REF_SAME_START = 1u;
static const uint REF_FURNACE = 2u;
static const uint REF_LOUT = 3u;
static const uint REF_CONTACT = 4u;
static const uint REF_SAME_ROUTE = 5u;
static const uint REF_CONTACT_SKY = 6u;
// E7-P's probe kind (u0a1_; unified_pt.md Part B 6.1 item 4, NQ5): REF_PATHS at a point on a particle quad, the texel's
// frozen position itself (no surface, no camera re-trace): every local light's colour x the game's falloff, `particle`
// (i) unshadowed, `particle_shadowed` (ii) x RefLightReaches' visibility (RefParticleLight).
static const uint REF_PARTICLE = 7u;
static const uint REF_PARTICLE_SHADOWED = 8u;
// `full` and `lout` in their parts, each the light arriving at the surface (no base colour), for a judge that reads the direct
// light, the sky and the bounce apart. [NV: RTXDI FullSample shades them in passes of their own: the direct memory's sun, lamps
// and sky (UserInterface.cpp:359-360), the paths' bounced light.] `first_sky`: the sky the surface sees; `bounce`: all the rest
// of `full`; `sun`, `torches`: the two halves of `lout`. Same seeds, same draws: first_sky + bounce = full.
static const uint REF_FIRST_SKY = 9u;
static const uint REF_BOUNCE = 10u;
static const uint REF_SUN = 11u;
static const uint REF_TORCHES = 12u;
// Its synthetic control (the word's bit 8): the reference x ref_parameters[1].x, its numerators alone (REF_REFLECT's
// shares x / y and z / w: a scaled y or w would cancel; opus_psr_rev2_read_1218.md S-c (iii)).
static const uint REF_SCALED = 256u;
// The word's bit 9 (RENODX_TW_REF_DIRECT): each sample also brings the texel's own direct light of the first 32 local lights (their
// exact sum, each with its own ray).
static const uint REF_DIRECT = 512u;
// The word's bits 10-13 (RENODX_TW_REF_BREAK, rt_d3d12.hpp REF_BREAKS: 0 none): the reference wrong in one known way, so a
// gate against it must read BIAS (ref_compare --expect-fail: CONTROL FAILED TO FAIL if it passes). src: reference_suite.md
// 2.6 control 1 (code break; its names) and fa9 B2: the synthetic x 1.03 (REF_SCALED) proves the compare tool, not that a
// broken integral is seen mask by mask. ours: the break sits in the reference's code (rt_reference_*.h only), not in the
// candidate's copies of 2.6, so a player's shaders stay byte-identical; either side broken must fail the same comparison.
static const uint REF_BREAK_SHIFT = 10u;
static const uint REF_BREAK_NOCAL = 1u;       // RefSky without its calibration (the raw cube: open sky off by OpenSky / E_cos)
static const uint REF_BREAK_RANGE_HALF = 2u;  // REF_PATHS: the first ray reaches half the integral's range; past
                                              // it the ray takes the sky (RefIncoming's miss branch, :474-479):
                                              // with Path-Traced Ambient the reference BRIGHTENS, without it darker
static const uint REF_BREAK_CONE2 = 3u;       // the sun's disk twice its radius: the receiver's penumbra (variant
                                              // lout) twice as wide; in the bounce only at path hits (averages out)
static const uint REF_BREAK_ONELIGHT = 4u;    // RefLights: the first local light only
static const uint REF_BREAK_NO_G2G1 = 5u;     // REF_REFLECT: every visible-normal sample above the horizon weighed 1, not G2 / G1
static const uint REF_BREAK_UNIFORM = 6u;     // RefCosineDirection uniform over the hemisphere, still weighed as
                                              // cosine-sampled: E[d_n^2] 1/3, not 1/2 (G0 open's sampler control, R-1575)
// The word's bit 14 (RENODX_TW_REF_INSIDE=dark): a hit inside a solid (RefNearest's `inside`) ends its path with no light;
// without it inside hits are only counted and lit two-sided as the helper's. ours: the dark rule (reference_suite.md 1.1)
// holds for scenes wound outward (the analytic harness); a game snapshot's winding is unproven (mirrored or two-sided
// meshes drawn without culling), so it is counted there until its back-face share is measured (fx1r_ review).
static const uint REF_INSIDE_DARK = 1u << 14;
// The word's bit 15 (RENODX_TW_REF_LIGHT_DISK, u0a1_ for the known-answer scenes K2 / K4, unified_pt.md A00.5): a local
// light's visibility is one ray to a point of its disk (radius light_size, facing the surface), its light still
// LightArriving's at the centre: the helper's soft rays (rt_lights.cs_6_5.hlsl LightRayReaches with rt_scene.hlsli
// DiskPoint: uniform by area on that disk). Without it one ray to the centre (hard), as before.
static const uint REF_LIGHT_DISK = 1u << 15;
// The word's bit 16 (RENODX_TW_REF_LIGHT, REF_REFLECT only; REF-RL: d_u9n_psr_1217.md 9.1 with opus_psr_rev2_read_1218.md
// S-c): the light the lobe meets. A draw that meets a surface within 1e4 m (the met test) brings RefIncoming's light along
// it, its first ray to the same 1e4 m (S-c (i): with REF_PATHS' bounce_range a far reflection would be cut as in the
// candidate whose reach is FirstRange, and that mutant could not fail); a draw that meets nothing brings none (the game's
// environment by 1 - a: the design's P3), or where the request had the game's cube (PATH_REFLECT_ENVIRONMENT) the cube
// along it, a light set of its own (REF_LIGHT_SET_ENVIRONMENT). It divides by its own draws' weights and never reads
// rt_lobe_weight's table. Sums: xyz the lobe weight x that light, w the weight, so a group's mean
// (REF_GROUP: its sum over its w) is the product, the integral of (w / E) L 1{met}, normalised by the group's own weights
// (the design's numerator / denominator). Its light set is REF_PATHS' (S-c (iv), pinned: RefEmitted's sun and 128 local
// lights, RefSky past the first vertex), not the module's later one; meta.json's light_set names it (rt_d3d12.hpp
// REF_LIGHT_SET: a change of RefEmitted or RefSky is a new id; with NVIDIA's material in the light its form's number behind
// it, REF_LIGHT_SET_MATERIAL). ref_aux's lanes are REF_PATHS': w the inside hits.
static const uint REF_REFLECT_LIGHT = 1u << 16;
// Whether the request traces this pixel's reflection (rt_path.hlsli ReflectPixel's `traced`): with reflections up to ROUGH_LIMIT, whole
// (PATH_REFLECT_ENVIRONMENT) at every roughness, a river's waves too. Else its specular occlusion alone, at every roughness.
bool RefReflectionTraced(float roughness, bool waves) {
  return (path_flags & PATH_REFLECTIONS) != 0u && ((path_flags & PATH_REFLECT_ENVIRONMENT) != 0u || waves || roughness <= ROUGH_LIMIT);
}
// The word's bits 17-18 (RENODX_TW_REF_MASK, rt_d3d12.hpp REF_MASKS; R-2509): which grass the rays meet. 0 not set and 1
// no_grass: the helper's own (none but the sun's rays, 0xFD, and the sky's contact, GRASS_STILL). With a name the first hits off
// their pixel are told apart (RefPrimary), the camera's ray meets each blade once (it is what the pixel shows), and a path hit's sun
// ray meets what the path's other rays do (RefSunVisibility). 2 all: every ray meets everything but
// the smoke and the still copies of swaying blades, 0xDD. [NV: every ray's mask 0xff, every instance in it (RTXPT
// PathTracerBridgeDonut.hlsli:123, :161; its reference mode the same scene, Sample.cpp:1891).] [OURS: the two kinds left out:
// the smoke has a pass of its own, a still copy is a second copy of the same blade.] 3 all_still: 0xFD, the control that
// meets a swaying blade and its still copy.
static const uint REF_MASK_SHIFT = 17u;
static const uint REF_MASK_UNSET = 0u;
static const uint REF_MASK_NO_GRASS = 1u;
static const uint REF_MASK_ALL = 2u;
static const uint REF_MASK_ALL_STILL = 3u;
static const uint GRASS_STILL_COPIES = 0x20u;  // rt_d3d12.hpp GRASS_STILL_INSTANCE
static const uint GRASS_ONCE = ALL_INSTANCES & ~(SMOKE | GRASS_STILL_COPIES);  // 0xDD: every blade once
// The word's bit 19 (RENODX_TW_REF_NO_END, R-2422 / R-2515): no ray ends before it meets something, whatever ranges the request
// holds (a light's ray ends at the light, the specular occlusion's at its range). [NV: RTXPT Config.h:93 kMaxRayTravel, every path
// ray's (PathState.hlsli:268).]
static const uint REF_NO_END = 1u << 19;
static const float REF_RAY_TRAVEL = 1.0e15f;
// The word's bit 20 (RENODX_TW_REF_DRAWN_NORMAL, R-2609): the light the drawn pixel asks for, around its own (G-buffer) normal
// from the exact start, not around the traced triangle's.
static const uint REF_DRAWN_NORMAL = 1u << 20;
// The word's bit 21 (RENODX_TW_REF_UNIFIED_HITS, else the frame's own paths): a hit's material as the unified path tracer takes it, with
// its shine, in place of the plain form of the hybrid's paths and the light cache.
static const uint REF_UNIFIED_HITS = 1u << 21;
// The word's bit 22 (RENODX_TW_REF_SHEET_SEEN; 21 is the materials'): the cloth or sail the camera sees passes its share of the light too, as
// every one a ray meets (RefTransmittance), from the sun, the local lights, and the sky with the bounced light: of each both sides' shares or, as
// without the bit, the front's whole. While the game's own ambient is its sky (no PATH_AMBIENT) that is the front's, whole, and so is the bounced light.
static const uint REF_SHEET_SEEN = 1u << 22;

// A slice's break (REF_BREAK_*; 0: none).
uint RefBreak() {
  return (ref_word >> REF_BREAK_SHIFT) & 15u;
}

// A slice's mask (REF_MASK_*).
uint RefMask() {
  return (ref_word >> REF_MASK_SHIFT) & 3u;
}

// The instances a slice's rays meet: `helper`'s without a mask of the run's own.
uint RefInstances(uint helper) {
  switch (RefMask()) {
#if defined(MUTANT_REF_MASK_ALL)  // tests only (test/tw_rt_reference): another set under the name
    case REF_MASK_ALL: return MUTANT_REF_MASK_ALL;
#else
    case REF_MASK_ALL: return GRASS_ONCE;
#endif
    case REF_MASK_ALL_STILL: return ALL_INSTANCES & ~SMOKE;
    default: return helper;
  }
}

// How far the rays without a range of their own go: the reflections' first, the later path rays, the sun's.
float RefFarRange() {
  return ((ref_word & REF_NO_END) != 0u) ? REF_RAY_TRAVEL : 1.0e4f;
}

static const float REF_PI = 3.14159265f;
// The unified path tracer's bounces past its last for mirrors: Medium's number (rt_pt_host.hpp PtFrame::mirror_bounces; Fast sends 1, Ultra 16).
static const uint REF_MIRROR_BOUNCES = 4u;
static const uint REF_MAX_VERTICES = 32u;  // a path's vertex cap (its paths cut there are counted)
static const uint REF_ROULETTE_FROM = 3u;  // Russian roulette after this many vertices
static const uint REF_MAX_CANDIDATES = 4096u;  // a visibility loop's candidates at most (past it counted, and blocked)

// The run's seed spread over a hash word (2^32 / the golden ratio): RefRandom's and RefSobol's seed words.
static const uint REF_SEED_SPREAD = 0x9E3779B9u;

// A number in [0, 1) of a texel, a sample (its index over the whole reference: group and place in it), a dimension and the
// run's seed: every texel's sequence its own (G3 checks that neighbours share no noise).
float RefRandom(uint2 texel, uint sample_index, uint dimension) {
  const uint4 hashed = Pcg4d(uint4(texel, sample_index, dimension ^ (ref_e * REF_SEED_SPREAD)));
  return (float)(hashed.x >> 8) * (1.f / 16777216.f);
}

// Shirley and Chiu 1997's concentric map of the unit square onto the unit disk.
float2 RefConcentricDisk(float2 u) {
  const float2 offset = 2.f * u - 1.f;
  if (all(offset == 0.f)) return 0.f;
  if (abs(offset.x) > abs(offset.y)) {
    const float angle = (REF_PI / 4.f) * (offset.y / offset.x);
    return offset.x * float2(cos(angle), sin(angle));
  }
  const float angle = (REF_PI / 2.f) - (REF_PI / 4.f) * (offset.x / offset.y);
  return offset.y * float2(cos(angle), sin(angle));
}

// Duff et al. 2017 ("Building an Orthonormal Basis, Revisited"): two tangents of a unit `normal`.
void RefBasis(float3 normal, out float3 tangent, out float3 bitangent) {
  const float sign = (normal.z >= 0.f) ? 1.f : -1.f;
  const float a = -1.f / (sign + normal.z);
  const float b = normal.x * normal.y * a;
  tangent = float3(1.f + sign * normal.x * normal.x * a, sign * b, -sign * normal.x);
  bitangent = float3(b, sign + normal.y * normal.y * a, -normal.y);
}

// A cosine-weighted direction around `normal` (Malley's method over the concentric disk); its density is n.w / pi.
float3 RefCosineDirection(float3 normal, float2 u) {
  const float2 disk = RefConcentricDisk(u);
  float3 tangent;
  float3 bitangent;
  RefBasis(normal, tangent, bitangent);
  if (RefBreak() == REF_BREAK_UNIFORM) {
    const float sine = sqrt(max(1.f - u.x * u.x, 0.f));
    return normalize(tangent * (sine * cos(6.28318531f * u.y)) + bitangent * (sine * sin(6.28318531f * u.y)) + normal * u.x);
  }
  return normalize(tangent * disk.x + bitangent * disk.y + normal * sqrt(max(1.f - dot(disk, disk), 0.f)));
}

// src: Burley 2020 ("Practical Hash-based Owen Scrambling", JCGT 9(4); its nested_uniform_scramble with Laine and
// Karras' hash, the paper's constants): `value`'s bits reversed through a hash whose every output bit depends only on
// the bits below it and the seed, reversed back: each bit flipped by a function of the bits above it, a nested
// scramble. The Laine-Karras hash makes it an approximation of Owen's uniform scramble: every point stays exactly
// uniform over the seeds (x + seed is uniform, each xor-multiply a bijection), only the flips' independence is
// approximate (a replicate's variance).
uint RefOwenScramble(uint value, uint seed) {
  uint bits = reversebits(value) + seed;
  bits ^= bits * 0x6c50b47cu;
  bits ^= bits * 0xb82f1e52u;
  bits ^= bits * 0xc7afe638u;
  bits ^= bits * 0x8d22f6e6u;
  return reversebits(bits);
}

// The `index`th point of a group's samples (R-1017). src: Burley 2020's shuffled_scrambled_sobol2d: Sobol's first two
// dimensions (van der Corput and the x + 1 polynomial's, a (0,2)-sequence in base 2), the index shuffled by seeds.x, each
// dimension scrambled by seeds.y / .z. Every aligned 2^m samples of a group are a (0,m,2)-net, each point uniform, each
// texel and group its own seeds (groups stay independent replicates).
// ours: the seeds are three Pcg4d lanes of one hash (the caller's), not the paper's hash_combine(seed, dimension).
// ours: dimension 1's direction numbers by the recurrence v_k = v_(k-1) ^ (v_(k-1) >> 1) from 0x80000000 (0x80000000,
// 0xC0000000, 0xA0000000, 0xF0000000, ...: Sobol 1967's second dimension, the Pascal matrix mod 2; Joe and Kuo 2008's
// table, m_1 = 1 for x + 1), not a table.
float2 RefSobol(uint index, uint3 seeds) {
  const uint shuffled = RefOwenScramble(index, seeds.x);
  uint sobol_y = 0u;
  uint direction_number = 0x80000000u;
  for (uint bits = shuffled; bits != 0u; bits >>= 1u) {
    if ((bits & 1u) != 0u) sobol_y ^= direction_number;
    direction_number ^= direction_number >> 1u;
  }
  const uint2 scrambled = uint2(RefOwenScramble(reversebits(shuffled), seeds.y), RefOwenScramble(sobol_y, seeds.z));
  return float2(scrambled >> 8u) * (1.f / 16777216.f);
}

// (cos, sin) of 2 pi t, t in [0, 1), without DXIL's Sin / Cos (maximum absolute error 0.0008 from -100 pi to 100 pi,
// DXIL.rst "Cos" / "Sin"): the quarter turn taken in turns (4 t and its distance to the nearest integer are exact in
// float32), then Taylor polynomials on |x| <= pi / 4 (truncation below 2e-9).
// ours (R-2164, R-2202): no SDK or paper gives a sampler this form; Heitz 2018 takes cos / sin of 2 pi U2. At alpha 0.0131
// the draws whose l falls below the horizon sit at the stretched hemisphere's rim (1 - r^2 ~ 1.5e-3), where the GPU's
// Sin / Cos lost ~0.06 % of them: R-E's pooled mean(E_hat - E) +2.1e-7 at 8 x 4096 draws, +6.5e-8 with this form (the
// 24-bit u and float32 left; S\coord_1218\refrl_e1_diag\diag_1218.md).
float2 RefCosSinTurns(float t) {
  const float quarter = round(4.f * t);
  const float x = (4.f * t - quarter) * (0.5f * REF_PI);
  const float x2 = x * x;
  const float s = x * (1.f + x2 * (-1.f / 6.f + x2 * (1.f / 120.f + x2 * (-1.f / 5040.f + x2 * (1.f / 362880.f)))));
  const float c = 1.f + x2 * (-0.5f + x2 * (1.f / 24.f + x2 * (-1.f / 720.f + x2 * (1.f / 40320.f + x2 * (-1.f / 3628800.f)))));
  const uint turn = uint(quarter) & 3u;
  return (turn == 0u) ? float2(c, s) : (turn == 1u) ? float2(-s, c) : (turn == 2u) ? float2(-c, -s) : float2(s, -c);
}

// Heitz 2018 ("Sampling the GGX Distribution of Visible Normals"): a microfacet normal of width `alpha` seen from `view`
// (local frame, z the surface normal); the disk's angle 2 pi u.y through RefCosSinTurns.
float3 RefVisibleNormal(float3 view, float alpha, float2 u) {
  const float3 stretched = normalize(float3(alpha * view.x, alpha * view.y, view.z));
  const float length_squared = stretched.x * stretched.x + stretched.y * stretched.y;
  const float3 first = (length_squared > 0.f) ? float3(-stretched.y, stretched.x, 0.f) * rsqrt(length_squared) : float3(1.f, 0.f, 0.f);
  const float3 second = cross(stretched, first);
  const float radius = sqrt(u.x);
  const float2 turn = RefCosSinTurns(u.y);
  const float along_first = radius * turn.x;
  const float blend = 0.5f * (1.f + stretched.z);
  const float along_second = (1.f - blend) * sqrt(max(1.f - along_first * along_first, 0.f)) + blend * radius * turn.y;
  const float3 hemisphere = along_first * first + along_second * second
                            + sqrt(max(1.f - along_first * along_first - along_second * along_second, 0.f)) * stretched;
  return normalize(float3(alpha * hemisphere.x, alpha * hemisphere.y, max(hemisphere.z, 0.f)));
}

// Smith's Lambda for GGX of width `alpha` at a direction of cosine `cosine` to the normal.
float RefSmithLambda(float cosine, float alpha) {
  const float c2 = max(cosine * cosine, 1e-12f);
  return 0.5f * (-1.f + sqrt(1.f + alpha * alpha * (1.f - c2) / c2));
}

// A visible-normal sample's weight: Smith's height-correlated G2 over the view's G1 (0 below the horizon).
float RefVisibleNormalWeight(float view_cosine, float light_cosine, float alpha) {
  if (light_cosine <= 0.f || view_cosine <= 0.f) return 0.f;
  const float lambda_view = RefSmithLambda(view_cosine, alpha);
  return (1.f + lambda_view) / (1.f + lambda_view + RefSmithLambda(light_cosine, alpha));
}

// Waechter and Binder 2019 ("A Fast and Robust Method for Avoiding Self-Intersection", Ray Tracing Gems ch. 6): a point off
// a surface along its normal by a few units in the last place (a fixed step near the origin).
float3 RefOffset(float3 position, float3 normal) {
  const int3 steps = int3(256.f * normal);
  const float3 stepped = asfloat(asint(position) + select(position < 0.f, -steps, steps));
  return select(abs(position) < (1.f / 32.f), position + (1.f / 65536.f) * normal, stepped);
}

// 128 m: 4 ulps of it (6.1e-5 m) clear the self-intersection-avoidance sample's RTX bound for the harness's 120 m
// ground (c0 |v0| + c1 x extent: 3.6e-6 + 4.3e-5 m).
static const float REF_ERROR_SCALE = 128.f;

// A shadow ray's step off a particle's point at `position` (RefParticleLight): src: RTXPT PathTracerHelpers.hlsli
// ComputeRayOrigin, 4 fp32 ulps of the error scale max(|position|, the triangle's extent)
// (PathTracerSurfaceBridgeDonut.hlsli:306-308); its 4 ulps are at least NVIDIA's bound ("Solving Self-Intersection
// Artifacts in DirectX Raytracing": c0 |v0| + c1 x extent, at most 2 ulps of max(|v0|, extent)) for barycentric hit
// points, which RTXPT, NVIDIA and Falcor all assume. ours (u1o_, R-593): REF_ERROR_SCALE stands in for the extent (the
// helper binds no vertex positions).
// `ray_t` (R-781, thc3_1208): the t of the ray whose origin + direction x t gave `position` (0: no ray). The scale is
// |position| + 2 t: src: Wachter & Binder (Ray Tracing Gems ch. 6): a hit point from the ray equation errs with its
// distance t (barycentric points do not); pbrt-v4 (Managing Rounding Error): o + t d rounds within ~eps (|o| + t |d|),
// |o| <= |position| + t. ours: the 2 t (that bound plus t's own error, relative to the vertices taken to the ray's
// origin, ~t, in the watertight test), RTXPT's 4 ulps kept; below 128 m the step is unchanged (every harness scene).
float RefErrorStep(float3 position, float ray_t) {
  return max(length(eye.xyz) + max(abs(position.x), max(abs(position.y), abs(position.z))) + 2.f * ray_t, REF_ERROR_SCALE) * (4.f / 8388608.f);
}

// The reference's path starts (REF_PATHS): every path vertex, its pass-through and the re-hit primary
// (rt_reference.cs_6_5.hlsl) start at rt_scene.hlsli's LeavingOrigin, NVIDIA's start as the helper's paths (R-1941, ATN
// 12-16; before it RefErrorStep's step plus R-593's back step along the incoming ray: R-759, R-781), and so do a path
// vertex's sun and light rays (RefEmitted, RefRouteIncoming: R-1963, RTXPT 1.9.0's NEE start,
// PathTracer/PathTracerNEE.hlsli:173-188; before it RefOffset); since R-1974 each from RefNearest's RTXPT point (posW, its
// error scale and face normal: rt_scene.hlsli HitSurfacePoint). REF_REFLECT's start keeps RefOffset (W&B): at harness
// scale none lost a hit (K4 lout, reference_mode.hpp:91-94); the reflections' first ray is its own row (R-933). A step
// along the hit surface's normal alone leaves a start at a junction as near the
// other surface as the hit was: R-759's J1 census (gc_1204, box furnace at 4K) counted 122 inside hits of the harness's
// 120 m ground at the walls' feet with a normal-only W&B step; in game snapshots walls on large terrain triangles make
// such junction inside hits (counted, lit two-sided unless REF_INSIDE_DARK): aux.w there is not only the mirrored /
// single-sided share. R-781's lab stems (never build.ps1's; built with RENODX_TW_CONTROL_DEFINES as REF_CAP_CENSUS):
// CONTROL_REF_GAP_OFFSET (a coverage gap's start is RefOffset's), CONTROL_REF_VERTEX_OFFSET (every path vertex starts at
// RefOffset, RefIncoming), and REF_GAP_CENSUS (rt_reference.cs_6_5.hlsl: ref_aux's lanes become whether the segment
// toward the camera, at most GRASS_AMBIENT_RANGE, from x this start, y RefOffset's, z 1 cm past the surface along the
// view ray (the must-fail control), meets GRASS_STILL or a solid, w z against every instance but the smoke). The camera
// saw that point, so a start whose segment is blocked sits behind what the first ray's grass test meets (ours).

// Whether an opaque or alpha-passing surface among `instances` lies along a ray within `range`: every candidate
// alpha-tested, no cap but REF_MAX_CANDIDATES (past it blocked and counted in `overflow`). Its queries and the ones below
// are SCENE_QUERY's: in the DXR 1.2 build (rt_reference_*_omm) on the micromapped TLAS the micromaps' known states answer
// before any alpha test, as for the helper's rays (without the flag such a query is undefined, X18).
bool RefBlocked(float3 origin, float3 direction, float range, uint instances, inout uint overflow) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH) query;
  query.TraceRayInline(scene, CardRayFlags(), instances, ray);
  uint candidates = 0u;
  while (query.Proceed()) {
    CARD_CANDIDATE(query)
    if (++candidates > REF_MAX_CANDIDATES) {
      ++overflow;
      query.CommitNonOpaqueTriangleHit();
    } else if (CANDIDATE_PASSES(query)) {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  return query.CommittedStatus() != COMMITTED_NOTHING;
}

// The transmittance toward the sun along a ray: 0 at an opaque or alpha-passing solid or a leaf, x ThinFilter a sheet's hit
// with Coloured Shadows (else it blocks; its colour left out: a share), every one met counted (no cap but
// REF_MAX_CANDIDATES); the smoke's TLAS's sun-only cards and sprites block where their alpha test passes. Opaque solids
// commit themselves; a layer beyond the final opaque hit would count but its product is multiplied by 0 then.
float RefSunTransmittance(float3 origin, float3 direction, float range, uint instances, inout uint overflow) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, instances, ray);
  float transmittance = 1.f;
  uint candidates = 0u;
  while (query.Proceed()) {
    if (++candidates > REF_MAX_CANDIDATES) {
      ++overflow;
      query.CommitNonOpaqueTriangleHit();
      query.Abort();
      break;
    }
    const uint record_index = query.CandidateInstanceID() + query.CandidateGeometryIndex();
    if (!CANDIDATE_PASSES(query)) continue;
    const uint record_flags = records[record_index].z >> 16;
    if ((flags & CLOTH_LIGHT) != 0u && ClothAt(record_index, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics())) {
      transmittance *= ThinFilter(record_flags, 1.f).x;
    } else {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return 0.f;
  if ((flags & SMOKE_MET) == 0u) return transmittance;
  // Not SMOKE_QUERY: SMOKE_MET is the frozen trace's word, and the paths' request may have bound the main scene here (rt_d3d12.hpp ROOT_SMOKE).
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) cards;
  cards.TraceRayInline(smoke_scene, RAY_FLAG_NONE, SUN_CARDS, ray);
  while (cards.Proceed()) {
    const uint record_index = cards.CandidateInstanceID() + cards.CandidateGeometryIndex();
    if (!OfStartCard(record_index, cards.CandidatePrimitiveIndex())
        && SunCardPasses(record_index, cards.CandidatePrimitiveIndex(), cards.CandidateTriangleBarycentrics(),
                         cards.CandidateInstanceContributionToHitGroupIndex())) {
      cards.CommitNonOpaqueTriangleHit();
    }
  }
  return (cards.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 0.f : transmittance;
}

// The nearest surface along a ray among `instances`, every candidate alpha-tested (no cap but REF_MAX_CANDIDATES): its
// distance (false: none), its record and normal facing back along the ray (the record's pool normal: the shared scene), and
// whether it is `inside`: a solid's back face. src: reference_suite.md 1.1 "Back faces" (I6): a solid record's (no
// RECORD_MASKED or RECORD_THIN: leaves, cut-outs and sheets are two-sided) back face is the inside of a closed solid, no
// light (with REF_INSIDE_DARK), counted; the helper's HitSurfacePoint turns every back face toward the ray, so the reference
// must see them (fa9 B1). Facing: src: D3D12 Raytracing spec, D3D12_RAYTRACING_INSTANCE_FLAGS (front = clockwise seen from the ray in
// object space, unchanged by the instance's transform; the helper sets no FRONT_COUNTERCLOCKWISE) via
// CommittedTriangleFrontFace, not the pool normal's sign.
#if defined(REF_CAP_CENSUS)
// REF_CAP_CENSUS (u0a1_, unified_pt.md A00.7, CAP-U0c; a lab stem, never in build.ps1: built with
// RENODX_TW_CONTROL_DEFINES as X08's stems, rt_path.hlsli:143-146): RefNearest's rays a texel that the helper's
// TRACE_SURFACE_TESTED cap (until 12-29) would leak, written to ref_aux's z and w in place of the cut paths and the inside / above counts.
// z: rays with more than 64 candidates and nothing committed among the first 64 (the
// helper's cap until 12-29 ended such a ray with nothing: a miss); w: the same past 256 (its far cap at TRACE_NEAREST_REACHING).
// ours: "committed" counts an opaque hit met before the cap too (the helper's Abort kept it). The reference's rays are not
// the helper's: a census of the scene. Per-thread statics (HLSL static globals: one copy a thread).
static const uint REF_CAP_NEAR = 64u;
static const uint REF_CAP_FAR = 256u;
static uint ref_cap_near_leaks = 0u;
static uint ref_cap_far_leaks = 0u;
#endif

#if defined(REF_GRASS_HITS)
static uint ref_met_instance = 0u;  // the instance RefNearest's last hit lies on
#endif

#if defined(RT_HIT_MATERIALS)
// What READ_HIT_MATERIAL asks of RefNearest's last hit.
struct RefMet {
  uint card;         // HIT_CARD's: the flat soldier's, whose hit has no triangle
  uint instance_id;  // its record: the geometry's index is in it
  uint instance_index;
  uint primitive_index;
  float2 barycentrics;
  float3x4 object_to_world;
  float ray_length;
  uint CommittedInstanceID() { return instance_id; }
  uint CommittedInstanceIndex() { return instance_index; }
  uint CommittedGeometryIndex() { return 0u; }
  uint CommittedPrimitiveIndex() { return primitive_index; }
  float2 CommittedTriangleBarycentrics() { return barycentrics; }
  float3x4 CommittedObjectToWorld3x4() { return object_to_world; }
  float CommittedRayT() { return ray_length; }
};
static RefMet ref_met = (RefMet)0;
#endif

// The flat soldier RefNearest's last hit lies on (rt_scene.hlsli, NO_CARD: none): the rays that leave the hit pass over his card.
static uint ref_met_card = NO_CARD;
// Its record's flags at that point (rt_scene.hlsli FlagsAt).
static uint ref_met_flags = 0u;

bool RefNearest(float3 origin, float3 direction, float range, uint instances, out float hit_distance, out uint record_index, out float3 hit_normal,
                out SurfacePoint surface_point, out bool inside, inout uint overflow) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_NONE) query;
  query.TraceRayInline(scene, CardRayFlags(), instances, ray);
  uint candidates = 0u;
  while (query.Proceed()) {
    CARD_CANDIDATE(query)
    if (++candidates > REF_MAX_CANDIDATES) {
      ++overflow;
      query.Abort();
      break;
    }
#if defined(REF_CAP_CENSUS)
    if ((candidates == REF_CAP_NEAR + 1u || candidates == REF_CAP_FAR + 1u) && query.CommittedStatus() == COMMITTED_NOTHING) {
      if (candidates == REF_CAP_NEAR + 1u) {
        ++ref_cap_near_leaks;
      } else {
        ++ref_cap_far_leaks;
      }
    }
#endif
    if (CANDIDATE_PASSES(query)) query.CommitNonOpaqueTriangleHit();
  }
  hit_distance = 0.f;
  record_index = 0u;
  hit_normal = 0.f;
  surface_point = (SurfacePoint)0;
  inside = false;
  ref_met_card = NO_CARD;
  ref_met_flags = 0u;
  if (query.CommittedStatus() == COMMITTED_NOTHING) return false;
  hit_distance = query.CommittedRayT();
  record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
#if defined(REF_GRASS_HITS)
  ref_met_instance = query.CommittedInstanceIndex();
#endif
  // RTXPT's point, start and face normal at the hit, as the helper's paths (R-1974, R-2365, rt_scene.hlsli HitSurfacePoint).
  if (query.CommittedStatus() == COMMITTED_PROCEDURAL_PRIMITIVE_HIT) {
    ref_met_card = CardName(record_index, query.CommittedInstanceContributionToHitGroupIndex());
    ref_met_flags = records[record_index].z >> 16;
    float2 card_at;
    float card_t;
    uint card_picture;
    CardMet(query.CommittedObjectToWorld3x4(), CornerWord(ref_met_card + CARD_TURN), query.WorldRayDirection(), query.CommittedObjectRayOrigin(),
            query.CommittedObjectRayDirection(), 0.f, 0.f, card_at, card_t, card_picture);
    surface_point = HitSurfacePoint(record_index, 0u, card_at, query.CommittedObjectToWorld3x4(), direction, ref_met_card);
    hit_normal = surface_point.face_normal;
#if defined(RT_HIT_MATERIALS)
    ref_met.card = ref_met_card;
    ref_met.instance_id = record_index;
    ref_met.instance_index = query.CommittedInstanceIndex();
    ref_met.primitive_index = 0u;
    ref_met.barycentrics = card_at;
    ref_met.object_to_world = query.CommittedObjectToWorld3x4();
    ref_met.ray_length = hit_distance;
#endif
    return true;  // seen from its front always
  }
  surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(),
                                  direction);
  hit_normal = surface_point.face_normal;
  ref_met_flags = COMMITTED_FLAGS(query);
#if defined(RT_HIT_MATERIALS)
  ref_met.card = NO_CARD;
  ref_met.instance_id = record_index;
  ref_met.instance_index = query.CommittedInstanceIndex();
  ref_met.primitive_index = query.CommittedPrimitiveIndex();
  ref_met.barycentrics = query.CommittedTriangleBarycentrics();
  ref_met.object_to_world = query.CommittedObjectToWorld3x4();
  ref_met.ray_length = hit_distance;
#endif
  inside = !query.CommittedTriangleFrontFace() && ((records[record_index].z >> 16) & (RECORD_MASKED | RECORD_THIN | RECORD_WATER)) == 0u && !IsRope(record_index);  // water is an open sheet
  return true;
}

#if defined(REF_GRASS_HITS)
// REF_GRASS_HITS (R-2509; a lab stem as REF_CAP_CENSUS, built with RENODX_TW_CONTROL_DEFINES): how often each kind of the
// reference's rays meets grass, and a still copy of a swaying blade. ref_aux keeps its lanes. RefRouteIncoming's rays are not counted.
static const uint REF_RAY_CAMERA = 0u;            // RefPrimary's
static const uint REF_RAY_FIRST_PATH = 1u;        // RefIncoming's first (REF_REFLECT: REF_RAY_FIRST_REFLECTION's again, not counted)
static const uint REF_RAY_LATER_PATH = 2u;
static const uint REF_RAY_SUN = 3u;
static const uint REF_RAY_LIGHT = 4u;
static const uint REF_RAY_FIRST_REFLECTION = 5u;
static const uint REF_RAY_SKY_CONTACT = 6u;
static const uint REF_RAY_KINDS = 7u;
static uint3 ref_grass_hits[REF_RAY_KINDS] = {uint3(0u, 0u, 0u), uint3(0u, 0u, 0u), uint3(0u, 0u, 0u), uint3(0u, 0u, 0u),
                                              uint3(0u, 0u, 0u), uint3(0u, 0u, 0u), uint3(0u, 0u, 0u)};
static uint ref_off_place = 0u;  // RefPrimary's hit lies off by more than 2 cm and the recorded place's own error: counted beside REF_OFF_PIXEL, no judge asks it

// RefNearest's last hit (`met` at `hit_distance`): on grass where the same ray among the grass alone, to 1 mm past it, ends on the
// same instance; on a still copy where it does among those. [OURS, for the brief's same record: a mesh's instances share their
// record, and at its root a swaying blade lies within that millimetre of its still copy.]
void RefCountNearest(uint kind, float3 origin, float3 direction, bool met, float hit_distance) {
  ref_grass_hits[kind].x += 1u;
  if (!met) return;
  const uint met_instance = ref_met_instance;
  const uint met_card = ref_met_card;
  const uint sets[2] = {GRASS, GRASS_STILL_COPIES};
  [unroll]
  for (uint set = 0u; set < 2u; ++set) {
    float set_distance;
    uint set_record;
    float3 set_normal;
    SurfacePoint set_point;
    bool set_inside;
    uint set_overflow = 0u;
    const bool same = RefNearest(origin, direction, hit_distance + 1e-3f, sets[set], set_distance, set_record, set_normal, set_point, set_inside, set_overflow)
                      && ref_met_instance == met_instance;
    ref_grass_hits[kind][set + 1u] += same ? 1u : 0u;
  }
  ref_met_card = met_card;
}

// A ray that asks only whether something among `instances` is in its way (`sun`: with the light through leaves): grass blocks it
// where nothing would without the grass, a still copy where nothing would without those.
void RefCountBlocked(uint kind, float3 origin, float3 direction, float range, uint instances, bool blocked, bool sun) {
  ref_grass_hits[kind].x += 1u;
  if (!blocked) return;
  const uint without[2] = {instances & SOLID_THINGS, instances & ~GRASS_STILL_COPIES};
  [unroll]
  for (uint set = 0u; set < 2u; ++set) {
    if (without[set] == instances) continue;
    uint set_overflow = 0u;
    const bool open = sun ? RefSunTransmittance(origin, direction, range, without[set], set_overflow) > 0.f
                          : !RefBlocked(origin, direction, range, without[set], set_overflow);
    ref_grass_hits[kind][set + 1u] += open ? 1u : 0u;
  }
}

// A 64-bit count of ref_state's (low, high).
void RefAddState(uint word, uint value) {
  uint before;
  InterlockedAdd(ref_state[word], value, before);
  if (before + value < before) InterlockedAdd(ref_state[word + 1u], 1u);
}
#endif

static float ref_seen_share = 0.f;  // of the light that goes through the surface RefPrimary met (REF_SHEET_SEEN): cloth's and sails', else 0

// A texel's primary surface as the reference sees it: the camera's ray toward its frozen position, to half a metre (or 8 depth steps) past it,
// against the solids (the G-buffer's surface; with a mask of the run's own the grass too): its exact point and geometric normal facing the camera (false: nothing
// there within the half metre, or 8 depth steps, either side, a coverage gap: the position and its depth normal then); `inside`: RefNearest's.
// Returned: 0 that gap, 1 a surface, 2 one more than REF_OFF_PIXEL of the distance before or behind what the pixel shows (with grass in
// the ray a blade the game faded or cut out there), told apart with a mask given by name or REF_GRASS_HITS: a judge leaves such pixels out.
// `surface_point`: RefNearest's (R-1974); in a gap the position with max |p| and the depth normal (RTXPT's overload for a
// point without a triangle, PathTracerHelpers.hlsli:34-38). `masked`: the met surface is a cut-out's (RECORD_MASKED).
// [NV: the camera's ray against what the raster drew is right within 0.1 % of the distance: vk_lod_clusters
// render_pathtrace_raygen.glsl:499 (--hybridmatchcheck).] A fixed length will not do: a place from the 24-bit depth is itself 2 cm off
// at 156 m on Attila's maps and 23 cm at 1000 m (one depth step and the rounding of the game's clip z), under 0.1 % up to 7 km.
#if defined(MUTANT_REF_OFF_PIXEL)  // tests only (test/tw_rt_reference): another limit
static const float REF_OFF_PIXEL = MUTANT_REF_OFF_PIXEL;
#else
static const float REF_OFF_PIXEL = 1e-3f;
#endif
uint RefPrimary(uint2 pixel, float4 position, out float3 surface, out float3 normal, out SurfacePoint surface_point, out bool inside, out bool masked,
                inout uint overflow) {
  const float3 camera = Camera();
  const float3 to_surface = position.xyz - camera;
  const float3 direction = to_surface / max(length(to_surface), 1e-6f);
  // Drawn ground: round the traced ground the camera's ray meets (TracedGroundPlace), metres behind the drawn one at a flat view.
  const float4 start_place = TracedGroundPlace(position, camera);
  const float distance_to = (start_place.w < 0.f) ? distance(start_place.xyz, camera) : length(to_surface);
  float hit_distance;
  uint record_index;
  float3 hit_normal;
  // The camera's ray meets the drawn surface first, so a longer look before and behind the stored place finds the same one. That place lies
  // some steps of the 24-bit depth off (t^2 / 2^24 at Attila's near plane of 1 m; night1's far water 2.7 behind its plane, 99 % within 5.2).
  const float window = max(0.5f, distance_to * distance_to * (8.f / 16777216.f));
  const float before = min(distance_to, window);
  const uint instances = RefInstances((RefMask() == REF_MASK_NO_GRASS) ? GRASS_ONCE : SOLID_THINGS) & ~CARDS;
  const bool met = RefNearest(camera + direction * (distance_to - before), direction, before + window, instances, hit_distance, record_index,
                              hit_normal, surface_point, inside, overflow);
#if defined(REF_GRASS_HITS)
  RefCountNearest(REF_RAY_CAMERA, camera + direction * (distance_to - before), direction, met, hit_distance);
#endif
  surface = position.xyz;
  normal = SurfaceNormal(int2(pixel), position);
  masked = met && ((records[record_index].z >> 16) & RECORD_MASKED) != 0u;
  if (!met) {
    surface_point.position = surface;
    surface_point.error_scale = length(eye.xyz) + max(abs(surface.x), max(abs(surface.y), abs(surface.z)));
    surface_point.face_normal = normal;
    return 0u;
  }
  surface = camera + direction * (distance_to - before + hit_distance);
  normal = hit_normal;
#if defined(CONTROL_STRANDS_ARE_SHEETS)
  // tests only: by the pixel's mark, as SeenSheet. A recording from before the ships' sails were thin has no RECORD_THIN on them.
  const bool sheet = (path_flags & PATH_GUIDES) != 0u && NrdMaterialId(guide_normals[pixel].a) == 2.f;
#else
  // A flag with an alpha test is masked, and blocks as a solid where it stands (RECORD_GRASS).
  const bool sheet = (ref_met_flags & RECORD_THIN) != 0u && (ref_met_flags & (RECORD_MASKED | RECORD_GRASS)) != RECORD_MASKED;
#endif
  if ((ref_word & REF_SHEET_SEEN) != 0u && sheet) ref_seen_share = THIN_TRANSMITTANCE;
#if defined(REF_GRASS_HITS)
  // How far off the recorded place itself can be along the ray (rt_start_place.hlsli TracedGroundPlace's depth_error: the depth's steps and
  // what float32 loses): over 2 cm from about 75 m (the low cameras) or 110 m on. Drawn ground's start is on the traced ground already.
  const float place_error = (start_place.w < 0.f)
                                ? 0.f
                                : DepthPlaceError(position.w) + (2.f * (length(eye.xyz) + length(camera)) + position.w) * (1.f / 8388608.f) * position.w / NearPlane();
  ref_off_place = (abs(hit_distance - before) > max(0.02f, place_error)) ? 1u : 0u;
#else
  if (RefMask() == REF_MASK_UNSET) return 1u;
#endif
  return (abs(hit_distance - before) > REF_OFF_PIXEL * distance_to) ? 2u : 1u;
}

// The cosine mean of the game's ambient cube over the hemisphere around `normal`: AmbientCube is each face's colour by the
// direction's squared component on that face's side, and under cosine-weighted directions E[d_a^2] = (1 + n_a^2) / 4 and
// E[d_a |d_a|] = n_a / 2, so a+ weighs their half sum and a- their half difference.
float3 RefCubeCosineMean(float3 normal) {
  const float3 square_mean = (1.f + normal * normal) * 0.25f;
  const float3 signed_mean = normal * 0.5f;
  const float3 positive = 0.5f * (square_mean + signed_mean);
  const float3 negative = 0.5f * (square_mean - signed_mean);
  return sun[uint2(3, 0)].rgb * positive.x + sun[uint2(4, 0)].rgb * negative.x + sun[uint2(5, 0)].rgb * positive.y + sun[uint2(6, 0)].rgb * negative.y
         + sun[uint2(7, 0)].rgb * positive.z + sun[uint2(8, 0)].rgb * negative.z;
}

// The sky's light along `direction` seen from a surface facing `normal`, as the game gives it (`full`): the cube by the
// direction, scaled so the surface's open sky is OpenSky(normal) (the game's ambient there; no learned value); the learned
// shade where the game gave no cube.
float3 RefSky(float3 direction, float3 normal) {
  if (sun[uint2(3, 0)].w == 0.f) return light_kept[0].rgb;
  if (RefBreak() == REF_BREAK_NOCAL) return AmbientCube(direction);
  if (env_fit[0].form != 0u) return EnvEval(direction, 0.f) * EnvReceiver(normal, OpenSky(normal));
  return AmbientCube(direction) * OpenSky(normal) / max(RefCubeCosineMean(normal), 1e-6f);
}

// The game's sun light (`full`: the sun texture's texel 2 where the addon wrote it, else the learned one).
float3 RefSunLight() {
  const float4 given = sun[uint2(SUN_LIGHT_TEXEL, 0)];
  return (given.w != 0.f) ? given.rgb : light_kept[1].rgb;
}

// The direction to one point of the sun's disk (radius sun_cone, by `u`; 0 without a sun): the surface's angle and the ray both take it.
// [NV: RTXPT IntroHitLighting.hlsli:84-112.] The angle to the disk's middle read up to 13 % too dark inside half shadows at 3 degrees (R-2985).
float3 RefSunPoint(float2 u) {
  const float4 toward_sun = sun[uint2(0, 0)];
#if MUTANT_REF_SURFACE_LIGHT != 1  // tests only (test/tw_rt_reference): a sky without a sun still aims
  if (toward_sun.w == 0.f) return 0.f;
#endif
  float3 tangent;
  float3 bitangent;
  RefBasis(toward_sun.xyz, tangent, bitangent);
  const float2 disk = RefConcentricDisk(u) * (sun_cone * ((RefBreak() == REF_BREAK_CONE2) ? 2.f : 1.f));
  return normalize(toward_sun.xyz + tangent * disk.x + bitangent * disk.y);
}

// The visibility of the sun's point in `direction` (RefSunPoint) from a surface, through RefSunTransmittance. With a mask
// given by name: from the surface the screen shows each blade once, as the player's sun shadows; from a path's hit (`path_hit`)
// the path's own rays, a leaf blocks. [NV: RTXPT's shadow ray at a hit, one mask, alpha tests only (PathTracerBridgeDonut.hlsli:119-142);
// the helper's paths the same, rt_path.hlsli SunReaches.] Without a name: every blade and its still copy too, as before.
float RefSunVisibility(float3 surface, float3 normal, float3 direction, bool path_hit, inout uint overflow) {
  if (dot(normal, direction) <= 0.f) return 0.f;
  const bool as_path = path_hit && RefMask() != REF_MASK_UNSET;
#if defined(MUTANT_REF_HIT_SUN)  // tests only (test/tw_rt_reference): the path hit's sun ray meets every blade and its still copy
  const uint path_instances = MUTANT_REF_HIT_SUN;
#else
  const uint path_instances = RefInstances(SOLID_THINGS);
#endif
  const uint instances = as_path ? path_instances : RefInstances((RefMask() == REF_MASK_NO_GRASS) ? GRASS_ONCE : (ALL_INSTANCES & ~SMOKE));
  const float range = RefFarRange();
  float transmittance;
  if (as_path) {
    transmittance = RefBlocked(surface, direction, range, instances, overflow) ? 0.f : 1.f;
  } else {
    transmittance = RefSunTransmittance(surface, direction, range, instances, overflow);
  }
#if defined(REF_GRASS_HITS)
  RefCountBlocked(REF_RAY_SUN, surface, direction, range, instances, transmittance <= 0.f, !as_path);
#endif
  return transmittance;
}

// Whether the ray from `origin` toward local light `index` (its centre `direction` at `light_distance`) reaches it,
// ending at VisibilityReach; leaves block, grass (REF_MASK_NO_GRASS) and smoke pass. With `on_disk`, REF_LIGHT_DISK and a light_size,
// toward one point of the light's disk instead (RefConcentricDisk: uniform by area; `u` turned by the light's index along
// the R2 sequence so two lights' points are not the same draw; ours: each light's marginal stays uniform). Off the disk
// the ray is cf893e33a's centre ray, the same expressions (u0a1b_, ku0a_ SHOULD: no-disk runs bit-exact as before).
// That point: `direction` and `light_distance`, the centre's, become its own.
void RefDiskPoint(bool on_disk, uint index, float2 u, inout float3 direction, inout float light_distance) {
  if (on_disk && (ref_word & REF_LIGHT_DISK) != 0u && light_size > 0.f) {
    float3 tangent;
    float3 bitangent;
    RefBasis(direction, tangent, bitangent);
    const float2 disk = RefConcentricDisk(frac(u + float2(0.7548777f, 0.5698403f) * (float)index)) * light_size;
    float3 toward = direction * light_distance;
    toward += tangent * disk.x + bitangent * disk.y;
    light_distance = length(toward);
    direction = toward / light_distance;
  }
}
bool RefLightReaches(uint index, float3 origin, float3 direction, float light_distance, bool on_disk, float2 u, inout uint overflow) {
  RefDiskPoint(on_disk, index, u, direction, light_distance);
  const float range = VisibilityReach(light_distance, REUSE_RAY_OFFSET);
  const uint instances = RefInstances(SOLID_THINGS);
  const bool blocked = RefBlocked(origin, direction, range, instances, overflow);
#if defined(REF_GRASS_HITS)
  RefCountBlocked(REF_RAY_LIGHT, origin, direction, range, instances, blocked, false);
#endif
  return !blocked;
}

#include "./rt_light_point.hlsli"
// Whether local light `index` (as RefArriving's) is a real torch.
bool RefReal(bool whole, uint index) {
#if defined(PATH_REGIR)
  if (whole) return (ListedLightOf(index, false).kind & TORCH_REAL) != 0u;
#endif
  return LightReal(index);
}

// RefReal, and for a real torch `light_point` is the point of its sphere that its light and
// its ray both take, drawn as RefLightReaches draws a disk's, seen from `surface`; else its centre.
bool RefRealPoint(bool whole, uint index, float3 surface, float2 u, out float3 light_point) {
  const bool real = RefReal(whole, index);
#if defined(PATH_REGIR)
  light_point = whole ? ListedLightOf(index, false).place.xyz : lights[index].xyz;
#else
  light_point = lights[index].xyz;
#endif
  float chance;
  if (real) light_point = LightPoint(surface, light_point, light_size, frac(u + float2(0.7548777f, 0.5698403f) * (float)index), true, chance);
  return real;
}

// Local light `index` for the sums below: of the whole list (`whole`, the PATH_REGIR builds'), else of b4's; the second form's
// is a real torch's from `light_point` (RefRealPoint).
float3 RefArriving(bool whole, uint index, float3 surface, float3 normal, float3 light_point, out float3 direction, out float light_distance) {
#if defined(PATH_REGIR)
  if (whole) return RealListedLightArriving(ListedLightOf(index, false), surface, normal, light_point, direction, light_distance);
#endif
  return LightArriving(index, surface, normal, light_point, direction, light_distance);
}
float3 RefArriving(bool whole, uint index, float3 surface, float3 normal, out float3 direction, out float light_distance) {
#if defined(PATH_REGIR)
  if (whole) return ListedLightArriving(index, surface, normal, direction, light_distance);
#endif
  return LightArriving(index, surface, normal, direction, light_distance);
}
// Lamps alone: the light of burning walls (rt_fire_lights.hlsl) is not in the exact picture, so it is no truth for a test with them.
#if defined(PATH_REGIR)
#define REF_WHOLE_COUNT listed_lights
#define REF_ROUTE_WHOLE TORCH_REGIR
#else
#define REF_WHOLE_COUNT min(light_count, 128u)
#define REF_ROUTE_WHOLE false
#endif

// Whether a light in `direction` stands on the far side of the triangle `face` (its normal on the start's side; 0: one start): its ray then
// leaves from behind it. [NV: Falcor MinimalPathTracer.rt.slang:277, the side of the triangle's own normal; RTXPT takes the shading normal's
// side (PathTracerNEE.hlsli:173-190).] The player's sun ray does the same (rt_camera.hlsli PixelSunStart, R-2609). A leaf whose triangle
// faces away while its drawn normal is lit would block itself from the near side; a solid is blocked by its own far side.
bool RefFromBehind(float3 face, float3 direction) {
#if MUTANT_REF_SURFACE_LIGHT == 2  // tests only: every ray from the camera's side
  return false;
#else
  return dot(face, direction) < 0.f;
#endif
}

// What the draw gave the primary surface, for its rays' starts: its triangle (NO_DRAWN_FACE: every ray leaves from the start), the start past
// that triangle's far side, and whether the start is the drawn place itself (REF_SAME_START), which RayStart leaves.
struct RefPrimaryStart {
  DrawnFace face;
  float3 behind;
  bool at_place;
};
static const RefPrimaryStart REF_NO_PRIMARY = (RefPrimaryStart)0;
float3 RefStartToward(float3 origin, RefPrimaryStart primary, float3 direction) {
  if (primary.at_place) return RayStart(origin, primary.face, direction) + direction * RayBegin(primary.face, PATH_RAY_TMIN);  // (RefNearest begins at 0)
  return UnderTriangle(primary.face, direction) ? primary.behind : origin;
}

// What the first surface's shine leaves of the matte light from a direction (REF_UNIFIED_HITS), for the draws and for REF_DIRECT's lights, as the
// unified path tracer's first surface has it (rt_rtxdi_pt_bridge.hlsli PtMatteValue).
struct RefShares {
  bool on;
  MaterialSplit split;
  float3 colour;
  float3 normal;  // the matte light's own, unturned: a direction's sign picks the front or the light through from behind
  float3 eye;
  float alpha;
  float view;
};
static const RefShares REF_NO_SHARES = (RefShares)0;
float3 RefMatteLeft(RefShares shares, float3 direction) {
  if (!shares.on) return 1.f;
  float3 left = MaterialMatteBehind(shares.split, shares.view);
  const float cosine = dot(direction, shares.normal);
  if (cosine >= 0.f) {
    left = MaterialMatteFront(shares.split, LobeShares(saturate(cosine), shares.alpha), shares.colour, shares.alpha, shares.normal, shares.eye, direction);
  }
  return left * MaterialMatteWhole(shares.split);
}

// Every local light's direct light at a surface (pbrt's sum over all lights, each with its own ray; `whole`: all of them, in
// `full`; else the paths' first 32 of b4's, `same_route` without the cells): the game's falloff by LightArriving, RefLightReaches' ray
// (`u` its disk point with `on_disk` and REF_LIGHT_DISK; REF_DIRECT's exact sum passes false: every light's centre). A real torch
// with `on_disk` is a sphere, REF_LIGHT_DISK set or not: RefRealPoint's point. A ray starts at `surface`, or `behind` it (RefFromBehind).
// With `primary` what the draw gave a pixel's own surface counts: a light under a solid's triangle gives nothing, a plant's comes from the far side.
// `shares`: what the surface's shine leaves of a real torch's; a lamp of the game's look stays whole, as in the helper (rt_di_shade.hlsl).
float3 RefLights(float3 surface, float3 behind, float3 face, float3 normal, bool whole, bool on_disk, float2 u, RefPrimaryStart primary, RefShares shares, inout uint overflow) {
  float3 total = 0.f;
  const uint count = whole ? REF_WHOLE_COUNT : min(light_count, 32u);
  [loop]
  for (uint index = 0u; index < ((RefBreak() == REF_BREAK_ONELIGHT) ? min(count, 1u) : count); ++index) {
    float3 direction;
    float light_distance;
    float3 light_point = 0.f;
    const bool real = on_disk && RefRealPoint(whole, index, surface, u, light_point);
    float3 arriving;
    if (real) {
      arriving = RefArriving(whole, index, surface, normal, light_point, direction, light_distance);
    } else {
      arriving = RefArriving(whole, index, surface, normal, direction, light_distance);
    }
    if (all(arriving <= 0.f) || UnderFace(primary.face, direction)) continue;
    if (shares.on && RefReal(whole, index)) arriving *= RefMatteLeft(shares, direction);
    const float3 place = surface + direction * light_distance;
    float3 start = RefFromBehind(face, direction) ? behind : surface;
    if (any(primary.face.normal != 0.f)) {  // aimed again from where the ray leaves
      start = RefStartToward(surface, primary, direction);
      direction = place - start;
      light_distance = length(direction);
      direction /= max(light_distance, 1e-6f);
    }
    // The fog asks the torch's kind, not `real`: REF_DIRECT's sum takes a real torch by its centre, and through the same fog.
    if (RefLightReaches(index, start, direction, light_distance, on_disk && !real, u, overflow)) {
      total += arriving * TorchFogLeft(RefReal(whole, index), place, surface);
    }
  }
  return total;
}
float3 RefLights(float3 surface, float3 normal, bool whole, bool on_disk, float2 u, inout uint overflow) {
  return RefLights(surface, surface, 0.f, normal, whole, on_disk, u, REF_NO_PRIMARY, REF_NO_SHARES, overflow);
}

// Every local light's at the surface RefPrimary met: a sheet's (ref_seen_share) on both its sides, as a hit's (RefEmitted).
float3 RefFirstLights(float3 front, float3 behind, float3 face, float3 normal, bool whole, bool on_disk, float2 u, RefPrimaryStart primary, RefShares shares, inout uint overflow) {
  const float3 before = RefLights(front, behind, face, normal, whole, on_disk, u, primary, shares, overflow);
  if (ref_seen_share <= 0.f) return before;
  // The drawn triangle asked from its other side, whose own start is `primary`'s behind [NV: RTXDI FullSample RAB_Surface.hlsli:316, by both normals on one side].
  RefPrimaryStart other = primary;
  other.face.normal = -primary.face.normal;
  other.behind = front;
  float3 there = front;
  if (any(primary.face.normal != 0.f) && !primary.at_place) there = primary.behind;
  return (1.f - ref_seen_share) * before + ref_seen_share * RefLights(there, behind, face, -normal, whole, on_disk, u, other, shares, overflow);
}

// The direct light arriving at a texel's own surface (the variants `lout`, `sun`, `torches`): a point of the sun's disk (`with_sun`), every
// local light (`with_lights`), on a sheet from both its sides. `front` and `behind`: the starts on the two sides of its triangle, `face` the
// triangle's normal on `front`'s side. `primary`: what the draw gave, asked first (RefLights). `sun_normal`: the game multiplies its sun by its own normal, unturned.
// `sun_share`: how much of the sun's disk this draw sees (0 or 1, or what thin cloth lets through).
float3 RefSurfaceLight(float3 front, float3 behind, float3 face, float3 normal, float3 sun_normal, RefPrimaryStart primary, bool with_sun, bool with_lights, float2 u,
                       out float sun_share, inout uint overflow) {
  float3 arriving = 0.f;
  sun_share = 0.f;
  if (with_sun) {
    const float3 toward_sun = RefSunPoint(u);
    const float3 lit_normal = (ref_seen_share > 0.f && dot(sun_normal, toward_sun) < 0.f) ? -sun_normal : sun_normal;
    float3 start = RefFromBehind(face, toward_sun) ? behind : front;
    if (any(primary.face.normal != 0.f)) start = RefStartToward(front, primary, toward_sun);  // on the sun's side of the triangle (rt_camera.hlsli PixelSunStart)
    sun_share = RefSunVisibility(start, lit_normal, toward_sun, false, overflow);
#if MUTANT_REF_SURFACE_LIGHT == 3  // tests only: the angle to the disk's middle
    arriving = RefSunLight() * max(dot(sun_normal, sun[uint2(0, 0)].xyz), 0.f) * sun_share;
#else
    arriving = RefSunLight() * SideCosine(sun_normal, toward_sun, ref_seen_share) * sun_share;
#endif
#if MUTANT_REF_SURFACE_LIGHT == 4  // tests only: the share with the angle in it
    sun_share *= max(dot(sun_normal, toward_sun), 0.f);
#endif
  }
  if (with_lights && (path_flags & PATH_LOCAL_LIGHTS) != 0u) arriving += RefFirstLights(front, behind, face, normal, true, true, u, primary, REF_NO_SHARES, overflow);
  return arriving;
}

#if defined(RT_HIT_MATERIALS)
// RefLights' at a hit with its material: once for both sides, each light with the slot's answer to its own direction inside the sum
// (rt_slot_light.hlsli SlotTorch: a torch of the Game's Look by its centre's), its ray from the side it leaves by.
float3 RefLights(float3 front, float3 behind, MaterialSlot slot, float3 view, bool whole, float2 u, inout uint overflow) {
  float3 total = 0.f;
  const uint count = whole ? REF_WHOLE_COUNT : min(light_count, 32u);
  [loop]
  for (uint index = 0u; index < ((RefBreak() == REF_BREAK_ONELIGHT) ? min(count, 1u) : count); ++index) {
    float3 direction;
    float light_distance;
    float3 light_point = 0.f;
    const bool real = RefRealPoint(whole, index, front, u, light_point);
    const float3 toward = normalize(light_point - front);
    float3 arriving;
    if (real) {
      arriving = RefArriving(whole, index, front, toward, light_point, direction, light_distance);
    } else {
      arriving = RefArriving(whole, index, front, toward, direction, light_distance);
    }
    arriving *= SlotValue(slot, view, toward) * TorchFogLeft(real, front + direction * light_distance, front);
    if (all(arriving <= 0.f)) continue;
    RefDiskPoint(!real, index, u, direction, light_distance);
    if (RefLightReaches(index, SlotStart(slot, direction, front, behind), direction, light_distance, false, u, overflow)) total += arriving;
  }
  return total;
}

// What of a sky's answer a drawn next ray brings where it meets nothing (the bridge's own miss): the sky by the lobes of the surface it left,
// a mirror's draw the shine's sky whole. `dome`: the sky a matte surface takes.
float3 RefSlotSky(MaterialSlot slot, float3 view, float3 start, float3 direction, bool mirrored, float3 dome) {
  if (!slot_unified || slot.matte >= 1.f) return dome;
  if (mirrored) return PT_SHINE_SKY(start, direction, false);
  const float3 value = SlotValue(slot, view, direction);
  return select(value > 0.f, SlotSky(slot, view, start, direction, dome) / value, 0.f);
}

// A hit's next ray: SlotDraw by this vertex's own numbers, its start, the normal of the side it leaves by and the cone. 0: the path ends.
float3 RefSlotDraw(MaterialSlot slot, float3 view, SurfacePoint hit, uint2 texel, uint sample_index, uint dimension, inout PathCone cone, out float3 origin,
                   out float3 direction, out float3 leaving_normal, out bool mirrored) {
  float density;
  float side_share;
  const float pick = RefRandom(texel, sample_index, dimension + 5u);
  const float3 kept = SlotDraw(slot, view, float3(pick, RefRandom(texel, sample_index, dimension + 2u), RefRandom(texel, sample_index, dimension + 3u)), direction,
                               density, side_share, mirrored);
  leaving_normal = (dot(direction, slot.normal) < 0.f) ? -slot.normal : slot.normal;
  origin = LeavingOrigin(hit.position, SlotBehind(slot.kind, slot.normal, slot.face, direction) ? -hit.face_normal : hit.face_normal, hit.error_scale);
  cone = ScatteredCone(cone, mirrored ? 1e30f : density, (slot_unified && pick >= slot.matte) ? slot.roughness : 1.f, side_share);
  return kept;
}
#endif

#if !defined(CONTROL_REF_SEEN_TORCH_T2)
// RefSeenTorchLight's capped rays (RefBlocked's `overflow`), handed to RefRouteIncoming's after its HitLight: the call has
// SeenDiffuseLight's arguments, which hold no overflow.
static uint ref_seen_overflow = 0u;
// A seen hit's torch term: RefLights over the lights TorchLight covers, its disk point drawn from SeenDiffuseLight's
// `light_seed` (the hit's position, T2's own seed). A sheet's from both sides, as RefEmitted has them.
float3 RefSeenTorchLight(float3 surface, float3 normal, uint4 light_seed, float transmittance, float3 behind) {
  const float2 u = float2(Random(light_seed), Random(uint4(light_seed.xyz, light_seed.w + 1u)));
  const float3 before = RefLights(surface, normal, REF_ROUTE_WHOLE, true, u, ref_seen_overflow);
  if (transmittance <= 0.f) return before;
  return (1.f - transmittance) * before + transmittance * RefLights(behind, -normal, REF_ROUTE_WHOLE, true, u, ref_seen_overflow);
}
#endif

// The light arriving at a particle's point `position` (E7-P): every local light's LightArriving with the light's own
// direction as the normal (N.L 1: a point has no surface; the game's falloff and diffuse scale), x RefLightReaches'
// visibility when `shadowed`: its ray from a step along the light's direction, aimed from there at the light, so it ends at
// the light (ku0a_ NIT: aimed from the point it ended the step past it). The step: RefErrorStep's, and
// the step runs along the light's ray, divided by its cosine to `normal` (the plane the point lies on; 0: none), so it
// clears the plane by RTXPT's step. W&B's RefOffset along the light's direction cleared the 120 m ground (vertices at
// +-60 m) by dir.y / 65536 m only, inside its intersection error: false self-hits (E7-P's lost probes). A step along the
// plane's normal instead moved the ray's start sideways and showed the light past the occluders' edges (round 1: every
// lit region of e7plift / e7pswap high, z 5-9); along the ray the visibility test is the point's own. src: the
// design's E7-P reference ("every light's colour x falloff, x V for (ii)"). ours: isotropic, no phase function (the
// helper's particle shading is NQ5's arm to measure against it). A real torch: the point of its sphere drawn from `position`.
float3 RefParticleLight(float3 position, float3 normal, bool shadowed, float2 u, inout uint overflow) {
  float3 total = 0.f;
  [loop]
  for (uint index = 0u; index < REF_WHOLE_COUNT; ++index) {
    float3 direction;
    float light_distance;
    float3 place;
    const bool real = RefRealPoint(true, index, position, u, place);
    float3 arriving;
    if (real) {
      arriving = RefArriving(true, index, position, normalize(place - position), place, direction, light_distance);
    } else {
      arriving = RefArriving(true, index, position, normalize(place - position), direction, light_distance);
    }
    if (all(arriving <= 0.f)) continue;
    if (shadowed) {
      // ours: the 1/16 cosine floor caps the step at 16x RTXPT's for lights grazing the plane.
      const float step = RefErrorStep(position, 0.f) /(any(normal) ? max(abs(dot(normal, direction)), 1.f / 16.f) : 1.f);
      const float3 origin = position + direction * step;
      const float3 from_origin = place - origin;
      const float reach = length(from_origin);
      if (!RefLightReaches(index, origin, from_origin / reach, reach, !real, u, overflow)) continue;
    }
    total += arriving * TorchFogLeft(real, place, position);
  }
  return total;
}

// The share of light through a surface by its record's flags at that point (the helper's model, 1.3): a leaf's, a sheet's, else none.
float RefTransmittance(uint record_flags) {
  if ((record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) return LEAF_TRANSMITTANCE;
  return ((record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : 0.f;
}

// The light leaving a surface at `hit` (normal `normal` facing the ray that met it, its record's flags there) by its own
// emission, as the game's model gives it (`full`): its base colour (HitColour, frozen) x the sun's light (from behind it
// through a leaf or a sheet at their transmittance: the design's 1.3) and every local light's alike; the furnace's a x E. Its
// rays start at RTXPT's start on the light's face side (`hit`'s face normal and error scale, R-1974).
float3 RefEmitted(SurfacePoint hit, float3 normal, uint record_flags, float3 albedo, bool furnace, float2 u, inout uint overflow) {
  if (furnace) return albedo * ref_parameters[0].y;
  const float transmittance = RefTransmittance(record_flags);
  const float3 toward_sun = RefSunPoint(u);
#if MUTANT_REF_SURFACE_LIGHT == 5  // tests only: a hit's angle to the disk's middle
  const float n_dot_l = dot(normal, sun[uint2(0, 0)].xyz);
#else
  const float n_dot_l = dot(normal, toward_sun);
#endif
  const float3 front = LeavingOrigin(hit.position, hit.face_normal, hit.error_scale);
  float3 emitted = 0.f;
  if (n_dot_l > 0.f) {
    emitted = RefSunLight() * (n_dot_l * (1.f - transmittance)) * RefSunVisibility(front, normal, toward_sun, true, overflow);
  } else if (transmittance > 0.f) {
    emitted = RefSunLight() * (-n_dot_l * transmittance) * RefSunVisibility(LeavingOrigin(hit.position, -hit.face_normal, hit.error_scale), -normal, toward_sun, true, overflow);
  }
  if ((path_flags & PATH_LOCAL_LIGHTS) != 0u) {
    emitted += (1.f - transmittance) * RefLights(front, normal, true, true, u, overflow);
    if (transmittance > 0.f) emitted += transmittance * RefLights(LeavingOrigin(hit.position, -hit.face_normal, hit.error_scale), -normal, true, true, u, overflow);
  }
  return albedo * emitted;
}

#if defined(RT_HIT_MATERIALS)
// The same at a hit with its material: the slot stands inside each light's product, for either side at once.
float3 RefEmitted(SurfacePoint hit, MaterialSlot slot, float3 view, bool furnace, float2 u, inout uint overflow) {
  if (furnace) return slot.base * ref_parameters[0].y;
  const float3 front = LeavingOrigin(hit.position, hit.face_normal, hit.error_scale);
  const float3 behind = LeavingOrigin(hit.position, -hit.face_normal, hit.error_scale);
  float3 emitted = 0.f;
  if (sun[uint2(0, 0)].w != 0.f) {  // without a sun its point has no direction
    const float3 toward_sun = RefSunPoint(u);
    emitted = RefSunLight() * SlotValue(slot, view, toward_sun);
    if (any(emitted > 0.f)) emitted *= RefSunVisibility(SlotStart(slot, toward_sun, front, behind), toward_sun, toward_sun, true, overflow);
  }
  if ((path_flags & PATH_LOCAL_LIGHTS) != 0u) emitted += RefLights(front, behind, slot, view, true, u, overflow);
  return emitted;
}
#endif

#if defined(RT_HIT_MATERIALS)
// RefNearest, but water on the way is a surface of the path (WaterIsSurface, CrossSheet). `matte` in `met_water`: what the surface that the ray left before
// gives its matte lobe of its answer in that direction (`left`, past the first), for RefSkyBehind; `first`: the path's first ray.
bool RefNearestWay(inout float3 origin, inout float3 direction, float range, float later_range, uint instances, bool first, bool mirrors_only, MaterialSlot left, float3 left_view, bool mirrored,
                   float pick, inout float3 radiance, inout float3 throughput, inout PathCone cone, out WaterMet met_water, out float hit_distance, out uint record_index,
                   out float3 normal, out SurfacePoint surface_point, out bool solid_inside, inout uint overflow) {
  met_water = (WaterMet)0;
  const uint asked = instances | (WaterIsSurface(first, (lights_in_bounce & LIGHTS_WATER_BENT) != 0u, mirrors_only) ? WATER_AT_HITS : 0u);
  bool met = RefNearest(origin, direction, range, asked, hit_distance, record_index, normal, surface_point, solid_inside, overflow);
  if (asked == instances) return met;
  [loop]
  for (uint sheet = 0u; sheet < WATER_SHEETS && met && RecordIsWater(record_index); ++sheet) {
    if (!met_water.behind) {
      met_water.matte = 1.f;
      if (mirrored || (first && water_mirror_start)) {
        met_water.matte = 0.f;
      } else if (!first && slot_unified && left.matte < 1.f) {
        float3 matte;
        float3 shine;
        SlotParts(left, left_view, direction, matte, shine);
        met_water.matte = select(matte + shine > 0.f, matte / (matte + shine), 0.f);
      }
    }
    ConeReaches(hit_distance, cone);
    CrossSheet(met_water, record_index, surface_point, hit_distance, true, first, pick, origin, direction, radiance, throughput);
    met = RefNearest(origin, direction, later_range, asked, hit_distance, record_index, normal, surface_point, solid_inside, overflow);
  }
  return met;
}
// The sky such a ray brings (the bridge's PtSkyBehindWater); `dome`: the sky a matte surface takes, by the normal of the last one that was no water.
float3 RefSkyBehind(WaterMet met_water, float3 start, float3 direction, float range, float3 dome) {
  return (met_water.matte * dome + (1.f - met_water.matte) * PT_SHINE_SKY(start, direction, false)) * BehindWater(met_water.water, direction, range);
}
#endif

// The light arriving at `origin` along `direction` (the integral's Li): Russian roulette after REF_ROULETTE_FROM vertices,
// REF_MAX_VERTICES at most (a path cut there counted in `cut`); one sun disk point and every local light at each vertex;
// an escape brings the game's sky at the surface it left (RefSky; none from the first ray without Path-Traced Ambient,
// whose screen pixel the game's ambient lights then, or, without a mask of the run's own, where grass within
// GRASS_AMBIENT_RANGE blocks it, as the AO's;
// the furnace's box has no sky); a hit `inside` a solid (RefNearest's) is counted in `inside` and, with REF_INSIDE_DARK,
// ends it with no light there.
// The first ray reaches `first_range` (the integral's), the rest RefFarRange. The variant `first_sky` ends at the first ray's
// answer, `bounce` leaves the sky out of it. (REF_REFLECT never misses at vertex 0: its met test has asked the same ray, so no
// reflection reads PATH_AMBIENT.) `helper_sky`: past the first vertex
// the sky as the helper's paths take it (PathRadiance: SkyLight x SkyCalibration at the surface left; `contact_sky`).
float3 RefIncoming(float3 origin, float3 direction, float3 origin_normal, float first_range, bool furnace, bool helper_sky,
                   uint2 texel, uint sample_index, inout uint overflow, inout uint cut, inout uint inside) {
  const uint card_before = start_card;  // the first ray leaves the caller's surface; each hit's rays their own
  float3 radiance = 0.f;
  float3 throughput = 1.f;
  float3 leaving_normal = origin_normal;
#if defined(PATH_CONE)
  PathCone cone = path_start;
#endif
#if defined(RT_HIT_MATERIALS)
  MaterialSlot left = (MaterialSlot)0;  // the surface the ray left, past the first vertex
  float3 left_view = 0.f;
  bool mirrored = false;
  bool mirrors_only = water_mirror_start;
#endif
  [loop]
  for (uint vertex = 0u; vertex < REF_MAX_VERTICES; ++vertex) {
    const uint dimension = 8u + vertex * 8u;
    float hit_distance;
    uint record_index;
    float3 normal;
    SurfacePoint surface_point;
    bool solid_inside;
#if defined(MUTANT_REF_LATER_END)  // tests only (test/tw_rt_reference): the later rays end at 10 km with REF_NO_END too
    const float range = (vertex == 0u) ? first_range : 1.0e4f;
#else
    const float range = (vertex == 0u) ? first_range : RefFarRange();
#endif
#if defined(RT_HIT_MATERIALS)
    if (vertex > 0u) mirrors_only = mirrors_only && mirrored;
    WaterMet met_water;
    const bool met = RefNearestWay(origin, direction, range, RefFarRange(), RefInstances(SOLID_THINGS), vertex == 0u, mirrors_only, left, left_view, mirrored, RefRandom(texel, sample_index, dimension + 6u),
                                   radiance, throughput, cone, met_water, hit_distance, record_index, normal, surface_point, solid_inside, overflow);
#else
    const bool met = RefNearest(origin, direction, range, RefInstances(SOLID_THINGS), hit_distance, record_index, normal,
                                surface_point, solid_inside, overflow);
#endif
#if defined(REF_GRASS_HITS)
#if defined(REF_REFLECT)
    if (vertex > 0u)
#endif
    {
      RefCountNearest((vertex == 0u) ? REF_RAY_FIRST_PATH : REF_RAY_LATER_PATH, origin, direction, met, hit_distance);
    }
#endif
    if (!met) {
      bool sky_seen = !furnace && (vertex > 0u || ((path_flags & PATH_AMBIENT) != 0u && (ref_word & 0xFFu) != REF_BOUNCE));
#if defined(RT_HIT_MATERIALS)
      if (met_water.behind) {
#if defined(REF_REFLECT)
        sky_seen = !furnace;  // a reflection's first ray brings the sky it mirrors, as one that met nothing does
#endif
        if (sky_seen) radiance += throughput * RefSkyBehind(met_water, origin, direction, range, (helper_sky && vertex > 0u) ? SkyLight(direction, KeptShade(), 0.f) * SkyCalibration(leaving_normal) : RefSky(direction, leaving_normal));
        break;
      }
#endif
      // With a mask of its own the path's ray has met the grass already: the still copies would block a second time.
      if (sky_seen && vertex == 0u && RefMask() <= REF_MASK_NO_GRASS) {
        const float contact_range = min(first_range, GRASS_AMBIENT_RANGE);
        const bool blocked = RefBlocked(origin, direction, contact_range, GRASS_STILL, overflow);
#if defined(REF_GRASS_HITS)
        RefCountBlocked(REF_RAY_SKY_CONTACT, origin, direction, contact_range, GRASS_STILL, blocked, false);
#endif
        sky_seen = !blocked;
      }
      if (sky_seen) {
        float3 sky = (helper_sky && vertex > 0u) ? SkyLight(direction, KeptShade(), 0.f) * SkyCalibration(leaving_normal) : RefSky(direction, leaving_normal);
#if defined(RT_HIT_MATERIALS)
        if (vertex > 0u) sky = RefSlotSky(left, left_view, origin, direction, mirrored, sky);
#endif
        radiance += throughput * sky * WATER_LEFT(vertex == 0u, origin, direction, range);
      }
      break;
    }
#if !defined(MUTANT_REF_HIT_CARD_LOST)  // tests only
    start_card = ref_met_card;
#endif
    if ((ref_word & 0xFFu) == REF_FIRST_SKY) break;
    if (solid_inside) {
      ++inside;
      if ((ref_word & REF_INSIDE_DARK) != 0u) break;
    }
    const float3 hit = surface_point.position;
    // The haze on every part, the first too (rt_path.hlsli FogBetween): rt_reference.cs_6_5.hlsl adds none of its own.
    const FogOnWay fog = FogBetween(origin, hit, vertex == 0u && !MET_WATER(met_water));
    const float3 water_left = PART_WATER_LEFT(met_water, vertex == 0u, origin, direction, hit_distance);
    radiance += throughput * fog.light * ((direction.y > 0.f) ? water_left : 1.f);
    throughput *= fog.left * water_left;
#if defined(RT_HIT_MATERIALS)
    ConeReaches(hit_distance, cone);
    HitMaterial material = READ_HIT_MATERIAL(ref_met, surface_point, direction, cone);
    left_view = -direction;
    BendHitNormal(material, left_view);
    if (furnace) {
      const MaterialNormals flat = {normal, normal};
      left = MakeSlot(SLOT_SOLID, true, ref_parameters[0].xxx, 0.f, 1.f, 1.f, 0.f, 0.f, flat, left_view);
    } else {
      left = SlotOf(material, ref_met_flags, left_view);
    }
#else
    const float3 albedo = furnace ? ref_parameters[0].xxx : HitColour(hit, normal);
#endif
    const float2 sun_point = float2(RefRandom(texel, sample_index, dimension), RefRandom(texel, sample_index, dimension + 1u));
#if defined(RT_HIT_MATERIALS)
    radiance += throughput * RefEmitted(surface_point, left, left_view, furnace, sun_point, overflow);
    float3 next_origin;
    float3 next_direction;
    throughput *= RefSlotDraw(left, left_view, surface_point, texel, sample_index, dimension, cone, next_origin, next_direction, leaving_normal, mirrored);
    if (!any(throughput > 0.f)) break;
#else
    radiance += throughput * RefEmitted(surface_point, normal, ref_met_flags, albedo, furnace, sun_point, overflow);
    throughput *= albedo;
#endif
    if (vertex + 1u >= REF_ROULETTE_FROM) {
      // Variance only, mean kept: a kept path divided by its survival (src: pbrt-v4 PathIntegrator's max-component rule;
      // ours: the 0.95 cap, so even a full-throughput path ends at each vertex with 5%).
      const float survival = min(max(throughput.r, max(throughput.g, throughput.b)), 0.95f);
      if (RefRandom(texel, sample_index, dimension + 4u) >= survival) break;
      throughput /= survival;
    }
    if (vertex + 1u == REF_MAX_VERTICES) {
      ++cut;
      break;
    }
#if defined(RT_HIT_MATERIALS)
    origin = next_origin;
    direction = next_direction;
#else
    // Through a leaf or a sheet at its transmittance (the helper's model, 1.3): the path goes on from behind it.
    const float transmittance = furnace ? 0.f : RefTransmittance(ref_met_flags);
    const bool through = transmittance > 0.f && RefRandom(texel, sample_index, dimension + 5u) < transmittance;
    leaving_normal = through ? -normal : normal;
#if defined(CONTROL_REF_VERTEX_OFFSET)
    origin = RefOffset(hit, leaving_normal);
#else
    origin = LeavingOrigin(hit, through ? -surface_point.face_normal : surface_point.face_normal, surface_point.error_scale);
#endif
    direction = RefCosineDirection(leaving_normal, float2(RefRandom(texel, sample_index, dimension + 2u), RefRandom(texel, sample_index, dimension + 3u)));
#endif
  }
  start_card = card_before;
  return radiance;
}

// `same_route`'s light arriving at `origin` along `direction`: the helper's route model (rt_path.hlsli PathRadiance's, the
// design's 1.2) with the reference's own numbers, starts and uncapped visibility. An escape: the sky as SkyLight x
// SkyCalibration at the surface the ray left (the first ray's at `origin_normal`, blocked by grass within
// GRASS_AMBIENT_RANGE); a surface the screen shows (or the cache knows, but CACHE_RELEARN of them, from a cell's size away)
// sends HitLight's; an unseen one SunLit's (its one ray to a point of the sun's disk) and its first TORCH_LIGHT_COUNT lights
// (where UnseenLight takes them: their exact sum, LocalLights' two picks' mean or T2's TorchLight) and goes on
// path_bounces surfaces: the last surface's own sun and lights, then one more ray (RTXPT; R-1815, rt_path.hlsli
// PATH_SEGMENT: its miss the sky, its hit HitLight without relearn, else nothing; CONTROL_PATH_TAIL_KEPT and
// MUTANT_TAIL_X3: the last x KeptShade, hab's; LAB_PATH_END_NO_SEGMENT: no more ray).
// src: reference_suite.md 1.1 ("Light choice": `same_route` keeps the helper's light set, `full` sums all 128) and 1.2
// (each route's cut). ours: the set is the helper's TORCH_LIGHT_COUNT (rt_path.hlsli: 32; 128 under T2, PT DI step 3
// f23d665ca, whose TorchLight covers every light), not a fixed 32, because a fixed 32 would cut 8 of night40's 40
// lights that the T2 candidate sums: a bias by construction, not a finding.
// Every surface two-sided, as the helper's HitSurfacePoint (RefNearest's `inside` unused: the route model, not the integral).
float3 RefRouteIncoming(float3 origin, float3 direction, float3 origin_normal, float first_range, uint2 texel, uint sample_index, inout uint overflow) {
  const uint card_before = start_card;
  float3 radiance = 0.f;
  float3 throughput = 1.f;
  float3 leaving_normal = 0.f;  // past the first vertex: the surface the ray left
  const float3 shade = KeptShade();
#if defined(RT_HIT_MATERIALS)
  PathCone cone = path_start;
  MaterialSlot left = (MaterialSlot)0;  // the surface the ray left, past the first vertex
  float3 left_view = 0.f;
  bool mirrored = false;
  bool mirrors_only = water_mirror_start;
  uint bounces = path_bounces;  // a mirror's draw gives one more, as the unified path tracer's (RAB_PathTrace), from the same budget
  uint mirror_budget = REF_MIRROR_BOUNCES;
#else
  const uint bounces = path_bounces;
#endif
  const bool unseen_lights = (path_flags & PATH_LOCAL_LIGHTS) != 0u
                             && !(SunLightGiven() && (path_flags & (PATH_LIGHT | PATH_LIGHT_FINAL)) == PATH_LIGHT && !TORCH_LIGHT_IN_PATHS);
  [loop]
#if defined(PATH_SEGMENT)
  for (uint vertex = 0u; vertex <= bounces + 1u; ++vertex) {  // rt_path.hlsli PATH_VERTICES: the extra segment too
#else
  for (uint vertex = 0u; vertex <= bounces; ++vertex) {
#endif
    const uint dimension = 8u + vertex * 8u;
    float hit_distance;
    uint record_index;
    float3 normal;
    SurfacePoint surface_point;
    bool solid_inside;
#if defined(RT_HIT_MATERIALS)
    if (vertex > 0u) mirrors_only = mirrors_only && mirrored;
    WaterMet met_water;
    const float range_behind = (vertex == 0u) ? max(first_range, bounce_range) : bounce_range;  // TRACE_PATH_SURFACE's
    const bool met = RefNearestWay(origin, direction, (vertex == 0u) ? first_range : bounce_range, range_behind, SOLID_THINGS, vertex == 0u, mirrors_only, left, left_view, mirrored,
                                   Random(uint4(texel, sample_index, DIM_PATH_THROUGH + vertex)), radiance, throughput, cone, met_water, hit_distance, record_index, normal, surface_point, solid_inside, overflow);
#else
    const bool met = RefNearest(origin, direction, (vertex == 0u) ? first_range : bounce_range, SOLID_THINGS, hit_distance, record_index, normal, surface_point,
                                solid_inside, overflow);
#endif
    if (!met) {
#if defined(RT_HIT_MATERIALS)
      if (met_water.behind) {
        if (vertex > 0u || (path_flags & PATH_AMBIENT) != 0u) radiance += throughput * RefSkyBehind(met_water, origin, direction, range_behind, SkyLight(direction, shade, 0.f) * SkyCalibration((vertex > 0u) ? leaving_normal : origin_normal));
        break;
      }
#endif
      const float3 water_left = WATER_LEFT(vertex == 0u, origin, direction, (vertex == 0u) ? first_range : bounce_range);
      if (vertex > 0u) {
#if defined(RT_HIT_MATERIALS)
        radiance += throughput * water_left * RefSlotSky(left, left_view, origin, direction, mirrored, SkyLight(direction, shade, 0.f) * SkyCalibration(leaving_normal));
#else
        radiance += throughput * SkyLight(direction, shade, 0.f) * SkyCalibration(leaving_normal);
#endif
      } else if ((path_flags & PATH_AMBIENT) != 0u && !RefBlocked(origin, direction, min(first_range, GRASS_AMBIENT_RANGE), GRASS_STILL, overflow)) {
        radiance += water_left * SkyLight(direction, shade, 0.f) * SkyCalibration(origin_normal);
      }
      break;
    }
#if !defined(MUTANT_REF_HIT_CARD_LOST)  // tests only
    start_card = ref_met_card;
#endif
    const float3 hit = surface_point.position;
    const FogOnWay fog = FogBetween(origin, hit, vertex == 0u && !MET_WATER(met_water));  // RefIncoming's
    const float3 water_left = PART_WATER_LEFT(met_water, vertex == 0u, origin, direction, hit_distance);
    radiance += throughput * fog.light * ((direction.y > 0.f) ? water_left : 1.f);
    throughput *= fog.left * water_left;
#if defined(PATH_SEGMENT)
    const bool relearn = vertex <= bounces && RefRandom(texel, sample_index, dimension + 6u) < CACHE_RELEARN;
#else
    const bool relearn = RefRandom(texel, sample_index, dimension + 6u) < CACHE_RELEARN;
#endif
    const float transmittance = RefTransmittance(ref_met_flags);
#if defined(CONTROL_THIN_SEEN)
    const bool lit_there = false;
#else
    const bool lit_there = vertex <= path_bounces && ThinHitRelit(ref_met_flags);  // rt_path.hlsli ThinHitLitThere
#endif
#if defined(RT_HIT_MATERIALS)
    ConeReaches(hit_distance, cone);
#endif
#if defined(MUTANT_CELL_OF_START) && defined(HITS_LIT_THERE)
    const bool narrow = !CellAnswers(hit_distance, cone, CacheCellSize(origin));  // tests only
#elif defined(HITS_LIT_THERE)
    const bool narrow = !CellAnswers(hit_distance, cone, CacheCellSize(hit));  // rt_path.hlsli PathRadiance's
#endif
    float3 light_there;
    if (!lit_there && HitLight(hit, GlobalPlace(hit), normal, light_there, !(NARROW_OR relearn) && hit_distance >= CacheCellSize(hit))) {
#if !defined(CONTROL_REF_SEEN_TORCH_T2)
      overflow += ref_seen_overflow;
      ref_seen_overflow = 0u;
#endif
      radiance += throughput * light_there;
      break;
    }
#if defined(PATH_SEGMENT)
    if (vertex > bounces) break;  // the extra segment's hit: the screen's or the cache's answer above, else nothing
#endif
#if defined(RT_HIT_MATERIALS)
    HitMaterial material = READ_HIT_MATERIAL(ref_met, surface_point, direction, cone);
    left_view = -direction;
    BendHitNormal(material, left_view);
    left = SlotOf(material, ref_met_flags, left_view);
    const float3 front = LeavingOrigin(hit, surface_point.face_normal, surface_point.error_scale);
    const float3 behind = LeavingOrigin(hit, -surface_point.face_normal, surface_point.error_scale);
    float3 emitted = SlotSunLight(front, behind, left, left_view, float2(RefRandom(texel, sample_index, dimension + 4u), RefRandom(texel, sample_index, dimension + 7u)));
    if (unseen_lights) {
      emitted += RefLights(front, behind, left, left_view, REF_ROUTE_WHOLE,
                           float2(RefRandom(texel, sample_index, dimension), RefRandom(texel, sample_index, dimension + 1u)), overflow);
    }
    float3 next_origin;
    float3 next_direction;
    const float3 albedo = RefSlotDraw(left, left_view, surface_point, texel, sample_index, dimension, cone, next_origin, next_direction, leaving_normal, mirrored);
#else
    const float3 albedo = lit_there ? HitColour(hit, normal) : HitAlbedo(hit, normal);
    const float3 front = LeavingOrigin(hit, surface_point.face_normal, surface_point.error_scale);
    const float3 behind = LeavingOrigin(hit, -surface_point.face_normal, surface_point.error_scale);
    float3 emitted = SunLit(front, behind, normal, albedo, transmittance, -1.f,
                            float2(RefRandom(texel, sample_index, dimension + 4u), RefRandom(texel, sample_index, dimension + 7u)));
    if (unseen_lights) {
      const float2 light_point = float2(RefRandom(texel, sample_index, dimension), RefRandom(texel, sample_index, dimension + 1u));
      emitted += (1.f - transmittance) * albedo * RefLights(front, normal, REF_ROUTE_WHOLE, true, light_point, overflow);
      if (transmittance > 0.f) emitted += transmittance * albedo * RefLights(behind, -normal, REF_ROUTE_WHOLE, true, light_point, overflow);
    }
#endif
#if defined(CONTROL_PATH_TAIL_KEPT) || defined(MUTANT_TAIL_X3)
    if (vertex == bounces) {
      radiance += throughput * (emitted + albedo * shade);
      break;
    }
#elif defined(LAB_PATH_END_NO_SEGMENT)
    if (vertex == bounces) {
      radiance += throughput * emitted;
      break;
    }
#endif
    radiance += throughput * emitted;
    throughput *= albedo;
#if defined(RT_HIT_MATERIALS)
    if (!any(throughput > 0.f)) break;
    if (mirrored && mirror_budget > 0u) {
      ++bounces;
      --mirror_budget;
    }
    origin = next_origin;
    direction = next_direction;
#else
    const bool through = transmittance > 0.f && RefRandom(texel, sample_index, dimension + 5u) < transmittance;
    leaving_normal = through ? -normal : normal;
    origin = LeavingOrigin(hit, through ? -surface_point.face_normal : surface_point.face_normal, surface_point.error_scale);
    direction = RefCosineDirection(leaving_normal, float2(RefRandom(texel, sample_index, dimension + 2u), RefRandom(texel, sample_index, dimension + 3u)));
#endif
  }
  start_card = card_before;
  return radiance;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REFERENCE_HLSLI_
