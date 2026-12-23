/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The local lights' part of a pixel (rt_lights.cs_6_5.hlsl main's body as it stood). Included INSIDE a kernel's main
// body, as its last statements (never at file scope: the includer defines RT_LIGHTS_PIXEL_BODY around the #include);
// every thread of the group reaches it (the tile build's group barriers). Interface:
//   reads   `id` (uint3, SV_DispatchThreadID), `group` (uint3, SV_GroupID), `index` (uint, SV_GroupIndex),
//           rt_scene / rt_camera / rt_light_tiles / rt_lights.hlsli's declarations;
//   writes  light_mask and light_history (the tile words, the pixel's word), di_members (LIGHTS_DI), torch_irradiance
//           (TORCH_IRRADIANCE); the group's tile_* groupshared;
//   declares in the includer's scope its locals (inside, position, surface, count, tiled, normal, planar,
//           light_origin, reached, parity_written, size, reached_slots, ...): nothing of the includer's may share them;
//   returns from main early (out of the frame, sky, a DI pixel, the bounce's ratio word).
// Includers: rt_lights (the hybrid) and rt_pt_primary (the unified path tracing mode).
// Deviation (U2, ours + why): text, not a function: DXC 1.9.2609 reorders an inlined function's blocks and dx.op
// declarations, other bytes than main's own text (W0; rt_sun_pixel.hlsli).
#if !defined(RT_LIGHTS_PIXEL_BODY)
#error rt_lights_pixel.hlsli is a kernel main's body: define RT_LIGHTS_PIXEL_BODY around its #include there
#endif
// ours: each pixel's local-light bits; the tile build in rt_light_tiles.hlsli (commit:2841222cf), and with LIGHTS_DI the
// tiles' members and the DI pixels (PT DI step 4c).

  TileClear(index);
  GroupMemoryBarrierWithGroupSync();
  const bool inside = id.x < width && id.y < height;
  const float4 position = inside ? positions[id.xy] : 0.f;
  const bool surface = position.w > 0.f;
  const uint count = min(light_count, 128u);
  const bool tiled = light_tile_row != 0u;
  SceneRayFlags();
  // A light out of reach keeps its bit: the game's own fall-off leaves the pixel dark. Every other light is asked by a ray,
  // whichever way the surface is turned, as the sun is (rt_sun_pixel.hlsli, 90bebfa1a): the game shades with its own
  // normal, so a bump, a blade of grass or skin takes light from behind the depth's plane, and what is thick blocks that
  // ray by itself [NV: RTXPT Rtxpt\Shaders\PathTracer\PathTracerNEE.hlsli ComputeVisibilityRay: a light before the shading
  // normal gets its ray from the face's front side, also where it stands behind the triangle].
  // `front`: the lights before the pixel's plane (at corners, cracks and edges all: the normal from the depth can be wrong),
  // first in the tile's list.
  float3 normal = 0.f;
  bool planar = false;
  float3 light_origin = 0.f;
  bool at_place = false;  // light_origin is the drawn place itself
  float4 start_place = position;
  uint4 reached = 0u;
  if (surface) {
    uint4 front = 0u;
    normal = SurfaceNormal(int2(id.xy), position);
    planar = Planar(int2(id.xy), position, normal);
    start_place = StartPlace(position);
    at_place = DrawnPlace(int2(id.xy), start_place);
    if (at_place) {
      light_origin = PastHidden(start_place);
    } else {
      light_origin = StartPast(RayOrigin(start_place, normal, planar), start_place);
    }
    [loop]
    for (uint light = 0u; light < count; ++light) {
      const float3 to_light = lights[light].xyz - light_origin;
      const float light_distance = length(to_light);
      if (!(light_distance < lights[light].w && light_distance > LIGHT_RAY_FLOOR)) continue;
      reached = WithBit(reached, light);
      if (!planar || dot(to_light, normal) > 0.f) front = WithBit(front, light);
    }
    TileReach(front, reached);
  }
  GroupMemoryBarrierWithGroupSync();
  TileList(index, count, tiled);
  GroupMemoryBarrierWithGroupSync();
