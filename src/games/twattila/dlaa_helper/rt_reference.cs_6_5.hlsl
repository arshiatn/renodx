/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reference build's passes (rt_reference.hlsli; tests only: build.ps1 with RENODX_TW_REFERENCE_BUILD compiles one
// header per -D REF_* into rt_reference_*.h, rt_d3d12.hpp runs them under RENODX_TW_REFERENCE):
// - REF_ACCUMULATE: the candidate's output at its grid into its batch means and their Welford sums (B1);
// - REF_CENSUS: one output's NaN, Inf, negative and above-FP16 counts (a run with any is INVALID);
// - REF_DIGEST: a raw buffer range (t8) hashed into this frame's scene digest (an order-free sum of its elements' hashes);
// - REF_STATE: one thread's bookkeeping (REF_OP_*);
// - REF_PATHS: a slice of the paths' reference at the bounce texels (rt_reference.hlsli's variants);
// - REF_REFLECT: a slice of the reflections' share and specular occlusion at the render pixels (sums of the lobe's weights),
//   or with REF_REFLECT_LIGHT the light the lobe meets (REF-RL);
// - REF_GROUP: a group's mean into the Welford sums over groups (and its own picture).
#include "./rt_reference.hlsli"

#if defined(REF_SHADED_NORMAL)
#error REF_SHADED_NORMAL is gone: RENODX_TW_REF_DRAWN_NORMAL=1 (REF_DRAWN_NORMAL)
#endif

#if defined(REF_CENSUS)
RWTexture2D<float4> ref_fog_lights_output : register(u34);  // rt_fog.cs_6_5.hlsl's

// A value's four checks: NaN, Inf, below 0 (`signed_ok`: not counted), above FP16's most.
void Count(uint output, uint2 id, float4 value, bool4 signed_ok) {
  const bool4 not_a_number = isnan(value);
  const bool4 infinite = isinf(value);
  const bool4 negative = and(and(!not_a_number, value < 0.f), !signed_ok);
  const bool4 overflowing = and(and(!not_a_number, !infinite), value > 65504.f);
  const bool4 found[4] = {not_a_number, infinite, negative, overflowing};
  bool bad = false;
  [unroll]
  for (uint kind = 0u; kind < 4u; ++kind) {
    if (!any(found[kind])) continue;
    InterlockedAdd(ref_state[REF_STATE_CENSUS + output * 4u + kind], 1u);
    bad = true;
  }
  uint previous;
  if (bad) InterlockedCompareExchange(ref_state[REF_STATE_FIRST_BAD + output], 0u, (id.x | (id.y << 16)) + 1u, previous);
}
// A census case's count of `value`, read from `texture`. REF_CENSUS_POISON (a control build only, never a player's;
// d_reflk_1207 11.M6): the thread at the bound texture's own last texel counts NaN there (a null descriptor's 0 x 0
// matches none), so a dead dispatch, a grid smaller than the texture, a null descriptor or a duplicated list entry fails
// the census plumbing's bar; a wrong texture of the same size it cannot tell.
#if defined(REF_CENSUS_POISON)
#define CENSUS_COUNT(texture, value, signed_ok)                                                                 \
  {                                                                                                             \
    uint2 size;                                                                                                 \
    texture.GetDimensions(size.x, size.y);                                                                      \
    Count(ref_word, id.xy, all(id.xy + 1u == size) ? asfloat(0x7FC00000u).xxxx : (float4)(value), signed_ok); \
  }
#else
#define CENSUS_COUNT(texture, value, signed_ok) Count(ref_word, id.xy, value, signed_ok)
#endif
#endif

#if defined(REF_ACCUMULATE)
RWTexture2D<unorm float> ref_fog_output : register(u27);  // rt_fog.cs_6_5.hlsl's fog
#endif

#if defined(REF_DIGEST)
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
#if defined(RT_HIT_MATERIALS)
  slot_unified = (ref_word & REF_UNIFIED_HITS) != 0u;
