/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's local light shadows (bridge v9; dlaa_helper/rt_d3d12.hpp), a pass after the trace: from
// each render pixel's world position a ray toward each light within reach (hard shadows, the rays stopping short of the
// light's own fixture). Up to 128 lights (bridge v31): each 8 x 8 tile (a group) lists the first 32 its pixels reach in
// the addon's order (by importance; R-930: 64 where the mask has its high plane, a pixel's bits 32-63 there), bit i of
// light_mask the list's light i (lit or out of reach); the lists in the mask's rows from light_tile_row down
// (rt_light_tiles.hlsli TileWord, a light's index a byte each, 0xFF past the end). light_tile_row 0 (an addon
// before v31, at most 32 lights): the lights' own order. With more lights in reach than LIGHT_RAYS_ALWAYS +
// LIGHT_RAYS_TURNS (a burning city: each light every pixel reaches cost ~0.18 ms at 4K) the list's first are traced
// every frame and the others in turns; one not traced keeps the last trace's bit where it saw the same surface
// (light_history, in the ambient's parity, its tiles' lists below it as the mask's). The harness at 4K: 16 lights in
// every pixel's reach 3.80 -> 3.13 ms, 32 lights 6.64 -> 5.17 ms, the bits the same as tracing all once the turns came
// round. Importance-Sampled Torch Shadows (LIGHT_IMPORTANCE) instead: LIGHT_IMPORTANCE_RAYS lights a pixel, picked by
// what they give it (ReSTIR DI's candidates: their colour, falloff and angle), stratified with one number a 8 x 8 block
// (its pixels refresh the same lights); the others keep their bits (dim lights' shadows follow slower). Steady Torch
// Shadows (LIGHT_STEADY, helpers 106 on) instead: every light the pixel reaches traced every frame (no turns, picks or kept
// bits: a still pixel's bits change only with the scene and the lights), hard (helpers 108 on): a bit can't hold a share of
// a light without noise that moves each frame, and helper106's fixed disk point a pixel was a fixed dither, black dots in
// every penumbra (Pharaoh's campaign, its torches' disk a quarter of their reach).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_lights.h -Vn RT_LIGHTS; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_LIGHTS_OMM;
// with -D LIGHTS_DI (RTXDI builds) rt_lights_di, Path-Traced Torch Light's (the tiles' members, the DI pixels' words), with
// TORCHES_IN_BOUNCE too rt_lights_di_bounce (only for Torch and Fire Shadows from the Light Bounce: DI wins there).
// TORCH_IRRADIANCE (the PATH_REGIR builds' twins, rt_lights_torch / rt_lights_bounce_torch, and with LIGHTS_DI
// rt_lights_di_torch / rt_lights_di_bounce_torch): Torch Light in Path-Traced GI's T1 too, in builds of their own (in this one it took every
// rt_lights 56 -> 64 registers, Nsight at 4K).
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_light_tiles.hlsli"

RWTexture2D<uint> light_mask : register(u22);
RWTexture2D<uint> light_history[2] : register(u32);  // the bits kept over frames

static const uint LIGHT_RAYS_ALWAYS = 4u;  // the list's first, traced every frame
static const uint LIGHT_RAYS_TURNS = 4u;   // and the others' a frame
static const uint LIGHT_IMPORTANCE_RAYS = 2u;
// Torch and Fire Shadows from the Light Bounce: a pixel's texels' ratios further apart than this hold a shadow's edge or a
// shadow narrower than a texel (a crack's): their blend lit the shadowed side; it gets its own bits (LIGHTS_RATIO_BITS).
static const float RATIO_SPREAD = 0.1f;
// The spread's rays at most this many a pixel (the bits' with Importance: 2 a pixel and their kept bits; 4 lights at every
// pixel cost 2.6 ms at 4K against the bits' 1.9).
static const uint RATIO_SPREAD_LIGHTS = 3u;

// A pixel's 64 slot bits into `texture` (light_mask or a light history): bits 32-63 in the high plane when the tiles list
// more than WORD_SLOTS. ours: a function (HLSL has no lambdas) for main's four stores.
void StoreSlots(RWTexture2D<uint> texture, uint2 pixel, uint2 slots, uint tile_lights) {
  texture[pixel] = slots.x;
  if (tile_lights > WORD_SLOTS) texture[MaskHighWord(pixel)] = slots.y;
}