#if defined(PT_PRIMARY) && defined(CONTROL_PT_TILE)
  // Test (M3, a control build's mode kernels): the list's first two slots swapped where it has two.
  if (index == 0u && tile_size >= 2u) {
    const uint first = tile_list[0];
    tile_list[0] = (first & 0xFFFF0000u) | ((first & 0xFFu) << 8u) | ((first >> 8u) & 0xFFu);
  }
  GroupMemoryBarrierWithGroupSync();
#endif
  const uint parity_written = (path_flags & PATH_AMBIENT_PARITY) != 0u ? 0u : 1u;
#if defined(LIGHTS_DI)
  // Torch and Fire Lights "All": every surface's torches are the DI passes' picks from the whole list. The game's light
  // shaders know it by the marker in the lists' first texel (rt_local_lights.hlsli); the history keeps that tile's list.
  const bool whole_list = tiled && (lights_in_bounce & LIGHTS_ALL) != 0u && DiShadedFrame();
#endif
  if (tiled && index < 8u) {
#if defined(LIGHTS_DI)
    light_mask[TileWord(group.xy, index)] = (whole_list && all(id.xy == 0u)) ? RT_LIGHT_LIST_MARKER : tile_list[index];
#else
    light_mask[TileWord(group.xy, index)] = tile_list[index];
#endif
    light_history[parity_written][TileWord(group.xy, index)] = tile_list[index];
  }
#if defined(LIGHTS_DI)
  // The listed lights (after TileList's barrier) as a set.
  if (index == 0u) di_members[group.xy] = uint4(tile_members[0], tile_members[1], tile_members[2], tile_members[3]);
#endif
#if defined(PT_DI_FUSED)
  // Arm F: the fused DI initial below reads this group's tile words (DiInitialSample) and members (RAB_GetGBufferSurface)
  // written above by threads 0-7: made visible to the group first (every thread reaches this).
  DeviceMemoryBarrierWithGroupSync();