#endif
#if defined(REF_ACCUMULATE)
  if (id.x >= ref_f || id.y >= ref_g) return;
  float4 value;
  switch (ref_word) {
    case REF_SOURCE_BOUNCE:
      value = bounce[id.xy];
      break;
    case REF_SOURCE_REFLECTION: {
      // The light the game composes from it, rgb x a (rt_reflection.hlsli: rgb x a + its environment x (1 - a); a 2, the light with
      // its material, counts as 1; the split's share of one frame reads up to 1.63 and is not cut, or its mean would be dark):
      // REF_REFLECT_LIGHT's candidate.
      const float4 reflected = reflection[id.xy];
      const float reflected_share = (reflected.a > 1.75f) ? 1.f : reflected.a;
      value = float4(reflected.rgb * reflected_share, reflected_share);
      break;
    }
    case REF_SOURCE_SHARE: {
      const float share = reflection[id.xy].a;
      const float open_share = specular_occlusion[id.xy] + specular_open[id.xy];  // one is a null view: 0 (rt_path.hlsli StoreOpen)
      const float roughness = GuideRoughness(saturate(guide_roughness[id.xy]));
      const bool traced = RefReflectionTraced(roughness, FollowsWaves(id.xy, normalize(Camera() - positions[id.xy].xyz)));
      value = float4(traced ? share : open_share, share, open_share, traced ? 1.f : 0.f);
      break;
    }
    case REF_SOURCE_VISIBILITY:
      value = float4(traced_visibility[id.xy], 0.f, 0.f, 0.f);
      break;
    case REF_SOURCE_FOG:
      value = float4(ref_fog_output[id.xy], 0.f, 0.f, 0.f);
      break;
    default:
      value = float4(ref_ambient_output[id.xy], 0.f, 0.f, 0.f);
      break;
  }
  // A colour's w its luminance (the compare's luminance variance: the channels' covariance kept).
  if (ref_word <= REF_SOURCE_REFLECTION) value.w = dot(value.rgb, float3(0.2126f, 0.7152f, 0.0722f));
  ref_candidate_last[id.xy] = value;
  const float4 batch = ((ref_a == 0u) ? 0.f : ref_candidate_batch[id.xy]) + value;
  ref_candidate_batch[id.xy] = batch;
  if (ref_a + 1u < REF_BATCH) return;
  const float4 batch_mean = batch / (float)REF_BATCH;
  if (ref_b == 0u) {
    ref_candidate_shift[id.xy] = batch_mean;
    ref_candidate_mean[id.xy] = 0.f;
    ref_candidate_m2[id.xy] = 0.f;
    ref_candidate_cross[id.xy] = 0.f;
    ref_candidate_previous[id.xy] = 0.f;
    return;
  }
  const float4 shifted = batch_mean - ref_candidate_shift[id.xy];
  const float4 mean = ref_candidate_mean[id.xy];
  const float4 delta = shifted - mean;
  const float4 new_mean = mean + delta / (float)(ref_b + 1u);
  ref_candidate_mean[id.xy] = new_mean;
  ref_candidate_m2[id.xy] = ref_candidate_m2[id.xy] + delta * (shifted - new_mean);
  ref_candidate_cross[id.xy] = ref_candidate_cross[id.xy] + shifted * ref_candidate_previous[id.xy];
  ref_candidate_previous[id.xy] = shifted;
#elif defined(REF_CENSUS)
  if (id.x >= ref_f || id.y >= ref_g) return;
  // World positions in a reservoir and the candidate's shifted sums may be below 0; their light, W and the M2 may not.
  switch (ref_word) {
    case REF_OUT_BOUNCE:
      CENSUS_COUNT(bounce, bounce[id.xy], false);
      break;
    case REF_OUT_REFLECTION:
      CENSUS_COUNT(reflection, reflection[id.xy], false);
      break;
    case REF_OUT_SPECULAR:
      CENSUS_COUNT(specular_accumulated, specular_accumulated[id.xy], false);
      break;
    case REF_OUT_OWN_SKY:
    case REF_OUT_OWN_SKY + 1u:
      CENSUS_COUNT(own_sky[ref_word - REF_OUT_OWN_SKY], own_sky[ref_word - REF_OUT_OWN_SKY][id.xy], false);
      break;
    case REF_OUT_REUSE:
    case REF_OUT_REUSE + 1u: {
      const uint set = ref_word - REF_OUT_REUSE;
      const Reservoir reservoir = LoadReservoir(reuse_samples[set], reuse_data[set], id.xy);
      CENSUS_COUNT(reuse_samples[set], float4(reservoir.light, reservoir.weight), false);
      break;
    }
    case REF_OUT_FOG_LIGHTS:
      CENSUS_COUNT(ref_fog_lights_output, ref_fog_lights_output[id.xy], false);
      break;
    case REF_OUT_REF_MEAN:
      CENSUS_COUNT(ref_mean, ref_mean[id.xy], false);
      break;
    case REF_OUT_REF_M2:
      CENSUS_COUNT(ref_m2, ref_m2[id.xy], false);
      break;
    case REF_OUT_CANDIDATE_M2:
      CENSUS_COUNT(ref_candidate_m2, ref_candidate_m2[id.xy], false);
      break;
    default:
      CENSUS_COUNT(ref_candidate_mean, ref_candidate_mean[id.xy], true);
      break;
  }
#elif defined(REF_DIGEST)
  // A 64-byte element a thread (an instance desc: its transform, ID, mask, flags; a record: four of them), hashed with the
  // lane and summed without its place: the same scene in another order is the same digest (placed instances come in the
  // order the GPU wrote them). An instance desc's BLAS address is left out (another in every process), and so is its
  // frame stamp (rt_place's low 24 bits at +52: the frame it was drawn in; a CPU instance's place there); its flags byte
  // is kept, and what is left of a fading one (rt_fade_word.hlsli).
  if (id.x >= ref_a) return;
  uint4 words[4] = {ref_digest_input.Load4(id.x * 64u), ref_digest_input.Load4(id.x * 64u + 16u), ref_digest_input.Load4(id.x * 64u + 32u),
                    ref_digest_input.Load4(id.x * 64u + 48u)};
  if (ref_word == 0u) words[3].yzw = uint3(words[3].y & (((words[3].y & FADE_MARK) != 0u) ? ~FADE_FRAMES : 0xFF000000u), 0u, 0u);
  uint4 hash = Pcg4d(words[0] ^ uint4(ref_word, 0x85EBCA6Bu, 0xC2B2AE35u, 0x27D4EB2Fu));
  hash = Pcg4d(hash ^ words[1]);
  hash = Pcg4d(hash ^ words[2]);
  hash = Pcg4d(hash ^ words[3]);
  // Records keep their place: InstanceID + geometry index names one.
  if (ref_word != 0u) hash = Pcg4d(hash ^ id.x);
  InterlockedAdd(ref_state[REF_STATE_DIGEST], hash.x);
  InterlockedXor(ref_state[REF_STATE_DIGEST + 1u], hash.y);
  InterlockedAdd(ref_state[REF_STATE_DIGEST + 2u], hash.z);
  InterlockedXor(ref_state[REF_STATE_DIGEST + 3u], hash.w);