// Whether a ray from `from` reaches local light `light`, stopping LIGHT_CLEARANCE short of its lamp; `soft`: to a point of
// its disk (light_size), picked by `pixel` and `index` (rt_scene.hlsli DIM_LIGHT_DISK's). Kind A (D-3 O-2, R-710):
// OCCLUDED_KIND_A.
bool LightRayReaches(uint light, float3 from, bool soft, uint2 pixel, uint index) {
  float3 to_light = lights[light].xyz - from;
  if (soft) {
    to_light += DiskPoint(normalize(to_light), light_size,
                          float2(Random(uint4(pixel, frame, DIM_LIGHT_DISK + index)), Random(uint4(pixel, frame, DIM_LIGHT_DISK + index + 1u))));
  }
  const float light_distance = length(to_light);
  return !OCCLUDED_KIND_A(from, to_light / light_distance, light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance), NO_GRASS_SMOKE);
}

// ours: each pixel's local-light bits; the tile build in rt_light_tiles.hlsli (commit:2841222cf), and with LIGHTS_DI the
// tiles' members and the DI pixels (PT DI step 4c).
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
  TileClear(index);
  GroupMemoryBarrierWithGroupSync();
  const bool inside = id.x < width && id.y < height;
  const float4 position = inside ? positions[id.xy] : 0.f;
  const bool surface = position.w > 0.f;
  const uint count = min(light_count, 128u);
  const bool tiled = light_tile_row != 0u;
  // R-930: TILE_LIGHTS where the mask has its high plane (dlaa_bridge.h LightMaskHeight), else WORD_SLOTS (an older addon's
  // mask, or no tiles).
  uint mask_width, mask_height;
  light_mask.GetDimensions(mask_width, mask_height);
  const uint tile_lights = (tiled && mask_height > MaskHighWord(0u).y) ? TILE_LIGHTS : WORD_SLOTS;
  SceneRayFlags();
  // Lights out of reach or behind a planar surface keep their bit: their own shading leaves those pixels dark (at
  // corners, cracks and edges the normal from the depth can be wrong: traced).
  float3 normal = 0.f;
  bool planar = false;
  float3 light_origin = 0.f;
  uint4 reached = 0u;
  if (surface) {
    normal = SurfaceNormal(int2(id.xy), position);
    planar = Planar(int2(id.xy), position, normal);
    light_origin = StartPast(RayOrigin(position, normal, planar), position);
    [loop]
    for (uint light = 0u; light < count; ++light) {
      const float3 to_light = lights[light].xyz - light_origin;
      const float light_distance = length(to_light);
      if (light_distance < lights[light].w && light_distance > LIGHT_RAY_FLOOR && (!planar || dot(to_light, normal) > 0.f)) reached = WithBit(reached, light);
    }
    TileReach(reached);
  }
  GroupMemoryBarrierWithGroupSync();
  TileList(index, count, tiled, tile_lights);
  GroupMemoryBarrierWithGroupSync();
  const uint parity_written = (path_flags & PATH_AMBIENT_PARITY) != 0u ? 0u : 1u;
  if (tiled && index < tile_lights / 4u) {
    light_mask[TileWord(group.xy, index)] = tile_list[index];
    light_history[parity_written][TileWord(group.xy, index)] = tile_list[index];
  }
#if defined(LIGHTS_DI)
  // The listed lights (after TileList's barrier): tile_reach with only its first tile_lights set bits (without tiles the
  // first tile_lights lights).
  if (index == 0u) di_members[group.xy] = uint4(tile_members[0], tile_members[1], tile_members[2], tile_members[3]);