#endif
  if (!inside) return;
  if (!surface) {
#if defined(TORCHES_IN_BOUNCE)
    // (Torch and Fire Shadows from the Light Bounce: the words are ratios, 1 here.)
    light_mask[id.xy] = ((flags & (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) == (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) ? asuint(1.f) : 0xFFFFFFFFu;
#else
    light_mask[id.xy] = 0xFFFFFFFFu;
#endif
    return;
  }
  const uint size = tile_size;
  uint reached_slots = 0u;  // bit s: the pixel reaches the list's light s
  [loop]
  for (uint slot = 0u; slot < size; ++slot) {
    if (SetBit(reached, ListLight(slot)) != 0u) reached_slots |= 1u << slot;
  }
#if defined(LIGHTS_DI)
  // Path-Traced Torch Light (the LIGHTS_DI build, a trace that runs the DI passes): a pixel reaching more than
  // LIGHT_RAYS_ALWAYS listed lights takes RTXDI's light of its listed lights (rt_di_shade): its word 0 (each listed light
  // dark in the game's shaders; the unlisted keep the game's), its history DI_PIXEL_WORD (the DI passes' mark), its torch
  // light left to the paths' own (T2). The others trace each reached light every frame (exact bits; Importance and Steady
  // do not apply). Without the game's HDR state this frame (the sun texel's w not written yet) no pixel is DI. With Torch
  // and Fire Shadows from the Light Bounce (rt_lights_di_bounce) the word 0 is the ratio 0 for the listed lights alike
  // (rt_local_lights.hlsli: the unlisted keep the game's shadow maps); that bounce leaves these lights out.
  // [OURS: exact: a pixel reaching at most LIGHT_RAYS_ALWAYS listed lights has a ray for each, so nothing is left to pick
  // or reuse; RTXDI samples such a pixel too (ATN 12-20, Q13). With the whole list every pixel is a DI pixel: a tile's list
  // does not hold all the torches that reach it.]
  // With the sun in the memory too (PATH_LIGHT_MEMORY).
  if (whole_list || (((path_flags & PATH_LIGHT_MEMORY) != 0u || countbits(reached_slots) > LIGHT_RAYS_ALWAYS) && DiShadedFrame())) {
    light_mask[id.xy] = 0u;
    light_history[parity_written][id.xy] = DI_PIXEL_WORD;
#if defined(TORCH_IRRADIANCE)
    // ours: a DI pixel's torch light 0 (alpha 0: not listed), so the paths' hits there take T2 (pd4r_ S6), never a
    // stale T1 value.
    torch_irradiance[id.xy] = 0.f;
#endif
#if defined(PT_DI_FUSED)
    // The unified mode's fused arms (rt_pt_primary): the DI pixel's initial reservoir here, as rt_di_initial.hlsl's pass
    // (its surface, its origin kept as a half-float offset in di_origin, its sampler, the store). The origin is this
    // pixel's light_origin: rt_di_initial's own StartPast(RayOrigin(...)) from the same position, normal and planar.
    RAB_Surface di_surface = RAB_GetGBufferSurface(int2(id.xy), false);
    if (RAB_IsSurfaceValid(di_surface)) {
      float3 di_start = light_origin;
      if (OnTracedGround(start_place)) di_start += normal * (length(light_origin - position.xyz) * (1.f / 1024.f));  // rt_di_initial.hlsl's
      const float3 di_offset = f16tof32(f32tof16(di_start - position.xyz));
      di_origin[DiParity()][id.xy] = float4(di_offset, at_place ? 1.f : 0.f);
      di_surface.at_place = at_place;
      di_surface.origin = position.xyz + di_offset;
      if ((di_flags & DI_SUN) != 0u) {
        float sun_t_min;
        float3 sun_start = PixelSunStart(int2(id.xy), start_place, normal, sun[uint2(0, 0)].xyz, sun_t_min);
        if (OnTracedGround(start_place)) sun_start += normal * (length(sun_start - position.xyz) * (1.f / 1024.f));  // rt_di_initial.hlsl's
        const float3 sun_offset = f16tof32(f32tof16(sun_start - position.xyz));
        di_sun_origin[DiParity()][id.xy] = float4(sun_offset, 0.f);
        di_surface.sun_origin = position.xyz + sun_offset;
      }
#if defined(CONTROL_PT_DI_SEED)
      // Test (M2, a control build's fused arms): another seed.
      RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_INITIAL + 1u));
#else
      RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_INITIAL));