#elif defined(REF_STATE)
  if (any(id.xy != 0u)) return;
  switch (ref_word) {
    case REF_OP_CLEAR:
      for (uint word = ref_a; word < ref_a + ref_b; ++word) ref_state[word] = 0u;
      break;
    case REF_OP_DIGEST_BEGIN:
      for (uint lane = 0u; lane < 4u; ++lane) ref_state[REF_STATE_DIGEST + lane] = 0u;
      break;
    case REF_OP_DIGEST_END: {
      ref_state[REF_STATE_DIGEST] += ref_a;
      ref_state[REF_STATE_DIGEST + 1u] ^= ref_b;
      const uint4 now = uint4(ref_state[REF_STATE_DIGEST], ref_state[REF_STATE_DIGEST + 1u], ref_state[REF_STATE_DIGEST + 2u], ref_state[REF_STATE_DIGEST + 3u]);
      const uint4 last = uint4(ref_state[REF_STATE_DIGEST_LAST], ref_state[REF_STATE_DIGEST_LAST + 1u], ref_state[REF_STATE_DIGEST_LAST + 2u],
                               ref_state[REF_STATE_DIGEST_LAST + 3u]);
      const uint4 frozen = uint4(ref_state[REF_STATE_DIGEST_FROZEN], ref_state[REF_STATE_DIGEST_FROZEN + 1u], ref_state[REF_STATE_DIGEST_FROZEN + 2u],
                                 ref_state[REF_STATE_DIGEST_FROZEN + 3u]);
      const uint digest_flags = ref_state[REF_STATE_DIGEST_FLAGS];
      if ((digest_flags & 2u) != 0u && any(now != last)) ref_state[REF_STATE_DIGEST_CHANGES] += 1u;
      ref_state[REF_STATE_MISMATCH] = ((digest_flags & 1u) != 0u && any(now != frozen)) ? 1u : 0u;
      for (uint lane = 0u; lane < 4u; ++lane) ref_state[REF_STATE_DIGEST_LAST + lane] = now[lane];
      ref_state[REF_STATE_DIGEST_FLAGS] = digest_flags | 2u;
      break;
    }
    case REF_OP_DIGEST_FREEZE:
      for (uint lane = 0u; lane < 4u; ++lane) ref_state[REF_STATE_DIGEST_FROZEN + lane] = ref_state[REF_STATE_DIGEST + lane];
      ref_state[REF_STATE_DIGEST_FLAGS] |= 1u;
      ref_state[REF_STATE_MISMATCH] = 0u;
      break;
    default:
      if (ref_state[REF_STATE_GROUP_SLICES + ref_a] != 0u) ref_state[REF_STATE_GROUPS_DONE] += 1u;
      break;
  }
#elif defined(REF_GROUP)
  if (id.x >= ref_f || id.y >= ref_g) return;
  const uint slices = ref_state[REF_STATE_GROUP_SLICES + ref_word];
  const float4 group_sum = ref_group_sum[id.xy];
  ref_group_sum[id.xy] = 0.f;
  if (slices == 0u) return;
  // The sum's w counts the samples taken (sky texels none: their group mean 0).
  const float4 group_mean = (group_sum.w > 0.f) ? group_sum / group_sum.w : 0.f;
  if (ref_c != 0u) ref_groups[uint3(id.xy, ref_word)] = group_mean;
  const uint finished = ref_state[REF_STATE_GROUPS_DONE];
  if (finished == 0u) {
    ref_mean[id.xy] = group_mean;
    ref_m2[id.xy] = 0.f;
    return;
  }
  const float4 mean = ref_mean[id.xy];
  const float4 delta = group_mean - mean;
  const float4 new_mean = mean + delta / (float)(finished + 1u);
  ref_mean[id.xy] = new_mean;
  ref_m2[id.xy] = ref_m2[id.xy] + delta * (group_mean - new_mean);
#else
  // A slice, or its band of rows: dropped where this frame's scene digest is not the freeze frame's (counted once a request, by
  // its first thread; a slice is counted by its first band).
  const bool counter = all(id.xy == 0u);
  if (ref_state[REF_STATE_MISMATCH] != 0u) {
    if (counter) InterlockedAdd(ref_state[REF_STATE_DROPPED], 1u);
    return;
  }
  const uint first_row = (uint)ref_parameters[1].y;
  if (counter && first_row == 0u) InterlockedAdd(ref_state[REF_STATE_GROUP_SLICES + ref_c], 1u);
  if (id.x >= ref_f || id.y >= ref_g) return;
#if !defined(MUTANT_REF_BAND_FIRST_ROW)  // tests only: every band at the picture's top
  id.y += first_row;
#endif
  const uint variant = ref_word & 0xFFu;
  uint overflow = 0u;
  uint cut = 0u;
  uint met = 0u;
  uint above_count = 0u;
  uint inside = 0u;  // REF_PATHS: hits inside a solid (RefNearest's), the primary's counted once a sample
  bool inside_start = false;
  float4 sum = 0.f;
#if defined(REF_GAP_CENSUS)
  uint4 camera_blocked = 0u;
#endif
#if defined(REF_GRASS_SET_CENSUS)
  uint grass_set_blocked = 0u;