#endif
  if (!inside) return;
  if (!surface) {
#if defined(TORCHES_IN_BOUNCE)
    // (Torch and Fire Shadows from the Light Bounce: the words are ratios, 1 here.)
    StoreSlots(light_mask, id.xy, uint2(((flags & (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) == (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) ? asuint(1.f) : 0xFFFFFFFFu, 0xFFFFFFFFu),
               tile_lights);
#else
    StoreSlots(light_mask, id.xy, 0xFFFFFFFFu, tile_lights);
#endif
    return;
  }
  const uint size = tile_size;
  uint2 reached_slots = 0u;  // slot bit s (SlotBit): the pixel reaches the list's light s
  [loop]
  for (uint slot = 0u; slot < size; ++slot) {
    if (SetBit(reached, ListLight(slot)) != 0u) reached_slots = WithSlot(reached_slots, slot);
  }
#if defined(LIGHTS_DI)
  // Path-Traced Torch Light (the LIGHTS_DI build, a trace that runs the DI passes): a pixel reaching more than
  // LIGHT_RAYS_ALWAYS listed lights takes RTXDI's light of its listed lights (rt_di_shade): its word 0 (each listed light
  // dark in the game's shaders; the unlisted keep the game's), its history DI_PIXEL_WORD (the DI passes' mark), its torch
  // light left to the paths' own (T2). The others trace each reached light every frame (exact bits; Importance and Steady
  // do not apply). Without the game's HDR state this frame (the sun texel's w not written yet) no pixel is DI. With Torch
  // and Fire Shadows from the Light Bounce (rt_lights_di_bounce) the word 0 is the ratio 0 for the listed lights alike
  // (rt_local_lights.hlsli: the unlisted keep the game's shadow maps); that bounce leaves these lights out.
  if (countbits(reached_slots.x) + countbits(reached_slots.y) > LIGHT_RAYS_ALWAYS && DiShadedFrame()) {
    StoreSlots(light_mask, id.xy, 0u, tile_lights);
    StoreSlots(light_history[parity_written], id.xy, uint2(DI_PIXEL_WORD, 0u), tile_lights);
#if defined(TORCH_IRRADIANCE)
    // ours: a DI pixel's torch light 0 (alpha 0: not listed), so the paths' hits there take T2 (pd4r_ S6), never a
    // stale T1 value.
    torch_irradiance[id.xy] = 0.f;
#endif
    return;
  }
  const bool steady = false;
#else
  const bool steady = (flags & LIGHT_STEADY) != 0u;
#endif
  const bool reconstructed = (flags & RECONSTRUCTED) != 0u;
  const bool soft = reconstructed && light_size > 0.f && !steady;
#if defined(TORCHES_IN_BOUNCE)
  // Torch and Fire Light in the Light Bounce (only this TORCHES_IN_BOUNCE build: the other is helper110's to the byte):
  // the paths' lights dark for the game's light shaders, untraced (their light, shadowed, comes with the bounce); their
  // kept bits stay lit (never read: the helper drops this history at a switch).
  uint2 bounce_slots = 0u;
  if ((flags & LIGHTS_IN_BOUNCE) != 0u) {
    [loop]
    for (uint slot = 0u; slot < size; ++slot) {
      if (SlotBit(reached_slots, slot) != 0u && ListLight(slot) < BOUNCE_LIGHTS) bounce_slots = WithSlot(bounce_slots, slot);
    }
    reached_slots &= ~bounce_slots;
  }
  // Torch and Fire Shadows from the Light Bounce: the word is the last bounce's shadow ratio at this surface, from its
  // texels around where the last trace saw it (by the bounce apply's weights: near, and alike in depth) whose surface
  // lies on this pixel's plane: across a corner or an edge the other face's texels, lit by a light this one's are blocked
  // from, made bright lines (the brighter face's sums outweigh), moved by every frame's jitter (ATN's debug44; the
  // harness's concave corners 12.3% of their pixel-frames over the exact light by a quarter of it, the rays' bits 0.4%).
  // Where the addon's light shaders read them (LIGHTS_RATIO_BITS), a pixel no texel serves (a corner, crack or edge, not
  // seen by the last trace, none on its plane with light, or its texels' ratios RATIO_SPREAD apart: a shadow's edge or one
  // narrower than a texel) gets its own bits instead, each reached light traced, the word's top bit set
  // (rt_local_lights.hlsli; its list's light 31 reads that bit: lit; lights 32-63 the high word's): one ratio for all its
  // lights from rays weighted by the normal from the depth went dark there. The rays stay near the bits' (the row is the faster choice; Nsight at 4K,
  // the harness with 8 lights at every pixel: 6.1 ms against the bits' 2.7): the spread's only with at most
  // RATIO_SPREAD_LIGHTS of the pixel's lights in the bounce, the others' with at most LIGHT_RAYS_ALWAYS +
  // LIGHT_RAYS_TURNS; more keep the texels' ratio as before (all faces counted). Else 1: the game's light unshadowed.
  if ((flags & (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) == (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) {
    const uint bounce_count = countbits(bounce_slots.x) + countbits(bounce_slots.y);
    const bool own_bits = (lights_in_bounce & LIGHTS_RATIO_BITS) != 0u && bounce_count <= LIGHT_RAYS_ALWAYS + LIGHT_RAYS_TURNS;
    const float spread_most = (bounce_count <= RATIO_SPREAD_LIGHTS) ? RATIO_SPREAD : 1.f;
    float2 sum = 0.f;
    float2 spread = float2(1.f, 0.f);  // the lowest and highest ratio of the texels counted
    uint2 seen_pixel;
    if ((planar || !own_bits) && any(bounce_slots != 0u) && (lights_in_bounce & LIGHTS_RATIO_VALID) != 0u && (path_flags & PATH_AMBIENT_HISTORY) != 0u
        && bounce_scale != 0u && SeenByLastTrace(position.xyz, seen_pixel)) {
      const uint read_set = ((lights_in_bounce & LIGHTS_RATIO_SET) != 0u) ? 1u : 0u;
      const float seen_depth = LastTracePosition(seen_pixel).w;
      // The texels whose surface (rt_path.hlsli TexelSurface: their block's centre pixel) lies within 1.5 texels each way
      // of the pixel: 3 a side, 4 where it falls halfway (the bounce apply's rule; the 3 x 3 around its texel, each at its
      // top-left, read the ratio 0.6 px off at Half).
      const float2 at = (float2(seen_pixel) - (float)(bounce_scale / 2u)) / (float)bounce_scale;
      const int2 first = max(int2(ceil(at - 1.5f)), 0);
      const int2 last = min(int2(floor(at + 1.5f)), int2(bounce_width, bounce_height) - 1);
      [loop]
      for (int y = first.y; y <= last.y; ++y) {
        [loop]
        for (int x = first.x; x <= last.x; ++x) {
          const int2 texel = int2(x, y);
          const float2 offset = float2(texel) - at;
          const float4 kept = light_ratio[read_set][texel];
          const float similar = saturate(1.f - abs(kept.w - seen_depth) / (0.030001808f * seen_depth));
          // Its surface as the last trace saw it, on this plane as PlanarOf takes it.
          bool on_plane = true;
          if (own_bits) {
            const float3 to_texel = LastTracePosition(min(uint2(texel) * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)).xyz - position.xyz;
            on_plane = abs(dot(to_texel, normal)) <= 0.2f * length(to_texel);
          }
          const float weight = (kept.w > 0.f && on_plane) ? exp2(-0.25f * dot(offset, offset)) * similar : 0.f;
          sum += kept.xy * weight;
          if (weight > 0.f && kept.y > 0.f) spread = float2(min(spread.x, kept.x / kept.y), max(spread.y, kept.x / kept.y));
        }
      }
    }
    uint2 word = uint2(asuint(1.f), 0xFFFFFFFFu);
    if (sum.y > 1e-8f && (!own_bits || spread.y - spread.x <= spread_most)) {
      word.x = asuint(saturate(sum.x / sum.y));
    } else if (own_bits && any(bounce_slots != 0u)) {
      word = 0xFFFFFFFFu;
      [loop]
      for (uint slot = 0u; slot < size; ++slot) {
        if (SlotBit(bounce_slots, slot) != 0u && !LightRayReaches(ListLight(slot), light_origin, soft, id.xy, ListLight(slot) * 16u)) {
          word &= ~WithSlot(0u, slot);
        }
      }
      word.x |= 0x80000000u;
    }
    StoreSlots(light_mask, id.xy, word, tile_lights);
    StoreSlots(light_history[parity_written], id.xy, 0xFFFFFFFFu, tile_lights);
#if defined(TORCH_IRRADIANCE)
    torch_irradiance[id.xy] = 0.f;  // its lights the bounce's: T2
#endif
    return;
  }
#endif
  uint2 traced = reached_slots;
  uint2 lit = 0xFFFFFFFFu;
  uint2 seen_pixel;
  const uint reached_count = countbits(reached_slots.x) + countbits(reached_slots.y);
#if defined(LIGHTS_DI)
  const bool importance = false;
#else
  const bool importance = (flags & LIGHT_IMPORTANCE) != 0u;
#endif
  if (!steady && reached_count > (importance ? LIGHT_IMPORTANCE_RAYS : LIGHT_RAYS_ALWAYS + LIGHT_RAYS_TURNS)
      && (path_flags & PATH_LIGHT_HISTORY) != 0u && SeenByLastTrace(position.xyz, seen_pixel)) {
    // The list's first LIGHT_RAYS_ALWAYS every frame, the others in turns by their place, each 8 x 8 block its own phase
    // (a light's shadows change a block at a time); a light new to the list, or not in the last trace's list where it saw
    // the surface, is traced.
    const uint parity_read = 1u - parity_written;
    const uint2 kept_bits = uint2(light_history[parity_read][seen_pixel],
                                  (tile_lights > WORD_SLOTS) ? light_history[parity_read][MaskHighWord(seen_pixel)] : 0xFFFFFFFFu);
    // The last trace's lights there (by their place in its whole list: light_previous) and those it found blocked.
    uint4 known = uint4(0xFFFFFFFFu, 0u, 0u, 0u);
    uint4 dark = uint4(~kept_bits.x, 0u, 0u, 0u);
    if (tiled) {
      known = 0u;
      dark = 0u;
      [loop]
      for (uint word = 0u; word < tile_lights / 4u; ++word) {
        const uint kept_lights = light_history[parity_read][TileWord(seen_pixel >> 3u, word)];
        [unroll]
        for (uint byte = 0u; byte < 4u; ++byte) {
          const uint previous = (kept_lights >> (byte * 8u)) & 0xFFu;
          if (previous == NO_LIGHT) continue;
          known = WithBit(known, previous);
          if (SlotBit(kept_bits, (word * 4u) + byte) == 0u) dark = WithBit(dark, previous);
        }
      }
    }
    const uint turns = max((size + LIGHT_RAYS_TURNS - 1u - min(size, LIGHT_RAYS_ALWAYS)) / LIGHT_RAYS_TURNS, 1u);
    const uint phase = frame + (id.x >> 3) + ((id.y >> 3) * 7u);
    uint2 chosen = 0u;
    if (importance) {
      // Systematic picks along the lights' weights (a light that gives more than one step takes one ray).
      float total = 0.f;
      [loop]
      for (uint slot = 0u; slot < size; ++slot) {
        float3 direction;
        float light_distance;
        if (SlotBit(reached_slots, slot) != 0u) total += Luminance(LightArriving(ListLight(slot), light_origin, normal, direction, light_distance));
      }
      const float step = total / (float)LIGHT_IMPORTANCE_RAYS;
      float next = Random(uint4(id.xy >> 3u, frame, DIM_LIGHT_IMPORTANCE)) * step;
      float running = 0.f;
      [loop]
      for (uint slot = 0u; slot < size && total > 0.f; ++slot) {
        float3 direction;
        float light_distance;
        if (SlotBit(reached_slots, slot) == 0u) continue;
        running += Luminance(LightArriving(ListLight(slot), light_origin, normal, direction, light_distance));
        if (running > next) {
          chosen = WithSlot(chosen, slot);
          next += step * ceil((running - next) / step);
        }
      }
    }
    uint2 kept_dark = 0u;  // the others the last trace found blocked
    [loop]
    for (uint slot = 0u; slot < size; ++slot) {
      const uint light = ListLight(slot);
      LIGHT_PREVIOUS_WORDS(light, words, lane)
      const uint previous = LIGHT_PREVIOUS_BYTE(light, words, lane);
      if (previous == NO_LIGHT || SetBit(known, previous) == 0u || (!importance && (slot < LIGHT_RAYS_ALWAYS || (slot + phase) % turns == 0u))) {
        chosen = WithSlot(chosen, slot);
      } else if (SlotBit(chosen, slot) == 0u && SetBit(dark, previous) != 0u) {
        kept_dark = WithSlot(kept_dark, slot);
      }
    }
    traced = reached_slots & chosen;
    lit = ~(reached_slots & kept_dark);
  }
  // Soft shadows under Ray Reconstruction: each ray to a point of the light's disk (light_size). Several rays a pixel
  // (Rays a Pixel) each from its own spot of a planar pixel, the spots turned per pixel; the bit lit where the share
  // of rays that reached the light beats a threshold uniform in [0, 1) (P(lit) = the share), which RR averages into
  // the share (hard: half). With one ray neither threshold nor turn decides anything (the bit is the ray's; its disk
  // point is Random already). Steady: each ray to the light's centre, most of a pixel's rays decide.
  // X20: under RR the threshold and the turn are white noise, new each frame (src: DLSS-RR Integration Guide 3.5,
  // p17-18: "DLSS RR assumes independent samples", "Do use high quality hash functions and white noise", avoid "screen
  // space dithering in the sampling algorithms"; Random is rt_scene.hlsli's pcg4d, the hash paper the guide cites),
  // a threshold for each light (the guide's "Correlations should be minimized between all lower-dimensional
  // projections": one shared threshold made a pixel's lights' bits move together). ours: one turn a pixel for all its
  // lights, the pixel's spots as the sun's (rt_trace). Torch Shadow Sampling Gradient (LIGHT_GRADIENT_NOISE: the helper
  // sets bit 30 on this dispatch alone, from the addon's RT_SCENE_LIGHT_GRADIENT_NOISE; rt_trace reads it as PART_SUN)
  // or CONTROL_LIGHT_GRADIENT_NOISE (tests): the interleaved gradient noise of before X20, one for all lights.
  static const uint LIGHT_GRADIENT_NOISE = 1u << 30;
  // Random's dimensions: DIM_LIGHT_DISK's indices past every light's rays (light x 16 + ray x 2 + 0 / 1 < 128 x 16):
  // the thresholds at + 2048 + light (light < 128), the turn at + 2176.
  static const uint DIM_LIGHT_THRESHOLD = DIM_LIGHT_DISK + 2048u;
  static const uint DIM_LIGHT_TURN = DIM_LIGHT_DISK + 2176u;
#if defined(CONTROL_LIGHT_GRADIENT_NOISE)
  const bool white_noise = false;
#else
  const bool white_noise = reconstructed && !steady && (flags & LIGHT_GRADIENT_NOISE) == 0u;
#endif
  const uint rays = clamp(shadow_rays, 1u, 8u);
  const float threshold = (reconstructed && !steady && (soft || rays > 1u)) ? InterleavedGradientNoise(float2(id.xy)) : 0.5f;
  const float turn = white_noise ? Random(uint4(id.xy, frame, DIM_LIGHT_TURN))
                                 : InterleavedGradientNoise(float2(id.xy) + 37.f);
  [loop]
  for (uint slot = 0u; slot < size; ++slot) {
    if (SlotBit(traced, slot) == 0u) continue;
    const uint light = ListLight(slot);
    uint reached_rays = 0u;
    [loop]
    for (uint ray = 0u; ray < rays; ++ray) {
      const float3 from = light_origin + ((rays > 1u && planar) ? PixelSpot(int2(id.xy), SpotOf(ray, turn)) : 0.f);
      if (LightRayReaches(light, from, soft, id.xy, light * 16u + ray * 2u)) ++reached_rays;
    }
    // A threshold for each light; one ray: none decides (no hash spent).
    if ((float)reached_rays <= ((white_noise && rays > 1u) ? Random(uint4(id.xy, frame, DIM_LIGHT_THRESHOLD + light)) : threshold) * (float)rays) {
      lit &= ~WithSlot(0u, slot);
    }
  }
#if defined(TORCH_IRRADIANCE)
  // Torch Light in Path-Traced GI's torch light here (PT DI step 3, T1: the paths' hits the screen shows take it,
  // rt_path.hlsli SeenDiffuseLight): the listed lights' light by their bits, kept ones too; its a 1 where the list held
  // every light reaching the tile (and none left to the Light Bounce), else the paths trace their own (T2).
  // ours: T1 (PT DI step 3, design 4): a screen hit takes rt_lights' torch light at this pixel (that tile's listed
  // lights' LightArriving times rt_lights' kept visibility bits, its own temporal reuse), no ray; probe seen / unseen
  // x1.07 at 29 / 128 lights (pd3r_ S5: gate not met, the base neither).
  float3 torch = 0.f;
  [loop]
  for (uint slot = 0u; slot < size; ++slot) {
    float3 direction;
    float light_distance;
    if (SlotBit(reached_slots & lit, slot) != 0u) torch += LightArriving(ListLight(slot), light_origin, normal, direction, light_distance);
  }
  const uint reaching = tiled ? countbits(tile_reach[0]) + countbits(tile_reach[1]) + countbits(tile_reach[2]) + countbits(tile_reach[3]) : count;
#if defined(TORCHES_IN_BOUNCE)
  const bool listed = reaching <= tile_lights && all(bounce_slots == 0u);
#else
  const bool listed = reaching <= tile_lights;
#endif
  torch_irradiance[id.xy] = float4(torch, listed ? 1.f : 0.f);
#endif
#if defined(TORCHES_IN_BOUNCE)
  StoreSlots(light_mask, id.xy, lit & ~bounce_slots, tile_lights);
#else
  StoreSlots(light_mask, id.xy, lit, tile_lights);
#endif
  StoreSlots(light_history[parity_written], id.xy, lit, tile_lights);
}