#endif
      RAB_LightSample picked;
      RTXDI_StoreDIReservoir(DiInitialSample(id.xy, di_surface, rng, picked), DiReservoirParameters(), id.xy, DI_INITIAL_ARRAY);
    }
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
  uint bounce_slots = 0u;
  if ((flags & LIGHTS_IN_BOUNCE) != 0u) {
    [loop]
    for (uint slot = 0u; slot < size; ++slot) {
      if (((reached_slots >> slot) & 1u) != 0u && ListLight(slot) < BOUNCE_LIGHTS) bounce_slots |= 1u << slot;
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
  // (rt_local_lights.hlsli; its list's light 31 reads that bit: lit): one ratio for all its lights from rays weighted by
  // the normal from the depth went dark there. The rays stay near the bits' (the row is the faster choice; Nsight at 4K,
  // the harness with 8 lights at every pixel: 6.1 ms against the bits' 2.7): the spread's only with at most
  // RATIO_SPREAD_LIGHTS of the pixel's lights in the bounce, the others' with at most LIGHT_RAYS_ALWAYS +
  // LIGHT_RAYS_TURNS; more keep the texels' ratio as before (all faces counted). Else 1: the game's light unshadowed.
  if ((flags & (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) == (LIGHTS_IN_BOUNCE | LIGHT_RATIO)) {
    const uint bounce_count = countbits(bounce_slots);
    const bool own_bits = (lights_in_bounce & LIGHTS_RATIO_BITS) != 0u && bounce_count <= LIGHT_RAYS_ALWAYS + LIGHT_RAYS_TURNS;
    const float spread_most = (bounce_count <= RATIO_SPREAD_LIGHTS) ? RATIO_SPREAD : 1.f;
    float2 sum = 0.f;
    float2 spread = float2(1.f, 0.f);  // the lowest and highest ratio of the texels counted
    uint2 seen_pixel;
    if ((planar || !own_bits) && bounce_slots != 0u && (lights_in_bounce & LIGHTS_RATIO_VALID) != 0u && (path_flags & PATH_AMBIENT_HISTORY) != 0u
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
    uint word = asuint(1.f);
    if (sum.y > 1e-8f && (!own_bits || spread.y - spread.x <= spread_most)) {
      word = asuint(saturate(sum.x / sum.y));
    } else if (own_bits && bounce_slots != 0u) {
      word = 0xFFFFFFFFu;
      [loop]
      for (uint slot = 0u; slot < size; ++slot) {
        if (((bounce_slots >> slot) & 1u) != 0u && !LightRayReaches(ListLight(slot), light_origin, soft, id.xy, ListLight(slot) * 16u, at_place)) {
          word &= ~(1u << slot);
        }
      }
      word |= 0x80000000u;
    }
    light_mask[id.xy] = word;
    light_history[parity_written][id.xy] = 0xFFFFFFFFu;
#if defined(TORCH_IRRADIANCE)
    torch_irradiance[id.xy] = 0.f;  // its lights the bounce's: T2
#endif
    return;
  }
#endif
  uint traced = reached_slots;
  uint lit = 0xFFFFFFFFu;
  uint2 seen_pixel;
  const uint reached_count = countbits(reached_slots);
#if defined(LIGHTS_DI)
  const bool importance = false;
#else
  const bool importance = (flags & LIGHT_IMPORTANCE) != 0u;
#endif
  if (!steady && reached_count > (importance ? LIGHT_IMPORTANCE_RAYS : LIGHT_RAYS_ALWAYS + LIGHT_RAYS_TURNS)
      && (path_flags & PATH_LIGHT_HISTORY) != 0u && SeenByLastTrace(position.xyz, seen_pixel)) {
    // The list's first LIGHT_RAYS_ALWAYS every frame, the others in turns by their place (each pixel its own random turn:
    // below); a light new to the list, or not in the last trace's list where it saw the surface, is traced.
    const uint parity_read = 1u - parity_written;
    const uint kept_bits = light_history[parity_read][seen_pixel];
    // The last trace's lights there (by their place in its whole list: light_previous) and those it found blocked.
    uint4 known = uint4(0xFFFFFFFFu, 0u, 0u, 0u);
    uint4 dark = uint4(~kept_bits, 0u, 0u, 0u);
    if (tiled) {
      known = 0u;
      dark = 0u;
      [loop]
      for (uint word = 0u; word < 8u; ++word) {
        const uint kept_lights = light_history[parity_read][TileWord(seen_pixel >> 3u, word)];
        [unroll]
        for (uint byte = 0u; byte < 4u; ++byte) {
          const uint previous = (kept_lights >> (byte * 8u)) & 0xFFu;
          if (previous == NO_LIGHT) continue;
          known = WithBit(known, previous);
          if (((kept_bits >> ((word * 4u) + byte)) & 1u) == 0u) dark = WithBit(dark, previous);
        }
      }
    }
    const uint turns = max((size + LIGHT_RAYS_TURNS - 1u - min(size, LIGHT_RAYS_ALWAYS)) / LIGHT_RAYS_TURNS, 1u);
    // The turn and the importance picks' start take numbers of their own per pixel and frame (under Ray Reconstruction
    // R-2015, ATN 12-19; without it R-2379, ATN 12-20 Q32), RTXDI's form (its sampler seeded by the pixel, the frame and the
    // pass, each local light pick a draw of the pixel's sampler [NV: RTXDI-Library
    // Include/Rtxdi/Utils/RandomSamplerState.hlsli:30-38, DI/InitialSampling.hlsli:272-283]), as the RR guide asks [NV:
    // DLSS-RR Integration Guide 3.5, rrg.txt:712-715 independent samples with minimal correlation in space and time, white
    // noise, :727-728 no screen-space dithering or sampling patterns shared across the screen, :742-744 the temporal reuse
    // step randomized]. The turn is a random group of the lights each frame: a light is traced in 1 / turns of the frames
    // on average, not surely once every turns frames. [OURS: the kept bits stay (the lights not traced keep the last
    // trace's bit, their temporal reuse); the RR guide's randomized reuse step is this random group.] Measured behind RR
    // with a still camera, a phase and start shared by each 8 x 8 block was a little better (turns: noise by 0.0002, edges
    // by 0.0004; picks: bias by 0.0005); NVIDIA's form stays (ATN).
#if defined(CONTROL_TURNS_SWAPPED)
#define OWN_TURNS false  // tests only: the 8 x 8 blocks' shared phase and start
#else
#define OWN_TURNS true
#endif
    const uint phase = OWN_TURNS ? (uint)(Random(uint4(id.xy, frame, DIM_LIGHT_IMPORTANCE + 1u)) * (float)turns)
                                 : frame + (id.x >> 3) + ((id.y >> 3) * 7u);
    uint chosen = 0u;
    if (importance) {
      // Systematic picks along the lights' weights (a light that gives more than one step takes one ray).
      float total = 0.f;
      [loop]
      for (uint slot = 0u; slot < size; ++slot) {
        if (((reached_slots >> slot) & 1u) != 0u) total += PickWeight(ListLight(slot), light_origin, normal, planar);
      }
      const float step = total / (float)LIGHT_IMPORTANCE_RAYS;
      float next = Random(uint4(OWN_TURNS ? id.xy : (id.xy >> 3u), frame, DIM_LIGHT_IMPORTANCE)) * step;
      float running = 0.f;
      [loop]
      for (uint slot = 0u; slot < size && total > 0.f; ++slot) {
        if (((reached_slots >> slot) & 1u) == 0u) continue;
        running += PickWeight(ListLight(slot), light_origin, normal, planar);
        if (running > next) {
          chosen |= 1u << slot;
          next += step * ceil((running - next) / step);
        }
      }
    }
    uint kept_dark = 0u;  // the others the last trace found blocked
    [loop]
    for (uint slot = 0u; slot < size; ++slot) {
      const uint light = ListLight(slot);
      LIGHT_PREVIOUS_WORDS(light, words, lane)
      const uint previous = LIGHT_PREVIOUS_BYTE(light, words, lane);
      if (previous == NO_LIGHT || SetBit(known, previous) == 0u || (!importance && (slot < LIGHT_RAYS_ALWAYS || (slot + phase) % turns == 0u))) {
        chosen |= 1u << slot;
      } else if (((chosen >> slot) & 1u) == 0u && SetBit(dark, previous) != 0u) {
        kept_dark |= 1u << slot;
      }
    }
    traced = reached_slots & chosen;
    lit = ~(reached_slots & kept_dark);
  }
  // Soft shadows under Ray Reconstruction: each ray to a point of the light's sphere (light_size). Several rays a pixel
  // (Rays a Pixel) each from its own spot of a planar pixel, the spots turned per pixel; the bit lit where the share
  // of rays that reached the light beats a threshold uniform in [0, 1) (P(lit) = the share), which RR, or off RR the
  // game's own TAA / DLSS, averages into the share. With one ray neither threshold nor turn decides anything (the bit is
  // the ray's; its point is Random already). Steady: each ray to the light's centre, most of a pixel's rays decide.
  // X20 (off RR too: R-2379, ATN Q32): the threshold and the turn are white noise, new each frame, draws of the pixel's own
  // [NV: RTXDI-Library Include/Rtxdi/Utils/RandomSamplerState.hlsli:30-38] (src: DLSS-RR Integration Guide 3.5,
  // p17-18: "DLSS RR assumes independent samples", "Do use high quality hash functions and white noise", avoid "screen
  // space dithering in the sampling algorithms"; Random is rt_scene.hlsli's pcg4d, the hash paper the guide cites),
  // a threshold for each light (the guide's "Correlations should be minimized between all lower-dimensional
  // projections": one shared threshold made a pixel's lights' bits move together). ours: one turn a pixel for all its
  // lights, the pixel's spots as the sun's (rt_trace). Torch Shadow Sampling Gradient (LIGHT_GRADIENT_NOISE: the helper
  // sets bit 30 on this dispatch alone, from the addon's RT_SCENE_LIGHT_GRADIENT_NOISE; rt_trace reads it as PART_SUN)
  // or CONTROL_LIGHT_GRADIENT_NOISE (tests): the interleaved gradient noise of before X20, one for all lights (off RR:
  // half of the rays decide, the turn that noise's).
  static const uint LIGHT_GRADIENT_NOISE = 1u << 30;
  // Random's dimensions: DIM_LIGHT_DISK's indices past every light's rays (light x 16 + ray x 2 + 0 / 1 < 128 x 16):
  // the thresholds at + 2048 + light (light < 128), the turn at + 2176.
  static const uint DIM_LIGHT_THRESHOLD = DIM_LIGHT_DISK + 2048u;
  static const uint DIM_LIGHT_TURN = DIM_LIGHT_DISK + 2176u;
#if defined(CONTROL_LIGHT_GRADIENT_NOISE)
  const bool white_noise = false;
#else
  const bool white_noise = !steady && (flags & LIGHT_GRADIENT_NOISE) == 0u;
#endif
  const uint rays = clamp(shadow_rays, 1u, 8u);
  const float threshold = (reconstructed && !steady && (soft || rays > 1u)) ? InterleavedGradientNoise(float2(id.xy)) : 0.5f;
  const float turn = white_noise ? Random(uint4(id.xy, frame, DIM_LIGHT_TURN))
                                 : InterleavedGradientNoise(float2(id.xy) + 37.f);
  [loop]
  for (uint slot = 0u; slot < size; ++slot) {
    if (((traced >> slot) & 1u) == 0u) continue;
    const uint light = ListLight(slot);
    uint reached_rays = 0u;
    [loop]
    for (uint ray = 0u; ray < rays; ++ray) {
      const float3 from = light_origin + ((rays > 1u && planar) ? PixelSpot(int2(id.xy), SpotOf(ray, turn)) : 0.f);
      if (LightRayReaches(light, from, soft, id.xy, light * 16u + ray * 2u, at_place)) ++reached_rays;
    }
    // A threshold for each light; one ray: none decides (no hash spent).
    if ((float)reached_rays <= ((white_noise && rays > 1u) ? Random(uint4(id.xy, frame, DIM_LIGHT_THRESHOLD + light)) : threshold) * (float)rays) {
      lit &= ~(1u << slot);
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
    if ((((reached_slots & lit) >> slot) & 1u) != 0u) torch += LightArriving(ListLight(slot), light_origin, normal, direction, light_distance);
  }
  const uint reaching = tiled ? SetCount(uint4(tile_front[0], tile_front[1], tile_front[2], tile_front[3])) : count;
#if defined(TORCHES_IN_BOUNCE)
  const bool listed = reaching <= TILE_LIGHTS && bounce_slots == 0u;
#else
  const bool listed = reaching <= TILE_LIGHTS;
#endif
  torch_irradiance[id.xy] = float4(torch, listed ? 1.f : 0.f);
#endif
#if defined(TORCHES_IN_BOUNCE)
  light_mask[id.xy] = lit & ~bounce_slots;
#else
  light_mask[id.xy] = lit;
#endif
  light_history[parity_written][id.xy] = lit;