#endif
#if defined(REF_PATHS)
  const uint2 pixel = min(id.xy * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
#else
  const uint2 pixel = id.xy;
#endif
  const float4 position = positions[pixel];
  if (position.w > 0.f) {
    float3 normal;
    float3 origin;
    float3 surface = position.xyz;
    float3 face_normal = 0.f;  // with REF_DRAWN_NORMAL: a draw behind the triangle's own plane brings no light
    bool met_masked = false;
#if defined(REF_PATHS)
    float3 game_normal = 0.f;    // with REF_DRAWN_NORMAL: the G-buffer's, unturned
    float3 origin_behind = 0.f;  // the start on the first triangle's far side
    RefPrimaryStart primary = REF_NO_PRIMARY;
    if (variant == REF_PARTICLE || variant == REF_PARTICLE_SHADOWED) {
      // E7-P: the frozen position is the particle's point (RefParticleLight; no surface to re-trace), its plane from the
      // positions where they are planar (RefParticleLight's step clears it), else none.
      const float3 surface_normal = SurfaceNormal(int2(pixel), position);
      normal = Planar(int2(pixel), position, surface_normal) ? surface_normal : 0.f;
      origin = position.xyz;
      met = 1u;
    } else if (variant == REF_SAME_START) {
      TexelSurface(id.xy, normal, origin, primary.face);
      primary.at_place = any(primary.face.normal != 0.f);
      met = 1u;
    } else {
      SurfacePoint primary_point;
      met = RefPrimary(pixel, position, surface, normal, primary_point, inside_start, met_masked, overflow);
      surface = primary_point.position;
      origin = LeavingOrigin(surface, primary_point.face_normal, primary_point.error_scale);
      face_normal = primary_point.face_normal;
      origin_behind = LeavingOrigin(surface, -face_normal, primary_point.error_scale);
      if ((ref_word & REF_DRAWN_NORMAL) != 0u) {
        normal = PixelNormal(pixel, position);
        game_normal = normal;
        primary.face = DrawnFaceOf(geo_normals[pixel]);
        if (all(primary.face.normal == 0.f)) {  // a take without drawn normals: its record's mark (fences and units' cut-outs count as plants there)
          primary.face.normal = primary_point.face_normal;
          primary.face.plant = met_masked;
        }
        primary.behind = LeavingOrigin(surface, -primary.face.normal, primary_point.error_scale);
        if (!primary.face.plant) normal = LobeNormal(normal, primary.face.normal, normalize(Camera() - surface));  // TexelSurface's
      }
      // R-781's lab stems (rt_reference.hlsli, the path starts' comment): a coverage gap's start as 14537d493's, and
      // the census of where each start sits against the camera's view.
#if defined(CONTROL_REF_GAP_OFFSET)
      if (met == 0u) {
        origin = RefOffset(surface, normal);
      }
#endif
#if defined(REF_GAP_CENSUS)
      const float3 behind = surface + normalize(surface - Camera()) * 0.01f;
      const float3 starts[4] = {origin, RefOffset(surface, normal), behind, behind};
      const uint masks[4] = {GRASS_STILL | NO_GRASS_SMOKE, GRASS_STILL | NO_GRASS_SMOKE, GRASS_STILL | NO_GRASS_SMOKE, ALL_INSTANCES & ~SMOKE};
      [unroll]
      for (uint start = 0u; start < 4u; ++start) {
        const float3 to_camera = Camera() - starts[start];
        const float reach = length(to_camera);
        camera_blocked[start] = RefBlocked(starts[start], to_camera / reach, min(GRASS_AMBIENT_RANGE, reach), masks[start], overflow) ? 1u : 0u;
      }
#endif
#if defined(REF_GRASS_SET_CENSUS)
      // R-1537: from the frozen G-buffer point (not RefPrimary's re-hit), 1 cm behind (side 0) and in front (side 1) along
      // the view ray, each instance set on its own (rt_scene.hlsli: 0x08 placed shown, 0x10 swaying, 0x20 still copies,
      // the solids, 0 the empty control): bit side x 5 + set when its segment toward the camera is blocked. R-1537 GRC3:
      // then NO_GRASS_SMOKE's members one by one (0x01 solids, 0x04 LEAVES, 0x40 CUT_OUTS, 0x80): bit 10 + side x 4 + member.
      const float3 view_ray = normalize(position.xyz - Camera());
      const float3 sides[2] = {position.xyz + view_ray * 0.01f, position.xyz - view_ray * 0.01f};
      const uint instance_sets[9] = {0x08u, 0x10u, 0x20u, NO_GRASS_SMOKE, 0u, 0x01u, LEAVES, CUT_OUTS, 0x80u};
      [unroll]
      for (uint side = 0u; side < 2u; ++side) {
        const float3 to_camera = Camera() - sides[side];
        const float reach = length(to_camera);
        [unroll]
        for (uint instance_set = 0u; instance_set < 9u; ++instance_set) {
          if (RefBlocked(sides[side], to_camera / reach, min(GRASS_AMBIENT_RANGE, reach), instance_sets[instance_set], overflow)) {
            grass_set_blocked |= 1u << (instance_set < 5u ? side * 5u + instance_set : 5u + side * 4u + instance_set);
          }
        }
      }
#if defined(REF_PLAYER_START_CENSUS)
      // R-1537 GRC4: the player's own start, RayOrigin from SurfaceNormal and Planar (rt_trace.cs_6_5.hlsl's sun and AO
      // origin; the paths', the bounce's and the reflections' is BounceOrigin; StartPast is a no-op in Attila 64, whose addon
      // binds no Rays Start Past row). Bit 18 when it is blocked toward the camera within GRASS_AMBIENT_RANGE by
      // NO_GRASS_SMOKE, 19 by the solids 0x01 alone; 20 when its ray along the normal (the AO's and the bounce's hemisphere
      // axis) is blocked within that reach; 21 when the sun's centre ray from the sun's planar start (origin + toward the
      // sun x SurfaceOffset, rt_trace.cs_6_5.hlsl's `start`) is, on pixels turned to a sun.
      const float3 start_normal = SurfaceNormal(int2(pixel), position);
      const bool start_planar = Planar(int2(pixel), position, start_normal);
      const float3 player_start = RayOrigin(StartPlace(position), start_normal, start_planar);
      const float3 to_eye = Camera() - player_start;
      const float eye_reach = length(to_eye);
      if (RefBlocked(player_start, to_eye / eye_reach, min(GRASS_AMBIENT_RANGE, eye_reach), NO_GRASS_SMOKE, overflow)) grass_set_blocked |= 1u << 18;
      if (RefBlocked(player_start, to_eye / eye_reach, min(GRASS_AMBIENT_RANGE, eye_reach), 0x01u, overflow)) grass_set_blocked |= 1u << 19;
      if (RefBlocked(player_start, start_normal, GRASS_AMBIENT_RANGE, NO_GRASS_SMOKE, overflow)) grass_set_blocked |= 1u << 20;
      const float4 toward_sun = sun[uint2(0, 0)];
      if (toward_sun.w != 0.f && dot(start_normal, toward_sun.xyz) > 0.f
          && RefBlocked(start_planar ? player_start + toward_sun.xyz * SurfaceOffset(position.w) : player_start, toward_sun.xyz,
                        GRASS_AMBIENT_RANGE, NO_GRASS_SMOKE, overflow)) {
        grass_set_blocked |= 1u << 21;
      }
#endif
#endif
    }
#else
    DrawnFace face = NO_DRAWN_FACE;  // with REF_SAME_START: ReflectPixel's
    if (variant == REF_SAME_START) {
      normal = PixelNormal(pixel, position);
      const float4 start_place = StartPlace(position);
      face = DrawnFaceAt(int2(pixel), start_place);
      origin = start_place.xyz;  // ReflectPixel's
      if (all(face.normal == 0.f)) origin = BounceOrigin(start_place, normal, Planar(int2(pixel), position, normal), view_projection[1], view_projection[3]);
      met = 1u;
    } else {
      SurfacePoint primary_point;  // the traced passes' start keeps RefOffset at `surface` (the comment in rt_reference.hlsli)
      met = RefPrimary(pixel, position, surface, normal, primary_point, inside_start, met_masked, overflow);
      if ((ref_word & REF_DRAWN_NORMAL) != 0u) {
        face_normal = primary_point.face_normal;
        surface = primary_point.position;
        origin = LeavingOrigin(surface, face_normal, primary_point.error_scale);
        normal = ViewFacingNormal(PixelNormal(pixel, position), normalize(Camera() - surface));
      } else {
        origin = RefOffset(surface, normal);
      }
    }
#endif
    // The flat soldier its rays leave: the camera ray's hit; the pixel's, by the draw's mark, where a start of the player's or no hit was taken
    // (at Sun Only too: his own card of the sun's is passed over).
    start_card = ref_met_card;
    if (variant == REF_SAME_START || met == 0u) {
      start_card = (geo_normals[pixel] == TEXEL_FLAT_SOLDIER) ? SoldierCardAt(position, position.xyz - Camera()) : NO_CARD;
    }
#if defined(REF_PATHS)
    const bool furnace = variant == REF_FURNACE;
    // The furnace's box closed for every ray (no first-ray reach: G1).
    const float first_range = ((furnace || (ref_word & REF_NO_END) != 0u) ? RefFarRange()
                                                                          : (((path_flags & PATH_AMBIENT) != 0u) ? min(bounce_range, sky_range) : bounce_range))
                              * ((RefBreak() == REF_BREAK_RANGE_HALF) ? 0.5f : 1.f);
    const float3 screen_albedo = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO;
    // The sky and the bounced light behind a sheet: only where the paths bring its sky (REF_SHEET_SEEN).
    const float bounce_share = (!furnace && (path_flags & PATH_AMBIENT) != 0u) ? ref_seen_share : 0.f;
    // What a shiny surface's shine leaves of the matte light, as the unified path tracer's first surface has it (rt_rtxdi_pt_bridge.hlsli
    // PtMatteValue): the view's half in the shine's frame, as REF_REFLECT's below, the light's by each draw's own cosine about `normal`. Not in
    // the furnace, whose hits are plain white: its sum asks the geometry alone.
    const float3 first_f0 = LobeF0(specular_f0_guide[pixel].rgb);
    const bool shares_light = (ref_word & REF_UNIFIED_HITS) != 0u && !furnace && any(first_f0 > 0.f);
    const float3 eye_direction = normalize(Camera() - surface);
    RefShares first_shares = REF_NO_SHARES;
    if (shares_light) {
      const Neighbours neighbours = LoadNeighbours(int2(pixel));
      const float3 surface_normal = SurfaceNormalOf(int2(pixel), position, neighbours);
      const float3 shine_plane = PlaneKnown(int2(pixel), position, surface_normal, neighbours, true) ? surface_normal : 0.f;
      // The bridge's own (PtLobesOf). Not ReflectAlpha: the word it asks, PATH_SQUARED_LOBE, only a reflections request has.
      const float first_roughness = saturate(guide_roughness[pixel]);
      first_shares.on = true;
      first_shares.colour = guide_albedo[pixel].rgb;
      first_shares.normal = normal;
      first_shares.eye = eye_direction;
      first_shares.alpha = first_roughness * first_roughness;
      first_shares.view = saturate(dot(LobeNormal(normal, shine_plane, eye_direction), eye_direction));
      first_shares.split = MaterialSplitOf(MaterialBrightness(first_shares.colour), first_f0, first_roughness, LobeShares(first_shares.view, first_shares.alpha));
    }
    // The direct term's rays to every light's centre, also with REF_LIGHT_DISK (ku0a_ MUST 1: u (0.5, 0.5) gave lights >= 1
    // a fixed off-centre point, frac(0.5 + R2 x index)). Each real torch's light with what the shine leaves of it.
    const float3 direct = ((ref_word & REF_DIRECT) != 0u) ? RefFirstLights(origin, origin_behind, face_normal, normal, false, false, 0.f, primary, first_shares, overflow) : 0.f;
#else
    const float roughness = GuideRoughness(saturate(guide_roughness[pixel]));
    const float alpha = ReflectAlpha(roughness);
    const bool waves = FollowsWaves(pixel, normalize(Camera() - surface));  // a river's facets, as the helper draws them (WaterFacetRay)
    if (waves && variant == REF_SAME_START) {
      face = NO_DRAWN_FACE;
      origin = BounceOrigin(StartPlace(position), float3(0.f, 1.f, 0.f), true, view_projection[1], view_projection[3]);  // ReflectPixel's
    }
    const bool mirror = !waves && ReflectsMirror(roughness);
    // Traced as the helper traces it (RefReflectionTraced). Whole (PATH_REFLECT_ENVIRONMENT) about the lobe's own normal, nothing from
    // under the surface's plane.
    const bool whole = (path_flags & PATH_REFLECT_ENVIRONMENT) != 0u;
    const bool traced = RefReflectionTraced(roughness, waves);
    const bool light = (ref_word & REF_REFLECT_LIGHT) != 0u;
    float3 plane = 0.f;
    if (whole) {
      const Neighbours neighbours = LoadNeighbours(int2(pixel));
      const float3 surface_normal = SurfaceNormalOf(int2(pixel), position, neighbours);
      if (PlaneKnown(int2(pixel), position, surface_normal, neighbours, true)) plane = surface_normal;
      if (variant == REF_SAME_START && any(plane != 0.f) && all(face.normal == 0.f) && !waves) {
        origin = BounceOrigin(StartPlace(position), plane, PlanarOf(position, plane, neighbours), view_projection[1], view_projection[3]);
      }
      normal = LobeNormal(normal, plane, normalize(Camera() - surface));
    }
    float3 tangent;
    float3 bitangent;
    RefBasis(normal, tangent, bitangent);
    const float3 view = normalize(Camera() - surface);
    const float3 view_local = float3(dot(view, tangent), dot(view, bitangent), dot(view, normal));
    // NVIDIA's material, as ReflectPixel: the Fresnel, the many bounces, over the samples and not their weights.
    const float4 f0_texel = specular_f0_guide[pixel];
#if defined(RT_HIT_MATERIALS)
    water_dry_start = f0_texel.a >= 0.5f;  // as ReflectPixel's
#endif
    const bool material = whole && (path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f;
    const float3 f0 = LobeF0(f0_texel.rgb);
    const float3 many_bounces = ((material && !mirror) ? MaterialShineBounces(alpha, max(view_local.z, 0.f), f0) : 1.f);
    // The unified path tracer's many bounces, each part's by its own F0 (rt_rtxdi_pt_bridge.hlsli PtSharesOf).
    const bool own_bounces = material && !mirror && (ref_word & REF_UNIFIED_HITS) != 0u;
    const float lost = MaterialLost(LobeShares(max(view_local.z, 0.f), alpha).x);
    const float3 f0_square = MaterialF0Square(MaterialBrightness(guide_albedo[pixel].rgb), f0);
    const float ray_begin = RayBegin(face, BounceRayTMin(position.w / UnitsPerMetre()));  // ReflectPixel's; (RefNearest begins at 0)
#endif
#if defined(RT_HIT_MATERIALS) && !defined(REF_PATHS)
    water_mirror_start = mirror;
#endif
    // The texel's and group's Sobol seeds. RefRandom hashes (texel, sample, dimension ^ the seed word), so it meets this
    // input only for dimension 0xFFFFFFFF, which none uses.
    const uint3 sobol_seeds = Pcg4d(uint4(id.xy, ref_c, ~(ref_e * REF_SEED_SPREAD))).xyz;
    [loop]
    for (uint sample = 0u; sample < ref_a; ++sample) {
      const uint in_group = ref_b + sample;
      const uint sample_index = ref_c * ref_d + in_group;
      fade_sample = sample_index + 1u;
      const float2 u = RefSobol(in_group, sobol_seeds);
#if defined(REF_PATHS)
      // The side this path leaves on, drawn before its cone, which has that side's share [NV: RTXPT PathTracerHandleHit.hlsli:116, :153]. The number
      // 0: RefIncoming's own begin at 8.
      const bool through = bounce_share > 0.f && RefRandom(id.xy, sample_index, 0u) < bounce_share;
      const float3 leaving_normal = through ? -normal : normal;
#if defined(PATH_CONE)
      const float side_share = through ? bounce_share : 1.f - bounce_share;
      path_start = ScreenCone(position.w, side_share * max(dot(RefCosineDirection(leaving_normal, u), leaving_normal), 0.f) / 3.14159265f, 1.f, side_share);
#endif
      float3 matte_left = 1.f;
      if (shares_light) matte_left = RefMatteLeft(first_shares, RefCosineDirection((variant == REF_SAME_ROUTE) ? normal : leaving_normal, u));
      const float3 direction = RefCosineDirection(normal, u);
      const bool under = UnderFace(primary.face, direction);  // no light from there, the sample counts
      const float3 start = RefStartToward(origin, primary, direction);
      if (variant == REF_PARTICLE || variant == REF_PARTICLE_SHADOWED) {
        sum += float4(RefParticleLight(origin, normal, variant == REF_PARTICLE_SHADOWED, u, overflow), 1.f);
      } else if (variant == REF_LOUT || variant == REF_SUN || variant == REF_TORCHES) {
        // The light the screen's surface sends back under the screen route's cut: its base colour x the sun's (a point of
        // its disk) and every local light's, no bounce; `sun` and `torches` the one half's light arriving.
        float sun_share;
        const float3 sun_normal = any(game_normal != 0.f) ? game_normal : normal;
        const float3 arriving = RefSurfaceLight(origin, origin_behind, face_normal, normal, sun_normal, primary, variant != REF_TORCHES, variant != REF_SUN, u, sun_share,
                                                overflow);
        // The share alone: what a shadow denoiser hands to a game that takes the angle to the disk's middle itself.
        // And whether this draw's ray left from behind the first triangle: there alone a picture may differ from one with a single start.
        if (variant == REF_SUN) {
          cut += (uint)(sun_share * 512.f + 0.5f);
          inside += (any(primary.face.normal != 0.f) ? UnderTriangle(primary.face, RefSunPoint(u)) : RefFromBehind(face_normal, RefSunPoint(u))) ? 1u : 0u;
        }
        sum += float4((variant == REF_LOUT) ? screen_albedo * arriving : arriving, 1.f);
      } else if (variant == REF_SAME_ROUTE) {
        // The helper's route model: two-sided as its HitSurfacePoint (an inside start lit as the helper lights it).
        float3 incoming = 0.f;
        if (!under) incoming = matte_left * RefRouteIncoming(start, direction, normal, first_range, id.xy, sample_index, overflow);
        sum += float4(direct + incoming, 1.f);
      } else if (inside_start && (ref_word & REF_INSIDE_DARK) != 0u) {
        // The camera's ray met a solid's back face: the texel's surface is inside it, no light (RefNearest's `inside`).
        sum.w += 1.f;
        ++inside;
      } else {
        inside += inside_start ? 1u : 0u;
        const float3 leaving = RefCosineDirection(leaving_normal, u);
        // The triangle's rule for the side the ray leaves by: a way through a sheet has its light from under the triangle, never from in front of it
        // [NV: RTXDI FullSample RAB_Surface.hlsli:316: by both normals on one side].
        DrawnFace side = primary.face;
        if (through) side.normal = -side.normal;
        float3 incoming = 0.f;
        if (!UnderFace(side, leaving)) {
          incoming = RefIncoming(RefStartToward(through ? origin_behind : origin, primary, leaving), leaving, leaving_normal, first_range, furnace, variant == REF_CONTACT_SKY, id.xy,
                                 sample_index, overflow, cut, inside);
        }
        sum += float4(direct + matte_left * incoming, 1.f);
      }
#else
      // The occlusion's rays round the normal (LIGHTS_OCCLUSION_NORMAL, rt_path.hlsli ReflectPixel): cosine-weighted, weight 1.
      // The lobe's weight w = D G2 / (4 n.v) over Heitz's visible-normal density G1 D / (4 n.v): G2 / G1 (0 below the
      // horizon). Sums: x the weight where the lobe meets a surface (traced) or is open within reflection_range (occlusion),
      // y the weight, z the same unweighted (the estimator's own share), w the samples; the aux's w the samples above the
      // horizon. REF_REFLECT_LIGHT (rt_reference.hlsli): xyz the weight x the light met (traced pixels only: the game
      // composes no light elsewhere), w the weight.
      float3 direction;
      float weight;
      if (!traced && !light && (lights_in_bounce & LIGHTS_OCCLUSION_NORMAL) != 0u) {
        direction = RefCosineDirection(normal, u);
        weight = 1.f;
      } else if (waves) {
        float density;
        direction = WaterFacetRay(UnpackWaterLobe(WaterLobeWords(pixel)), view, u, density);
        weight = 1.f;
      } else if (mirror) {
        direction = reflect(-view, normal);
        weight = 1.f;
      } else {
        const float3 half_local = RefVisibleNormal(view_local, alpha, u);
        const float3 light_local = 2.f * dot(view_local, half_local) * half_local - view_local;
        direction = normalize(tangent * light_local.x + bitangent * light_local.y + normal * light_local.z);
        weight = (RefBreak() == REF_BREAK_NO_G2G1) ? ((light_local.z > 0.f) ? 1.f : 0.f) : RefVisibleNormalWeight(view_local.z, light_local.z, alpha);
      }
#if defined(PATH_CONE)
      path_start = ScreenCone(position.w, mirror ? 1e30f : GgxReflectionDensity(view_local.z, saturate(dot(normal, normalize(view + direction))), alpha), sqrt(alpha));
#endif
      // [NV: RTXDI FullSample RAB_Surface.hlsli:310-317: no light between the shading normal's plane and the triangle's.]
      const bool above = waves || (dot(direction, normal) > 0.f && (all(face_normal == 0.f) || dot(direction, face_normal) > 0.f)
                         && dot(direction, plane) >= 0.f);
      bool counted = false;
      const float3 start = (ray_begin > 0.f) ? origin + direction * ray_begin : origin;
      if (above && traced) {
        float hit_distance;
        uint record_index;
        float3 hit_normal;
        SurfacePoint hit_point;
        bool solid_inside;  // a surface met either side: specular occlusion's share (no light read)
#if defined(RT_HIT_MATERIALS)
        const uint water_too = WaterIsSurface(true, (lights_in_bounce & LIGHTS_WATER_BENT) != 0u, mirror) ? WATER_AT_HITS : 0u;
#else
        const uint water_too = 0u;
#endif
        counted = RefNearest(start, direction, RefFarRange(), RefInstances(NO_GRASS_SMOKE) | water_too, hit_distance, record_index, hit_normal, hit_point, solid_inside, overflow);
#if defined(REF_GRASS_HITS)
        RefCountNearest(REF_RAY_FIRST_REFLECTION, start, direction, counted, hit_distance);
#endif
      } else if (above && !light) {
        counted = !RefBlocked(start, direction, reflection_range, RefInstances(NO_GRASS_SMOKE), overflow);
#if defined(REF_GRASS_HITS)
        RefCountBlocked(REF_RAY_FIRST_REFLECTION, start, direction, reflection_range, RefInstances(NO_GRASS_SMOKE), !counted, false);
#endif
      }
      if (light) {
        // RefIncoming's first ray repeats the met test's (the same query: the same hit).
        float3 met_light = counted ? RefIncoming(start, direction, normal, RefFarRange(), variant == REF_FURNACE, false, id.xy, sample_index, overflow, cut, inside)
                                   : 0.f;
        // With the game's environment a draw that meets nothing brings it (rt_path.hlsli; light_set REF_LIGHT_SET_ENVIRONMENT).
        if (traced && above && !counted && (path_flags & PATH_REFLECT_ENVIRONMENT) != 0u) met_light = SkyThroughFog(origin, direction, true) * WATER_LEFT(true, origin, direction, RefFarRange());
        if (own_bounces) {
          sum += float4(weight * MaterialShineOwn(f0, f0_square, lost, dot(view, normalize(view + direction))) * met_light, 1.f);
        } else if (material) {
          sum += float4(weight * MaterialShineFresnel(f0, dot(view, normalize(view + direction))) * many_bounces * met_light, 1.f);
        } else {
          sum += float4(weight * met_light, weight);
        }
      } else {
        sum += float4(counted ? weight : 0.f, weight, counted ? 1.f : 0.f, 1.f);
        above_count += above ? 1u : 0u;
      }
#endif
    }
  }
  // The synthetic control (REF_SCALED): the reference x ref_parameters[1].x, its numerators alone (rt_reference.hlsli).
#if defined(REF_PATHS)
  if ((ref_word & REF_SCALED) != 0u) sum.xyz *= ref_parameters[1].x;
#else
  if ((ref_word & REF_SCALED) != 0u) {
    sum *= ((ref_word & REF_REFLECT_LIGHT) != 0u) ? float4(ref_parameters[1].xxx, 1.f) : float4(ref_parameters[1].x, 1.f, ref_parameters[1].x, 1.f);
  }
#endif
  ref_group_sum[id.xy] = ref_group_sum[id.xy] + sum;
  // One census owns ref_aux's lanes (the precedence below would drop another silently); the player-start bits ride the
  // grass-set census (alone they build nothing); REF_GRASS_HITS counts in ref_state, one with another's lanes would read as both.
#if defined(REF_CAP_CENSUS) + defined(REF_GAP_CENSUS) + defined(REF_GRASS_SET_CENSUS) + defined(REF_GRASS_HITS) > 1
#error "REF_CAP_CENSUS, REF_GAP_CENSUS, REF_GRASS_SET_CENSUS and REF_GRASS_HITS: one at a time"
#endif
#if defined(REF_GRASS_HITS)
  for (uint count = 0u; count < REF_RAY_KINDS * 3u; ++count) {
    if (ref_grass_hits[count / 3u][count % 3u] != 0u) RefAddState(REF_STATE_GRASS_HITS + count * 2u, ref_grass_hits[count / 3u][count % 3u]);
  }
  if (met != 0u) RefAddState(REF_STATE_FIRST_HITS, 1u);
  if (met == 2u) RefAddState(REF_STATE_FIRST_HITS + 2u, 1u);
  if (ref_off_place != 0u) RefAddState(REF_STATE_FIRST_HITS + 4u, 1u);
#endif
#if defined(REF_PLAYER_START_CENSUS) && !defined(REF_GRASS_SET_CENSUS)
#error "REF_PLAYER_START_CENSUS needs REF_GRASS_SET_CENSUS"
#endif
#if defined(REF_CAP_CENSUS)
  ref_aux[id.xy] = ref_aux[id.xy] + uint4(met * ref_a, overflow, ref_cap_near_leaks, ref_cap_far_leaks);
#elif defined(REF_GAP_CENSUS) && defined(REF_PATHS)
  ref_aux[id.xy] = ref_aux[id.xy] + camera_blocked * ref_a;
#elif defined(REF_GRASS_SET_CENSUS) && defined(REF_PATHS)
  // x met and y the census bits, each x the samples (w), so y / w decodes the bits; z the overflow. The bits are under
  // 2^22, so y holds 1024 samples a texel at most (rt_d3d12.hpp refuses a run that asks more).
  ref_aux[id.xy] = ref_aux[id.xy] + uint4(met * ref_a, grass_set_blocked * ref_a, overflow, ref_a);
#else
  ref_aux[id.xy] = ref_aux[id.xy] + uint4(met * ref_a, overflow, cut, above_count + inside);
#endif
#endif
}
